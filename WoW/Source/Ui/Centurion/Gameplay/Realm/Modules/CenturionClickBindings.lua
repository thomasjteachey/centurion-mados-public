-- CENTURION: Click Cast Bindings.
--
-- Spells and macros bound to mouse buttons, cast by clicking a unit frame. The
-- window lists the two built-in actions (target the unit, open its menu) and
-- the player's own bindings; a row takes its binding from the mouse button
-- (and Shift/Ctrl/Alt) it is clicked with. Open it with the Click Casting
-- button in the Key Bindings window, /clickcasting or /cc.
--
-- The feature and its layout follow WoW Forever's click casting; the code,
-- the art (drawn by tc-lplus clientedits/mados/build_click_cast_art.py) and
-- the longer texts are this client's own. Names other code may rely on are
-- the ones Forever uses: ClickBindingFrame, InClickBindingMode(),
-- ToggleClickBindingFrame(), the C_ClickBindings API (Ui/ClickBindings.cpp),
-- Enum.ClickBindingType and Enum.ClickBindingInteraction.
--
-- What differs from a modern client, because this one is 3.3.5 underneath:
--   * a profile belongs to a talent group (there are no specializations);
--   * the spell side is the 3.3.5 spellbook, opened to the right of the
--     window; the macro window opens to its left, as in Forever;
--   * the "bindable thing on the cursor" signal is worked out here from
--     the action bars' grid events instead of arriving as a client event;
--   * Mouseover Cast belongs to the combat input options: its checkbox and
--     key menu are shown here and drive that option when the client has it.

local API = C_ClickBindings;
local ART = CenturionClickBindingsArt;
if ( not API or not ART ) then
	return;
end

local MEDIA = "Interface\\Centurion\\ClickCast\\";

Enum = Enum or {};
Enum.ClickBindingType = Enum.ClickBindingType or { None = 0, Spell = 1, Macro = 2, Interaction = 3, PetAction = 4 };
Enum.ClickBindingInteraction = Enum.ClickBindingInteraction or { Target = 1, OpenContextMenu = 2 };
local TYPE, INTERACTION = Enum.ClickBindingType, Enum.ClickBindingInteraction;

-- ------------------------------------------------------------------ text
-- Labels keep the names a modern client gives them; a string the client
-- already has wins.
local TEXT = {
	CLICK_CAST_BINDINGS = "Click Cast Bindings",
	CLICK_BIND_MODE = "Click Casting",
	ADD_BINDING = "Add Binding",
	RESET_TO_DEFAULT = "Reset To Default",
	SAVE = "Save",
	EMPTY = "Empty",
	MACROS = "Macros",
	LEFT_BUTTON_STRING = "Left Button",
	RIGHT_BUTTON_STRING = "Right Button",
	MIDDLE_BUTTON_STRING = "Middle Button",
	CLICK_BINDINGS_BINDING_TEXT_FORMAT = "%s-%s",
	CLICK_BINDINGS_DEFAULTS_HEADER = "Default Mouse Bindings",
	CLICK_BINDINGS_CUSTOMS_HEADER = "Custom Mouse Bindings",
	CLICK_BINDING_INTERACTION_TITLE = "%s (Default)",
	CLICK_BINDING_MACRO_TITLE = "%s (Macro)",
	CLICK_BINDING_TARGET_UNIT = "Target Unit Frame",
	CLICK_BINDING_OPEN_MENU = "Open Context Menu",
	CLICK_BINDING_UNBOUND_OUTPUT = "%s Unbound",
	CLICK_CAST_ABOUT_HEADER = "About Click Cast Bindings",
	ENABLE_MOUSEOVER_CAST = "Mouseover Cast",
	MOUSEOVER_CAST_KEY = "Mouseover Cast Key",
	ALT_KEY = "ALT key",
	CTRL_KEY = "CTRL key",
	SHIFT_KEY = "SHIFT key",
	NONE_KEY = "None",
	THRALL_NAME = "Thrall",
	-- Sentences, in this client's own words.
	CLICK_BINDINGS_NEW_EMPTY_PROMPT = "Pick a spell or macro to begin",
	CLICK_BINDINGS_SET_BINDING_PROMPT = "Point here and press a mouse button to bind it",
	CLICK_BINDINGS_UNBOUND_TEXT = "Not bound - point here and click to bind",
	CLICK_BINDING_BUTTON_DISABLED = "Unavailable while Click Cast Bindings is open",
	CLICK_BINDING_NOT_AVAILABLE = "Cannot be used as a click cast binding",
	CLICK_CAST_TITLE = "Put spells and macros on your mouse buttons",
	CLICK_CAST_INFO = "A click on a unit frame casts whatever is bound to that mouse button",
	CLICK_CAST_ALTERNATE = "Hold Shift, Ctrl or Alt while clicking to set further bindings",
	CLICK_CAST_UNSAVED = "Your click cast bindings have changes that are not saved. Closing now discards them.",
	CLICK_CAST_RESET = "Reset every click binding to its default?",
	CLICK_CAST_CONFIRMATION = "Your key bindings have changes that are not saved. Save them before opening Click Cast Bindings?",
};
for name, text in pairs(TEXT) do
	if ( _G[name] == nil ) then
		_G[name] = text;
	end
end
for index = 4, 31 do
	local name = "BUTTON_" .. index .. "_STRING";
	if ( _G[name] == nil ) then
		_G[name] = "Button " .. index;
	end
end
-- Owned by the combat input options; these stand in until that module is there.
local MOUSEOVER_TEXT = {
	OPTION_TOOLTIP_ENABLE_MOUSEOVER_CAST = "While this is on, a spell cast from a key goes to the unit whose frame the pointer is over, without targeting it.",
	OPTION_TOOLTIP_MOUSEOVER_CAST_NONE_KEY = "No key is needed.",
	OPTION_TOOLTIP_MOUSEOVER_CAST_ALT_KEY = "Mouseover casting works only while ALT is held.",
	OPTION_TOOLTIP_MOUSEOVER_CAST_CTRL_KEY = "Mouseover casting works only while CTRL is held.",
	OPTION_TOOLTIP_MOUSEOVER_CAST_SHIFT_KEY = "Mouseover casting works only while SHIFT is held.",
};
local function MouseoverText(name)
	return _G[name] or MOUSEOVER_TEXT[name];
end

local GREY, GREEN, RED = "|cff808080", "|cff19ff19", "|cffff2020";

local function ButtonLabel(button)
	if ( button == "LeftButton" or button == "Button1" ) then
		return LEFT_BUTTON_STRING;
	elseif ( button == "RightButton" or button == "Button2" ) then
		return RIGHT_BUTTON_STRING;
	elseif ( button == "MiddleButton" or button == "Button3" ) then
		return MIDDLE_BUTTON_STRING;
	end
	return _G["BUTTON_" .. (tostring(button):match("^Button(%d+)$") or "") .. "_STRING"] or tostring(button);
end

-- ------------------------------------------------------------------ small helpers
local function SetShown(region, shown)
	if ( shown ) then
		region:Show();
	else
		region:Hide();
	end
end

local function SetArt(texture, name)
	local a = ART[name];
	texture:SetTexture(MEDIA .. a[1]);
	texture:SetTexCoord(a[2] / a[6], a[3] / a[6], a[4] / a[7], a[5] / a[7]);
end

local function ArtTexture(parent, layer, name, sized)
	local texture = parent:CreateTexture(nil, layer);
	SetArt(texture, name);
	if ( sized ) then
		texture:SetWidth(ART[name][8]);
		texture:SetHeight(ART[name][9]);
	end
	return texture;
end

local function Desaturate(texture, on)
	local done = texture:SetDesaturated(on and 1 or nil);
	if ( on and not done ) then
		texture:SetVertexColor(0.5, 0.5, 0.5);
	else
		texture:SetVertexColor(1, 1, 1);
	end
end

-- The window border is one square picture cut into a 3 x 3 grid: corners keep
-- their size, the pieces between them stretch.
local function AddBorder(frame, layer)
	local a = ART.Window;
	local step, size = (a[3] - a[2]) / 3, a[8] / 3;
	local function Cut(column, row)
		local texture = frame:CreateTexture(nil, layer);
		texture:SetTexture(MEDIA .. a[1]);
		texture:SetTexCoord((a[2] + column * step) / a[6], (a[2] + (column + 1) * step) / a[6],
			(a[4] + row * step) / a[7], (a[4] + (row + 1) * step) / a[7]);
		return texture;
	end
	local corners = {};
	for _, spot in ipairs({ { "TOPLEFT", 0, 0 }, { "TOPRIGHT", 2, 0 }, { "BOTTOMLEFT", 0, 2 }, { "BOTTOMRIGHT", 2, 2 } }) do
		local texture = Cut(spot[2], spot[3]);
		texture:SetWidth(size);
		texture:SetHeight(size);
		texture:SetPoint(spot[1], frame, spot[1], 0, 0);
		corners[spot[1]] = texture;
	end
	local function Between(column, row, first, firstPoint, second, secondPoint)
		local texture = Cut(column, row);
		texture:SetPoint("TOPLEFT", corners[first], firstPoint, 0, 0);
		texture:SetPoint("BOTTOMRIGHT", corners[second], secondPoint, 0, 0);
	end
	Between(1, 0, "TOPLEFT", "TOPRIGHT", "TOPRIGHT", "BOTTOMLEFT");
	Between(1, 2, "BOTTOMLEFT", "TOPRIGHT", "BOTTOMRIGHT", "BOTTOMLEFT");
	Between(0, 1, "TOPLEFT", "BOTTOMLEFT", "BOTTOMLEFT", "TOPRIGHT");
	Between(2, 1, "TOPRIGHT", "BOTTOMLEFT", "BOTTOMRIGHT", "TOPRIGHT");
