-- CenturionMatchMusic.lua - battleground and arena music that follows the match.
--
-- Three levels:
--   calm     the zone's own music
--   tense    your side carries the flag, or the score is close past the half
--   climax   one side is about to win, or an arena team is down to its last player
--
-- The level comes only from the scores, flag marks and "players left" counts that everybody in the match
-- sees at the top of the screen, so the music gives nothing away. No server part: these are world states
-- the server sends anyway (Ui/MatchMusic.cpp reads them out).
--
-- The track goes over the zone's music in the client's own zone music player, so the Music volume and
-- the Music box on the Sound page count as always, and one track fades into the next.
--
-- Options > Interface > Centurion: "Match music" (CVar matchMusic, on by default).

if ( not CenturionMatchMusic_Play ) then
	return;
end

local CALM, TENSE, CLIMAX = 1, 2, 3;

------------------------------------------------------------------------------------------------
-- The tracks. Swap one by putting another sound kit here: an ID from SoundEntries.dbc. A kit with
-- several files plays them in turn. 0 = the zone's own music.
------------------------------------------------------------------------------------------------
local TRACKS = {
	[CALM]   = { name = "calm",   kit = 0 },
	[TENSE]  = { name = "tense",  kit = 14869 },  -- Zone-WintergraspCombat: the battle for Wintergrasp (3 pieces)
	[CLIMAX] = { name = "climax", kit = 17346 },  -- Event-Gunships (One-Shot): Icecrown's gunship battle (2 pieces)
};

-- Seconds. A level is taken once the match has asked for a higher (or lower) one for STEADY seconds
-- without a break, and once the last change is STAY seconds old. The fades themselves take 4.
local RISE_STEADY, RISE_STAY = 3, 8;
local FALL_STEADY, FALL_STAY = 10, 20;

-- Shares of the score that wins.
local ABOUT_TO_WIN = 0.875;  -- 1400 of 1600, where Arathi Basin says "near victory"
local LATE = 0.5;            -- "the score is close" only counts from here on
local CLOSE = 0.125;         -- and means this far apart at most

------------------------------------------------------------------------------------------------
-- Reading a match
------------------------------------------------------------------------------------------------
local W = CenturionMatchMusic_GetWorldState;

local match = {};  -- this match: map, rule, level, changed, direction, since, peak, squads

-- flag = { Alliance, Horde }: 2 while that side carries the flag (it puts the flag beside their score).
local function Carries(rule, side)
	return rule.flag and W(rule.flag[side]) == 2;
end

local function MySide()
	return GetBattlefieldArenaFaction() and 1 or 2;
end

-- Points up to a goal, or lives down from one (drain).
local function Race(rule)
	local alliance, horde = W(rule[1]), W(rule[2]);
	local goal = rule.max and W(rule.max) or 0;
	if ( goal <= 0 ) then
		goal = rule.goal;
	end
	if ( rule.drain or goal == rule.drainAt ) then
		if ( alliance <= 0 and horde <= 0 ) then
			return CALM;  -- not told yet
		end
		match.peak = max(match.peak, alliance, horde);
		goal = max(goal, match.peak);
		alliance, horde = goal - horde, goal - alliance;
	end
	local lead = max(alliance, horde) / goal;
	if ( lead >= ABOUT_TO_WIN ) then
		return CLIMAX;
	end
	if ( Carries(rule, MySide()) or (lead >= LATE and abs(alliance - horde) / goal <= CLOSE) ) then
		return TENSE;
	end
	return CALM;
end

-- A few flag captures decide it: one short of the last, a side with the flag in hand is about to win.
local function Captures(rule)
	local goal = W(rule.max);
	if ( goal <= 0 ) then
		goal = rule.goal;
	end
	local points = 0;
	for side = 1, 2 do
		if ( W(rule[side]) >= goal - 1 ) then
			if ( Carries(rule, side) ) then
				return CLIMAX;
			end
			points = points + 1;
		end
	end
	if ( goal > 1 and points == 2 ) then
		return CLIMAX;  -- the next capture decides it
	end
	if ( Carries(rule, MySide()) or (goal > 1 and points > 0) ) then
		return TENSE;
	end
	return CALM;
