-- CENTURION_TanarisWarBase: the base in the console of the War for Tanaris: the lower half of the
-- card, the pages behind it, and the check of where a building may stand.
-- The console itself, and what the server and the client say to each other: CENTURION_TanarisWar.lua,
-- loaded before this.
--
-- The first version's war has a workshop and a cannon to build. With the tech tree the lower half is the
-- whole base: the Core and every kind of building, each a click away from standing on the field.
-- Soldiers are not hired here: a building that trains is climbed into, and its own bar hires. While you
-- sit in one, or have it targeted, the console shows who waits there. The Core, and a building that
-- studies, open a page of what there is to learn.
-- Nothing here knows a building, a soldier or a price: the server sends its tables (T, H, R).

local War = CenturionTanarisWar;
local card, CommandButton, Price, Light, Tooltip, Send = War.card, War.CommandButton, War.Price, War.Light, War.Tooltip, War.Send;
local ICON, ART = War.ICON, War.ART;
local WORKSHOP, CORE = 1, 0;             -- their rows in the server's table
local TIERS = { "first", "second", "third" };

local costs, workshopSpell;              -- the first version's
local tree;                              -- the tech tree is on
local types, soldiers, techs = {}, {}, {};
local owned = {};                        -- [building type] = its buildings
local placed, work = "", {};             -- the server's last word on them: where, and [id] = what goes on
local tier, known, core = 1, 0, nil;     -- the Core's tier, the techs had (a mask), the Core as a building
local page, shownId;                     -- nil: the main page, or a building type; and which one of them

local function Click()
	PlaySound("igMainMenuOptionCheckBoxOn");
end

local function Place(id)
	if ( SpellIsTargeting() ) then
		SpellStopTargeting();
	elseif ( id ) then
		CastSpellByID(id);
	end
end

-- ---------------------------------------------------- the first version's row

local first = {};
local workshop = CommandButton(1, 3, "INV_Misc_Gear_01");
workshop:SetScript("OnClick", function() Place(workshopSpell); end);
workshop:SetScript("OnEnter", function()
	Tooltip("Goblin Workshop", "Click, then click the ground where it should stand: its gate opens toward you. Right-click it to climb in and hire soldiers from its bar. A workshop near the front saves your army the walk.", costs and costs.workshop);
end);
local cannon = CommandButton(2, 3, "Ability_Vehicle_SiegeEngineCannon");
cannon:SetScript("OnClick", function()
	Send("CANNON");
	Click();
end);
cannon:SetScript("OnEnter", function()
	Tooltip("Guard Cannon", "Built right in front of you. It fires on enemies who come near. It must stand near your Core, a workshop or a well you hold.", costs and costs.cannon);
end);
table.insert(first, workshop);
table.insert(first, cannon);

-- ------------------------------------------------------------ the pages' buttons

-- Sixteen buttons over the whole card, handed out anew whenever a page is drawn.
local cells = {};
for row = 1, 4 do
	for column = 1, 4 do
		local button = CommandButton(column, row, "INV_Misc_QuestionMark");
		button.back = button:CreateTexture(nil, "OVERLAY");
		button.back:SetTexture(0, 0, 0, 0.8);
		button.back:SetPoint("TOPLEFT", 6, -6);
		button.back:SetWidth(32);
		button.back:SetHeight(5);
		button.bar = button:CreateTexture(nil, "OVERLAY");
		button.bar:SetTexture(0.3, 1.0, 0.3, 1);
		button.bar:SetPoint("TOPLEFT", 7, -7);
		button.bar:SetHeight(3);
		button:SetScript("OnClick", function(self)
			if ( self.press ) then
				self.press(self);
				Click();
			end
		end);
		button:SetScript("OnEnter", function(self)
			War.under = self;
			if ( self.tip ) then
				self.tip(self);
			end
		end);
		button:SetScript("OnLeave", function()
			War.under = nil;
			GameTooltip_Hide();
		end);
		button:Hide();
		table.insert(cells, button);
	end
end

local function CellAt(column, row)
	return cells[(row - 1) * 4 + column];
end

local function Progress(button, percent)
	if ( percent ) then
		button.bar:SetWidth(math.max(0.1, 30 * percent / 100));
		button.bar:Show();
		button.back:Show();
	else
		button.bar:Hide();
		button.back:Hide();
	end
end

local function Fill(button, icon, cost, ready, press, tip)
	button.icon:SetTexture(ICON..icon);
	Price(button, cost, ready);
	button.count:SetText("");
	button.press, button.tip = press, tip;
	Light(button, false);
	Progress(button, nil);
	button:Show();
	return button;
end

