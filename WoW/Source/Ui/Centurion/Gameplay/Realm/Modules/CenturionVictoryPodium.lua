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
-- It comes by itself once a match, and never over scores the player has asked for: whoever goes from
-- the Play of the Game to the scoreboard stays there, and so does who arrives when the match is about
-- to close. Show Podium on the final scoreboard brings it, or brings it back, at any time. Replay Play
-- of the Game beside it shows that again, and then whatever was there before: the podium beside the
-- scores, or the scores alone.
--
-- Interface > PvP: "Victory podium" (CVar victoryPodium, on by default).

if ( not CenturionPodium_Show or not WorldStateScoreFrame ) then
	return;
end

local FADE = 0.3;
local ALONE = 9;                -- seconds before the scores open beside it
local ENOUGH = 10;              -- it does not begin by itself when the match closes sooner than that
local FIRST_EMOTE, BETWEEN_WINNERS, REST = 1.0, 0.7, 7;

-- The part of WorldStateScoreFrame its art fills, in its own units (WorldStateFrame.xml): the
-- border starts 13 from the left and ends 117 short of the right edge.
local SCORE_LEFT, SCORE_RIGHT = 13, 117;
local MARGIN = 12;
local GAP, REPLAY_WIDTH = 6, 180;       -- its buttons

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
	[10] = { "Clutch Heals", HEALER },
	[11] = { "Interrupts", FIGHTER },
	[12] = { "Kills in a Row", FIGHTER },
	[13] = { "Teammates Avenged", HERO },
	[14] = { nil, HERO, "Never Died" },
};

-- PodiumTitle there: what stands above their heads, as Heroes of the Storm calls it.
local TITLES = {
	"Painbringer", "Main Healer", "Finisher", "Dominator", "Stunner", "Clutch Healer", "Silencer", "Avenger",
	"Sole Survivor", "Flag Runner", "Point Guard", "Siege Master", "Team Player", "Scrapper", "Guardian", "Protector",
};

local frame, black, words;
local places = {};
local state;            -- nil, "dark" (to black, and until everything is loaded) or "up"
local dark;             -- how black the picture is
local beside;           -- the interface is back, the scores beside the podium
local began;            -- when it was "up"
local waiting;          -- for the end of the Play of the Game: the frames since then
local done;             -- it has begun by itself in this match, or is not to any more
local again;            -- Show Podium, on the scoreboard
local replay;           -- Replay Play of the Game, beside it
local resume;           -- that was pressed with the podium up: it comes back after the play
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

local function ClosesSoon()
	local left = GetBattlefieldInstanceExpiration() / 1000;
	return left > 0 and left < ENOUGH;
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

-- The buttons on the final scoreboard: there while the podium does not have the screen for itself.
local Begin, Replay;
local function UpdateReplay()
	local offered = CenturionReplayPlayOfTheGame and GetBattlefieldWinner() and (not state or beside) and select(4, CenturionPlayOfTheGame("state"));
	if ( not offered ) then
		if ( replay ) then
			replay:Hide();
		end
		return;
	end
	local leave = WorldStateScoreFrameLeaveButton;
	if ( not replay ) then
		replay = CreateFrame("Button", "CenturionPlayOfTheGameAgain", WorldStateScoreFrame, "UIPanelButtonTemplate");
		replay:SetWidth(REPLAY_WIDTH);
		replay:SetHeight(leave:GetHeight());
		replay:SetFrameLevel(leave:GetFrameLevel());
		replay:SetText("Replay Play of the Game");
		replay:SetScript("OnClick", function()
			PlaySound("igMainMenuOptionCheckBoxOn");
			Replay();
		end);
	end
	-- The last one in the row; an arena's scoreboard is narrower, and has empty lines above the buttons.
	local last = again and again:IsShown() and again or leave;
	local right = last:GetRight();
	local fits = not right or right + GAP + REPLAY_WIDTH <= WorldStateScoreFrame:GetRight() - SCORE_RIGHT;
	if ( replay.last ~= last or replay.fits ~= fits ) then
		replay.last, replay.fits = last, fits;
		replay:ClearAllPoints();
		if ( fits ) then
			replay:SetPoint("LEFT", last, "RIGHT", GAP, 0);
		else
			replay:SetPoint("BOTTOMRIGHT", last, "TOPRIGHT", 0, GAP);
		end
	end
	replay:Show();
end

local function UpdateAgain()
	local offered = Wanted() and (not state or beside) and not PlayOfTheGame();
	if ( offered and not again ) then
		local leave = WorldStateScoreFrameLeaveButton;
		again = CreateFrame("Button", "CenturionVictoryPodiumAgain", WorldStateScoreFrame, "UIPanelButtonTemplate");
		again:SetWidth(120);
		again:SetHeight(leave:GetHeight());
		again:SetPoint("LEFT", leave, "RIGHT", GAP, 0);
		again:SetFrameLevel(leave:GetFrameLevel());
		again:SetText("Show Podium");
		again:SetScript("OnClick", function()
			PlaySound("igMainMenuOptionCheckBoxOn");
			if ( Wanted() ) then
				Begin(0);
			end
		end);
	end
	if ( again ) then
		if ( offered ) then
			again:Show();
		else
			again:Hide();
		end
	end
	UpdateReplay();
end