end

local function AddStoneFill(frame)
	local fill = frame:CreateTexture(nil, "BACKGROUND");
	SetArt(fill, "Bg");
	fill:SetTexCoord(0, 0.85, 0, 1);
	fill:SetPoint("TOPLEFT", 3, -21);
	fill:SetPoint("BOTTOMRIGHT", -3, 3);
	return fill;
end

-- A vertical bar from a picture with rounded ends: the ends keep their size.
local function NewPill(parent, layer)
	local pill = {
		top = parent:CreateTexture(nil, layer),
		middle = parent:CreateTexture(nil, layer),
		bottom = parent:CreateTexture(nil, layer),
	};
	pill.top:SetPoint("TOPLEFT");
	pill.top:SetPoint("TOPRIGHT");
	pill.top:SetHeight(4);
	pill.bottom:SetPoint("BOTTOMLEFT");
	pill.bottom:SetPoint("BOTTOMRIGHT");
	pill.bottom:SetHeight(4);
	pill.middle:SetPoint("TOPLEFT", pill.top, "BOTTOMLEFT");
	pill.middle:SetPoint("BOTTOMRIGHT", pill.bottom, "TOPRIGHT");
	function pill:SetArt(name)
		if ( self.name == name ) then
			return;
		end
		self.name = name;
		local a = ART[name];
		local file, l, r = MEDIA .. a[1], a[2] / a[6], a[3] / a[6];
		local cap = 4 * (a[5] - a[4]) / a[9];
		for _, texture in ipairs({ self.top, self.middle, self.bottom }) do
			texture:SetTexture(file);
		end
		self.top:SetTexCoord(l, r, a[4] / a[7], (a[4] + cap) / a[7]);
		self.middle:SetTexCoord(l, r, (a[4] + cap) / a[7], (a[5] - cap) / a[7]);
		self.bottom:SetTexCoord(l, r, (a[5] - cap) / a[7], a[5] / a[7]);
	end
	return pill;
end

-- ------------------------------------------------------------------ the list's rows
-- A row is { kind, info, unbound }; info is a binding as the API gives and
-- takes it: { type, actionID, button, modifiers }.
local KIND = { DefaultsHeader = 1, Interaction = 2, CustomsHeader = 3, Custom = 4, NewSlot = 5 };
local rows = {};
local created = 0;

local function NewRow(kind, info, unbound)
	created = created + 1;
	return { kind = kind, info = info, unbound = unbound and true or false, order = created };
end

-- Headers lead their sections; the built-in actions keep their own order;
-- bound custom rows go by button name, then modifiers; unbound ones follow by
-- kind of action, then action; the slot being filled comes last.
local function RowBefore(a, b)
	if ( a.kind ~= b.kind ) then
		return a.kind < b.kind;
	end
	if ( a.kind == KIND.Interaction ) then
		if ( a.info.actionID ~= b.info.actionID ) then
			return a.info.actionID < b.info.actionID;
		end
	elseif ( a.kind == KIND.Custom ) then
		if ( a.unbound ~= b.unbound ) then
			return b.unbound;
		elseif ( a.unbound ) then
			if ( a.info.type ~= b.info.type ) then
				return a.info.type < b.info.type;
			elseif ( a.info.actionID ~= b.info.actionID ) then
				return a.info.actionID < b.info.actionID;
			end
		elseif ( a.info.button ~= b.info.button ) then
			return a.info.button < b.info.button;
		elseif ( a.info.modifiers ~= b.info.modifiers ) then
			return a.info.modifiers < b.info.modifiers;
		end
	end
	return a.order < b.order;
end

local function SortRows()
	table.sort(rows, RowBefore);
end

local function RowsFromProfile(profile)
	local list = { NewRow(KIND.DefaultsHeader), NewRow(KIND.CustomsHeader) };
	local found = {};
	for _, binding in ipairs(profile or {}) do
		local info = { type = binding.type, actionID = binding.actionID, button = binding.button, modifiers = binding.modifiers };
		if ( info.type == TYPE.Interaction ) then
			found[info.actionID] = true;
			tinsert(list, NewRow(KIND.Interaction, info));
		else
			tinsert(list, NewRow(KIND.Custom, info));
		end
	end
	for _, action in ipairs({ INTERACTION.Target, INTERACTION.OpenContextMenu }) do
		if ( not found[action] ) then
			tinsert(list, NewRow(KIND.Interaction, { type = TYPE.Interaction, actionID = action }, true));
		end
	end
	tinsert(list, NewRow(KIND.NewSlot, nil, true));
	return list;
end

local function ProfileFromRows()
	local profile = {};
	for _, row in ipairs(rows) do
		if ( row.info and not row.unbound ) then
			tinsert(profile, { type = row.info.type, actionID = row.info.actionID, button = row.info.button, modifiers = row.info.modifiers });
		end
	end
	return profile;
end

-- An action needs only one unbound row.
local function DropRepeatedUnbound()
	local seen, kept = {}, {};
	for _, row in ipairs(rows) do
		local key = row.kind == KIND.Custom and row.unbound and (row.info.type .. ":" .. row.info.actionID);
		if ( not key or not seen[key] ) then
			tinsert(kept, row);
		end
		if ( key ) then
			seen[key] = true;
		end
	end
	rows = kept;
end

