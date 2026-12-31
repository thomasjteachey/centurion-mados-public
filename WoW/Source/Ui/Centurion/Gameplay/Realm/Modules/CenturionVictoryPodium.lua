-- CenturionVictoryPodium.lua - when the victory podium is to be seen, and the words around it.
--
-- When a battleground or arena ends, the three best players of the winning side stand on a podium
-- somewhere on the map, in their own gear, and everybody looks at them (Ui/VictoryPodium.cpp puts
-- that up; the server ranks them and picks the spot, BattlegroundPodium.h there). Without them, or
-- on a map without a spot, the end is what it always was: the final scores.
--
-- After the Play of the Game, if there is one, the podium has the screen for itself for a few
-- seconds. Show Scoreboard, Escape and Leave Battleground are there from the first moment on.
-- Then the interface comes back with the scores on the left, and the podium moves over to the right
-- of them. It stays until the player leaves or the match closes.
--
-- Options > Interface, "In a match": "Victory podium" (CVar victoryPodium, on by default).

if ( not CenturionPodium_Show or not WorldStateScoreFrame ) then
	return;
end

local FADE = 0.3;
local ALONE = 9;                -- seconds before the scores open beside it
local FIRST_EMOTE, BETWEEN_WINNERS, REST = 1.0, 0.7, 7;

-- The part of WorldStateScoreFrame its art fills, in its own units (WorldStateFrame.xml): the
-- border starts 13 from the left and ends 117 short of the right edge.
local SCORE_LEFT, SCORE_RIGHT = 13, 117;
local MARGIN = 12;

local RANKS = {
	{ "1st", 1.00, 0.82, 0.25 },
	{ "2nd", 0.80, 0.83, 0.88 },
	{ "3rd", 0.85, 0.55, 0.32 },
};

-- PodiumReason in the server's BattlegroundPodium.h: what earned the place, and how they show it
-- (Emotes.dbc).
local BOW, WAVE, CHEER, ROAR, APPLAUD, FLEX, SALUTE = 2, 3, 4, 15, 21, 23, 66;
local FIGHTER, HEALER, HERO = { ROAR, FLEX }, { BOW, WAVE, APPLAUD }, { CHEER, SALUTE };
local REASONS = {
	[0] = { "Killing Blows", FIGHTER },
	[1] = { "Healing", HEALER },
	[2] = { "Damage", FIGHTER },
	[3] = { "Flags", HERO },
	[4] = { "Bases", HERO },
	[5] = { "Flags and Bases", HERO },
	[6] = { "Objectives", HERO },
	[7] = { "Objectives", HERO },
	[8] = { "Honorable Kills", FIGHTER },
	[9] = { "seconds of Hard CC", FIGHTER },
};

local frame, black, words;
local places = {};
local state;            -- nil, "dark" (to black, and until everything is loaded) or "up"
local dark;             -- how black the picture is
local beside;           -- the interface is back, the scores beside the podium
local began;            -- when it was "up"
local waiting;          -- for the end of the Play of the Game
local anchor;           -- where the scoreboard was before it made room

CenturionPodium_Show(false);    -- the interface was loaded anew in the middle of it

local function Number(value)
	local text = format("%d", value);
	local count;
	repeat
		text, count = gsub(text, "^(%d+)(%d%d%d)", "%1,%2");
	until ( count == 0 );
	return text;
end

local function Wanted()
	return GetBattlefieldWinner() and CenturionPodium_GetNumPlaces() > 0 and GetCVar("victoryPodium") == "1";
end

local function PlayOfTheGame()
	return CenturionPlayOfTheGame and CenturionPlayOfTheGame("state") == "playing";
end

local function PutScoresBack()
	if ( anchor ) then
		WorldStateScoreFrame:ClearAllPoints();
		WorldStateScoreFrame:SetPoint(unpack(anchor, 1, 5));
		anchor = nil;
	end
end

-- The scores go to the left edge, and the podium is seen in what they leave free.
local function Arrange()
	local scores = WorldStateScoreFrame;
	local left = 0;
	if ( beside and scores:IsVisible() ) then
		if ( not anchor ) then
			anchor = { scores:GetPoint(1) };
			scores:ClearAllPoints();
			scores:SetPoint("LEFT", UIParent, "LEFT", MARGIN - SCORE_LEFT, 0);
		end
		left = (MARGIN - SCORE_LEFT + scores:GetWidth() - SCORE_RIGHT + MARGIN) * scores:GetScale() / UIParent:GetWidth();
	end
	CenturionPodium_SetView(left, 1);