local function ShowScores()
	beside = true;
	frame.scores:Hide();
	frame.leave:Hide();
	frame:EnableMouse(false);
	frame:EnableMouseWheel(false);
	frame:SetFrameStrata("BACKGROUND");
	CenturionShowInterface(true);
	SetUIVisibility(false);         -- the nameplates and marks of those who are not to be seen; not the interface
	WorldStateScoreFrame_Update();  -- opens the scores if they are not, and Refresh below follows
end

local function PutBack()
	waiting, resume = nil, nil;
	if ( not state ) then
		return;
	end
	state = nil;
	CenturionPodium_Show(false);
	PutScoresBack();
	frame:Hide();
	CenturionShowInterface(true);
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
		UpdateAgain();
		return;
	end
	if ( state == "dark" and self.unasked and ClosesSoon() ) then
		PutBack();              -- the time comes right behind the scores: too late for it
		UpdateAgain();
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
		x, y = CenturionPodium_GetHead(index);
		if ( x and place.emotes ) then
			place.title:SetPoint("BOTTOM", frame, "BOTTOMLEFT", x * frame:GetWidth(), y * frame:GetHeight());
			place.title:Show();
		else
			place.title:Hide();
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
		local place = { name = Line(17), value = Line(15), title = Line(20) };
		place.value:SetPoint("TOP", place.name, "BOTTOM", 0, -2);
		place.value:SetTextColor(1, 1, 1);
		place.title:SetTextColor(rank[2], rank[3], rank[4]);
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

-- `from` is how black the screen already is. `unasked`: it begins by itself.
function Begin(from, unasked)
	if ( not frame ) then
		Build();
	end
	waiting = nil;
	done = true;
	frame.unasked = unasked;
	state = "dark";
	dark = from;
	beside = nil;
	frame.title:SetText(WorldStateScoreWinnerFrameText and WorldStateScoreWinnerFrameText:GetText() or "");
	frame.title:SetTextColor(Colour());
	for index, place in ipairs(places) do
		local name, class, reason, value, title = CenturionPodium_GetPlace(index);
		place.emotes = nil;
		if ( name ) then
			local why = REASONS[reason];     -- nil from a newer server: only the name then
			local colour = RAID_CLASS_COLORS[class] or NORMAL_FONT_COLOR;
			place.name:SetText(place.rank .. name);
			place.name:SetTextColor(colour.r, colour.g, colour.b);
			place.value:SetText(why and (why[3] or Number(value) .. " " .. why[1]) or "");
			title = TITLES[title] or "";
			place.title:SetText(index == 1 and (title == "" and "MVP" or "MVP\n" .. title) or title);
			place.emotes = why and why[2] or HERO;
		end
	end
	frame:SetScale(UIParent:GetScale());
	frame.leave:SetText(IsActiveBattlefieldArena() and LEAVE_ARENA or LEAVE_BATTLEGROUND or "Leave Battleground");
	frame.scores:Show();
	frame.leave:Show();
	frame:EnableMouse(true);        -- the world behind it is not the one the player is in
	frame:EnableMouseWheel(true);
	frame:SetFrameStrata("FULLSCREEN_DIALOG");
	CenturionShowInterface(false);
	SetUIVisibility(false);
	black:SetAlpha(dark);
	words:SetAlpha(0);
	frame:Show();
end

function Replay()
	local up = state ~= nil;
	PutBack();
	resume = CenturionReplayPlayOfTheGame() and up;
end

-- The Play of the Game is over and leaves its black screen to whatever follows.
function CenturionAfterPlayOfTheGame()
	if ( resume and Wanted() ) then
		resume = nil;
		Begin(1);
		ShowScores();
		return true;
	end
	if ( done or not Wanted() or ClosesSoon() ) then
		return false;
	end
	Begin(1, true);
	return true;
end

local function Refresh()
	if ( not done and Wanted() ) then
		if ( PlayOfTheGame() ) then
			waiting = 0;
		elseif ( not waiting ) then
			Begin(0, true);
		end
	end
	UpdateAgain();
end

hooksecurefunc("WorldStateScoreFrame_Update", Refresh);
-- A play that was too late for its card can still come while the scores are open.
WorldStateScoreFrame:HookScript("OnUpdate", UpdateAgain);
-- In the match after this one it opens where it always does.
WorldStateScoreFrame:HookScript("OnHide", PutScoresBack);

local watcher = CreateFrame("Frame");
watcher:RegisterEvent("PLAYER_ENTERING_WORLD");
watcher:RegisterEvent("PLAYER_LEAVING_WORLD");
watcher:SetScript("OnEvent", function(_, event)
	PutBack();
	done = event ~= "PLAYER_ENTERING_WORLD";
	UpdateAgain();
end);
-- Nobody called CenturionAfterPlayOfTheGame, in the frame the play ended or the next: the player went from it to the scores.
watcher:SetScript("OnUpdate", function()
	if ( waiting and not PlayOfTheGame() ) then
		waiting = waiting + 1;
		if ( waiting > 2 ) then
			waiting = nil;
			done = true;
			UpdateAgain();
		end
	end
end);

if ( CenturionOptions ) then
	local section = CenturionOptions.Section(CenturionMatchOptionsPanel, "match");
	section:CVarCheck("CenturionVictoryPodiumCheck", "victoryPodium", "Victory podium",
		"When a battleground or arena ends, see the three best players of the winning side on a podium before the final scores. You can skip it at any time.",
		function()
			if ( GetBattlefieldWinner() ) then
				done = true;    -- with the scores open: only their button comes and goes
			end
			Refresh();
		end);
end
