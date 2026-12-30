-- CenturionVictoryPodium.lua - the victory podium beside the final scoreboard.
--
-- When a battleground or arena ends, the three best players of the winning side stand on a podium
-- next to the scores, in their own gear. The server ranks them and sends their looks with the
-- final scores (BattlegroundPodium.h there, Ui/VictoryPodium.cpp here), so it does not matter how
-- far away they are. Without them the scoreboard stays exactly as it was.
--
-- The panel is a part of WorldStateScoreFrame: it opens and closes with it, sits to the right of
-- it and never covers it. The two are centred together while the podium shows.
--
-- Interface > Battlegrounds and Arenas: "Victory podium" (CVar victoryPodium, on by default).

if ( not CenturionPodium_GetNumPlaces or not WorldStateScoreFrame ) then
	return;
end

local MEDIA = "Interface\\Centurion\\Podium\\";
local MAX_PLACES = 3;

-- The part of WorldStateScoreFrame its art fills, in its own units (WorldStateFrame.xml): the
-- border starts 13 from the left and 18 from the top, and ends 117 short of the right edge.
local SCORE_LEFT, SCORE_TOP, SCORE_RIGHT = 13, 18, 117;
local GAP = 8;                             -- clears the scoreboard's close button
local WIDTH, HEIGHT = 372, 421;            -- the height of the scoreboard's art
local BORDER = 3;

-- build_podium_art.py draws the steps to these sizes.
local STEPS_WIDTH, STEPS_HEIGHT, STEP = 366, 162, 122;
local LIGHT_WIDTH, LIGHT_HEIGHT = 366, 404;

-- By place: its step from the middle, how high the winner's feet are, and the plate for the name.
local LAYOUT = {
	{ x = 0,     feet = 149, plate = 101, rank = "1st", colour = { 1.00, 0.82, 0.25 } },
	{ x = -STEP, feet = 131, plate = 83,  rank = "2nd", colour = { 0.80, 0.83, 0.88 } },
	{ x = STEP,  feet = 113, plate = 65,  rank = "3rd", colour = { 0.85, 0.55, 0.32 } },
};
local PIXELS_PER_YARD = (HEIGHT - 2 * BORDER) / 6.2;    -- VIEW_HEIGHT in VictoryPodium.cpp

-- PodiumReason in the server's BattlegroundPodium.h: what earned the place, and how they show it.
local CHEER, ROAR, FLEX, WAVE, BOW, SALUTE = 68, 74, 82, 67, 66, 113;
local FIGHTER, HEALER, HERO = { FLEX, ROAR }, { BOW, WAVE }, { CHEER, SALUTE };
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
	[9] = { "Hard CC", FIGHTER, " s" },
};
local FIRST_EMOTE, BETWEEN_WINNERS, REST = 0.4, 0.7, 5;

local panel;
local places = {};
local shownAs;          -- who stands there, as last dressed
local anchor, scale;    -- where the scoreboard was before the podium moved it

local function Number(value)
	local text = format("%d", value);
	local count;
	repeat
		text, count = gsub(text, "^(%d+)(%d%d%d)", "%1,%2");
	until ( count == 0 );
	return text;
end

local function Line(layer, red, green, blue)
	local line = panel:CreateTexture(nil, layer);
	line:SetTexture(red, green, blue);
	return line;
end

-- Plain blocks, should the art not be there (a client that is newer than its patch).
local function PlainSteps()
	for _, place in ipairs(LAYOUT) do
		local step = Line("ARTWORK", 0.16, 0.16, 0.17);
		step:SetWidth(STEP - 2);
		step:SetHeight(place.feet - 6);
		step:SetPoint("BOTTOM", panel, "BOTTOM", place.x, BORDER);
		local top = Line("OVERLAY", 0.55, 0.43, 0.20);
		top:SetHeight(2);
		top:SetPoint("TOPLEFT", step);
		top:SetPoint("TOPRIGHT", step);
	end
end