local function LastRow()
	return rows[#rows];
end

local TARGET_ICON = "Interface\\Icons\\Ability_Hunter_SniperShot";
local MENU_ICON = "Interface\\Icons\\INV_Misc_Note_05";
local UNKNOWN_ICON = "Interface\\Icons\\INV_Misc_QuestionMark";

-- Name and icon of a row; the icon of the empty slot is a piece of the art sheet.
local function RowNameAndIcon(row)
	local info = row.info;
	if ( info ) then
		if ( info.type == TYPE.Spell or info.type == TYPE.PetAction ) then
			local name, _, icon = GetSpellInfo(info.actionID);
			return name or UNKNOWN, icon or UNKNOWN_ICON;
		elseif ( info.type == TYPE.Macro ) then
			local name, icon = GetMacroInfo(info.actionID);
			return CLICK_BINDING_MACRO_TITLE:format(name or UNKNOWN), icon or UNKNOWN_ICON;
		elseif ( info.actionID == INTERACTION.Target ) then
			return CLICK_BINDING_INTERACTION_TITLE:format(CLICK_BINDING_TARGET_UNIT), TARGET_ICON;
		else
			return CLICK_BINDING_INTERACTION_TITLE:format(CLICK_BINDING_OPEN_MENU), MENU_ICON;
		end
	elseif ( row.kind == KIND.DefaultsHeader ) then
		return CLICK_BINDINGS_DEFAULTS_HEADER;
	elseif ( row.kind == KIND.CustomsHeader ) then
		return CLICK_BINDINGS_CUSTOMS_HEADER;
	end
	return EMPTY, nil, "IconAdd";
end

local function RowTitle(row)
	local name, icon, art = RowNameAndIcon(row);
	local dim = row.unbound;
	if ( row.kind == KIND.NewSlot ) then
		dim = not row.info;
	end
	if ( dim ) then
		name = GREY .. name .. "|r";
	end
	return name, icon, art;
end

local function RowBindingText(row)
	if ( row.kind == KIND.NewSlot ) then
		return GREEN .. (row.info and CLICK_BINDINGS_SET_BINDING_PROMPT or CLICK_BINDINGS_NEW_EMPTY_PROMPT) .. "|r";
	elseif ( not row.info or not row.info.button ) then
		return RED .. CLICK_BINDINGS_UNBOUND_TEXT .. "|r";
	end
	local keys = GetStringFromModifiers(row.info.modifiers or 0);
	if ( keys and keys ~= "" ) then
		return CLICK_BINDINGS_BINDING_TEXT_FORMAT:format(keys, ButtonLabel(row.info.button));
	end
	return ButtonLabel(row.info.button);
end

-- ------------------------------------------------------------------ what the cursor holds
local function SpellFromBook(slot, book)
	local link = GetSpellLink(slot, book);
	local id = link and tonumber(link:match("spell:(%d+)"));
	if ( id ) then
		return id, (book == BOOKTYPE_PET) and TYPE.PetAction or TYPE.Spell;
	end
end

-- Returns the kind of action and its id when the cursor holds something a
-- click can cast.
local function CursorAction()
	local kind, first, second, third = GetCursorInfo();
	if ( kind == "macro" ) then
		return TYPE.Macro, first;
	elseif ( kind == "spell" ) then
		local book = (second == BOOKTYPE_PET or second == "pet") and BOOKTYPE_PET or BOOKTYPE_SPELL;
		local id, action = SpellFromBook(first, book);
		id = third or id;
		if ( id and API.CanSpellBeClickBound(id) ) then
			return action or TYPE.Spell, id;
		end
	end
end

-- ------------------------------------------------------------------ the window
local FRAME_WIDTH, FRAME_HEIGHT = 440, 620;
local MOUSEOVER_ROOM = 25;                 -- extra height while the key menu shows
local LIST_TOP, LIST_BOTTOM = 535, 50;     -- the list box, measured from the window's bottom
local VIEW_HEIGHT = LIST_TOP - LIST_BOTTOM - 10;
local ROW_HEIGHT, HEADER_HEIGHT = 46, 20;
local PAD, PAD_BOTTOM, GAP = 7, 53, 4;     -- the bottom room is where a dragged action is dropped
local WHEEL_STEP = (HEADER_HEIGHT + GAP) * 2;
local MIN_THUMB = 23;

local frame = CreateFrame("Frame", "ClickBindingFrame", UIParent);
frame:SetWidth(FRAME_WIDTH);
frame:SetHeight(FRAME_HEIGHT);
frame:SetPoint("TOPLEFT", 100, -84);
frame:SetFrameStrata("MEDIUM");
frame:SetToplevel(true);
frame:EnableMouse(true);
frame:Hide();
UIPanelWindows["ClickBindingFrame"] = { area = "left", pushable = 2, whileDead = 1, width = 450 };

AddStoneFill(frame);
AddBorder(frame, "BORDER");

local title = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal");
title:SetPoint("TOP", frame, "TOP", 17, -5);
title:SetText(CLICK_CAST_BINDINGS);
frame.TitleText = title;

local emblem = CreateFrame("Frame", nil, frame);
emblem:SetWidth(62);
emblem:SetHeight(62);
emblem:SetPoint("TOPLEFT", -5, 7);
emblem:SetFrameLevel(frame:GetFrameLevel() + 3);
ArtTexture(emblem, "ARTWORK", "PortraitMouse"):SetAllPoints(emblem);
ArtTexture(emblem, "OVERLAY", "PortraitRing", true):SetPoint("CENTER");

local close = CreateFrame("Button", "ClickBindingFrameCloseButton", frame, "UIPanelCloseButton");
close:SetPoint("TOPRIGHT", 4, 5);
frame.CloseButton = close;

local note = frame:CreateFontString(nil, "OVERLAY", "GameFontRed");
note:SetPoint("CENTER", frame, "BOTTOM", 0, 40);
frame.UnboundText = note;

local function PanelButton(name, text, width)
	local button = CreateFrame("Button", name, frame, "UIPanelButtonTemplate");
	button:SetWidth(width);
	button:SetHeight(23);
	button:SetText(text);
	return button;
end

local save = PanelButton("ClickBindingFrameSaveButton", SAVE, 90);
save:SetPoint("BOTTOMRIGHT", -6, 5);
local add = PanelButton("ClickBindingFrameAddBindingButton", ADD_BINDING, 130);
add:SetPoint("RIGHT", save, "LEFT", 0, 0);
local reset = PanelButton("ClickBindingFrameResetButton", RESET_TO_DEFAULT, 165);
reset:SetPoint("BOTTOMLEFT", 4, 5);
frame.SaveButton, frame.AddBindingButton, frame.ResetButton = save, add, reset;

-- The list box.
local box = CreateFrame("Frame", "ClickBindingFrameScrollBoxBackground", frame);
box:SetPoint("TOPLEFT", frame, "BOTTOMLEFT", 4, LIST_TOP);
box:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -31, LIST_BOTTOM);
box:SetBackdrop({
	bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
	edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
	tile = true, tileSize = 16, edgeSize = 16,
	insets = { left = 4, right = 4, top = 4, bottom = 4 },
});
box:SetBackdropColor(0, 0, 0, 1);
box:SetBackdropBorderColor(0.4, 0.4, 0.4);

local list = CreateFrame("Button", "ClickBindingFrameScrollBox", frame);
list:SetPoint("TOPLEFT", box, "TOPLEFT", 5, -5);
list:SetPoint("BOTTOMRIGHT", box, "BOTTOMRIGHT", -5, 5);
list:SetFrameLevel(box:GetFrameLevel() + 1);
list:RegisterForClicks("AnyUp");
list:EnableMouseWheel(true);
frame.ScrollBox = list;

local LIST_WIDTH = FRAME_WIDTH - 4 - 31 - 10;
local scroll = CreateFrame("ScrollFrame", "ClickBindingFrameScrollFrame", list);
scroll:SetAllPoints(list);
local content = CreateFrame("Frame", "ClickBindingFrameScrollChild", scroll);
content:SetWidth(LIST_WIDTH);
content:SetHeight(VIEW_HEIGHT);
scroll:SetScrollChild(content);

-- The scroll bar: a thin track with a step button at each end.
local bar = CreateFrame("Frame", "ClickBindingFrameScrollBar", frame);
bar:SetWidth(8);
bar:SetPoint("TOPLEFT", box, "TOPRIGHT", 5, -5);
bar:SetPoint("BOTTOMLEFT", box, "BOTTOMRIGHT", 5, 5);
frame.ScrollBar = bar;

local track = CreateFrame("Button", nil, bar);
track:SetPoint("TOPLEFT", 0, -19);
track:SetPoint("BOTTOMRIGHT", 0, 19);
NewPill(track, "BACKGROUND"):SetArt("Track");
local TRACK_HEIGHT = VIEW_HEIGHT - 38;

local thumb = CreateFrame("Button", nil, track);
thumb:SetWidth(8);
thumb.art = NewPill(thumb, "ARTWORK");
thumb.art:SetArt("Thumb");

local function StepButton(point, flipped)
	local button = CreateFrame("Button", nil, bar);
	button:SetWidth(17);
	button:SetHeight(11);
	button:SetPoint(point, bar, point, 0, 0);
	for _, state in ipairs({ { "SetNormalTexture", "GetNormalTexture", "Arrow" }, { "SetPushedTexture", "GetPushedTexture", "ArrowDown" },
		{ "SetHighlightTexture", "GetHighlightTexture", "ArrowOver" } }) do
		local a = ART[state[3]];
		if ( state[3] == "ArrowOver" ) then
			button:SetHighlightTexture(MEDIA .. a[1], "BLEND");
		else
			button[state[1]](button, MEDIA .. a[1]);
		end
		local top, bottom = a[4] / a[7], a[5] / a[7];
		if ( flipped ) then
			top, bottom = bottom, top;
		end
		button[state[2]](button):SetTexCoord(a[2] / a[6], a[3] / a[6], top, bottom);
	end
	return button;
end
local stepUp, stepDown = StepButton("TOP", false), StepButton("BOTTOM", true);

-- ------------------------------------------------------------------ list drawing
local offset, contentHeight = 0, VIEW_HEIGHT;
local shown = {};                          -- the frames in use, top to bottom
local rowPool, headerPool = {}, {};
local highlights = false;

local function ScrollRange()
	return math.max(0, contentHeight - VIEW_HEIGHT);
end

-- Rows that leave the box stop taking the mouse there.
local function PlaceScroll()
	local range = ScrollRange();
	offset = math.max(0, math.min(offset, range));
	scroll:SetVerticalScroll(offset);
	for _, line in ipairs(shown) do
		local top = line.top - offset;
		local bottom = top + line.height;
		if ( bottom <= 0 or top >= VIEW_HEIGHT ) then
			line:Hide();
		else
			line:Show();
			if ( line.SetHitRectInsets ) then
				line:SetHitRectInsets(0, 0, math.max(0, -top), math.max(0, bottom - VIEW_HEIGHT));
			end
			line.reachable = top >= -4;
		end
	end
	if ( range > 0 ) then
		local height = math.max(MIN_THUMB, TRACK_HEIGHT * VIEW_HEIGHT / contentHeight);
		thumb:SetHeight(height);
		thumb:ClearAllPoints();
		thumb:SetPoint("TOP", track, "TOP", 0, -(TRACK_HEIGHT - height) * offset / range);
		thumb:Show();
	else
		thumb:Hide();
	end
	for button, usable in pairs({ [stepUp] = offset > 0, [stepDown] = offset < range }) do
		if ( usable ) then
			button:Enable();
			button:SetAlpha(1);
		else
			button:Disable();
			button:SetAlpha(0.4);
		end
	end
