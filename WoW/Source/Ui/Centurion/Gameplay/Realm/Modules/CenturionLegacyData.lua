-- CenturionLegacyData.lua - what the client knows about the Legacy system.
--
-- The server (Eternity only) describes the perk trees, the reward track and the challenges once
-- at login, then sends the account's and the character's state after every change. Both arrive
-- as CCGAME addon messages, "LEGACY:<record>"; the contract is D:\mados-forever\protocol\legacy.md.
-- On every other realm nothing ever arrives, and the whole Legacy UI stays hidden.
--
-- This file holds no frames that show anything: it reads the records, keeps the points a player
-- has placed but not applied yet, and answers questions. The window (CenturionLegacyWindow.lua and
-- the page files after it) draws from it and listens through CenturionLegacy.Listen.
--
-- Rules for placing points, the same ones the server checks on Apply:
--   * a rank costs one point. Tournament characters get the full cap even on a new account.
--   * a perk behind a gate needs that many points in perks of its tree that stand before the gate;
--   * a perk with arrows pointing at it needs one of those perks at full rank. An arrow from a
--     perk that is not for sale is drawn but asks for nothing.

RegisterForSavePerCharacter("CENTURION_LEGACY_UNVIEWED");

CenturionLegacy = {};
local Legacy = CenturionLegacy;

local PREFIX_IN, PREFIX_OUT = "CCGAME", "CCGAMEREQ";
local VERB = "LEGACY:";
local ASK_AFTER = 4;         -- seconds in the world without a word from the server
local COMMIT_TIMEOUT = 10;   -- seconds to wait for the answer to Apply

local NODE_NEVER_PURCHASABLE = 2;

Legacy.REWARD_ITEM = 1;
Legacy.REWARD_TITLE = 2;
Legacy.REWARD_SPELL = 3;
Legacy.REWARD_GOLD = 4;
Legacy.REWARD_HONOR = 5;
Legacy.REWARD_QUEST = 6;

-- The server's perk numbers the client has to act on itself.
Legacy.PERK_TALENTED = 10;
Legacy.PERK_FREQUENT_FLIER = 12;

local defs, state;               -- the last complete blocks, nil until they came
local newDefs, newState;         -- the blocks being received
local staged = {};               -- node -> rank placed but not applied
local cascade;                   -- what the last refund took along: { node, rank, ranks }
local committing;                -- GetTime() of the Apply still waiting for its answer
local off;                       -- the server said the system does not cover this character
local listeners = {};

-- ------------------------------------------------------------------ listeners

-- fn(event, ...) with event one of DEFS, STATE, STAGED, OFF, RESULT, EARN, UNVIEWED.
function Legacy.Listen(fn)
	table.insert(listeners, fn);
end

local function Tell(event, ...)
	for _, fn in ipairs(listeners) do
		fn(event, ...);
	end
end

local function Send(request)
	local name = UnitName("player");
	if ( name and SendAddonMessage ) then
		SendAddonMessage(PREFIX_OUT, VERB .. request, "WHISPER", name);
	end
end
Legacy.Send = Send;

-- ------------------------------------------------------------------ records