local function Emote(place, now)
	local emotes = place.emotes;
	place.turn = place.turn % #emotes + 1;
	local length = CenturionPodium_PlayEmote(place.model, emotes[place.turn]);
	-- nil: the model is still loading, or this race has no such animation
	place.nextEmote = now + (length and length + REST or 0.3);
end

local function StartEmotes()
	local now = GetTime();
	for index, place in ipairs(places) do
		place.turn = 0;
		place.nextEmote = now + FIRST_EMOTE + (index - 1) * BETWEEN_WINNERS;
	end
end

local function Build()
	panel = CreateFrame("Frame", "CenturionVictoryPodium", WorldStateScoreFrame);
	panel:SetWidth(WIDTH);
	panel:SetHeight(HEIGHT);
	panel:SetPoint("TOPLEFT", WorldStateScoreFrame, "TOPRIGHT", GAP - SCORE_RIGHT, -SCORE_TOP);

	local edge = Line("BACKGROUND", 0, 0, 0);
	edge:SetAllPoints(panel);
	local border = Line("BORDER", 0.44, 0.44, 0.41);
	border:SetPoint("TOPLEFT", panel, "TOPLEFT", 1, -1);
	border:SetPoint("BOTTOMRIGHT", panel, "BOTTOMRIGHT", -1, 1);
	local fill = Line("ARTWORK", 0, 0, 0);
	fill:SetPoint("TOPLEFT", panel, "TOPLEFT", 2, -2);
	fill:SetPoint("BOTTOMRIGHT", panel, "BOTTOMRIGHT", -2, 2);

	local stage = CreateFrame("Frame", nil, panel);
	stage:SetPoint("TOPLEFT", panel, "TOPLEFT", BORDER, -BORDER);
	stage:SetPoint("BOTTOMRIGHT", panel, "BOTTOMRIGHT", -BORDER, BORDER);
	local light = stage:CreateTexture(nil, "BACKGROUND");
	light:SetTexture(MEDIA .. "Light");
	light:SetTexCoord(0, LIGHT_WIDTH / 512, 0, LIGHT_HEIGHT / 512);
	light:SetWidth(LIGHT_WIDTH);
	light:SetHeight(LIGHT_HEIGHT);
	light:SetPoint("BOTTOM", stage, "BOTTOM");
	panel.light = light;
	local steps = stage:CreateTexture(nil, "ARTWORK");
	if ( steps:SetTexture(MEDIA .. "Steps") ) then
		steps:SetTexCoord(0, 2 * STEPS_WIDTH / 1024, 0, 2 * STEPS_HEIGHT / 512);
		steps:SetWidth(STEPS_WIDTH);
		steps:SetHeight(STEPS_HEIGHT);
		steps:SetPoint("BOTTOM", stage, "BOTTOM");
	else
		PlainSteps();
	end

	-- The middle step stands in front, so its winner is drawn over the other two.
	local text = CreateFrame("Frame", nil, panel);
	text:SetAllPoints(stage);
	text:SetFrameLevel(stage:GetFrameLevel() + 3);
	for index, layout in ipairs(LAYOUT) do
		local model = CreateFrame("VictoryPodiumModel", nil, panel);
		model:SetAllPoints(stage);
		model:SetFrameLevel(stage:GetFrameLevel() + (index == 1 and 2 or 1));
		model:SetPosition(0, layout.x / PIXELS_PER_YARD, layout.feet / PIXELS_PER_YARD);
		model:SetFacing(-0.0018 * layout.x);   -- the outer two turn a little to the middle

		local name = text:CreateFontString(nil, "ARTWORK", "GameFontNormal");    -- a name and a surname, one a line
		name:SetWidth(STEP - 18);
		name:SetHeight(28);
		name:SetPoint("BOTTOM", text, "BOTTOM", layout.x, layout.plate - 20);
		local rank = text:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge");
		rank:SetPoint("BOTTOM", name, "TOP", 0, 0);
		rank:SetText(layout.rank);
		rank:SetTextColor(unpack(layout.colour));
		local value = text:CreateFontString(nil, "ARTWORK", "GameFontHighlightLarge");
		value:SetPoint("TOP", name, "BOTTOM", 0, -1);
		local label = text:CreateFontString(nil, "ARTWORK", "GameFontNormalSmall");
		label:SetPoint("TOP", value, "BOTTOM", 0, -1);
		places[index] = { model = model, rank = rank, name = name, value = value, label = label, turn = 0, nextEmote = 0, emotes = HERO };
	end

	panel:SetScript("OnShow", StartEmotes);
	panel:SetScript("OnUpdate", function()
		local now = GetTime();
		for _, place in ipairs(places) do
			if ( place.taken and now >= place.nextEmote ) then
				Emote(place, now);
			end
		end
	end);
	panel:Hide();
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