local function Red(text)
	return text and "\n\n|cffff4030"..text.."|r" or "";
end

local function Seconds(seconds)
	return seconds > 0 and "\n\n|cffa0a0a0Takes "..seconds.." seconds.|r" or "";
end

-- ------------------------------------------------------ what stands in the way of it

local function NeedsTier(wanted)
	return tier < wanted and "Your Core must reach its "..TIERS[wanted].." tier first." or nil;
end

local function BuildLock(info)
	if ( owned[info.type] and #owned[info.type] >= info.cap ) then
		return info.cap == 1 and "Your side has one already." or "Your side can have no more than "..info.cap..".";
	end
	return NeedsTier(info.tier);
end

local function Has(tech)
	return math.floor(known / 2 ^ tech) % 2 == 1;
end

local function TechLock(tech, building)
	if ( building and building.built < 100 ) then
		return "It is still being built.";
	end
	for _, list in pairs(owned) do
		for _, other in ipairs(list) do
			if ( other.tech == tech.id ) then
				return "Your side is working on it.";
			end
		end
	end
	if ( core and core.tech == tech.id ) then
		return "Your side is working on it.";
	elseif ( NeedsTier(tech.tier) ) then
		return NeedsTier(tech.tier);
	elseif ( building and building.tech ) then
		return "It is busy with something else.";
	elseif ( not building ) then
		return "You need a "..(types[tech.at] and types[tech.at].name or "Core").." first.";
	end
end

-- -------------------------------------------------------------- one building's work

-- Under the buttons of a building's page: its name, and what waits there.
local strip = CreateFrame("Frame", nil, card.hole);
strip:SetPoint("TOPLEFT", 4, -100);
strip:SetWidth(188);
strip:SetHeight(44);
strip.back = strip:CreateTexture(nil, "BORDER");
strip.back:SetTexture(0, 0, 0, 0.72);
strip.back:SetAllPoints();
strip.title = strip:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall");
strip.title:SetPoint("TOPLEFT", 4, -2);
strip.bar = strip:CreateTexture(nil, "OVERLAY");
strip.bar:SetTexture(0.3, 1.0, 0.3, 1);
strip.bar:SetPoint("BOTTOMLEFT", 4, 1);
strip.bar:SetHeight(3);
strip.icons = {};
for index = 1, 5 do
	local icon = strip:CreateTexture(nil, "ARTWORK");
	icon:SetTexCoord(0.08, 0.92, 0.08, 0.92);
	icon:SetWidth(index == 1 and 24 or 20);
	icon:SetHeight(index == 1 and 24 or 20);
	icon:SetPoint("BOTTOMLEFT", index == 1 and 4 or 34 + (index - 2) * 23, 6);
	strip.icons[index] = icon;
end
strip.note = strip:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
strip.note:SetPoint("BOTTOMRIGHT", -4, 10);
strip:Hide();

-- What it is at this moment: the text and how far along, or nothing.
local function Work(building)
	if ( building.built < 100 ) then
		return "Going up", building.built;
	elseif ( building.tech ) then
		return techs[building.tech] and techs[building.tech].name or "", building.techDone;
	elseif ( building.queue[1] ) then
		return "Training", building.trained;
	end
end

local function DrawStrip(name, building, number, count)
	strip.title:SetText(name..(count > 1 and " "..number.." of "..count or ""));
	local text, percent = Work(building);
	if ( not text ) then
		strip.note:SetText("Idle");
	else
		strip.note:SetText(building.queue[1] and percent.."%" or text.."  "..percent.."%");
	end
	if ( percent ) then
		strip.bar:SetWidth(math.max(0.1, 180 * percent / 100));
		strip.bar:Show();
	else
		strip.bar:Hide();
	end
	for index, icon in ipairs(strip.icons) do
		local soldier = soldiers[building.queue[index]];
		if ( soldier ) then
			icon:SetTexture(ICON..soldier.icon);
			icon:Show();
		else
			icon:Hide();
		end
	end
	strip:Show();
end

-- ------------------------------------------------------------------------ pages

local function Open(where, id)
	page, shownId = where, id;
	GameTooltip:Hide();
	War.Refresh();
end

-- The one of its kind with the least to do.
local function Idlest(list)
	local best;
	for _, building in ipairs(list) do
		if ( not best or building.built > best.built or (building.built == best.built and #building.queue < #best.queue) ) then
			best = building;
		end
	end
	return best;
end

-- Who can be trained in it.
local function Trainees(info)
	local names = {};
	for id = 0, 23 do
		if ( soldiers[id] and math.floor(info.trains / 2 ^ id) % 2 == 1 ) then
			table.insert(names, soldiers[id].name);
		end
	end
	return #names > 0 and "\n\n|cffffffffTrains: "..table.concat(names, ", ")..".|r Right-click it to climb in and hire them from its bar." or "";
end

local function BuildButton(button, info)
	local list = owned[info.type] or {};
	local lock = BuildLock(info);
	Fill(button, info.icon, info.cost, not lock, function()
		if ( BuildLock(info) ) then
			UIErrorsFrame:AddMessage(BuildLock(info), 1.0, 0.1, 0.1, 1.0);
		elseif ( info.spell > 0 ) then
			Place(info.spell);
		else
			Send("CANNON");
		end
	end, function()
		local how = info.spell > 0 and "\n\nClick, then click the ground where it should stand: its door opens toward you." or "";
		Tooltip(info.name, info.about..Trainees(info)..how..Seconds(info.seconds)..Red(BuildLock(info)), info.cost);
	end);
	button.count:SetText(#list > 0 and #list or "");
	return button;
end

-- How far the work nearest its end is.
local function Furthest(list)
	local furthest;
	for _, building in ipairs(list) do
		local _, percent = Work(building);
		if ( percent and percent > (furthest or -1) ) then
			furthest = percent;
		end
	end
	return furthest;
end

local function DrawMain()
	local at = 8;
	local function Next()
		at = at + 1;
		return cells[at];
	end
	local button = Fill(Next(), War.CORE.icon, nil, true, function() Open(CORE, core.id); end, function()
		Tooltip(War.CORE.name, War.CORE.about.."\n\nClick to see what it can grow into.");
	end);
	button.count:SetText(tier);
	Progress(button, Furthest({ core }));
	for type = 1, 15 do
		local info, list = types[type], owned[type] or {};
		if ( info and at < #cells ) then
			if ( info.studies and list[1] ) then
				button = Fill(Next(), info.icon, nil, true, function() Open(type, Idlest(list).id); end, function()
					Tooltip(info.name, info.about.."\n\nClick to see what it can teach your army.");
				end);
				button.count:SetText(#list);
			else
				button = BuildButton(Next(), info);
			end
			Progress(button, Furthest(list));
		end
	end
end

local function BackButton()
	Fill(CellAt(4, 4), "Spell_ChargeNegative", nil, true, function() Open(nil); end, function() Tooltip("Back", "To your army."); end);
end

local function DrawPage(type)
	local info = type == CORE and War.CORE or types[type];
	local list = type == CORE and { core } or owned[type] or {};
	local building, number = nil, 0;
	for index, other in ipairs(list) do
		if ( other.id == shownId ) then
			building, number = other, index;
		end
	end
	if ( not building and list[1] ) then
		building, number = list[1], 1;   -- the one shown is gone
		shownId = building.id;
	end

	-- where soldiers are trained the orders stay in reach: you may sit there and lead
	local trains = info.trains > 0;
	local self = Fill(CellAt(1, trains and 4 or 1), info.icon, nil, building ~= nil, function()
		if ( #list > 1 ) then
			Open(type, list[number % #list + 1].id);
		end
	end, function()
		Tooltip(info.name, info.about..Trainees(info)..(#list > 1 and "\n\nClick for the next one." or ""));
	end);
	self.count:SetText(type == CORE and tier or "");
	Light(self, building ~= nil);

	local at = trains and 13 or 1;
	for id = 0, 31 do
		local tech = techs[id];
		if ( tech and tech.at == type ) then
			at = at + 1;
			local done = Has(id);
			local lock = not done and TechLock(tech, building);
			local button = Fill(cells[at], tech.icon, not done and tech.cost or nil, done or not lock, function()
				if ( done ) then
					return;
				elseif ( lock ) then
					UIErrorsFrame:AddMessage(lock, 1.0, 0.1, 0.1, 1.0);
				else
					Send("TECH:"..id);
				end
			end, function()
				if ( done ) then
					Tooltip(tech.name, tech.about.."\n\n|cff40ff40Your side has it.|r");
				else
					Tooltip(tech.name, tech.about..Seconds(tech.seconds)..Red(lock), tech.cost);
				end
			end);
			Light(button, done);
			if ( building and building.tech == id ) then
				Progress(button, building.techDone);
			end
		end
	end
	if ( building ) then
		DrawStrip(info.name, building, number, #list);
		for column = 1, 4 do
			War.sockets[3][column]:Hide();
		end
	end
	if ( type ~= CORE ) then
		BuildButton(CellAt(trains and 2 or 1, 4), info);
	end
	BackButton();
end

function War.DrawBase()
	if ( not tree ) then
		for index, button in ipairs(cells) do
			button:Hide();
		end
		strip:Hide();
		for _, button in ipairs(first) do
			button:Show();
		end
		if ( costs ) then
			Price(workshop, costs.workshop, true);
			Price(cannon, costs.cannon, true);
		end
	else
		for _, button in ipairs(first) do
			button:Hide();
		end
		for _, button in ipairs(cells) do
			button.press, button.tip = nil, nil;
			button:Hide();
		end
		strip:Hide();
		if ( not page ) then
			DrawMain();
		else
			DrawPage(page);
		end
		-- a tooltip that is up tells of the new state
		if ( War.under and War.under.tip and War.under:IsShown() ) then
			War.under.tip(War.under);
		end
	end
	-- the squads and the orders are the main page's
	for _, button in ipairs(War.orderButtons) do
		if ( tree and page and (page == CORE or types[page].trains == 0) ) then
			button:Hide();
		else
			button:Show();
		end
	end
	for row = 1, 4 do
		for column = 1, 4 do
			if ( row ~= 3 or not strip:IsShown() ) then
				War.sockets[row][column]:Show();
			end
		end
	end
end

-- ------------------------------------------------------------- what the server says

function War.StartBase(line, again)
	local _, id, workshopCost, cannonCost, _, _, _, techTree = strsplit(":", line);
	workshopSpell = tonumber(id);
	costs = { workshop = tonumber(workshopCost), cannon = tonumber(cannonCost) };
	tree = techTree == "1";
	if ( not again ) then
		types, soldiers, techs = {}, {}, {};
		page, shownId = nil, nil;
		owned, placed, work, core, tier, known = {}, "", {}, nil, 1, 0;
	end
	core = core or { id = 0, built = 100, queue = {} };
end

War.CORE = { type = CORE, name = "Core", icon = "INV_Misc_Head_ClockworkGnome_01", trains = 0, tier = 1, cap = 1, cost = 0, seconds = 0,
	about = "If it falls, your side loses. It grows through three tiers, and each opens more of your base." };

function War.on.T(line)
	local type, letter, needs, cost, seconds, cap, id, trains, name, icon, about = strsplit(":", line, 11);
	type = tonumber(type);
	types[type] = { type = type, letter = letter, tier = tonumber(needs), cost = tonumber(cost), seconds = tonumber(seconds), cap = tonumber(cap),
		spell = tonumber(id), trains = tonumber(trains), name = name, icon = icon, about = about };
end

function War.on.H(line)
	local id, _, cost, seconds, name, icon, about = strsplit(":", line, 7);
	soldiers[tonumber(id)] = { cost = tonumber(cost), seconds = tonumber(seconds), name = name, icon = icon, about = about };
end

function War.on.R(line)
	local id, at, needs, cost, seconds, name, icon, about = strsplit(":", line, 8);
	id, at = tonumber(id), tonumber(at);
	techs[id] = { id = id, at = at, tier = tonumber(needs), cost = tonumber(cost), seconds = tonumber(seconds), name = name, icon = icon, about = about };
	if ( types[at] ) then
		types[at].studies = true;
	end
end

function War.on.K(line)
	local now, mask, id, tech, percent = strsplit(":", line);
	tier, known = tonumber(now), tonumber(mask);
	tech = tonumber(tech);
	core = { id = tonumber(id), built = 100, queue = {}, tech = tech > 0 and tech - 1 or nil, techDone = tonumber(percent) };
	War.Refresh();
end

-- What the side has built. The map draws the same line: every letter but C is something to work in.
local function SetOwned()
	owned = {};
	for letter, id in string.gmatch(placed, "(%u),%-?%d+,%-?%d+,(%d+)") do
		for type, info in pairs(types) do
			if ( info.letter == letter ) then
				owned[type] = owned[type] or {};
				table.insert(owned[type], work[id] or { id = tonumber(id), built = 100, queue = {} });
			end
		end
	end
	War.Refresh();
end

local DrawOnMap = War.on.B;
function War.on.B(line)
	placed = line;
	SetOwned();
	DrawOnMap(line);
end

function War.on.W(line)
	work = {};
	for id, built, queue, trained, tech, percent in string.gmatch(line, "(%d+),(%d+),([%d.-]+),(%d+),(%d+),(%d+)") do
		tech = tonumber(tech);
		local building = { id = tonumber(id), built = tonumber(built), queue = {}, trained = tonumber(trained),
			tech = tech > 0 and tech - 1 or nil, techDone = tonumber(percent) };
		for soldier in string.gmatch(queue, "%d+") do
			table.insert(building.queue, tonumber(soldier));
		end
		work[id] = building;
	end
	SetOwned();
end

-- ------------------------------------------------- where a building may stand

-- While a building is being placed the server is asked about the spot under the cursor. Where it
-- would refuse, the preview is red and the reason stands beside the cursor.
local why = CreateFrame("Frame", nil, War.console);
why:SetFrameStrata("TOOLTIP");
why:SetWidth(1);
why:SetHeight(1);
why.text = why:CreateFontString(nil, "OVERLAY", "GameFontNormal");
why.text:SetPoint("BOTTOMLEFT", 24, 8);
why.text:SetTextColor(1.0, 0.25, 0.2);
local refusal, askedAt, askedX, askedY, waiting = nil, 0, nil, nil, nil;
War.console.why = why.text;

local function TypeOf(id)
	for type, info in pairs(types) do
		if ( info.spell == id ) then
			return type;
		end
	end
	return id == workshopSpell and WORKSHOP or nil;
end

function War.WatchPlacement()
	local placing, x, y, inRange;
	if ( CenturionPlacement ) then
		placing, x, y, inRange = CenturionPlacement();
	end
	local type = placing and TypeOf(placing);
	if ( not type ) then
		why:Hide();
		if ( not SpellIsTargeting() ) then
			refusal, askedX, waiting = nil, nil, nil;
		end
		return;
	end
	local now = GetTime();
	local moved = not askedX or math.abs(x - askedX) + math.abs(y - askedY) > 0.5;
	-- one question at a time, ten a second at most; a still preview is asked about again, for things change
	if ( (not waiting or now - askedAt > 1) and now - askedAt > (moved and 0.1 or 0.5) ) then
		askedAt, askedX, askedY, waiting = now, x, y, true;
		local question = string.format("CHECK:%d:%d", math.floor(x * 10 + 0.5), math.floor(y * 10 + 0.5));
		Send(type == WORKSHOP and question or question..":"..type);
	end
	CenturionPlacement(refusal ~= nil);
	local text = not inRange and "Out of range." or refusal;
	if ( text ) then
		local cursorX, cursorY = GetCursorPosition();
		local scale = why:GetEffectiveScale();
		why:SetPoint("BOTTOMLEFT", UIParent, "BOTTOMLEFT", cursorX / scale, cursorY / scale);
		why.text:SetText(text);
		why:Show();
	else
		why:Hide();
	end
end

function War.on.P(line)
	waiting = nil;
	refusal = line ~= "" and line or nil;
end

-- ------------------------------------------------------------------- the game's own

-- Which of your side's buildings a guid is, and its kind.
local function BuildingOf(guid)
	local id = guid and tonumber(string.sub(guid, -6), 16);
	if ( id and core and core.id == id ) then
		return CORE, id;
	end
	for type, list in pairs(owned) do
		for _, building in ipairs(list) do
			if ( building.id == id ) then
				return type, id;
			end
		end
	end
end

local events = CreateFrame("Frame");
events:RegisterEvent("PLAYER_TARGET_CHANGED");
events:RegisterEvent("UNIT_ENTERED_VEHICLE");
events:RegisterEvent("UNIT_EXITED_VEHICLE");
events:SetScript("OnEvent", function(self, event, unit)
	if ( not War.side or not tree ) then
		return;
	end
	if ( event == "UNIT_EXITED_VEHICLE" ) then
		if ( unit == "player" and page and page ~= CORE and types[page].trains > 0 ) then
			Open(nil);
		end
		return;
	end
	-- You climbed into one of them, or targeted it: its page opens.
	local type, id;
	if ( event == "UNIT_ENTERED_VEHICLE" ) then
		if ( unit ~= "player" ) then
			return;
		end
		type, id = BuildingOf(UnitGUID("vehicle"));
	elseif ( event == "PLAYER_TARGET_CHANGED" and UnitExists("target") and not UnitIsPlayer("target") and UnitIsFriend("player", "target") ) then
		type, id = BuildingOf(UnitGUID("target"));
	end
	if ( type and (type == CORE or types[type].trains > 0 or types[type].studies) ) then
		Open(type, id);
	end
end);

-- The spells that place the buildings are lent for the match. The game would announce each as learned.
ChatFrame_AddMessageEventFilter("CHAT_MSG_SYSTEM", function(self, event, text)
	for _, format in ipairs({ ERR_LEARN_SPELL_S, ERR_LEARN_ABILITY_S, ERR_SPELL_UNLEARNED_S }) do
		for _, info in pairs(types) do
			local name = info.spell > 0 and GetSpellInfo(info.spell);
			if ( name and text == string.format(format, name) ) then
				return true;
			end
		end
	end
end);