end

local function ScrollBy(amount)
	offset = offset + amount;
	PlaceScroll();
end

list:SetScript("OnMouseWheel", function(self, delta)
	ScrollBy(-delta * WHEEL_STEP);
end);
stepUp:SetScript("OnClick", function() ScrollBy(-WHEEL_STEP / 2); end);
stepDown:SetScript("OnClick", function() ScrollBy(WHEEL_STEP / 2); end);
track:SetScript("OnClick", function()
	local _, y = GetCursorPosition();
	local middle = thumb:IsShown() and thumb:GetTop() and (thumb:GetTop() + thumb:GetBottom()) / 2;
	if ( middle ) then
		ScrollBy((y / UIParent:GetEffectiveScale() > middle) and -VIEW_HEIGHT or VIEW_HEIGHT);
	end
end);

local function ThumbArt()
	thumb.art:SetArt(thumb.dragFrom and "ThumbDown" or thumb.over and "ThumbOver" or "Thumb");
end
thumb:SetScript("OnEnter", function(self) self.over = true; ThumbArt(); end);
thumb:SetScript("OnLeave", function(self) self.over = nil; ThumbArt(); end);
thumb:SetScript("OnMouseDown", function(self)
	local _, y = GetCursorPosition();
	self.dragFrom, self.dragOffset = y / UIParent:GetEffectiveScale(), offset;
	ThumbArt();
end);
thumb:SetScript("OnMouseUp", function(self)
	self.dragFrom = nil;
	ThumbArt();
end);
thumb:SetScript("OnHide", function(self)
	self.dragFrom, self.over = nil, nil;
	ThumbArt();
end);
thumb:SetScript("OnUpdate", function(self)
	if ( not self.dragFrom ) then
		return;
	end
	local travel = TRACK_HEIGHT - self:GetHeight();
	if ( travel > 0 ) then
		local _, y = GetCursorPosition();
		offset = self.dragOffset + (self.dragFrom - y / UIParent:GetEffectiveScale()) * ScrollRange() / travel;
		PlaceScroll();
	end
end);

local RowClicked, RowDeleted;              -- defined with the window's behaviour below

local function CanDelete(line)
	return line.row and line.row.kind ~= KIND.Interaction and line.reachable;
end

local function NewLine()
	local line = CreateFrame("Button", nil, content);
	line:SetWidth(LIST_WIDTH - PAD * 2);
	line:SetHeight(ROW_HEIGHT);
	line:RegisterForClicks("AnyUp");
	line:EnableMouseWheel(true);
	line:SetScript("OnMouseWheel", function(self, delta) ScrollBy(-delta * WHEEL_STEP); end);

	line.Background = ArtTexture(line, "BACKGROUND", "LineBackground", true);
	line.Background:SetPoint("CENTER");
	line.Icon = line:CreateTexture(nil, "ARTWORK");
	line.Icon:SetWidth(35);
	line.Icon:SetHeight(35);
	line.Icon:SetPoint("LEFT");
	line.Name = line:CreateFontString(nil, "ARTWORK", "GameFontNormal");
	line.Name:SetJustifyH("LEFT");
	line.Name:SetWidth(290);
	line.Name:SetHeight(12);
	line.Name:SetPoint("LEFT", line.Icon, "RIGHT", 5, 7);
	line.BindingText = line:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall");
	line.BindingText:SetJustifyH("LEFT");
	line.BindingText:SetWidth(320);
	line.BindingText:SetHeight(10);
	line.BindingText:SetPoint("LEFT", line.Name, "LEFT", 0, -15);
	line.NewOutline = ArtTexture(line, "OVERLAY", "LineNew", true);
	line.NewOutline:SetPoint("CENTER");
	line.IconHighlight = ArtTexture(line, "OVERLAY", "IconHighlight", true);
	line.IconHighlight:SetPoint("CENTER", line.Icon, "CENTER");
	line.IconHighlight:SetBlendMode("ADD");
	line.FrameHighlight = ArtTexture(line, "HIGHLIGHT", "LineHighlight", true);
	line.FrameHighlight:SetPoint("CENTER");
	line.FrameHighlight:SetBlendMode("ADD");
	line.EmptySlotIconHighlight = ArtTexture(line, "HIGHLIGHT", "IconAdd");
	line.EmptySlotIconHighlight:SetAllPoints(line.Icon);
	line.EmptySlotIconHighlight:SetBlendMode("ADD");

	local delete = CreateFrame("Button", nil, line);
	delete:SetWidth(24);
	delete:SetHeight(22);
	delete:SetPoint("CENTER", line, "RIGHT", -12, 8);
	delete:SetNormalTexture("Interface\\Buttons\\UI-Panel-Button-Up");
	delete:GetNormalTexture():SetTexCoord(0, 0.625, 0, 0.6875);
	delete:SetPushedTexture("Interface\\Buttons\\UI-Panel-Button-Down");
	delete:GetPushedTexture():SetTexCoord(0, 0.625, 0, 0.6875);
	delete:SetHighlightTexture("Interface\\Buttons\\UI-Common-MouseHilight", "ADD");
	ArtTexture(delete, "OVERLAY", "DeleteX", true):SetPoint("CENTER");
	delete:Hide();
	delete:SetScript("OnLeave", function(self) self:Hide(); end);
	delete:SetScript("OnClick", function(self) RowDeleted(line.row); end);
	line.DeleteButton = delete;

	line:SetScript("OnEnter", function(self)
		if ( CanDelete(self) ) then
			self.DeleteButton:Show();
		end
	end);
	line:SetScript("OnLeave", function(self)
		if ( not self.DeleteButton:IsMouseOver() ) then
			self.DeleteButton:Hide();
		end
	end);
	line:SetScript("OnClick", function(self, button) RowClicked(self.row, button); end);
	return line;
end

local function NewHeader()
	local header = CreateFrame("Frame", nil, content);
	header:SetWidth(LIST_WIDTH - PAD * 2);
	header:SetHeight(HEADER_HEIGHT);
	header.Name = header:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall");
	header.Name:SetJustifyH("LEFT");
	header.Name:SetPoint("LEFT");
	return header;
end

local function DrawLine(line)
	local row = line.row;
	local name, icon, art = RowTitle(row);
	line.Name:SetText(name);
	if ( not line.Icon ) then
		return;
	end
	line.BindingText:SetText(RowBindingText(row));
	if ( art ) then
		SetArt(line.Icon, art);
	else
		line.Icon:SetTexture(icon);
		line.Icon:SetTexCoord(0, 1, 0, 1);
	end
	Desaturate(line.Icon, row.unbound and row.kind ~= KIND.NewSlot);
	SetShown(line.NewOutline, row.kind == KIND.NewSlot and row.info ~= nil);
	SetShown(line.EmptySlotIconHighlight, row.kind == KIND.NewSlot and row.info == nil);
	SetShown(line.IconHighlight, highlights and (row.kind == KIND.Custom or row.kind == KIND.NewSlot));
end

local function DrawList()
	for _, line in ipairs(shown) do
		line:Hide();
		line.row = nil;
		tinsert(line.Icon and rowPool or headerPool, line);
	end
	shown = {};
	local y = PAD;
	for _, row in ipairs(rows) do
		local header = (row.kind == KIND.DefaultsHeader or row.kind == KIND.CustomsHeader);
		local line = tremove(header and headerPool or rowPool) or (header and NewHeader() or NewLine());
		line.row, line.top, line.height = row, y, header and HEADER_HEIGHT or ROW_HEIGHT;
		line:ClearAllPoints();
		line:SetPoint("TOPLEFT", content, "TOPLEFT", PAD, -y);
		DrawLine(line);
		tinsert(shown, line);
		y = y + line.height + GAP;
	end
	contentHeight = y - GAP + PAD_BOTTOM;
	content:SetHeight(math.max(contentHeight, VIEW_HEIGHT));
	scroll:UpdateScrollChildRect();
	PlaceScroll();
	for _, line in ipairs(shown) do
		if ( line.DeleteButton ) then
			SetShown(line.DeleteButton, CanDelete(line) and line:IsShown() and line:IsMouseOver());
		end
	end
end

-- ------------------------------------------------------------------ the windows beside it
-- In click binding mode the spellbook marks what can be bound and a click on
-- a spell or macro puts it in the open slot.
local function RefreshNeighbours()
	if ( SpellBookFrame and SpellBookFrame:IsShown() ) then
		for index = 1, SPELLS_PER_PAGE or 12 do
			local button = _G["SpellButton" .. index];
			if ( button ) then
				SpellButton_UpdateButton(button);
			end
		end
	end
	if ( MacroFrame and MacroFrame:IsShown() and MacroFrame_Update ) then
		MacroFrame_Update();
	end
end

