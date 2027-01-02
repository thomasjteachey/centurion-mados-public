-- CenturionPlayOfTheGame.lua - the card, the words and the buttons around the Play of the Game
-- (Object/ObjectClient/PlayOfTheGame.cpp).
--
-- When a battleground or arena is decided, the client shows its best few seconds once more and says who did it. The
-- rest of the interface is put away for that long, as with Alt-Z, and comes back as it was: the final scores open
-- behind the picture. Nobody has to wait for them: Show Scoreboard, Escape and Leave Battleground are there from the
-- first moment on, and when the play itself is slow to arrive the card just gives way to them. Replay Play of the Game on
-- the final scoreboard (CenturionVictoryPodium.lua, with Show Podium) shows it again, as often as they like.
--
-- While the play is seen the mouse, its wheel and a gamepad move its camera, as they do in the game; the client does that
-- by itself once the clicks go through to the world.
--
-- Options > Interface > Battlegrounds: "Play of the Game" (CVar playOfTheGame, on by default).

if ( not CenturionPlayOfTheGame ) then
	return;     -- a client without it
end

local FADE = 0.3;
local CLASSES = { "WARRIOR", "PALADIN", "HUNTER", "ROGUE", "PRIEST", "DEATHKNIGHT", "SHAMAN", "MAGE", "WARLOCK", nil, "DRUID" };

-- Reason in the server's BattlegroundPlayScore.h: its number, the name of whom it was about, what is carried here.
local CARRIER = { [0] = "the flag carrier", "an orb carrier" };
local FLAG = { [0] = "the flag", "an orb" };
local function Number(value)
	return (gsub(format("%d", value), "^(%d+)(%d%d%d)$", "%1,%2"));
end
local LINES = {
	function(count, name)
		if ( count > 1 or name == "" ) then
			return count > 1 and format("Killed %d players", count) or "Killed a player";
		end
		return "Killed " .. name;
	end,
	function(count, name, carried)
		local line = "Stopped " .. (CARRIER[carried] or CARRIER[0]);
		return count > 1 and format("%s and killed %d more", line, count - 1) or line;
	end,
	function(count, name, carried)
		local line = "Captured " .. (FLAG[carried] or FLAG[0]);
		return count > 1 and format("%s with %d enemies around", line, count) or line;
	end,
	function(count, name)
		if ( count > 1 or name == "" ) then
			return count > 1 and format("Saved a teammate's life %d times", count) or "Saved a teammate";
		end
		return "Saved " .. name;
	end,
	function() return "Took a base"; end,
	function() return "Defended a base"; end,
	function(count, name, carried) return "Returned " .. (FLAG[carried] or FLAG[0]); end,
	function() return "Won the match with the last kill"; end,
	function(count, name)
		if ( count > 1 or name == "" ) then
			return count > 1 and format("Interrupted %d casts", count) or "Interrupted an enemy";
		end
		return "Interrupted " .. name;
	end,
	function(count, name)
		if ( count > 1 or name == "" ) then
			return count > 1 and format("Kept %d enemies out of the fight", count) or "Kept an enemy out of the fight";
		end
		return format("Kept %s out of the fight", name);
	end,
	function(amount) return "Dealt " .. Number(amount) .. " damage"; end,
	function(amount) return "Healed " .. Number(amount) .. " damage"; end,
	function(count, name)
		if ( count > 1 or name == "" ) then
			return count > 1 and format("Vanished before %d big hits landed", count) or "Vanished before a big hit landed";
		end
		return format("Vanished before %s's big hit landed", name);
	end,
	function(scored, name, carried)
		return format(scored > 0 and "Handed %s to %s, who scored" or "Handed %s to %s", FLAG[carried] or FLAG[0], name ~= "" and name or "a teammate");
	end,
};

local frame, black, card, caption, hint;
local phase;                -- "card", "play" or "closing"
local skipped;              -- the player has moved on: only the black is left, behind the interface
local leaving;              -- seconds of black left once it is over