end

-- Strand of the Ancients: walls stand at 1, 2 is damaged, 3 is gone.
local function Siege(rule)
	local left = 0;
	if ( W(rule.timer) ~= 0 ) then
		left = W(rule.minutes) * 60 + W(rule.tens) * 10 + W(rule.seconds);
	end
	if ( W(rule.relic) >= 2 or (left > 0 and left <= 60) ) then
		return CLIMAX;
	end
	return W(rule.lastWall) == 3 and TENSE or CALM;
end

-- One party against the house: the last stage, or its last member standing.
local function Party(rule)
	local alive, total, stage = W(rule.alive), W(rule.total), W(rule.stage);
	local last = rule.last or W(rule.lastState);
	if ( alive <= 0 or stage <= 0 ) then
		return CALM;
	end
	if ( (last > 0 and stage >= last) or (alive == 1 and total > 1) ) then
		return CLIMAX;
	end
	return (alive < total or stage == rule.champion) and TENSE or CALM;
end

local function InPreparation()
	for i = 1, 40 do
		local name, _, _, _, _, _, _, _, _, _, spell = UnitBuff("player", i);
		if ( not name ) then
			return false;
		end
		if ( spell == 32727 or spell == 32728 or spell == 44521 ) then
			return true;
		end
	end
	return false;
end

-- Arenas count the players left (All-Star: the lives left). SQUAD_*: up to four squads, one per corner.
local GREEN, GOLD = 3600, 3601;
local SQUAD_SHOWN, SQUAD_LEFT, SQUADS = 9431, 9441, 4;

local function Arena()
	local least, squads;
	for squad = 0, SQUADS - 1 do
		if ( W(SQUAD_SHOWN + squad) ~= 0 ) then
			local left = W(SQUAD_LEFT + squad);
			squads = squads or 0;
			match.peak = max(match.peak, left);
			if ( left > 0 ) then
				squads = squads + 1;
				least = min(least or left, left);
			end
		end
	end
	if ( squads ) then
		match.squads = max(match.squads, squads);
	else
		least = min(W(GREEN), W(GOLD));
		match.peak = max(match.peak, W(GREEN), W(GOLD));
	end
	if ( InPreparation() or not least or least <= 0 ) then
		return CALM;  -- people are still walking in, or it is over
	end
	if ( squads and squads ~= 2 ) then
		return squads < match.squads and TENSE or CALM;
	end
	if ( least == 1 and (match.peak > 1 or match.squads > 2) ) then
		return CLIMAX;
	end
	-- One against one has no "last pair": it is tense from the gates on.
	if ( match.peak == 1 or match.squads > 2 or least <= match.peak * 2 / 3 ) then
		return TENSE;
	end
	return CALM;
end

-- By map. The numbers are world states: { Alliance score, Horde score, max = the score that wins }.
-- goal stands in where the server sends none. Summoner's Rift is left out: it has League's own music
-- and no score on screen.
local RULES = {
	[489]  = { Captures, 1581, 1582, max = 1601, goal = 3, flag = { 2339, 2338 } },     -- Warsong Gulch
	[726]  = { Captures, 6101, 6102, max = 6100, goal = 3, flag = { 6111, 6110 } },     -- Twin Peaks
	[529]  = { Race, 1776, 1777, max = 1780, goal = 1600 },                             -- Arathi Basin
	[761]  = { Race, 6202, 6203, max = 6204, goal = 2000 },                             -- Battle for Gilneas
	[566]  = { Race, 2749, 2750, goal = 1600, flag = { 2769, 2770 } },                  -- Eye of the Storm
	[2997] = { Race, 2749, 2750, max = 1780, goal = 1600, flag = { 2769, 2770 } },      -- Darkspear Islands
	[998]  = { Race, 9500, 9501, max = 9502, goal = 1600 },                             -- Temple of Kotmogu
	[1189] = { Race, 9000, 9001, max = 9002, goal = 30 },                               -- Scarlet Chapel
	[1230] = { Race, 9100, 9101, max = 9102, goal = 30 },                               -- Blackrock Throne
	[1615] = { Race, 9200, 9201, max = 9202, goal = 50, flag = { 9203, 9204 } },        -- Obsidian Colosseum
	-- Tanaris: kills up to 30, or in the War for Tanaris the Cores' health down from 100.
	[1620] = { Race, 9300, 9301, max = 9302, goal = 30, drainAt = 100 },
	[30]   = { Race, 3127, 3128, goal = 600, drain = true },                            -- Alterac Valley
	[628]  = { Race, 4226, 4227, goal = 300, drain = true },                            -- Isle of Conquest
	[801]  = { Race, 6000, 6001, goal = 80, drain = true },                             -- Slavery Valley
	[607]  = { Siege, relic = 3849, lastWall = 3638,                                    -- Strand of the Ancients
		timer = 3564, minutes = 3559, tens = 3560, seconds = 3561 },
	[1608] = { Party, alive = 9401, total = 9405, stage = 9403, last = 25, champion = 15 },  -- Violet Hold
	[1691] = { Party, alive = 9701, total = 9702, stage = 9703, lastState = 9704 },     -- Balin's Tomb
};
-- { function, ... } reads better above; the scores are wanted at 1 and 2.
for _, rule in pairs(RULES) do
	rule.read = tremove(rule, 1);