local function Fields(text)
	local list = {};
	for field in string.gmatch(text, "%S+") do
		list[#list + 1] = field;
	end
	return list;
end

local function Numbers(text)
	local list = {};
	for number in string.gmatch(text or "", "%-?%d+") do
		list[#list + 1] = tonumber(number);
	end
	return list;
end

-- "a:b,c:d" -> fn({ "a", "b" }), fn({ "c", "d" })
local function EachItem(text, fn)
	for item in string.gmatch(text or "", "[^,]+") do
		local parts = {};
		for part in string.gmatch(item .. ":", "([^:]*):") do
			parts[#parts + 1] = part;
		end
		fn(parts);
	end
end

local function Count(t)
	local n = 0;
	for _ in pairs(t) do
		n = n + 1;
	end
	return n;
end

local function FinishDefs(counts)
	local d = newDefs;
	newDefs = nil;
	if ( not d ) then
		return;
	end

	local entries = 0;
	for _, list in pairs(d.entries) do
		entries = entries + #list;
	end
	local got = { #d.trees, Count(d.nodes), entries, #d.edges, Count(d.challenges), #d.rewards };
	for i, expected in ipairs(counts) do
		if ( got[i] ~= expected ) then
			-- A record was lost: ask once more, and show nothing half-built meanwhile.
			if ( not Legacy.askedAgain ) then
				Legacy.askedAgain = true;
				Send("DEFS");
			end
			return;
		end
	end

	table.sort(d.trees, function(a, b)
		if ( a.order ~= b.order ) then
			return a.order < b.order;
		end
		return a.id < b.id;
	end);
	table.sort(d.rewards, function(a, b)
		if ( a.level ~= b.level ) then
			return a.level < b.level;
		end
		return a.id < b.id;
	end);
	for id, node in pairs(d.nodes) do
		-- One entry holds all the ranks of an ordinary perk; a tiered perk has an entry per rank.
		local list = d.entries[id] or {};
		table.sort(list, function(a, b) return a.index < b.index; end);
		node.spells = {};
		for _, entry in ipairs(list) do
			for _, spell in ipairs(entry.spells) do
				node.spells[#node.spells + 1] = spell;
			end
		end
		node.sources = {};
	end
	for _, edge in ipairs(d.edges) do
		local target = d.nodes[edge.to];
		if ( target ) then
			table.insert(target.sources, edge.from);
		end
	end

	defs = d;
	off = nil;
	Tell("DEFS");
end

local function FinishState()
	local s = newState;
	newState = nil;
	if ( not s ) then
		return;
	end
	-- The server counts committed ranks in spent. Keep them in the budget when
	-- previewing refunds, even if the account itself has earned no points.
	s.budget = math.min(s.cap, s.available + s.spent);
	if ( state and s.budget < state.budget ) then
		staged, cascade = {}, nil;
	end
	state = s;
	off = nil;
	-- What the server now says is no longer a pending change.
	for node, rank in pairs(staged) do
		if ( rank == (s.ranks[node] or 0) ) then
			staged[node] = nil;
		end
	end
	Tell("STATE");
end

local Read = {};

function Read.DEFS(f)
	newDefs = { version = tonumber(f[1]), currency = tonumber(f[2]), cap = tonumber(f[3]) or 0,
		faction = tonumber(f[4]), trees = {}, nodes = {}, entries = {}, edges = {}, challenges = {}, rewards = {} };
end

function Read.TREE(f)
	if ( newDefs ) then
		table.insert(newDefs.trees, { id = tonumber(f[1]), config = tonumber(f[2]), flags = tonumber(f[3]) or 0,
			order = tonumber(f[4]) or 0 });
	end
end

function Read.NODE(f)
	local id = tonumber(f[1]);
	if ( newDefs and id ) then
		local flags = tonumber(f[6]) or 0;
		newDefs.nodes[id] = { id = id, tree = tonumber(f[2]), x = tonumber(f[3]) or 0, y = tonumber(f[4]) or 0,
			type = tonumber(f[5]) or 0, flags = flags, maxRanks = tonumber(f[7]) or 0, gate = tonumber(f[8]) or 0,
			perk = tonumber(f[9]) or 0, forSale = bit.band(flags, NODE_NEVER_PURCHASABLE) == 0 };
	end
end

function Read.ENTRY(f)
	local node = tonumber(f[1]);
	if ( newDefs and node ) then
		newDefs.entries[node] = newDefs.entries[node] or {};
		table.insert(newDefs.entries[node], { index = tonumber(f[2]) or 0, id = tonumber(f[3]),
			definition = tonumber(f[4]), maxRanks = tonumber(f[5]) or 0, spells = Numbers(f[6]) });
	end
end

function Read.EDGE(f)
	if ( newDefs ) then
		table.insert(newDefs.edges, { from = tonumber(f[1]), to = tonumber(f[2]) });
	end
end

function Read.CHAL(f)
	if ( newDefs ) then
		EachItem(f[1], function(part)
			local id = tonumber(part[1]);
			if ( id ) then
				newDefs.challenges[id] = { id = id, points = tonumber(part[2]) or 0, hardcore = part[3] == "1" };
			end
		end);
	end
end

function Read.TRWD(f)
	if ( newDefs ) then
		table.insert(newDefs.rewards, { id = tonumber(f[1]), level = tonumber(f[2]) or 0, kind = tonumber(f[3]) or 0,
			param1 = tonumber(f[4]) or 0, param2 = tonumber(f[5]) or 0, perCharacter = f[6] == "1" });
	end
end

function Read.DEFSEND(f)
	local counts = {};
	for i, field in ipairs(f) do
		counts[i] = tonumber(field);
	end
	FinishDefs(counts);
end

function Read.STATE(f)
	newState = { earned = tonumber(f[1]) or 0, available = tonumber(f[2]) or 0, cap = tonumber(f[3]) or 0,
		spent = tonumber(f[4]) or 0, level = tonumber(f[5]) or 0, maxLevel = tonumber(f[6]) or 0,
		progress = tonumber(f[7]) or 0, next = tonumber(f[8]) or 1,
		ranks = {}, challenges = {}, claimed = {}, noReagent = {} };
end

function Read.RANKS(f)
	if ( newState ) then
		EachItem(f[1], function(part)
			local id, rank = tonumber(part[1]), tonumber(part[2]);
			if ( id and rank ) then
				newState.ranks[id] = rank;
			end
		end);
	end
end

function Read.EARNED(f)
	if ( newState ) then
		EachItem(f[1], function(part)
			local id = tonumber(part[1]);
			if ( id ) then
				newState.challenges[id] = { date = tonumber(part[2]) or 0, mine = part[3] == "1", name = part[4] };
			end
		end);
	end
end

function Read.CLAIMED(f)
	if ( newState ) then
		for _, id in ipairs(Numbers(f[1])) do
			newState.claimed[id] = true;
		end
	end
end

function Read.NOREAGENT(f)
	if ( newState ) then
		for _, id in ipairs(Numbers(f[1])) do
			newState.noReagent[id] = true;
		end
	end
end

function Read.STATEEND()
	FinishState();
end

function Read.EARN(f)
	local id = tonumber(f[1]);
	if ( id ) then
		Legacy.MarkUnviewed(id);
		Tell("EARN", id, tonumber(f[4]) or 0);
	end
end

function Read.RESULT(f)
	local what, code = f[1], tonumber(f[2]) or 0;
	if ( what == "SET" or what == "RESET" ) then
		committing = nil;
		if ( code == 0 ) then
			staged = {};
			cascade = nil;
		end
	end
	Tell("RESULT", what, code, tonumber(f[3]));
	if ( what == "SET" or what == "RESET" ) then
		Tell("STAGED");
	end
end

function Read.OFF()
	off = true;
	defs, state, newDefs, newState, committing, cascade = nil, nil, nil, nil, nil, nil;
	staged = {};
	Tell("OFF");
end

-- One addon message. Returns true when it was a Legacy record.
function Legacy.OnMessage(text)
	if ( type(text) ~= "string" or string.sub(text, 1, #VERB) ~= VERB ) then
		return false;
	end
	local kind, rest = string.match(text, "^LEGACY:(%u+)%s*(.*)$");
	local reader = kind and Read[kind];
	if ( reader ) then
		reader(Fields(rest));
	end
	return true;
end

-- ------------------------------------------------------------------ the account and the character

-- Is there anything to show on this realm, for this character?
function Legacy.IsActive()
	return defs ~= nil and state ~= nil and not off;
end

function Legacy.HasTournamentPoints()
	return state and state.budget > state.earned;
end

function Legacy.IsUnlocked()
	return Legacy.IsActive() and (state.level > 0 or state.budget > 0);
end

function Legacy.GetTrees()
	return defs and defs.trees or {};
end

function Legacy.GetNode(id)
	return defs and defs.nodes[id];
end

function Legacy.GetNodes(tree)
	local list = {};
	if ( defs ) then
		for _, node in pairs(defs.nodes) do
			if ( node.tree == tree ) then
				list[#list + 1] = node;
			end
		end
		table.sort(list, function(a, b)
			if ( a.x ~= b.x ) then
				return a.x < b.x;
			end
			if ( a.y ~= b.y ) then
				return a.y < b.y;
			end
			return a.id < b.id;
		end);
	end
	return list;
end

function Legacy.GetEdges(tree)
	local list = {};
	for _, edge in ipairs(defs and defs.edges or {}) do
		local from, to = defs.nodes[edge.from], defs.nodes[edge.to];
		if ( from and to and from.tree == tree ) then
			list[#list + 1] = edge;
		end
	end
	return list;
end

function Legacy.GetEarned()
	return state and state.earned or 0;
end

function Legacy.GetCap()
	return state and state.cap or defs and defs.cap or 0;
end

-- The points every challenge of the realm adds up to.
function Legacy.GetTotalPoints()
	local total = 0;
	for _, challenge in pairs(defs and defs.challenges or {}) do
		total = total + challenge.points;
	end
	return total;
end

-- level, highest level with a reward, progress inside the level, size of the level
function Legacy.GetTrack()
	if ( not state ) then
		return 0, 0, 0, 1;
	end
	return state.level, state.maxLevel, state.progress, math.max(1, state.next);
end

function Legacy.GetRewards()
	return defs and defs.rewards or {};
end

function Legacy.IsClaimed(reward)
	return state and state.claimed[reward] or false;
end

function Legacy.Claim(reward)
	Send("CLAIM " .. reward);
end

-- The rank the server knows of (what the character really has).
function Legacy.GetAppliedRank(node)
	return state and state.ranks[node] or 0;
end

function Legacy.GetPerkRank(perk)
	for id, node in pairs(defs and defs.nodes or {}) do
		if ( node.perk == perk ) then
			return Legacy.GetAppliedRank(id);
		end
	end
	return 0;
end

-- ------------------------------------------------------------------ placing points

-- The rank with the points placed but not applied.
function Legacy.GetRank(node)
	return staged[node] or Legacy.GetAppliedRank(node);
end

local function AllRanks()
	local ranks = {};
	for id in pairs(defs and defs.nodes or {}) do
		local rank = Legacy.GetRank(id);
		if ( rank > 0 ) then
			ranks[id] = rank;
		end
	end
	return ranks;
end

local function SpentIn(ranks, tree, beforeGate)
	local spent = 0;
	for id, rank in pairs(ranks) do
		local node = defs.nodes[id];
		if ( node and (not tree or node.tree == tree) and (not beforeGate or node.gate < beforeGate) ) then
			spent = spent + rank;
		end
	end
	return spent;
end

function Legacy.GetSpent(tree)
	return defs and SpentIn(AllRanks(), tree) or 0;
end

function Legacy.GetAvailable()
	if ( not state ) then
		return 0;
	end
	return math.max(0, state.budget - Legacy.GetSpent());
end

-- Points still missing before the perk's gate.
local function GateMissing(node, ranks)
	if ( node.gate == 0 ) then
		return 0;
	end
	return math.max(0, node.gate - SpentIn(ranks, node.tree, node.gate));
end

-- The perks of which one has to be at full rank first; nil when nothing is asked.
local function MissingSources(node, ranks)
	local missing;
	for _, id in ipairs(node.sources) do
		local source = defs.nodes[id];
		if ( source and source.forSale ) then
			if ( (ranks[id] or 0) >= source.maxRanks ) then
				return nil;
			end
			missing = missing or {};
			missing[#missing + 1] = source;
		end
	end
	return missing;
end

-- What stands in the way of the next rank: points missing before the gate, perks missing.
function Legacy.GetRequirements(id)
	local node = Legacy.GetNode(id);
	if ( not node or not node.forSale ) then
		return 0, nil;
	end
	local ranks = AllRanks();
	return GateMissing(node, ranks), MissingSources(node, ranks);
end

-- Could this perk take a rank if there were a point for it?
function Legacy.IsOpen(id)
	local node = Legacy.GetNode(id);
	if ( not node or not node.forSale ) then
		return false;
	end
	local gate, sources = Legacy.GetRequirements(id);
	return gate == 0 and sources == nil;
end

function Legacy.IsCommitting()
	return committing ~= nil;
end

function Legacy.CanPurchase(id)
	local node = Legacy.GetNode(id);
	return node ~= nil and not committing and Legacy.GetRank(id) < node.maxRanks and Legacy.GetAvailable() > 0
		and Legacy.IsOpen(id);
end

function Legacy.CanRefund(id)
	return Legacy.GetNode(id) ~= nil and not committing and Legacy.GetRank(id) > 0;
end

local function Place(id, rank)
	if ( rank == Legacy.GetAppliedRank(id) ) then
		staged[id] = nil;
	else
		staged[id] = rank;
	end
end

function Legacy.Purchase(id)
	if ( not Legacy.CanPurchase(id) ) then
		return false;
	end
	Place(id, Legacy.GetRank(id) + 1);
	cascade = nil;
	Tell("STAGED");
	return true;
end

-- Take one rank back. Perks that only stood on it go too, all their ranks; Restore brings them back.
function Legacy.Refund(id)
	if ( not Legacy.CanRefund(id) ) then
		return false;
	end
	local before = Legacy.GetRank(id);
	Place(id, before - 1);

	local taken = {};
	local again = true;
	while ( again ) do
		again = false;
		local ranks = AllRanks();
		for other, rank in pairs(ranks) do
			local node = defs.nodes[other];
			if ( GateMissing(node, ranks) > 0 or MissingSources(node, ranks) ) then
				taken[other] = (taken[other] or 0) + rank;
				Place(other, 0);
				again = true;
				break;
			end
		end
	end
	cascade = next(taken) and { node = id, rank = before, ranks = taken } or nil;
	Tell("STAGED");
	return true;
end

function Legacy.CanRestore(id)
	return cascade ~= nil and cascade.node == id and not committing;
end

-- The refund of this perk and everything it took along, undone.
function Legacy.Restore(id)
	if ( not Legacy.CanRestore(id) ) then
		return false;
	end
	local back = cascade;
	cascade = nil;
	Place(back.node, back.rank);
	for other, rank in pairs(back.ranks) do
		Place(other, rank);
	end
	Tell("STAGED");
	return true;
end

function Legacy.HasChanges()
	return not committing and next(staged) ~= nil;
end

function Legacy.HasRanks(tree)
	return Legacy.GetSpent(tree) > 0;
end

function Legacy.Undo()
	if ( committing ) then
		return;
	end
	staged = {};
	cascade = nil;
	Tell("STAGED");
end

-- Take every point out of one tree. Like any other change it waits for Apply.
function Legacy.ResetTree(tree)
	if ( committing or not defs ) then
		return;
	end
	for id, node in pairs(defs.nodes) do
		if ( node.tree == tree ) then
			Place(id, 0);
		end
	end
	cascade = nil;
	Tell("STAGED");
end

function Legacy.Apply()
	if ( not Legacy.HasChanges() ) then
		return false;
	end
	local ids = {};
	for id in pairs(staged) do
		ids[#ids + 1] = id;
	end
	table.sort(ids);
	for i, id in ipairs(ids) do
		ids[i] = id .. "=" .. staged[id];
	end
	committing = GetTime();
	Send("SET " .. table.concat(ids, ","));
	Tell("STAGED");
	return true;
end

-- ------------------------------------------------------------------ challenges

function Legacy.IsChallenge(id)
	return defs ~= nil and defs.challenges[id] ~= nil;
end

function Legacy.GetChallengePoints(id)
	return defs and defs.challenges[id] and defs.challenges[id].points or 0;
end

-- Everything a card shows. "mine": this character has it; "earner": the character of the account
-- that brought the point, when it was another one.
function Legacy.GetChallenge(id)
	local challenge = defs and defs.challenges[id];
	if ( not challenge ) then
		return nil;
	end
	local _, name, _, _, _, _, _, description, _, icon, reward = GetAchievementInfo(id);
	local earned = state and state.challenges[id];
	return { id = id, points = challenge.points, hardcore = challenge.hardcore, name = name or "",
		description = description or "", icon = icon, reward = reward or "", category = GetAchievementCategory(id),
		mine = earned ~= nil and earned.mine, earned = earned ~= nil, date = earned and earned.date or 0,
		earner = earned and not earned.mine and earned.name or nil };
end

-- The ids of a category in the achievement table's own order, this character's finished ones first.
function Legacy.GetCategoryChallenges(category)
	local list, seen = {}, {};
	for index = 1, GetCategoryNumAchievements(category) or 0 do
		local id = GetAchievementInfo(category, index);
		if ( id and not seen[id] and Legacy.IsChallenge(id) ) then
			seen[id] = true;
			list[#list + 1] = id;
		end
	end
	local finished, open = {}, {};
	for _, id in ipairs(list) do
		local earned = state and state.challenges[id];
		table.insert(earned and earned.mine and finished or open, id);
	end
	for _, id in ipairs(open) do
		finished[#finished + 1] = id;
	end
	return finished;
end

-- The categories that hold challenges, with their parents, in the table's order:
-- { { id, name, parent, children = { ... }, challenges = { ids } }, ... } (top level only)
function Legacy.GetCategories()
	if ( not defs ) then
		return {};
	end
	local used = {};
	for id in pairs(defs.challenges) do
		local category = GetAchievementCategory(id);
		if ( category ) then
			used[category] = true;
		end
	end
	local byId = {};
	local function Get(id)
		if ( not byId[id] ) then
			local name, parent = GetCategoryInfo(id);
			byId[id] = { id = id, name = name or "", parent = parent or -1, children = {},
				challenges = used[id] and Legacy.GetCategoryChallenges(id) or {} };
			if ( byId[id].parent ~= -1 ) then
				Get(byId[id].parent);
			end
		end
		return byId[id];
	end
	for id in pairs(used) do
		Get(id);
	end
	local top = {};
	for _, id in ipairs(GetCategoryList() or {}) do
		local category = byId[id];
		if ( category ) then
			table.insert(byId[category.parent] and byId[category.parent].children or top, category);
		end
	end
	return top;
end

-- ------------------------------------------------------------------ earned since last looked at

local function Unviewed()
	if ( type(CENTURION_LEGACY_UNVIEWED) ~= "table" ) then
		CENTURION_LEGACY_UNVIEWED = {};
	end
	return CENTURION_LEGACY_UNVIEWED;
end

function Legacy.MarkUnviewed(id)
	local category = GetAchievementCategory(id);
	if ( category and not Unviewed()[id] ) then
		Unviewed()[id] = category;
		Tell("UNVIEWED");
	end
end

function Legacy.HasUnviewed()
	return next(Unviewed()) ~= nil;
end

-- True for a category with a new challenge in it or in one of its subcategories.
function Legacy.IsCategoryUnviewed(category)
	for _, holder in pairs(Unviewed()) do
		local id = holder;
		while ( type(id) == "number" and id ~= -1 ) do
			if ( id == category ) then
				return true;
			end
			local _, parent = GetCategoryInfo(id);
			id = parent;
		end
	end
	return false;
end

function Legacy.MarkCategoryViewed(category)
	local changed = false;
	for id, holder in pairs(Unviewed()) do
		if ( holder == category ) then
			Unviewed()[id] = nil;
			changed = true;
		end
	end
	if ( changed ) then
		Tell("UNVIEWED");
	end
end

-- ------------------------------------------------------------------ the wire

local link = CreateFrame("Frame", "CenturionLegacyLink");
link:RegisterEvent("CHAT_MSG_ADDON");
link:RegisterEvent("PLAYER_ENTERING_WORLD");
local askIn;

link:SetScript("OnEvent", function(self, event, prefix, text)
	if ( event == "CHAT_MSG_ADDON" ) then
		if ( prefix == PREFIX_IN ) then
			Legacy.OnMessage(text);
		end
	elseif ( not Legacy.asked ) then
		askIn = ASK_AFTER;
		self:Show();
	end
end);

link:SetScript("OnUpdate", function(self, elapsed)
	if ( askIn ) then
		askIn = askIn - elapsed;
		if ( askIn <= 0 ) then
			askIn = nil;
			Legacy.asked = true;
			-- The login blocks can come before this file listens (and do after a UI reload).
			if ( not Legacy.IsActive() and not off ) then
				Send("SYNC");
			end
		end
	end
	if ( committing and GetTime() - committing > COMMIT_TIMEOUT ) then
		-- No answer: let the player try again, and ask what the server has.
		committing = nil;
		Send("STATE");
		Tell("STAGED");
	end
end);
