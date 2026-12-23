-- CenturionGamePadInteract.lua - WoW Forever's gamepad interact prompt.
--
-- In gamepad mode Forever turns on soft interact targeting: the nearest NPC or
-- object you can use, within 20 yards and in front of you, gets the icon its
-- hover cursor would show (Speak, Buy, Loot, Mine, Quest...) drawn over it, and
-- the interact button uses it without targeting it first.
--
-- GamePad.cpp picks the target with the client's own cursor rules and answers
-- GetGamePadInteract() with nil or: cursor (an Interface\Cursor name, or a full
-- texture path), x and y (fractions of the world frame from its bottom left),
-- the controller button bound to interact (nil when none) and whether it is
-- still out of reach. The button glyph comes from Forever's art
-- (CenturionGamePadRadialArt, Xbox or PlayStation by gamepadDualSense).

local ART = CenturionGamePadRadialArt;
local MEDIA = "Interface\\Centurion\\GamePadRadial\\";
local ICON_SIZE, GLYPH_SIZE = 32, 22;

local Prompt = CreateFrame("Frame", "CenturionGamePadInteract", UIParent);
Prompt:SetFrameStrata("BACKGROUND");
Prompt:SetWidth(ICON_SIZE);
Prompt:SetHeight(ICON_SIZE);
Prompt:EnableMouse(false);
Prompt:Hide();

Prompt.Icon = Prompt:CreateTexture(nil, "ARTWORK");
Prompt.Icon:SetAllPoints();

Prompt.Glyph = Prompt:CreateTexture(nil, "OVERLAY");
Prompt.Glyph:SetWidth(GLYPH_SIZE);
Prompt.Glyph:SetHeight(GLYPH_SIZE);
Prompt.Glyph:SetPoint("CENTER", Prompt, "BOTTOMRIGHT", -2, 4);

local shownCursor, shownGlyph;

local function SetGlyph(button)
	local sony = GetCVar("gamepadDualSense") == "1";
	local key = button and ((sony and "PS" or "Xbox") .. button);
	if ( key == shownGlyph ) then
		return;
	end
	shownGlyph = key;
	local a = key and ART and ART[key];
	if ( not a ) then
		Prompt.Glyph:Hide();
		return;
	end
	Prompt.Glyph:SetTexture(MEDIA .. a[1]);
	Prompt.Glyph:SetTexCoord(a[2] / a[6], a[3] / a[6], a[4] / a[7], a[5] / a[7]);
	Prompt.Glyph:Show();
end

local function SetCursorIcon(cursor, unable)
	local path;
	if ( string.find(cursor, "\\", 1, true) ) then
		path = cursor;
	else
		path = "Interface\\Cursor\\" .. (unable and ("Unable" .. cursor) or cursor);
	end
	if ( path ~= shownCursor ) then
		shownCursor = path;
		Prompt.Icon:SetTexture(path);
	end
	if ( unable and string.find(cursor, "\\", 1, true) ) then
		Prompt.Icon:SetVertexColor(1, 0.3, 0.3);
	else
		Prompt.Icon:SetVertexColor(1, 1, 1);
	end
end

local driver = CreateFrame("Frame");
driver:SetScript("OnUpdate", function()
	local cursor, x, y, button, unable;
	if ( GetGamePadInteract and UIParent:IsShown() ) then
		cursor, x, y, button, unable = GetGamePadInteract();
	end
	if ( not cursor ) then
		if ( Prompt:IsShown() ) then
			Prompt:Hide();
		end
		return;
	end
	SetCursorIcon(cursor, unable);
	SetGlyph(button);
	local scale = WorldFrame:GetEffectiveScale() / Prompt:GetEffectiveScale();
	Prompt:ClearAllPoints();
	Prompt:SetPoint("BOTTOM", WorldFrame, "BOTTOMLEFT",
		x * WorldFrame:GetWidth() * scale, y * WorldFrame:GetHeight() * scale);
	if ( not Prompt:IsShown() ) then
		Prompt:Show();
	end
end);