end

local function ShowScores()
	beside = true;
	frame.scores:Hide();
	frame.leave:Hide();
	frame:EnableMouse(false);
	frame:EnableMouseWheel(false);
	frame:SetFrameStrata("BACKGROUND");
	UIParent:Show();
	SetUIVisibility(false);         -- the nameplates and marks of those who are not to be seen; not the interface
	WorldStateScoreFrame_Update();  -- opens the scores if they are not
end

local function PutBack()
	waiting = nil;
	if ( not state ) then
		return;
	end
	state = nil;
	CenturionPodium_Show(false);
	PutScoresBack();
	frame:Hide();
	UIParent:Show();
	SetUIVisibility(true);
end

local function Button(name, text, x, onClick)
	local button = CreateFrame("Button", name, frame, "UIPanelButtonTemplate");
	button:SetWidth(170);
	button:SetHeight(26);
	button:SetPoint("BOTTOM", x, 48);       -- where the Play of the Game has its two
	button:SetText(text);
	button:SetFrameLevel(frame:GetFrameLevel() + 5);
	button:SetScript("OnClick", function()
		PlaySound("igMainMenuOptionCheckBoxOn");
		onClick();
	end);
	return button;
end

local function Line(size)
	local line = words:CreateFontString(nil, "OVERLAY", "GameFontNormalHuge");
	line:SetFont(GameFontNormalHuge:GetFont(), size, "OUTLINE");
	return line;
end

local function Emotes(now)
	for index, place in ipairs(places) do
		if ( place.emotes and now >= place.nextEmote ) then
			place.turn = place.turn % #place.emotes + 1;
			place.nextEmote = now + REST;
			CenturionPodium_Emote(index, place.emotes[place.turn]);
		end
	end
end

local function OnUpdate(self, elapsed)
	if ( not Wanted() ) then
		PutBack();
		return;
	end

	local now = GetTime();
	if ( state == "dark" ) then
		dark = min(1, dark + elapsed / FADE);
		if ( dark == 1 ) then
			CenturionPodium_Show(true);
			if ( CenturionPodium_IsReady() ) then
				state = "up";
				began = now;
				for index, place in ipairs(places) do
					place.turn = 0;
					place.nextEmote = now + FIRST_EMOTE + (index - 1) * BETWEEN_WINNERS;
				end
			end
		end
	else
		dark = max(0, dark - elapsed / FADE);
		Emotes(now);
	end
	black:SetAlpha(dark);
	words:SetAlpha(state == "up" and 1 - dark or 0);

	-- Escape and Alt-Z bring the interface back: that is what they are for.
	if ( not beside and (UIParent:IsShown() or (state == "up" and now - began > ALONE)) ) then
		ShowScores();
	end

	Arrange();
	for index, place in ipairs(places) do
		local x, y = CenturionPodium_GetAnchor(index);
		if ( x and place.emotes ) then
			place.name:SetPoint("TOP", frame, "BOTTOMLEFT", x * frame:GetWidth(), y * frame:GetHeight() - 6);
			place.name:Show();
			place.value:Show();
		else
			place.name:Hide();
			place.value:Hide();
		end
	end
end

local function Build()
	-- Not a child of UIParent: that one is hidden meanwhile.
	frame = CreateFrame("Frame", "CenturionVictoryPodium");
	frame:Hide();
	frame:SetAllPoints(WorldFrame);
	frame:SetScript("OnMouseWheel", function() end);
	frame:SetScript("OnUpdate", OnUpdate);

	black = frame:CreateTexture(nil, "BACKGROUND");
	black:SetTexture(0, 0, 0);
	black:SetAllPoints(frame);

	words = CreateFrame("Frame", nil, frame);
	words:SetAllPoints(frame);
	frame.title = Line(34);
	frame.title:SetPoint("TOP", frame, "TOP", 0, -48);
	for index, rank in ipairs(RANKS) do
		local place = { name = Line(17), value = Line(15) };
		place.value:SetPoint("TOP", place.name, "BOTTOM", 0, -2);
		place.value:SetTextColor(1, 1, 1);
		place.rank = format("|cff%02x%02x%02x%s|r  ", rank[2] * 255, rank[3] * 255, rank[4] * 255, rank[1]);
		places[index] = place;
	end

	frame.scores = Button("CenturionVictoryPodiumScores", "Show Scoreboard", -92, ShowScores);
	frame.leave = Button("CenturionVictoryPodiumLeave", LEAVE_BATTLEGROUND or "Leave Battleground", 92, function()
		ShowScores();
		LeaveBattlefield();
	end);