local function Words(parent, height, point, x, y)
	local words = CreateFrame("Frame", nil, parent);
	words:SetAllPoints(parent);
	local file = GameFontNormalHuge:GetFont();
	local previous;
	words.lines = {};
	for index, size in ipairs({ height * 0.6, height, height * 0.6 }) do
		local line = words:CreateFontString(nil, "OVERLAY", "GameFontNormalHuge");
		line:SetFont(file, size, "OUTLINE");
		if ( previous ) then
			line:SetPoint("TOP" .. point, previous, "BOTTOM" .. point, 0, -height * 0.2);
		elseif ( point == "" ) then
			line:SetPoint("CENTER", parent, "CENTER", x, y);
		else
			line:SetPoint("BOTTOMLEFT", parent, "BOTTOMLEFT", x, y);
		end
		previous = line;
		words.lines[index] = line;
	end
	words.lines[1]:SetText("Play of the Game");
	words.lines[3]:SetTextColor(1, 1, 1);
	return words;
end

local function Button(name, text, x, onClick)
	local button = CreateFrame("Button", name, frame, "UIPanelButtonTemplate");
	button:SetWidth(170);
	button:SetHeight(26);
	button:SetPoint("BOTTOM", x, 48);
	button:SetText(text);
	button:SetFrameLevel(frame:GetFrameLevel() + 5);
	button:SetScript("OnClick", function()
		PlaySound("igMainMenuOptionCheckBoxOn");
		onClick();
	end);
	return button;
end

-- Straight to the final scores, whether or not the client is done with loading what is behind them. `why` is for the realm's log.
-- The interface goes and comes by CenturionShowInterface, here and in CenturionVictoryPodium.lua: UIParent:Hide() is refused while
-- the player is in combat, as they are when a match ends in the middle of a fight, if an addon has touched anything we use. It then
-- stayed up, and that looked like Escape: no play.
local function Skip(why)
	CenturionPlayOfTheGame("stop", why);
	skipped = true;
	card:Hide();
	caption:Hide();
	frame:EnableMouse(true);
	frame.scores:Hide();
	frame.leave:Hide();
	frame:SetFrameStrata("BACKGROUND");
	CenturionShowInterface(true);
	if ( CenturionPlayOfTheGame("state") == "playing" ) then
		SetUIVisibility(false);     -- Escape has brought back the nameplates too: whose they are is not over yet
	end
	if ( GetBattlefieldWinner() ) then
		WorldStateScoreFrame_Update();      -- opens them if they are not, and what stands beside them finds its place
	end
end

local function Build()
	-- Not a child of UIParent: that one is hidden meanwhile.
	frame = CreateFrame("Frame", "CenturionPlayOfTheGameFrame");
	frame:SetAllPoints(WorldFrame);
	frame:SetFrameStrata("FULLSCREEN_DIALOG");
	frame:EnableMouseWheel(true);
	frame:SetScript("OnMouseWheel", function(self, delta)
		if ( phase == "play" and not skipped ) then
			(delta > 0 and CameraZoomIn or CameraZoomOut)(1);      -- whatever the wheel is bound to
		end
	end);
	frame:Hide();

	black = frame:CreateTexture(nil, "BACKGROUND");
	black:SetTexture(0, 0, 0);
	black:SetAllPoints(frame);

	card = Words(frame, 44, "", 0, 60);
	caption = Words(frame, 26, "LEFT", 60, 150);

	hint = caption:CreateFontString(nil, "OVERLAY", "GameFontHighlight");
	hint:SetPoint("BOTTOM", frame, "BOTTOM", 0, 24);
	hint:SetText("Drag to look around, scroll to zoom");

	frame.scores = Button("CenturionPlayOfTheGameSkip", "Show Scoreboard", -92, function() Skip("scores"); end);
	frame.leave = Button("CenturionPlayOfTheGameLeave", LEAVE_BATTLEGROUND or "Leave Battleground", 92, function()
		Skip("leave");
		LeaveBattlefield();
	end);
end