local function Dress()
	local signature = "";
	for index = 1, CenturionPodium_GetNumPlaces() do
		local name, _, reason, value = CenturionPodium_GetPlace(index);
		signature = format("%s%s:%d:%d;", signature, name or "?", reason, value);
	end
	if ( signature == shownAs ) then
		return;
	end
	shownAs = signature;
	panel.light:SetVertexColor(Colour());
	for index, place in ipairs(places) do
		local name, class, reason, value = CenturionPodium_GetPlace(index);
		place.taken = ( reason ~= nil );
		if ( place.taken ) then
			place.rank:Show();
			local colour = RAID_CLASS_COLORS[class] or NORMAL_FONT_COLOR;
			local why = REASONS[reason] or REASONS[7];
			place.name:SetText(name);
			place.name:SetTextColor(colour.r, colour.g, colour.b);
			place.value:SetText(Number(value) .. (why[3] or ""));
			place.label:SetText(why[1]);
			place.emotes = why[2];
		else
			place.rank:Hide();
			place.name:SetText("");
			place.value:SetText("");
			place.label:SetText("");
		end
		CenturionPodium_SetPlace(place.model, place.taken and index or 0);
	end
	StartEmotes();
end

-- The scoreboard and the podium are centred together, and shrink together on a screen that is too
-- narrow for both.
local function Arrange()
	local frame = WorldStateScoreFrame;
	if ( not anchor ) then
		anchor = { frame:GetPoint(1) };
		scale = frame:GetScale();
	end
	local added = GAP + WIDTH;
	local total = frame:GetWidth() - SCORE_LEFT - SCORE_RIGHT + added;
	local fit = min(scale, (UIParent:GetWidth() - 16) / total);
	-- from the middle of the frame to the middle of what is seen
	local offset = (SCORE_LEFT - SCORE_RIGHT + added) / 2;
	frame:SetScale(fit);
	frame:ClearAllPoints();
	frame:SetPoint("CENTER", UIParent, "CENTER", -offset, 0);
end

local function PutBack()
	if ( anchor ) then
		WorldStateScoreFrame:SetScale(scale);
		WorldStateScoreFrame:ClearAllPoints();
		WorldStateScoreFrame:SetPoint(unpack(anchor, 1, 5));
		anchor = nil;
	end
end

local function Refresh()
	local wanted = WorldStateScoreFrame:IsShown() and GetBattlefieldWinner()
		and CenturionPodium_GetNumPlaces() > 0 and GetCVar("victoryPodium") == "1";
	if ( wanted ) then
		if ( not panel ) then
			Build();
		end
		Dress();
		Arrange();
		panel:Show();
	elseif ( panel and panel:IsShown() ) then
		panel:Hide();
		PutBack();
	end
end

hooksecurefunc("WorldStateScoreFrame_Update", Refresh);
hooksecurefunc("WorldStateScoreFrame_Resize", Refresh);
-- In the match after this one it opens where it always does.
WorldStateScoreFrame:HookScript("OnHide", PutBack);

if ( CenturionOptions ) then
	local section = CenturionOptions.Section(CenturionOptions.home, "match", "In a match");
	section:CVarCheck("CenturionVictoryPodiumCheck", "victoryPodium", "Victory podium",
		"When a battleground or arena ends, the three best players of the winning side stand on a podium beside the final scores.",
		Refresh);
end