-- Forever keeps its spellbook to the right of this window and the macro
-- window to the left; the panel manager decides that from "pushable".
local PUSHABLE = { SpellBookFrame = 3, MacroFrame = 1 };
local stockPushable = {};

local function SetPushable(name, value)
	local panel, info = _G[name], UIPanelWindows[name];
	if ( info ) then
		info.pushable = value;
	end
	if ( panel and panel:GetAttribute("UIPanelLayout-defined") ) then
		panel:SetAttribute("UIPanelLayout-pushable", value);
	end
end

local function ArrangeNeighbours(inMode)
	for name, value in pairs(PUSHABLE) do
		local info = UIPanelWindows[name];
		if ( info ) then
			if ( inMode ) then
				if ( stockPushable[name] == nil ) then
					stockPushable[name] = info.pushable or 0;
				end
				SetPushable(name, value);
			elseif ( stockPushable[name] ~= nil ) then
				SetPushable(name, stockPushable[name]);
				stockPushable[name] = nil;
			end
		end
	end
end

-- ------------------------------------------------------------------ the window's behaviour
local function SetNote(row)
	note:SetText(row and CLICK_BINDING_UNBOUND_OUTPUT:format((RowNameAndIcon(row))) or "");
end

local function SetHasNewSlot(has)
	if ( has ) then
		add:Disable();
	else
		add:Enable();
	end
	RefreshNeighbours();
end

function frame:HasNewSlot()
	local last = LastRow();
	return last ~= nil and last.kind == KIND.NewSlot;
end

function frame:HasEmptySlot()
	local last = LastRow();
	return last ~= nil and last.kind == KIND.NewSlot and not last.info;
end

function frame:Refresh()
	rows = RowsFromProfile(API.GetProfileInfo());
	SortRows();
	offset = 0;
	self.currentSpec = GetActiveTalentGroup and GetActiveTalentGroup() or 1;
	self.pendingChanges = false;
	SetNote(nil);
	DrawList();
	SetHasNewSlot(true);
end

-- Puts an action in the list: into the open slot when there is one, else as a
-- new unbound row.
function frame:AddNewAction(actionType, actionID)
	if ( actionType ~= TYPE.Spell and actionType ~= TYPE.Macro and actionType ~= TYPE.PetAction and actionType ~= TYPE.Interaction ) then
		return;
	end
	PlaySound("igAbilityIconDrop");
	if ( self:HasNewSlot() ) then
		LastRow().info = { type = actionType, actionID = actionID };
		offset = math.huge;
	else
		tinsert(rows, NewRow(KIND.Custom, { type = actionType, actionID = actionID }, true));
	end
	DropRepeatedUnbound();
	SortRows();
	SetNote(nil);
	self.pendingChanges = true;
	DrawList();
	RefreshNeighbours();
end

-- Takes what the cursor holds for a row or for the list. Returns whether
-- something was taken.
local function TakeCursor(use)
	local action, id = CursorAction();
	ClearCursor();
	if ( not action ) then
		return false;
	end
	use(action, id);
	return true;
end

RowClicked = function(row, button)
	if ( not row ) then
		return;
	end
	if ( row.kind ~= KIND.Interaction ) then
		local taken = TakeCursor(function(action, id)
			row.info = row.info or {};
			row.info.type, row.info.actionID = action, id;
		end);
		if ( taken ) then
			DropRepeatedUnbound();
			SortRows();
			SetNote(nil);
			frame.pendingChanges = true;
			DrawList();
			RefreshNeighbours();
			return;
		end
	end
	if ( not row.info ) then
		return;
	end
	local modifiers = MakeModifiers();
	if ( row.info.button == button and row.info.modifiers == modifiers ) then
		return;
	end
	PlaySound("igMainMenuOptionCheckBoxOn");
	row.info.button, row.info.modifiers, row.unbound = button, modifiers, false;
	local wasNew = (row.kind == KIND.NewSlot);
	if ( wasNew ) then
		row.kind = KIND.Custom;
	end
	SetNote(nil);
	-- A mouse button with the same keys held belongs to one row only.
	for _, other in ipairs(rows) do
		if ( other ~= row and other.info and other.info.button == button and other.info.modifiers == modifiers ) then
			other.info.button, other.info.modifiers, other.unbound = nil, nil, true;
			SetNote(other);
		end
	end
	DropRepeatedUnbound();
	SortRows();
	frame.pendingChanges = true;
	DrawList();
	if ( wasNew ) then
		SetHasNewSlot(false);
	end
end

RowDeleted = function(row)
	PlaySound("igMainMenuOptionCheckBoxOff");
	for index, other in ipairs(rows) do
		if ( other == row ) then
			tremove(rows, index);
			break;
		end
	end
	SetNote(nil);
	DrawList();
	if ( row.kind == KIND.NewSlot ) then
		SetHasNewSlot(false);
	else
		frame.pendingChanges = true;
	end
end

list:SetScript("OnClick", function()
	TakeCursor(function(action, id) frame:AddNewAction(action, id); end);
end);

save:SetScript("OnClick", function()
	PlaySound("igMainMenuOptionCheckBoxOn");
	API.SetProfileByInfo(ProfileFromRows());
	frame.pendingChanges = false;
	HideUIPanel(frame);
end);

add:SetScript("OnClick", function()
	if ( frame:HasNewSlot() ) then
		return;
	end
	PlaySound("igMainMenuOptionCheckBoxOn");
	tinsert(rows, NewRow(KIND.NewSlot, nil, true));
	SortRows();
	SetNote(nil);
	DrawList();
	SetHasNewSlot(true);
end);

-- Back to the defaults; the player's own actions stay listed, unbound.
function frame:ResetToDefaultProfile()
	local old = rows;
	API.ResetCurrentProfile();
	rows = RowsFromProfile(API.GetProfileInfo());
	for _, row in ipairs(old) do
		if ( row.kind == KIND.Custom ) then
			tinsert(rows, NewRow(KIND.Custom, { type = row.info.type, actionID = row.info.actionID }, true));
		end
	end
	DropRepeatedUnbound();
	SortRows();
	SetNote(nil);
	self.pendingChanges = false;
	DrawList();
	SetHasNewSlot(true);
end

StaticPopupDialogs["CONFIRM_LOSE_UNSAVED_CLICK_BINDINGS"] = {
	text = CLICK_CAST_UNSAVED,
	button1 = OKAY,
	button2 = CANCEL,
	OnAccept = function() HideUIPanel(frame); end,
	timeout = 0,
	whileDead = 1,
	showAlert = 1,
};
StaticPopupDialogs["CONFIRM_RESET_CLICK_BINDINGS"] = {
	text = CLICK_CAST_RESET,
	button1 = OKAY,
	button2 = CANCEL,
	OnAccept = function() frame:ResetToDefaultProfile(); end,
	timeout = 0,
	whileDead = 1,
	showAlert = 1,
};

reset:SetScript("OnClick", function()
	StaticPopup_Show("CONFIRM_RESET_CLICK_BINDINGS");
end);

close:SetScript("OnClick", function()
	if ( frame.pendingChanges ) then
		StaticPopup_Show("CONFIRM_LOSE_UNSAVED_CLICK_BINDINGS");
	else
		HideUIPanel(frame);
		PlaySound("igMainMenuOptionCheckBoxOff");
	end
end);

function frame:SetIconHighlightsShown(show)
	highlights = show and true or false;
	for _, line in ipairs(shown) do
		if ( line.IconHighlight ) then
			SetShown(line.IconHighlight, highlights and (line.row.kind == KIND.Custom or line.row.kind == KIND.NewSlot));
		end
	end
end

-- ------------------------------------------------------------------ the two round buttons
local portraits = {};
frame.FramePortraits = portraits;

local function PortraitButton(name, picture, tooltip, getFrame)
	local button = CreateFrame("Button", name, frame);
	button:SetWidth(31);
	button:SetHeight(31);
	local face = button:CreateTexture(nil, "ARTWORK");
	face:SetTexture(picture);
	face:SetAllPoints(button);
	button.Frame = ArtTexture(button, "OVERLAY", "RoundRing", true);
	button.Frame:SetPoint("CENTER");
	local glow = ArtTexture(button, "HIGHLIGHT", "RoundHighlight");
	glow:SetWidth(31);
	glow:SetHeight(31);
	glow:SetPoint("CENTER", 0, 1);
	glow:SetBlendMode("ADD");
	button.GetFrame = getFrame;
	function button:SetSelectedState(selected)
		Desaturate(self.Frame, not selected);
		face:SetVertexColor(selected and 1 or 0.75, selected and 1 or 0.75, selected and 1 or 0.75);
	end
	button:SetSelectedState(false);
	button:SetScript("OnEnter", function(self)
		GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
		GameTooltip:SetText(tooltip, 1, 1, 1);
		GameTooltip:Show();
	end);
	button:SetScript("OnLeave", function() GameTooltip:Hide(); end);
	button:SetScript("OnClick", function(self)
		local target = self:GetFrame();
		if ( frame:GetFocusedFrame() == target ) then
			frame:ClearFocusedFrame();
		else
			frame:SetFocusedFrame(target);
		end
	end);
	tinsert(portraits, button);
	return button;