end
local ARENA = { read = Arena };

------------------------------------------------------------------------------------------------
-- The level: holds still while the match flickers
------------------------------------------------------------------------------------------------
local function SetLevel(level, now)
	match.changed = now;
	match.direction = nil;
	if ( match.level ~= level ) then
		match.level = level;
		CenturionMatchMusic_Play(TRACKS[level].kit, TRACKS[level].name);
	end
end

local function Follow(wanted, now)
	local direction = wanted - match.level;
	if ( direction == 0 ) then
		match.direction = nil;
		return;
	end
	direction = direction > 0 and 1 or -1;
	if ( match.direction ~= direction ) then
		match.direction, match.since = direction, now;
	end
	local steady, stay = RISE_STEADY, RISE_STAY;
	if ( direction < 0 ) then
		steady, stay = FALL_STEADY, FALL_STAY;
	end
	if ( now - match.since >= steady and now - match.changed >= stay ) then
		SetLevel(wanted, now);
	end
end

local frame = CreateFrame("Frame");
frame:Hide();

frame:SetScript("OnUpdate", function(self, elapsed)
	self.wait = self.wait - elapsed;
	if ( self.wait > 0 ) then
		return;
	end
	self.wait = 0.5;
	local now = GetTime();
	if ( GetBattlefieldWinner() or not GetCVarBool("matchMusic") ) then
		SetLevel(CALM, now);  -- the match is over, or the box is off: at once
	else
		Follow(match.rule.read(match.rule), now);
	end
end);

-- Into a match, out of it, or into the next one: everything starts over.
frame:SetScript("OnEvent", function(self, event)
	if ( match.level ) then
		SetLevel(CALM, 0);
	end
	local rule;
	if ( event == "PLAYER_ENTERING_WORLD" ) then
		local _, kind = IsInInstance();
		if ( kind == "arena" ) then
			rule = ARENA;
		elseif ( kind == "pvp" ) then
			rule = RULES[CenturionMatchMusic_GetMap()];
		end
	end
	match = { rule = rule, level = CALM, changed = GetTime() - FALL_STAY, peak = 0, squads = 0 };
	self.wait = 0.5;
	if ( rule ) then
		self:Show();
	else
		self:Hide();
	end
end);
frame:RegisterEvent("PLAYER_ENTERING_WORLD");
frame:RegisterEvent("PLAYER_LEAVING_WORLD");

------------------------------------------------------------------------------------------------
-- Interface > Centurion. The section is shared with whatever else belongs to a match.
------------------------------------------------------------------------------------------------
if ( CenturionOptions ) then
	local section = CenturionOptions.Section(CenturionOptions.home, "match", "In a match");
	section:CVarCheck("CenturionMatchMusicCheck", "matchMusic", "Match music",
		"In battlegrounds and arenas the music picks up when your side carries the flag or the score is close, and again when one side is about to win. It plays at your Music volume, and not at all with Music turned off.");
end