local function Begin()
	local name, class, bot, reason, number, target, carried = CenturionPlayOfTheGame("play");
	if ( not name ) then
		return;     -- it is about to begin
	end
	if ( not frame ) then
		Build();
	end
	local line = LINES[reason] and LINES[reason](number, target or "", carried) or "";
	local colour = RAID_CLASS_COLORS[CLASSES[class] or ""] or HIGHLIGHT_FONT_COLOR;
	for _, words in ipairs({ card, caption }) do
		words.lines[2]:SetText(name);
		words.lines[2]:SetTextColor(colour.r, colour.g, colour.b);
		words.lines[3]:SetText(line);
		words:Show();
	end
	frame.leave:SetText(IsActiveBattlefieldArena() and LEAVE_ARENA or LEAVE_BATTLEGROUND or "Leave Battleground");
	frame.scores:Show();
	frame.leave:Show();
	frame:SetFrameStrata("FULLSCREEN_DIALOG");
	frame:SetScale(UIParent:GetScale());
	frame.dark = 0;
	frame:EnableMouse(true);            -- the world behind it is not the one the player is in
	hint:Show();
	phase, skipped, leaving = "card", nil, nil;
	CenturionShowInterface(false);
	SetUIVisibility(false);
	frame:Show();
end

-- The card comes with the black and gives way to the caption with it; the black at the end has neither.
local function Paint(dark, moved)
	if ( phase == "card" and dark < frame.dark ) then
		phase = "play";
		if ( not skipped ) then
			frame:EnableMouse(false);       -- to the camera
		end
	elseif ( phase == "play" and dark > frame.dark ) then
		phase = "closing";
	end
	frame.dark = dark;
	black:SetAlpha(dark);
	card:SetAlpha(phase == "closing" and 0 or dark);
	caption:SetAlpha(phase == "card" and 0 or 1 - dark);
	if ( moved ) then
		hint:Hide();        -- they know
	end
end

-- Once more, from the card on: black at once, not by and by. False when there is none.
function CenturionReplayPlayOfTheGame()
	if ( not select(4, CenturionPlayOfTheGame("state")) ) then
		return false;
	end
	CenturionPlayOfTheGame("replay");
	Begin();
	Paint(1);
	return true;
end

-- Whatever it was in the middle of, everything is as it was before.
local function PutBack()
	if ( frame and frame:IsShown() ) then
		frame:Hide();
		CenturionShowInterface(true);
		SetUIVisibility(true);
	end
	leaving = nil;
end

local watcher = CreateFrame("Frame");
watcher:Hide();
watcher:RegisterEvent("PLAYER_ENTERING_WORLD");
watcher:RegisterEvent("PLAYER_LEAVING_WORLD");

watcher:SetScript("OnEvent", function(self, event)
	PutBack();
	if ( event == "PLAYER_ENTERING_WORLD" and IsInInstance() ) then
		self:Show();
	else
		self:Hide();
	end
end);

watcher:SetScript("OnUpdate", function(self, elapsed)
	local state, dark, moved = CenturionPlayOfTheGame("state");
	if ( state == "playing" ) then
		if ( not frame or not frame:IsShown() or leaving ) then
			Begin();
		elseif ( not skipped and UIParent:IsShown() ) then
			Skip("interface");      -- Escape or Alt-Z brought it back: that is what they are for
		end
		if ( frame and frame:IsShown() ) then
			Paint(dark, moved);
		end
	elseif ( leaving ) then
		leaving = leaving - elapsed;
		if ( leaving > 0 ) then
			black:SetAlpha(leaving / FADE);
		else
			leaving = nil;
			frame:Hide();
		end
	elseif ( frame and frame:IsShown() ) then
		-- Over: the picture behind the black is the player's own again.
		if ( not skipped ) then
			-- Unless something else begins under this black: CenturionAfterPlayOfTheGame() returns true when it takes over
			-- the screen, black and with the interface away (UIParent hidden, SetUIVisibility(false)), and puts all of that
			-- back itself. It is not asked after the player has chosen the scores.
			if ( CenturionAfterPlayOfTheGame and CenturionAfterPlayOfTheGame() ) then
				frame:Hide();
				return;
			end
			Skip();
		end
		SetUIVisibility(true);
		leaving = frame.dark * FADE;
	end
end);

if ( CenturionOptions ) then
	local section = CenturionOptions.Section(CenturionMatchOptionsPanel, "match");
	section:CVarCheck("CenturionPlayOfTheGameCheck", "playOfTheGame", "Play of the Game",
		"When a battleground or arena ends, see its best moment once more before the final scores. You can look around in it with the mouse, and skip it at any time.");
end