end

local InstallMacroHooks;

local spellsPortrait = PortraitButton("ClickBindingFramePlayerSpellsPortrait", "Interface\\Spellbook\\Spellbook-Icon", SPELLBOOK or "Spellbook",
	function() return SpellBookFrame; end);
spellsPortrait:SetPoint("TOPRIGHT", -40, -40);
local macrosPortrait = PortraitButton("ClickBindingFrameMacrosPortrait", "Interface\\MacroFrame\\MacroFrame-Icon", MACROS, function()
	if ( not MacroFrame and MacroFrame_LoadUI ) then
		MacroFrame_LoadUI();
	end
	InstallMacroHooks();
	return MacroFrame;
end);
macrosPortrait:SetPoint("RIGHT", spellsPortrait, "LEFT", -5, 0);
frame.PlayerSpellsPortrait, frame.MacrosPortrait = spellsPortrait, macrosPortrait;

-- The window shown beside this one; nil once the player has closed it.
function frame:GetFocusedFrame()
	local focused = self.focusedFrame;
	if ( focused and focused:IsShown() ) then
		return focused;
	end
end

function frame:SetFocusedFrame(target)
	if ( not target or target == self:GetFocusedFrame() or not (target == SpellBookFrame or target == MacroFrame) ) then
		return;
	end
	local previous = self:GetFocusedFrame();
	if ( previous ) then
		HideUIPanel(previous);
	end
	ArrangeNeighbours(true);
	self.focusedFrame = target;
	if ( not target:IsShown() ) then
		ShowUIPanel(target);
	end
	for _, portrait in ipairs(portraits) do
		portrait:SetSelectedState(portrait:GetFrame() == target);
	end
end

function frame:ClearFocusedFrame()
	local focused = self:GetFocusedFrame();
	self.focusedFrame = nil;
	if ( focused ) then
		HideUIPanel(focused);
	end
	for _, portrait in ipairs(portraits) do
		portrait:SetSelectedState(false);
	end
end

-- ------------------------------------------------------------------ the About box
local tutorial = CreateFrame("Frame", "ClickBindingFrameTutorialFrame", frame);
tutorial:SetWidth(496);
tutorial:SetHeight(253);
tutorial:SetPoint("TOPLEFT", list, "TOPLEFT", 300, 0);
tutorial:SetFrameStrata("DIALOG");
tutorial:EnableMouse(true);
tutorial:Hide();
frame.TutorialFrame = tutorial;
AddStoneFill(tutorial);
AddBorder(tutorial, "BORDER");
do
	local picture = ArtTexture(tutorial, "ARTWORK", "Tutorial", true);
	picture:SetPoint("BOTTOM", 0, 5);
	local header = tutorial:CreateFontString(nil, "OVERLAY", "GameFontNormal");
	header:SetPoint("TOP", 0, -5);
	header:SetText(CLICK_CAST_ABOUT_HEADER);
	local summary = tutorial:CreateFontString(nil, "OVERLAY", "GameFontHighlightLarge");
	summary:SetPoint("CENTER", 0, 70);
	summary:SetText(CLICK_CAST_TITLE);
	local info = tutorial:CreateFontString(nil, "OVERLAY", "GameFontNormal");
	info:SetPoint("LEFT", tutorial, "CENTER", 25, 0);
	info:SetWidth(198);
	info:SetJustifyH("LEFT");
	info:SetText(CLICK_CAST_INFO);
	local alternate = tutorial:CreateFontString(nil, "OVERLAY", "GameFontHighlight");
	alternate:SetPoint("CENTER", 0, -84);
	alternate:SetText(CLICK_CAST_ALTERNATE);
	local name = tutorial:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall");
	name:SetPoint("CENTER", -126, 13);
	name:SetText(THRALL_NAME);
	local closeTutorial = CreateFrame("Button", "ClickBindingFrameTutorialFrameCloseButton", tutorial, "UIPanelCloseButton");
	closeTutorial:SetPoint("TOPRIGHT", 4, 5);
	closeTutorial:SetScript("OnClick", function() tutorial:Hide(); end);
end
-- Seen once it has been closed, with the window or by itself.
tutorial:SetScript("OnHide", function() API.SetTutorialShown(); end);

local help = CreateFrame("Button", "ClickBindingFrameTutorialButton", frame);
help:SetWidth(64);
help:SetHeight(64);
help:SetPoint("TOPLEFT", 39, 20);
help:SetHitRectInsets(20, 20, 20, 20);
help:SetFrameLevel(emblem:GetFrameLevel() + 1);
do
	local glyph = ArtTexture(help, "ARTWORK", "HelpI");
	glyph:SetWidth(32);
	glyph:SetHeight(32);
	glyph:SetPoint("CENTER");
	local glow = ArtTexture(help, "HIGHLIGHT", "RoundHighlight");
	glow:SetWidth(26);
	glow:SetHeight(26);
	glow:SetPoint("CENTER");
	glow:SetBlendMode("ADD");
end
help:SetScript("OnClick", function()
	SetShown(tutorial, not tutorial:IsShown());
end);
help:SetScript("OnEnter", function(self)
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	GameTooltip:SetText("Show or hide the help for this window.", nil, nil, nil, nil, 1);
	GameTooltip:Show();
end);
help:SetScript("OnLeave", function() GameTooltip:Hide(); end);
frame.TutorialButton = help;

-- ------------------------------------------------------------------ Mouseover Cast
-- The option itself is the combat input module's (cvar enableMouseoverCast,
-- modified click MOUSEOVERCAST); without it the checkbox stays off and greyed.
local function MouseoverCastKnown()
	local ok, value = pcall(GetCVar, "enableMouseoverCast");
	return ok and value ~= nil, ok and value == "1";
end

local MODIFIER_KEYS = { "NONE", "ALT", "CTRL", "SHIFT" };

local function MouseoverKey()
	local key = GetModifiedClick("MOUSEOVERCAST");
	for _, known in ipairs(MODIFIER_KEYS) do
		if ( key == known ) then
			return key;
		end
	end
	return "NONE";
end

local check = CreateFrame("CheckButton", "ClickBindingFrameEnableMouseoverCastCheckbox", frame);
check:SetWidth(26);
check:SetHeight(26);
check:SetPoint("TOPLEFT", 60, -30);
check:SetHitRectInsets(0, -100, 0, 0);
check:SetNormalTexture("Interface\\Buttons\\UI-CheckBox-Up");
check:SetPushedTexture("Interface\\Buttons\\UI-CheckBox-Down");
check:SetHighlightTexture("Interface\\Buttons\\UI-CheckBox-Highlight", "ADD");
check:SetCheckedTexture("Interface\\Buttons\\UI-CheckBox-Check");
check:SetDisabledCheckedTexture("Interface\\Buttons\\UI-CheckBox-Check-Disabled");
check.Label = check:CreateFontString(nil, "BACKGROUND", "GameFontHighlightMedium");
check.Label:SetPoint("LEFT", check, "RIGHT", 0, 0);
check.Label:SetText(ENABLE_MOUSEOVER_CAST);
check:SetScript("OnEnter", function(self)
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	GameTooltip:SetText(MouseoverText("OPTION_TOOLTIP_ENABLE_MOUSEOVER_CAST"), nil, nil, nil, nil, 1);
	GameTooltip:Show();
end);
check:SetScript("OnLeave", function() GameTooltip:Hide(); end);
check:SetScript("OnClick", function()
	local known, on = MouseoverCastKnown();
	if ( known ) then
		SetCVar("enableMouseoverCast", on and "0" or "1", "ENABLE_MOUSEOVER_CAST");
		PlaySound(on and "igMainMenuOptionCheckBoxOff" or "igMainMenuOptionCheckBoxOn");
	end
	frame:UpdateMouseoverCastUI();
end);
if ( check.SetMotionScriptsWhileDisabled ) then
	check:SetMotionScriptsWhileDisabled(true);
end
frame.EnableMouseoverCastCheckbox = check;

local keyMenu = CreateFrame("Frame", "ClickBindingFrameMouseoverCastKeyDropdown", frame, "UIDropDownMenuTemplate");
keyMenu:SetPoint("TOPLEFT", check, "BOTTOMLEFT", -13, -11);
keyMenu.Label = keyMenu:CreateFontString(nil, "BACKGROUND", "GameFontNormal");
keyMenu.Label:SetPoint("BOTTOMLEFT", keyMenu, "TOPLEFT", 20, 0);
keyMenu.Label:SetText(MOUSEOVER_CAST_KEY);
keyMenu:Hide();
frame.MouseoverCastKeyDropdown = keyMenu;