end

-- Horde and Alliance in a battleground, green and gold in an arena, as the winner's banner is.
local function Colour()
	local winner = GetBattlefieldWinner();
	if ( IsActiveBattlefieldArena() ) then
		if ( winner == 0 ) then
			return 0.30, 0.90, 0.25;
		end
		return 1.0, 0.80, 0.30;
	end
	if ( winner == 0 ) then
		return 1.0, 0.22, 0.20;
	end
	return 0.25, 0.50, 1.0;
end

-- `from` is how black the screen already is. `scores`: the player has asked for them, so they stay open over it.
local function Begin(from, scores)
	if ( not frame ) then
		Build();
	end
	waiting = nil;
	state = "dark";
	dark = from;
	frame.title:SetText(WorldStateScoreWinnerFrameText and WorldStateScoreWinnerFrameText:GetText() or "");
	frame.title:SetTextColor(Colour());
	for index, place in ipairs(places) do
		local name, class, reason, value = CenturionPodium_GetPlace(index);
		place.emotes = nil;
		if ( name ) then
			local why = REASONS[reason] or REASONS[7];
			local colour = RAID_CLASS_COLORS[class] or NORMAL_FONT_COLOR;
			place.name:SetText(place.rank .. name);
			place.name:SetTextColor(colour.r, colour.g, colour.b);
			place.value:SetText(Number(value) .. " " .. why[1]);
			place.emotes = why[2];
		end
	end
	frame:SetScale(UIParent:GetScale());
	frame.leave:SetText(IsActiveBattlefieldArena() and LEAVE_ARENA or LEAVE_BATTLEGROUND or "Leave Battleground");
	if ( scores ) then
		ShowScores();
	else
		beside = nil;
		frame.scores:Show();
		frame.leave:Show();
		frame:EnableMouse(true);        -- the world behind it is not the one the player is in
		frame:EnableMouseWheel(true);
		frame:SetFrameStrata("FULLSCREEN_DIALOG");
		UIParent:Hide();
		SetUIVisibility(false);
	end
	black:SetAlpha(dark);
	words:SetAlpha(0);
	frame:Show();
end

-- The Play of the Game is over and leaves its black screen to whatever follows.
function CenturionAfterPlayOfTheGame()
	if ( state or not Wanted() ) then
		return false;
	end
	Begin(1, false);
	return true;
end

local function Refresh()
	if ( state or not Wanted() ) then
		return;
	end
	if ( PlayOfTheGame() ) then
		waiting = true;
	else
		Begin(0, false);
	end
end

hooksecurefunc("WorldStateScoreFrame_Update", Refresh);
-- In the match after this one it opens where it always does.
WorldStateScoreFrame:HookScript("OnHide", PutScoresBack);

local watcher = CreateFrame("Frame");
watcher:RegisterEvent("PLAYER_ENTERING_WORLD");
watcher:RegisterEvent("PLAYER_LEAVING_WORLD");
watcher:SetScript("OnEvent", PutBack);
-- The player went from the Play of the Game straight to the scores, and CenturionAfterPlayOfTheGame was not called.
watcher:SetScript("OnUpdate", function()
	if ( waiting and not PlayOfTheGame() ) then
		waiting = nil;
		if ( Wanted() ) then
			Begin(0, true);
		end
	end
end);

if ( CenturionOptions ) then
	local section = CenturionOptions.Section(CenturionOptions.home, "match", "In a match");
	section:CVarCheck("CenturionVictoryPodiumCheck", "victoryPodium", "Victory podium",
		"When a battleground or arena ends, see the three best players of the winning side on a podium before the final scores. You can skip it at any time.",
		Refresh);
end
