-- CenturionKillAnnouncer.lua - an arena announcer for your own kills: "Double Kill", "Killing Spree" and so on.
--
-- Counts the killing blows you (or your pet) land on other players, anywhere:
--   several within WINDOW seconds of each other     Double, Triple, Multi, Mega, Ultra, Monster Kill
--   several without dying                           Killing Spree, Dominating, Rampage, Unstoppable, Godlike
-- Only you hear it, and it says nothing you do not know already. No server part: the client is told of
-- every killing blow anyway (PARTY_KILL in the combat log).
--
-- Quiet in Summoner's Rift, which has an announcer of its own (CENTURION_Rift_RiftAnnouncer.lua), and in
-- War for Tanaris, where the soldiers of an army are players to the client.
--
-- The voice is ours: tc-lplus clientedits/mados/build_kill_announcer_voice.py makes the files (patch-R).
--
-- Options > Interface > PvP: "Kill announcer" (CVar killAnnouncer, off by default).

local FOLDER = "Interface\\Centurion\\KillAnnouncer\\";
local WINDOW = 10;      -- seconds from one kill to the next, as in Summoner's Rift

-- Kills in a row -> line. Past the end of MULTI the last one stays; past the end of STREAK its last line
-- comes again every STREAK_AGAIN kills.
local MULTI = { [2] = "double_kill", [3] = "triple_kill", [4] = "multi_kill", [5] = "mega_kill", [6] = "ultra_kill", [7] = "monster_kill" };
local MULTI_TOP = 7;
local STREAK = { [3] = "killing_spree", [5] = "dominating", [7] = "rampage", [10] = "unstoppable", [15] = "godlike" };
local STREAK_TOP, STREAK_AGAIN = 15, 5;

-- Seconds each line lasts, so that one never talks over another (the build script prints them).
local LINES = {
	double_kill   = 0.97,
	triple_kill   = 0.96,
	multi_kill    = 0.95,
	mega_kill     = 0.93,
	ultra_kill    = 0.96,
	monster_kill  = 1.09,
	killing_spree = 1.06,
	dominating    = 0.88,
	rampage       = 0.76,
	unstoppable   = 0.98,
	godlike       = 0.82,
};

local SILENT_MAPS = {
	[1690] = true,      -- Summoner's Rift
	[1620] = true,      -- War for Tanaris
};

local multi, streak, lastKill = 0, 0, 0;
local nextMulti, nextStreak;    -- lines waiting for the one being said; a newer one takes the older one's place
local busyUntil = 0;

local frame = CreateFrame("Frame");
frame:Hide();

local LISTEN = { "COMBAT_LOG_EVENT_UNFILTERED", "PLAYER_DEAD" };

local function Reset()
	multi, streak, lastKill = 0, 0, 0;
	nextMulti, nextStreak = nil, nil;
	frame:Hide();
end

local function Speak(now)
	local line = nextMulti or nextStreak;
	if ( nextMulti ) then
		nextMulti = nil;
	else
		nextStreak = nil;
	end
	if ( line ) then
		busyUntil = now + LINES[line];
		PlaySoundFile(FOLDER .. line .. ".wav");
	end
	if ( nextMulti or nextStreak ) then
		frame:Show();
	else
		frame:Hide();
	end
end

frame:SetScript("OnUpdate", function()
	local now = GetTime();
	if ( now >= busyUntil ) then
		Speak(now);
	end
end);

local function StreakLine(kills)
	if ( kills > STREAK_TOP ) then
		return (kills - STREAK_TOP) % STREAK_AGAIN == 0 and STREAK[STREAK_TOP] or nil;
	end
	return STREAK[kills];
end

local function OnKill()
	local now = GetTime();
	multi = now - lastKill <= WINDOW and multi + 1 or 1;
	streak = streak + 1;
	lastKill = now;
	nextMulti = MULTI[min(multi, MULTI_TOP)] or nextMulti;
	nextStreak = StreakLine(streak) or nextStreak;
	if ( (nextMulti or nextStreak) and now >= busyUntil ) then
		Speak(now);
	elseif ( nextMulti or nextStreak ) then
		frame:Show();
	end
end

-- "0x" and 16 digits; a player's has 0 for its kind in the low three bits of the third digit
local function IsPlayerGUID(guid)
	local kind = guid and tonumber(strsub(guid, 5, 5), 16);
	return kind and kind % 8 == 0;
end

-- Nothing is listened to while it is off. A death, or going to another place, starts the counts over.
local function Update()
	Reset();
	for _, event in ipairs(LISTEN) do
		if ( GetCVarBool("killAnnouncer") ) then
			frame:RegisterEvent(event);
		else
			frame:UnregisterEvent(event);
		end
	end
end

frame:SetScript("OnEvent", function(self, event, _, what, source, _, _, victim)
	if ( event == "PLAYER_ENTERING_WORLD" ) then
		Update();       -- also the first moment the saved setting is there
	elseif ( event == "PLAYER_DEAD" ) then
		Reset();
	elseif ( what == "PARTY_KILL" and source == UnitGUID("player") and victim ~= source and IsPlayerGUID(victim)
		and not (CenturionMatchMusic_GetMap and SILENT_MAPS[CenturionMatchMusic_GetMap()]) ) then
		OnKill();
	end
end);

frame:RegisterEvent("PLAYER_ENTERING_WORLD");

------------------------------------------------------------------------------------------------
-- Interface > PvP
------------------------------------------------------------------------------------------------
if ( CenturionOptions and CenturionMatchOptionsPanel ) then
	local section = CenturionOptions.Section(CenturionMatchOptionsPanel, "kills", "Your kills");
	section:CVarCheck("CenturionKillAnnouncerCheck", "killAnnouncer", "Kill announcer",
		"A voice calls out your killing blows on other players: \"Double Kill\" and up for kills in quick succession, \"Killing Spree\" and up for kills without dying. Only you hear it.",
		function(on)
			Update();
			if ( on ) then
				nextMulti = "double_kill";      -- what it sounds like, and how loud
				Speak(GetTime());
			end
		end);
end