local function KeyMenuInit()
	local current = MouseoverKey();
	for _, key in ipairs(MODIFIER_KEYS) do
		local info = UIDropDownMenu_CreateInfo();
		info.text = _G[key .. "_KEY"];
		info.value = key;
		info.checked = (key == current);
		info.tooltipTitle = info.text;
		info.tooltipText = MouseoverText("OPTION_TOOLTIP_MOUSEOVER_CAST_" .. key .. "_KEY");
		info.func = function()
			SetModifiedClick("MOUSEOVERCAST", key);
			SaveBindings(GetCurrentBindingSet());
			UIDropDownMenu_SetText(keyMenu, _G[key .. "_KEY"]);
		end;
		UIDropDownMenu_AddButton(info);
	end
end

keyMenu:SetScript("OnEnter", function(self)
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	GameTooltip:SetText(MouseoverText("OPTION_TOOLTIP_MOUSEOVER_CAST_" .. MouseoverKey() .. "_KEY"), nil, nil, nil, nil, 1);
	GameTooltip:Show();
end);
keyMenu:SetScript("OnLeave", function() GameTooltip:Hide(); end);

function frame:UpdateMouseoverCastUI()
	local known, on = MouseoverCastKnown();
	check:SetChecked(on);
	if ( known ) then
		check:Enable();
		check.Label:SetTextColor(1, 1, 1);
	else
		check:Disable();
		check.Label:SetTextColor(0.5, 0.5, 0.5);
	end
	SetShown(keyMenu, on);
	if ( on ) then
		UIDropDownMenu_SetWidth(keyMenu, 130);
		UIDropDownMenu_Initialize(keyMenu, KeyMenuInit);
		UIDropDownMenu_SetText(keyMenu, _G[MouseoverKey() .. "_KEY"]);
	end
	-- The key menu needs room above the list.
	self:SetHeight(FRAME_HEIGHT + (on and MOUSEOVER_ROOM or 0));
end

-- ------------------------------------------------------------------ events
frame:SetScript("OnShow", function(self)
	local firstTime = not API.GetTutorialShown();
	SetShown(tutorial, firstTime);
	self:Refresh();
	self:SetFocusedFrame(spellsPortrait:GetFrame());
	if ( firstTime ) then
		tutorial:Raise();
	end
	self:UpdateMouseoverCastUI();
end);

frame:SetScript("OnHide", function(self)
	self:ClearFocusedFrame();
	ArrangeNeighbours(false);
	StaticPopup_Hide("CONFIRM_LOSE_UNSAVED_CLICK_BINDINGS");
	StaticPopup_Hide("CONFIRM_RESET_CLICK_BINDINGS");
	RefreshNeighbours();
end);

for _, event in ipairs({ "ACTIVE_TALENT_GROUP_CHANGED", "SPELLS_CHANGED", "CVAR_UPDATE", "ADDON_LOADED", "UPDATE_MACROS",
		"ACTIONBAR_SHOWGRID", "ACTIONBAR_HIDEGRID", "PET_BAR_SHOWGRID", "PET_BAR_HIDEGRID" }) do
	frame:RegisterEvent(event);
end

local AddKeyBindingsButton;

frame:SetScript("OnEvent", function(self, event, first)
	if ( event == "ADDON_LOADED" ) then
		if ( first == "Blizzard_MacroUI" ) then
			InstallMacroHooks();
		elseif ( first == "Blizzard_BindingUI" ) then
			AddKeyBindingsButton();
		end
	elseif ( event == "CLICKBINDINGS_SET_HIGHLIGHTS_SHOWN" ) then
		self:SetIconHighlightsShown(first);
	elseif ( event == "CVAR_UPDATE" ) then
		if ( (first == "enableMouseoverCast" or first == "ENABLE_MOUSEOVER_CAST") and self:IsShown() ) then
			self:UpdateMouseoverCastUI();
		end
	elseif ( not self:IsShown() ) then
		return;
	elseif ( event:find("GRID", 1, true) ) then
		-- The client tells the action bars when the cursor picks up or lets go of
		-- an action. A modern client has an event of its own for this window.
		local show = event:find("SHOWGRID", 1, true) ~= nil and CursorAction() ~= nil;
		if ( show ~= highlights ) then
			self:GetScript("OnEvent")(self, "CLICKBINDINGS_SET_HIGHLIGHTS_SHOWN", show);
		end
	elseif ( event == "ACTIVE_TALENT_GROUP_CHANGED" ) then
		if ( (GetActiveTalentGroup and GetActiveTalentGroup() or 1) ~= self.currentSpec ) then
			self:Refresh();
		end
	elseif ( event == "SPELLS_CHANGED" ) then
		-- A spell the player no longer has leaves the list.
		local kept = {};
		for _, row in ipairs(rows) do
			if ( not (row.info and row.info.type == TYPE.Spell and not IsSpellKnown(row.info.actionID)) ) then
				tinsert(kept, row);
			end
		end
		if ( #kept ~= #rows ) then
			rows = kept;
			DrawList();
		end
	elseif ( event == "UPDATE_MACROS" ) then
		DrawList();
	end
end);

-- ------------------------------------------------------------------ opening it
function InClickBindingMode()
	return frame:IsShown() and true or false;
end

function ClickBindingFrame_Toggle()
	if ( frame:IsShown() ) then
		HideUIPanel(frame);
	else
		ShowUIPanel(frame);
	end
end

function ClickBindingFrame_LoadUI()
end

function ToggleClickBindingFrame()
	ClickBindingFrame_Toggle();
end

SLASH_CLICKCASTING1 = "/clickcasting";
SLASH_CLICKCASTING2 = "/cc";
SlashCmdList["CLICKCASTING"] = function()
	ToggleClickBindingFrame();
end;

-- From a settings window: put that window (and the game menu behind it) away
-- first, or the panel manager refuses to open this one.
local function OpenFromSettings()
	if ( GameMenuFrame and GameMenuFrame:IsShown() ) then
		HideUIPanel(GameMenuFrame);
	end
	if ( not frame:IsShown() ) then
		ShowUIPanel(frame);
	end
end

StaticPopupDialogs["CONFIRM_SAVE_BINDINGS_FOR_CLICK_CAST"] = {
	text = CLICK_CAST_CONFIRMATION,
	button1 = YES,
	button2 = NO,
	OnAccept = function()
		KeyBindingFrameOkayButton:Click();
		if ( not KeyBindingFrame:IsShown() ) then
			OpenFromSettings();
		end
	end,
	OnCancel = function()
		KeyBindingFrameCancelButton:Click();
		OpenFromSettings();
	end,
	timeout = 0,
	whileDead = 1,
	showAlert = 1,
};

-- The Key Bindings window's bottom row: Reset To Default, Click Casting,
-- Quick Keybind Mode, then Unbind Key, Okay and Cancel. The six share 590
-- pixels, so each gives up some width.
AddKeyBindingsButton = function()
	if ( not KeyBindingFrame or KeyBindingFrameClickCastingButton ) then
		return;
	end
	if ( CenturionQuickKeybind_AddButton ) then
		CenturionQuickKeybind_AddButton();
	end
	KeyBindingFrameDefaultButton:SetWidth(110);
	KeyBindingFrameUnbindButton:SetWidth(80);
	KeyBindingFrameOkayButton:SetWidth(80);
	KeyBindingFrameCancelButton:SetWidth(80);

	local button = CreateFrame("Button", "KeyBindingFrameClickCastingButton", KeyBindingFrame, "UIPanelButtonTemplate");
	button:SetWidth(92);
	button:SetHeight(22);
	button:SetPoint("LEFT", KeyBindingFrameDefaultButton, "RIGHT", 0, 0);
	button:SetText(CLICK_BIND_MODE);
	button:SetScript("OnClick", function()
		PlaySound("igMainMenuOptionCheckBoxOn");
		if ( KeyBindingFrame.bindingsChanged ) then
			StaticPopup_Show("CONFIRM_SAVE_BINDINGS_FOR_CLICK_CAST");
		else
			KeyBindingFrameCancelButton:Click();
			OpenFromSettings();
		end
	end);
	if ( KeyBindingFrameQuickKeybindButton ) then
		KeyBindingFrameQuickKeybindButton:SetWidth(134);
		KeyBindingFrameQuickKeybindButton:ClearAllPoints();
		KeyBindingFrameQuickKeybindButton:SetPoint("LEFT", button, "RIGHT", 0, 0);
	end
end
AddKeyBindingsButton();

-- ------------------------------------------------------------------ the spellbook in click binding mode
local GLOW_SCALE = ART.IconHighlight[8] / 35;

local function BookSpell(button)
	-- An empty square has no icon. Its number is no help: after a tab's last
	-- spell the squares carry the numbers of the next tab's spells.
	if ( not _G[button:GetName() .. "IconTexture"]:IsShown() ) then
		return;
	end
	local slot = SpellBook_GetSpellID(button:GetID());
	local book = SpellBookFrame.bookType;
	local id, action = SpellFromBook(slot, book);
	local usable = id and not IsPassiveSpell(slot, book) and API.CanSpellBeClickBound(id);
	return id, action, usable and true or false;
end

if ( SpellBookFrame and SpellButton_OnClick ) then
	local stockClick, stockEnter = SpellButton_OnClick, SpellButton_OnEnter;

	-- A click offers the spell to the open slot instead of casting it.
	function SpellButton_OnClick(self, button)
		if ( not InClickBindingMode() ) then
			return stockClick(self, button);
		end
		local id, action, usable = BookSpell(self);
		if ( usable and frame:HasNewSlot() ) then
			frame:AddNewAction(action, id);
		end
	end

	function SpellButton_OnEnter(self, ...)
		stockEnter(self, ...);
		if ( InClickBindingMode() ) then
			local id, _, usable = BookSpell(self);
			if ( id and not usable ) then
				GameTooltip:AddLine(CLICK_BINDING_NOT_AVAILABLE, 1, 0.125, 0.125, 1);
				GameTooltip:Show();
			end
		end
	end

	-- Spells that can be bound glow while a slot is waiting; the rest go grey.
	hooksecurefunc("SpellButton_UpdateButton", function(self)
		local icon = _G[self:GetName() .. "IconTexture"];
		local id, usable;
		if ( InClickBindingMode() ) then
			local _;
			id, _, usable = BookSpell(self);
		end
		if ( id and usable and frame:HasEmptySlot() ) then
			if ( not self.ClickBindingHighlight ) then
				self.ClickBindingHighlight = ArtTexture(self, "OVERLAY", "IconHighlight");
				self.ClickBindingHighlight:SetWidth(self:GetWidth() * GLOW_SCALE);
				self.ClickBindingHighlight:SetHeight(self:GetHeight() * GLOW_SCALE);
				self.ClickBindingHighlight:SetPoint("CENTER");
				self.ClickBindingHighlight:SetBlendMode("ADD");
			end
			self.ClickBindingHighlight:Show();
		elseif ( self.ClickBindingHighlight ) then
			self.ClickBindingHighlight:Hide();
		end
		local grey = id ~= nil and not usable;
		if ( icon and (grey or self.clickBindingGrey) ) then
			Desaturate(icon, grey);
			self.clickBindingGrey = grey or nil;
		end
	end);

	SpellBookFrame:HookScript("OnHide", function()
		if ( frame.focusedFrame == SpellBookFrame ) then
			spellsPortrait:SetSelectedState(false);
		end
	end);
end

-- ------------------------------------------------------------------ the macro window in click binding mode
local macroHooks = false;
InstallMacroHooks = function()
	if ( macroHooks or not MacroFrame or not MacroButton_OnClick ) then
		return;
	end
	macroHooks = true;
	local stockClick = MacroButton_OnClick;

	-- Selecting a macro also offers it to the open slot.
	function MacroButton_OnClick(self, ...)
		stockClick(self, ...);
		if ( InClickBindingMode() and frame:HasNewSlot() ) then
			frame:AddNewAction(TYPE.Macro, MacroFrame.macroBase + self:GetID());
		end
	end

	-- Macros keep their numbers while bindings point at them.
	local locked = { MacroEditButton, MacroDeleteButton, MacroNewButton };
	local function Explain(self)
		GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
		GameTooltip:AddLine(CLICK_BINDING_BUTTON_DISABLED, 1, 0.125, 0.125);
		GameTooltip:Show();
	end
	local function Unexplain()
		GameTooltip:Hide();
	end
	hooksecurefunc("MacroFrame_Update", function()
		local inMode = InClickBindingMode();
		for _, button in ipairs(locked) do
			if ( inMode ) then
				button:Disable();
				if ( button.SetMotionScriptsWhileDisabled ) then
					button:SetMotionScriptsWhileDisabled(true);
				end
				button:SetScript("OnEnter", Explain);
				button:SetScript("OnLeave", Unexplain);
				button.clickBindingLocked = true;
			elseif ( button.clickBindingLocked ) then
				button:SetScript("OnEnter", nil);
				button:SetScript("OnLeave", nil);
				button.clickBindingLocked = nil;
			end
		end
	end);

	MacroFrame:HookScript("OnHide", function()
		if ( frame.focusedFrame == MacroFrame ) then
			macrosPortrait:SetSelectedState(false);
		end
	end);
end
InstallMacroHooks();

-- ------------------------------------------------------------------ unit frames
-- Every frame built on SecureUnitButtonTemplate runs SecureUnitButton_OnClick:
-- player, pet, target, focus, their targets, party and party pets, boss and
-- arena frames, raid pullouts. A click first asks the bindings what the mouse
-- button means; the built-in "target" and "menu" actions run only for a
-- button bound to them.
local stockUnitClick = SecureUnitButton_OnClick;

local function IsCast(kind)
	return kind == TYPE.Spell or kind == TYPE.Macro or kind == TYPE.PetAction;
end

local function UnitFrameClick(self, button, ...)
	local modifiers = MakeModifiers();
	local kind = API.GetBindingType(button, modifiers);
	if ( IsCast(kind) ) then
		local unit = SecureButton_GetModifiedUnit(self, button);
		if ( unit and UnitExists(unit) ) then
			API.ExecuteBinding(unit, button, modifiers);
		end
		return;
	end
	if ( kind == TYPE.Interaction ) then
		button = API.GetEffectiveInteractionButton(button, modifiers) or button;
	else
		local action = SecureButton_GetModifiedAttribute(self, "type", button);
		if ( action == "target" or action == "menu" or action == "togglemenu" ) then
			return;
		end
	end
	return stockUnitClick(self, button, ...);
end

-- For a frame that names its unit itself (Centurion's squad frames reach
-- players the client has no unit token for). The frame's own left and right
-- click actions stand in for "target" and "menu".
function CenturionClickBindings_NamedClick(self, button, name, ...)
	local modifiers = MakeModifiers();
	local kind = API.GetBindingType(button, modifiers);
	if ( IsCast(kind) ) then
		if ( name ) then
			API.ExecuteBinding(name, button, modifiers);
		end
		return;
	end
	if ( kind == TYPE.Interaction ) then
		button = API.GetEffectiveInteractionButton(button, modifiers) or button;
	end
	return SecureActionButton_OnClick(self, button, ...);
end

local adopted = setmetatable({}, { __mode = "k" });

-- Frames made before this file ran hold the stock function; give them this
-- one, and let every mouse button reach them.
local function Adopt(unitFrame)
	if ( adopted[unitFrame] or not unitFrame.HasScript or not unitFrame:HasScript("OnClick") ) then
		return false;
	end
	local script = unitFrame:GetScript("OnClick");
	if ( script ~= stockUnitClick and script ~= UnitFrameClick ) then
		return false;
	end
	if ( script == stockUnitClick ) then
		unitFrame:SetScript("OnClick", UnitFrameClick);
	end
	unitFrame:RegisterForClicks("AnyUp");
	adopted[unitFrame] = true;
	return true;
end

local function AdoptUnitFrames()
	local count = 0;
	local unitFrame = EnumerateFrames();
	while ( unitFrame ) do
		if ( Adopt(unitFrame) ) then
			count = count + 1;
		end
		unitFrame = EnumerateFrames(unitFrame);
	end
	return count;
end

-- Raid pull-outs make their buttons when the player drags one out.
local pulloutsHooked = false;
local function HookRaidPullouts()
	if ( not pulloutsHooked and RaidPulloutButton_OnLoad ) then
		pulloutsHooked = true;
		hooksecurefunc("RaidPulloutButton_OnLoad", function(self) Adopt(self); end);
	end
end

if ( stockUnitClick ) then
	SecureUnitButton_OnClick = UnitFrameClick;

	local watcher = CreateFrame("Frame");
	watcher:RegisterEvent("PLAYER_ENTERING_WORLD");
	watcher:RegisterEvent("ADDON_LOADED");
	watcher:RegisterEvent("PARTY_MEMBERS_CHANGED");
	watcher:RegisterEvent("RAID_ROSTER_UPDATE");
	watcher:SetScript("OnEvent", function()
		HookRaidPullouts();
		AdoptUnitFrames();
	end);
	HookRaidPullouts();
	AdoptUnitFrames();
end

-- For tests and the self-test harness.
CenturionClickBindings = {
	KIND = KIND,
	Rows = function() return rows; end,
	Lines = function() return shown; end,
	RowBefore = RowBefore,
	RowClicked = function(row, button) RowClicked(row, button); end,
	RowDeleted = function(row) RowDeleted(row); end,
	RowText = function(row) return RowTitle(row), RowBindingText(row); end,
	ProfileFromRows = ProfileFromRows,
	Scroll = function() return offset, ScrollRange(); end,
	ScrollBy = ScrollBy,
	UnitFrameClick = UnitFrameClick,
	AdoptUnitFrames = AdoptUnitFrames,
};
