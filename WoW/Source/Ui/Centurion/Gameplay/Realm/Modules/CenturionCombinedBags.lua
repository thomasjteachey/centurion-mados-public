-- Combined Backpack and the Clean Up Bags button, as WoW Forever (1.60.1.71542)
-- has them: Blizzard_UIPanels_Game ContainerFrame.xml/.lua (the mainline files
-- Forever's "camelot" game type loads), drawn with Forever's own "-c60" frame
-- art (CenturionCombinedBagsArt, built by tc-lplus
-- clientedits/mados/build_combined_bags_art.py), rebuilt on the 3.3.5 API.
--
--  * The frame is Forever's: 10 columns of 37 px slots 5 px apart, filled from
--    the bottom right (last bag's last slot) to the backpack's first slot at
--    the top left; search box, Clean Up button, money box, portrait menu.
--  * Clean Up sorts here in Lua, since the 3.3.5 server has no sort: stacks
--    merge first, then items move into order in rounds of swaps. Items that fit
--    a special bag (soul, quiver, herb...) go there; "Assign to Bag" fills that
--    bag with its category first; "Ignore this bag: Cleanup" leaves a bag alone.
--  * "Assign to Bag" only steers Clean Up: the 3.3.5 server still puts loot in
--    the first free slot.
--  * While combined mode is on, the bag functions (ToggleBackpack, ToggleBag,
--    OpenAllBags, OpenBackpack...) send bags 0-4 to this frame. This file loads
--    before CENTURION_Rift_RiftInventory, which hooks those functions.
--  * The portrait menu's last line switches between this and separate bags
--    (Forever's combinedBags setting); separate bags get the same menu on their
--    portraits and the Clean Up button on the backpack.

local ART = CenturionCombinedBagsArt;
local MEDIA = "Interface\\Centurion\\CombinedBags\\";
local SORT_SOUND = MEDIA .. "BagSort.wav";

-- Forever's enUS GlobalStrings.
local COMBINED_BAG_TITLE = "Combined Backpack";
local BAG_CLEANUP_BAGS = "Clean Up Bags";
local BAG_CLEANUP_BAGS_DESCRIPTION = "Auto-sorts your inventory to make room for new items.";
local BAG_COMMAND_CONVERT_TO_INDIVIDUAL = "Convert to separate bags";
local BAG_COMMAND_CONVERT_TO_COMBINED = "Convert to combined bag";
local BAG_FILTER_TITLE_SORTING = "Sorting";
local BAG_FILTER_ASSIGN_TO = "Assign to Bag:";
local BAG_FILTER_ASSIGNED_TO = "Assigned to: |cffffffff%s|r";
local BAG_FILTER_IGNORE = "Ignore this bag";
local BAG_FILTER_CLEANUP = "Cleanup";
local CLICK_BAG_SETTINGS = "|cff00ff00<Click for Bag Settings>|r";
local SEARCH_TEXT = SEARCH or "Search";
local BAG_NAMES = { [0] = "Backpack", "Bag 1", "Bag 2", "Bag 3", "Bag 4" };

-- Forever's bag filters (Enum.BagSlotFlags.Class*), in its menu order.
local FILTERS = { "equipment", "consumables", "profession", "junk", "quest" };
local FILTER_LABELS = {
	equipment = "Equipment", consumables = "Consumables", profession = "Profession Goods",
	junk = "Junk", quest = "Quest Items",
};

-- Forever's ContainerFrame constants.
local COLUMNS = 10;
local ITEM_SIZE = 37;
local SPACING = 5;
local PADDING_WIDTH = 15;
local PADDING_HEIGHT = 75;
local CONTAINER_SCALE_MIN = 0.75;
-- Forever's PANEL_BACKGROUND_COLOR (GlobalColor.db2: cc1f1e21).
local PANEL_BG = { 31 / 255, 30 / 255, 33 / 255, 0.8 };

local NUM_HELD = NUM_BAG_FRAMES or 4;

-- ------------------------------------------------------------------ settings

-- CENTURION_COMBINED_BAGS (account): { separate = true } when the player chose
-- separate bags; combined is the default.
-- CENTURION_COMBINED_BAGS_CHAR (character): { ignore = { [bag] = true },
-- assign = { [filter] = bag } }.
local function CharSettings()
	local s = CENTURION_COMBINED_BAGS_CHAR;
	if ( type(s) ~= "table" ) then
		s = {};
		CENTURION_COMBINED_BAGS_CHAR = s;
	end
	s.ignore = s.ignore or {};
	s.assign = s.assign or {};
	return s;
end

local function IsCombined()
	return not (type(CENTURION_COMBINED_BAGS) == "table" and CENTURION_COMBINED_BAGS.separate);
end

local function IsHeldBag(id)
	return type(id) == "number" and id >= 0 and id <= NUM_HELD;
end

local function AssignedFilters(bag)
	local list;
	for _, filter in ipairs(FILTERS) do
		if ( CharSettings().assign[filter] == bag ) then
			list = list and (list .. ", " .. FILTER_LABELS[filter]) or FILTER_LABELS[filter];
		end
	end
	return list;
end

-- ------------------------------------------------------------------ art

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

-- ------------------------------------------------------------------ frame

local frame = CreateFrame("Frame", "ContainerFrameCombinedBags", UIParent);
frame:SetFrameStrata("MEDIUM");
frame:SetToplevel(true);
frame:EnableMouse(true);
frame:SetWidth(COLUMNS * ITEM_SIZE + (COLUMNS - 1) * SPACING + PADDING_WIDTH);
frame:SetHeight(300);
frame:Hide();
tinsert(UISpecialFrames, "ContainerFrameCombinedBags");

-- FlatPanelBackgroundTemplate, inset TOPLEFT (2, -20) / BOTTOMRIGHT (-2, 3).
do
	local bl = ArtTexture(frame, "BACKGROUND", "BgBottomLeft", true);
	bl:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", 2, 3);
	local br = ArtTexture(frame, "BACKGROUND", "BgBottomRight", true);
	br:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -2, 3);
	local bottom = frame:CreateTexture(nil, "BACKGROUND");
	bottom:SetTexture(1, 1, 1, 1);
	bottom:SetPoint("TOPLEFT", bl, "TOPRIGHT");
	bottom:SetPoint("BOTTOMRIGHT", br, "BOTTOMLEFT");
	local top = frame:CreateTexture(nil, "BACKGROUND");
	top:SetTexture(1, 1, 1, 1);
	top:SetPoint("TOPLEFT", frame, "TOPLEFT", 2, -20);
	top:SetPoint("BOTTOMRIGHT", br, "TOPRIGHT");
	for _, texture in ipairs({ bl, br, bottom, top }) do
		texture:SetVertexColor(PANEL_BG[1], PANEL_BG[2], PANEL_BG[3], PANEL_BG[4]);
	end
end

-- NineSlice "HeldBagLayout" with Forever's camelot offsets
-- (NineSliceLayoutOverrides.lua: right corners x - 2, bottom corners y = -8).
local border = CreateFrame("Frame", nil, frame);
border:SetAllPoints(frame);
local corners = {
	TopLeft = ArtTexture(border, "OVERLAY", "TopLeft", true),
	TopRight = ArtTexture(border, "OVERLAY", "TopRight", true),
	BottomLeft = ArtTexture(border, "OVERLAY", "BottomLeft", true),
	BottomRight = ArtTexture(border, "OVERLAY", "BottomRight", true),
};
corners.TopLeft:SetPoint("TOPLEFT", frame, "TOPLEFT", -13, 16);
corners.TopRight:SetPoint("TOPRIGHT", frame, "TOPRIGHT", 2, 16);
corners.BottomLeft:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", -13, -8);
corners.BottomRight:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", 2, -8);

-- The edges tile: one texture per tile, the last one cut short.
local edges = { EdgeTop = {}, EdgeBottom = {}, EdgeLeft = {}, EdgeRight = {} };

local function LayoutEdge(name, length, horizontal, anchor, relativeTo, relativePoint, x, y)
	local a = ART[name];
	local tile = horizontal and a[8] or a[9];
	local list = edges[name];
	local count = length > 0 and math.ceil(length / tile) or 0;
	for i = 1, math.max(count, #list) do
		local texture = list[i];
		if ( i <= count ) then
			if ( not texture ) then
				texture = border:CreateTexture(nil, "OVERLAY");
				texture:SetTexture(MEDIA .. a[1]);
				list[i] = texture;
			end
			local part = math.min(tile, length - (i - 1) * tile);
			local fraction = part / tile;
			local l, r, t, b = a[2] / a[6], a[3] / a[6], a[4] / a[7], a[5] / a[7];
			texture:ClearAllPoints();
			if ( horizontal ) then
				texture:SetWidth(part);
				texture:SetHeight(a[9]);
				texture:SetTexCoord(l, l + (r - l) * fraction, t, b);
				texture:SetPoint(anchor, relativeTo, relativePoint, x + (i - 1) * tile, y);
			else
				texture:SetWidth(a[8]);
				texture:SetHeight(part);
				texture:SetTexCoord(l, r, t, t + (b - t) * fraction);
				texture:SetPoint(anchor, relativeTo, relativePoint, x, y - (i - 1) * tile);
			end
			texture:Show();
		elseif ( texture ) then
			texture:Hide();
		end
	end
end

-- NineSliceUtil: corners keep their size unless the frame is shorter than the
-- two of them together; then both are cropped (UpdateCornerCropping).
local function LayoutBorder(width, height)
	local topH, bottomH = ART.TopLeft[9], ART.BottomLeft[9];
	local span = height + 16 + 8;               -- the corners stick out 16 up and 8 down
	local topShown, bottomShown = topH, bottomH;
	if ( span < topH + bottomH ) then
		topShown = math.floor(span * topH / (topH + bottomH));
		bottomShown = span - topShown;
	end
	for name, texture in pairs(corners) do
		local a = ART[name];
		local isTop = (name == "TopLeft" or name == "TopRight");
		local shown = isTop and topShown or bottomShown;
		local full = a[9];
		local l, r, t, b = a[2] / a[6], a[3] / a[6], a[4] / a[7], a[5] / a[7];
		texture:SetHeight(shown);
		if ( isTop ) then
			texture:SetTexCoord(l, r, t, t + (b - t) * shown / full);
		else
			texture:SetTexCoord(l, r, b - (b - t) * shown / full, b);
		end
	end
	local topW = width + 13 + 2 - ART.TopLeft[8] - ART.TopRight[8];
	local bottomW = width + 13 + 2 - ART.BottomLeft[8] - ART.BottomRight[8];
	local sideH = span - topShown - bottomShown;
	LayoutEdge("EdgeTop", topW, true, "TOPLEFT", corners.TopLeft, "TOPRIGHT", 0, 0);
	LayoutEdge("EdgeBottom", bottomW, true, "BOTTOMLEFT", corners.BottomLeft, "BOTTOMRIGHT", 0, 0);
	LayoutEdge("EdgeLeft", sideH, false, "TOPLEFT", corners.TopLeft, "BOTTOMLEFT", 0, 0);
	LayoutEdge("EdgeRight", sideH, false, "TOPRIGHT", corners.TopRight, "BOTTOMRIGHT", 0, 0);
end

-- Portrait (PortraitFrameBaseTemplate; ContainerFrame_OnLoad sets 36 px at -4, 1).
local portraitFrame = CreateFrame("Frame", nil, frame);
portraitFrame:SetWidth(1);
portraitFrame:SetHeight(1);
portraitFrame:SetPoint("TOPLEFT");
local portrait = portraitFrame:CreateTexture("ContainerFrameCombinedBagsPortrait", "OVERLAY");
portrait:SetWidth(36);
portrait:SetHeight(36);
portrait:SetPoint("TOPLEFT", frame, "TOPLEFT", -4, 1);

-- Title (TitleContainer 35 .. -24, text 5 below its top).
local titleFrame = CreateFrame("Frame", nil, frame);
titleFrame:SetHeight(20);
titleFrame:SetPoint("TOPLEFT", frame, "TOPLEFT", 35, -1);
titleFrame:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -24, -1);
local title = titleFrame:CreateFontString(nil, "OVERLAY", "GameFontNormal");
title:SetPoint("TOP", titleFrame, "TOP", 0, -5);
title:SetPoint("LEFT", titleFrame, "LEFT");
title:SetPoint("RIGHT", titleFrame, "RIGHT");
title:SetText(COMBINED_BAG_TITLE);

-- Close button (UIPanelCloseButtonDefaultAnchors, camelot: 28 px at TOPRIGHT 0, 3).
local close = CreateFrame("Button", "ContainerFrameCombinedBagsCloseButton", frame);
close:SetWidth(28);
close:SetHeight(28);
close:SetPoint("TOPRIGHT", frame, "TOPRIGHT", 0, 3);
close:SetNormalTexture(MEDIA .. ART.CloseUp[1]);
SetArt(close:GetNormalTexture(), "CloseUp");
close:SetPushedTexture(MEDIA .. ART.CloseDown[1]);
SetArt(close:GetPushedTexture(), "CloseDown");
close:SetDisabledTexture(MEDIA .. ART.CloseDisabled[1]);
SetArt(close:GetDisabledTexture(), "CloseDisabled");
close:SetHighlightTexture(MEDIA .. ART.CloseHighlight[1], "ADD");
SetArt(close:GetHighlightTexture(), "CloseHighlight");
close:SetScript("OnClick", function() frame:Hide(); end);

-- ------------------------------------------------------------------ portrait menu

local menu = CreateFrame("Frame", "ContainerFrameCombinedBagsMenu", UIParent, "UIDropDownMenuTemplate");
local menuBag = nil;      -- nil: the combined frame's menu; a bag ID: that separate bag's
local SetCombined;        -- below

local function AddTitle(text, level)
	local info = UIDropDownMenu_CreateInfo();
	info.text = text;
	info.isTitle = 1;
	info.notCheckable = 1;
	UIDropDownMenu_AddButton(info, level);
end

local function AddDivider(level)
	local info = UIDropDownMenu_CreateInfo();
	info.text = "";
	info.disabled = 1;
	info.notCheckable = 1;
	UIDropDownMenu_AddButton(info, level);
end

-- ContainerFrame_AddButtons_BagFilters: bags 1-4 only.
local function AddBagFilters(bag, level)
	if ( bag < 1 or bag > NUM_HELD ) then
		return;
	end
	AddTitle(BAG_FILTER_ASSIGN_TO, level);
	for _, filter in ipairs(FILTERS) do
		local info = UIDropDownMenu_CreateInfo();
		info.text = FILTER_LABELS[filter];
		info.checked = (CharSettings().assign[filter] == bag);
		info.func = function()
			local assign = CharSettings().assign;
			if ( assign[filter] == bag ) then
				assign[filter] = nil;
			else
				assign[filter] = bag;       -- one bag per category, as in Forever
			end
			CloseDropDownMenus();
		end;
		UIDropDownMenu_AddButton(info, level);
	end
end

-- ContainerFrame_AddButtons_BagCleanup (the 3.3.5 server has no Sell Junk).
local function AddBagCleanup(bag, level)
	AddTitle(BAG_FILTER_IGNORE, level);
	local info = UIDropDownMenu_CreateInfo();
	info.text = BAG_FILTER_CLEANUP;
	info.checked = CharSettings().ignore[bag] and true or false;
	info.func = function()
		local ignore = CharSettings().ignore;
		ignore[bag] = not ignore[bag] or nil;
		CloseDropDownMenus();
	end;
	UIDropDownMenu_AddButton(info, level);
end

local function AddModeToggle(level)
	AddDivider(level);
	local info = UIDropDownMenu_CreateInfo();
	info.text = IsCombined() and BAG_COMMAND_CONVERT_TO_INDIVIDUAL or BAG_COMMAND_CONVERT_TO_COMBINED;
	info.notCheckable = 1;
	info.func = function()
		CloseDropDownMenus();
		SetCombined(not IsCombined());
	end;
	UIDropDownMenu_AddButton(info, level);
end

UIDropDownMenu_Initialize(menu, function(self, level)
	level = level or 1;
	if ( menuBag ) then
		-- A separate bag: ContainerFrame_OnLoad's menu.
		AddBagFilters(menuBag, level);
		AddBagCleanup(menuBag, level);
		AddModeToggle(level);
	elseif ( level == 1 ) then
		AddTitle(BAG_FILTER_TITLE_SORTING, level);
		for bag = 0, NUM_HELD do
			local info = UIDropDownMenu_CreateInfo();
			info.text = BAG_NAMES[bag];
			info.hasArrow = 1;
			info.notCheckable = 1;
			info.value = bag;
			UIDropDownMenu_AddButton(info, level);
		end
		AddModeToggle(level);
	elseif ( level == 2 ) then
		local bag = UIDROPDOWNMENU_MENU_VALUE;
		AddBagFilters(bag, level);
		AddBagCleanup(bag, level);
	end
end, "MENU");

local function OpenMenu(anchor, bag)
	menuBag = bag;
	ToggleDropDownMenu(1, nil, menu, anchor, 0, 0);
end

-- ContainerFramePortraitButtonTemplate: 50 x 40 over the portrait, round highlight.
local portraitButton = CreateFrame("Button", "ContainerFrameCombinedBagsPortraitButton", portraitFrame);
portraitButton:SetWidth(50);
portraitButton:SetHeight(40);
portraitButton:SetPoint("CENTER", portrait, "CENTER", 3, -3);
do
	local highlight = ArtTexture(portraitButton, "HIGHLIGHT", "RoundHighlight", true);
	highlight:SetBlendMode("ADD");
	highlight:SetPoint("CENTER", portrait, "CENTER");
end
portraitButton:SetScript("OnClick", function(self) OpenMenu(self, nil); end);

local function AddBindingText(binding)
	local key = GetBindingKey(binding);
	if ( key ) then
		GameTooltip:AppendText(" " .. NORMAL_FONT_COLOR_CODE .. "(" .. key .. ")" .. FONT_COLOR_CODE_CLOSE);
	end
end

portraitButton:SetScript("OnEnter", function(self)
	GameTooltip:SetOwner(self, "ANCHOR_LEFT");
	GameTooltip:SetText(BACKPACK_TOOLTIP or "Backpack", 1.0, 1.0, 1.0);
	AddBindingText("TOGGLEBACKPACK");
	GameTooltip:AddLine(CLICK_BAG_SETTINGS);
	GameTooltip:Show();
end);
portraitButton:SetScript("OnLeave", function() GameTooltip:Hide(); end);

-- ------------------------------------------------------------------ search box

-- BagSearchBoxTemplate (SearchBoxTemplate, Forever's -c60 border), 330 x 18 at 62, -37.
local search = CreateFrame("EditBox", "ContainerFrameCombinedBagsSearchBox", frame);
search:SetWidth(330);
search:SetHeight(18);
search:SetPoint("TOPLEFT", frame, "TOPLEFT", 62, -37);
search:SetAutoFocus(false);
search:SetMaxLetters(15);
search:SetFontObject(GameFontHighlightSmall);
search:SetTextInsets(16, 20, 0, 0);
do
	local left = ArtTexture(search, "BACKGROUND", "SearchLeft", true);
	left:SetPoint("LEFT", search, "LEFT", -5, 0);
	local right = ArtTexture(search, "BACKGROUND", "SearchRight", true);
	right:SetPoint("RIGHT", search, "RIGHT", 0, 0);
	local middle = ArtTexture(search, "BACKGROUND", "SearchMiddle", false);
	middle:SetHeight(ART.SearchMiddle[9]);
	middle:SetPoint("LEFT", left, "RIGHT");
	middle:SetPoint("RIGHT", right, "LEFT");
end
local searchIcon = ArtTexture(search, "OVERLAY", "SearchIcon", false);
searchIcon:SetWidth(10);
searchIcon:SetHeight(10);
searchIcon:SetPoint("LEFT", search, "LEFT", 1, -1);
searchIcon:SetVertexColor(0.6, 0.6, 0.6);
local instructions = search:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall");
instructions:SetPoint("TOPLEFT", search, "TOPLEFT", 16, 0);
instructions:SetPoint("BOTTOMRIGHT", search, "BOTTOMRIGHT", -20, 0);
instructions:SetJustifyH("LEFT");
instructions:SetJustifyV("MIDDLE");
instructions:SetText(SEARCH_TEXT);
local clearButton = CreateFrame("Button", nil, search);
clearButton:SetWidth(17);
clearButton:SetHeight(17);
clearButton:SetPoint("RIGHT", search, "RIGHT", -3, 0);
clearButton:Hide();
local clearIcon = ArtTexture(clearButton, "ARTWORK", "SearchClear", false);
clearIcon:SetWidth(10);
clearIcon:SetHeight(10);
clearIcon:SetPoint("TOPLEFT", clearButton, "TOPLEFT", 3, -3);
clearIcon:SetAlpha(0.5);
clearButton:SetScript("OnEnter", function() clearIcon:SetAlpha(1.0); end);
clearButton:SetScript("OnLeave", function() clearIcon:SetAlpha(0.5); end);
clearButton:SetScript("OnMouseDown", function() clearIcon:SetPoint("TOPLEFT", clearButton, "TOPLEFT", 4, -4); end);
clearButton:SetScript("OnMouseUp", function() clearIcon:SetPoint("TOPLEFT", clearButton, "TOPLEFT", 3, -3); end);
clearButton:SetScript("OnClick", function()
	search:SetText("");
	search:ClearFocus();
end);

-- ------------------------------------------------------------------ Clean Up button

local function CleanUpTooltip(self)
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	GameTooltip:SetText(BAG_CLEANUP_BAGS, HIGHLIGHT_FONT_COLOR.r, HIGHLIGHT_FONT_COLOR.g, HIGHLIGHT_FONT_COLOR.b);
	GameTooltip:AddLine(BAG_CLEANUP_BAGS_DESCRIPTION, NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
	GameTooltip:Show();
end

local function MakeSortButton(name, parent, width, height)
	local button = CreateFrame("Button", name, parent);
	button:SetWidth(width);
	button:SetHeight(height);
	button:SetNormalTexture(MEDIA .. ART.SortUp[1]);
	SetArt(button:GetNormalTexture(), "SortUp");
	button:SetPushedTexture(MEDIA .. ART.SortDown[1]);
	SetArt(button:GetPushedTexture(), "SortDown");
	button:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD");
	local highlight = button:GetHighlightTexture();
	highlight:ClearAllPoints();
	highlight:SetWidth(width - 4);
	highlight:SetHeight(height - 3);
	highlight:SetPoint("CENTER");
	button:SetScript("OnClick", function()
		PlaySoundFile(SORT_SOUND);
		CenturionSortBags();
	end);
	button:SetScript("OnEnter", CleanUpTooltip);
	button:SetScript("OnLeave", function() GameTooltip:Hide(); end);
	return button;
end

-- BagItemAutoSortButton: 28 x 26 at TOPRIGHT -9, -34.
local sortButton = MakeSortButton("BagItemAutoSortButton", frame, 28, 26);
sortButton:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -9, -34);

-- ------------------------------------------------------------------ money and tokens

-- ContainerMoneyFrameTemplate: the player's money in Forever's coin box.
local money = CreateFrame("Frame", "ContainerFrameCombinedBagsMoneyFrame", frame, "SmallMoneyFrameTemplate");
MoneyFrame_SetType(money, "PLAYER");
do
	local left = ArtTexture(money, "BACKGROUND", "CoinLeft", true);
	left:SetPoint("LEFT", money, "LEFT");
	local right = ArtTexture(money, "BACKGROUND", "CoinRight", true);
	right:SetPoint("RIGHT", money, "RIGHT");
	local middle = ArtTexture(money, "BACKGROUND", "CoinCenter", false);
	middle:SetPoint("TOPLEFT", left, "TOPRIGHT");
	middle:SetPoint("BOTTOMRIGHT", right, "BOTTOMLEFT");
end

-- The backpack token tracker: watched currencies under the money.
local tokens = CreateFrame("Frame", nil, frame);
tokens:SetHeight(17);
tokens:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", 8, 8);
tokens:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -8, 8);
tokens.entries = {};

local function UpdateTokens()
	local shown = 0;
	local previous;
	for i = 1, (MAX_WATCHED_TOKENS or 3) do
		local name, count, _, icon = nil, nil, nil, nil;
		if ( GetBackpackCurrencyInfo ) then
			name, count, _, icon = GetBackpackCurrencyInfo(i);
		end
		local entry = tokens.entries[i];
		if ( name ) then
			if ( not entry ) then
				entry = CreateFrame("Frame", nil, tokens);
				entry:SetHeight(17);
				entry.icon = entry:CreateTexture(nil, "ARTWORK");
				entry.icon:SetWidth(12);
				entry.icon:SetHeight(12);
				entry.icon:SetPoint("RIGHT", entry, "RIGHT");
				entry.count = entry:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall");
				entry.count:SetPoint("RIGHT", entry.icon, "LEFT", -2, 0);
				entry:EnableMouse(true);
				entry:SetScript("OnEnter", function(self)
					GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
					GameTooltip:SetBackpackToken(self.index);
				end);
				entry:SetScript("OnLeave", function() GameTooltip:Hide(); end);
				tokens.entries[i] = entry;
			end
			entry.index = i;
			entry.icon:SetTexture(icon);
			entry.count:SetText(count > 99999 and "*" or count);
			entry:SetWidth(entry.count:GetStringWidth() + 16);
			entry:ClearAllPoints();
			if ( previous ) then
				entry:SetPoint("RIGHT", previous, "LEFT", -8, 0);
			else
				entry:SetPoint("RIGHT", tokens, "RIGHT", -4, 0);
			end
			entry:Show();
			previous = entry;
			shown = shown + 1;
		elseif ( entry ) then
			entry:Hide();
		end
	end
	if ( shown > 0 ) then tokens:Show(); else tokens:Hide(); end
	money:ClearAllPoints();
	if ( shown > 0 ) then
		money:SetPoint("BOTTOMRIGHT", tokens, "TOPRIGHT", 0, 3);
		money:SetPoint("BOTTOMLEFT", tokens, "TOPLEFT", 0, 3);
	else
		money:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", 8, 8);
		money:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -8, 8);
	end
	return shown > 0 and tokens:GetHeight() or 0;
end

-- ------------------------------------------------------------------ item buttons

-- One hidden holder per bag carries the bag ID the template's scripts read
-- (ContainerFrameItemButton_OnClick: self:GetParent():GetID()).
local holders = {};
for bag = 0, NUM_HELD do
	local holder = CreateFrame("Frame", "ContainerFrameCombinedBagsBag" .. bag, frame);
	holder:SetID(bag);
	holder:SetAllPoints(frame);
	holders[bag] = holder;
end

local buttons = {};       -- every button made, in layout order
local shownCount = 0;

local function SetShownSafe(region, shown)
	if ( shown ) then region:Show(); else region:Hide(); end
end

local function NewButton(index)
	local name = "ContainerFrameCombinedBagsItem" .. index;
	local button = CreateFrame("Button", name, holders[0], "ContainerFrameItemButtonTemplate");
	button.icon = _G[name .. "IconTexture"];
	button.questTexture = _G[name .. "IconQuestTexture"];
	button.cooldown = _G[name .. "Cooldown"];
	button.IconBorder = button:CreateTexture(nil, "OVERLAY");
	SetArt(button.IconBorder, "IconBorder");
	button.IconBorder:SetWidth(ITEM_SIZE);
	button.IconBorder:SetHeight(ITEM_SIZE);
	button.IconBorder:SetPoint("CENTER");
	button.IconBorder:Hide();
	button.JunkIcon = ArtTexture(button, "OVERLAY", "JunkCoin", true);
	button.JunkIcon:SetPoint("TOPLEFT", button, "TOPLEFT", 1, 0);
	button.JunkIcon:Hide();
	button.searchOverlay = button:CreateTexture(nil, "OVERLAY");
	button.searchOverlay:SetTexture(0, 0, 0, 0.8);
	button.searchOverlay:SetAllPoints(button);
	button.searchOverlay:Hide();
	buttons[index] = button;
	return button;
end

local searchText = "";

local function MatchesSearch(link)
	if ( searchText == "" ) then
		return true;
	end
	if ( not link ) then
		return true;             -- empty slots never dim (retail: info and info.isFiltered)
	end
	local name, _, _, _, _, itemType, itemSubType = GetItemInfo(link);
	for _, text in ipairs({ name, itemType, itemSubType }) do
		if ( text and strfind(strlower(text), searchText, 1, true) ) then
			return true;
		end
	end
	return false;
end

local function UpdateButton(button)
	local bag, slot = button.bag, button:GetID();
	local texture, count, locked, quality, readable = GetContainerItemInfo(bag, slot);
	local link = GetContainerItemLink(bag, slot);
	local sellPrice;
	if ( link ) then
		local _, _, itemQuality, _, _, _, _, _, _, _, price = GetItemInfo(link);
		quality = itemQuality or quality;
		sellPrice = price;
	end

	-- Forever shows bags-item-slot64 where a slot is empty.
	if ( texture ) then
		button.icon:SetTexture(texture);
		button.icon:SetTexCoord(0, 1, 0, 1);
	else
		SetArt(button.icon, "ItemSlot");
	end
	button.icon:Show();
	button.hasItem = texture and 1 or nil;
	button.readable = readable;
	SetItemButtonCount(button, count);
	SetItemButtonDesaturated(button, locked, 0.5, 0.5, 0.5);

	-- SetItemButtonQuality: a quality-coloured WhiteIconFrame from Uncommon up.
	if ( texture and quality and quality >= 2 and ITEM_QUALITY_COLORS[quality] ) then
		local color = ITEM_QUALITY_COLORS[quality];
		local r, g, b = GetWildforgedColor(link);		-- Wildforged gear has shades of its own
		button.IconBorder:SetVertexColor(r or color.r, g or color.g, b or color.b);
		button.IconBorder:Show();
	else
		button.IconBorder:Hide();
	end

	local isQuestItem, questId, isActive = GetContainerItemQuestInfo(bag, slot);
	if ( questId and not isActive ) then
		button.questTexture:SetTexture(TEXTURE_ITEM_QUEST_BANG);
		button.questTexture:Show();
	elseif ( questId or isQuestItem ) then
		button.questTexture:SetTexture(TEXTURE_ITEM_QUEST_BORDER);
		button.questTexture:Show();
	else
		button.questTexture:Hide();
	end

	-- UpdateJunkItem: the coin on grey items while a merchant is open.
	SetShownSafe(button.JunkIcon, texture and quality == 0 and sellPrice and sellPrice > 0
		and MerchantFrame and MerchantFrame:IsShown());

	if ( texture ) then
		ContainerFrame_UpdateCooldown(bag, button);
	else
		button.cooldown:Hide();
	end

	SetShownSafe(button.searchOverlay, not MatchesSearch(link));

	if ( GameTooltip:IsOwned(button) ) then
		if ( texture ) then
			ContainerFrameItemButton_OnEnter(button);
		else
			GameTooltip:Hide();
		end
	end
end

-- The grid: Forever's GridLayout BottomRightToTopLeft from the money box,
-- items ordered last bag first, each bag's slots last first.
local function Layout()
	local index = 0;
	for bag = NUM_HELD, 0, -1 do
		local size = GetContainerNumSlots(bag);
		for i = 1, size do
			index = index + 1;
			local button = buttons[index] or NewButton(index);
			button.bag = bag;
			button:SetID(size - i + 1);
			if ( button:GetParent() ~= holders[bag] ) then
				button:SetParent(holders[bag]);
			end
			local column = (index - 1) % COLUMNS;
			local row = math.floor((index - 1) / COLUMNS);
			button:ClearAllPoints();
			button:SetPoint("BOTTOMRIGHT", money, "TOPRIGHT",
				-column * (ITEM_SIZE + SPACING), 4 + row * (ITEM_SIZE + SPACING));
			button:Show();
		end
	end
	for i = index + 1, #buttons do
		buttons[i]:Hide();
	end
	shownCount = index;

	local extra = UpdateTokens() + money:GetHeight() + 12;
	local rows = math.max(1, math.ceil(index / COLUMNS));
	local height = rows * ITEM_SIZE + (rows - 1) * SPACING + PADDING_HEIGHT + extra;
	frame:SetHeight(height);
	LayoutBorder(frame:GetWidth(), height);
	-- Above the background and the item buttons' own level, under the frame art.
	border:SetFrameLevel(frame:GetFrameLevel() + 5);
	portraitFrame:SetFrameLevel(frame:GetFrameLevel() + 8);
	titleFrame:SetFrameLevel(frame:GetFrameLevel() + 8);
	close:SetFrameLevel(frame:GetFrameLevel() + 9);
	for bag = 0, NUM_HELD do
		holders[bag]:SetFrameLevel(frame:GetFrameLevel() + 1);
	end
end

local function UpdateItems()
	for i = 1, shownCount do
		UpdateButton(buttons[i]);
	end
end

search:SetScript("OnTextChanged", function(self)
	local text = self:GetText();
	SetShownSafe(instructions, text == "" and not self.hasFocus);
	SetShownSafe(clearButton, text ~= "");
	searchText = strlower(text);
	UpdateItems();
end);
search:SetScript("OnEditFocusGained", function(self)
	self.hasFocus = true;
	instructions:Hide();
	searchIcon:SetVertexColor(1.0, 1.0, 1.0);
end);
search:SetScript("OnEditFocusLost", function(self)
	self.hasFocus = nil;
	SetShownSafe(instructions, self:GetText() == "");
	searchIcon:SetVertexColor(0.6, 0.6, 0.6);
end);
search:SetScript("OnEscapePressed", function(self) self:ClearFocus(); end);
search:SetScript("OnEnterPressed", function(self) self:ClearFocus(); end);

-- ------------------------------------------------------------------ placement

-- UpdateContainerFrameAnchors: bottom right above the action bars, shrunk to
-- fit the screen (down to CONTAINER_SCALE); other open bags (bank bags) move
-- to its left.
local function Place()
	local xOffset = CONTAINER_OFFSET_X or 0;
	local yOffset = CONTAINER_OFFSET_Y or 70;
	local available = UIParent:GetHeight() - yOffset;
	local scale = 1;
	if ( frame:GetHeight() > available ) then
		scale = math.max(CONTAINER_SCALE_MIN, available / frame:GetHeight());
	end
	frame:SetScale(scale);
	frame:ClearAllPoints();
	frame:SetPoint("BOTTOMRIGHT", UIParent, "BOTTOMRIGHT", -xOffset / scale, yOffset / scale);
end

if ( updateContainerFrameAnchors ) then
	hooksecurefunc("updateContainerFrameAnchors", function()
		if ( not frame:IsShown() ) then
			return;
		end
		Place();
		local shift = frame:GetWidth() * frame:GetScale() + (CONTAINER_SPACING or 0) + 8;
		for _, name in ipairs(ContainerFrame1.bags or {}) do
			local bagFrame = _G[name];
			local point, relativeTo, relativePoint, x, y = bagFrame:GetPoint(1);
			if ( relativeTo == bagFrame:GetParent() or relativeTo == UIParent ) then
				bagFrame:ClearAllPoints();
				bagFrame:SetPoint(point, relativeTo, relativePoint, x - shift / bagFrame:GetEffectiveScale() * UIParent:GetEffectiveScale(), y);
			end
		end
	end);
end

-- ------------------------------------------------------------------ events

local dirty = false;
local updater = CreateFrame("Frame");
updater:Hide();
updater:SetScript("OnUpdate", function(self)
	self:Hide();
	if ( dirty and frame:IsShown() ) then
		dirty = false;
		Layout();
		UpdateItems();
		Place();
	end
end);

local function MarkDirty()
	dirty = true;
	updater:Show();
end

local function SetBagButtonsChecked(checked)
	if ( MainMenuBarBackpackButton ) then
		MainMenuBarBackpackButton:SetChecked(checked);
	end
	for i = 0, NUM_HELD - 1 do
		local slot = _G["CharacterBag" .. i .. "Slot"];
		if ( slot ) then
			slot:SetChecked(checked);
		end
	end
end

local SHOWN_EVENTS = {
	"BAG_UPDATE", "ITEM_LOCK_CHANGED", "BAG_UPDATE_COOLDOWN", "UNIT_INVENTORY_CHANGED",
	"QUEST_ACCEPTED", "UNIT_QUEST_LOG_CHANGED", "MERCHANT_SHOW", "MERCHANT_CLOSED",
	"CURRENCY_DISPLAY_UPDATE",
};

frame:SetScript("OnShow", function(self)
	for _, event in ipairs(SHOWN_EVENTS) do
		self:RegisterEvent(event);
	end
	SetPortraitToTexture(portrait, "Interface\\Icons\\INV_Misc_Bag_08");
	Layout();
	UpdateItems();
	Place();
	-- Toplevel frames are raised on show only if they overlap something, and
	-- the first show comes before Place: raise again now that it has a spot,
	-- or it stays under the minimap buttons (MEDIUM, above level 1).
	self:Raise();
	if ( updateContainerFrameAnchors ) then
		updateContainerFrameAnchors();
	end
	MoneyFrame_UpdateMoney(money);
	SetBagButtonsChecked(1);
	PlaySound("igBackPackOpen");
end);

frame:SetScript("OnHide", function(self)
	for _, event in ipairs(SHOWN_EVENTS) do
		self:UnregisterEvent(event);
	end
	search:ClearFocus();
	local owner = GameTooltip:GetOwner();
	if ( owner and not owner:IsVisible() ) then
		GameTooltip:Hide();
	end
	SetBagButtonsChecked(nil);
	if ( updateContainerFrameAnchors ) then
		updateContainerFrameAnchors();
	end
	PlaySound("igBackPackClose");
end);

frame:SetScript("OnEvent", function(self, event, arg1, arg2)
	if ( event == "ITEM_LOCK_CHANGED" ) then
		if ( IsHeldBag(arg1) and arg2 ) then
			for i = 1, shownCount do
				local button = buttons[i];
				if ( button.bag == arg1 and button:GetID() == arg2 ) then
					local _, _, locked = GetContainerItemInfo(arg1, arg2);
					SetItemButtonDesaturated(button, locked, 0.5, 0.5, 0.5);
				end
			end
		end
	elseif ( event == "BAG_UPDATE_COOLDOWN" ) then
		for i = 1, shownCount do
			local button = buttons[i];
			if ( button.hasItem ) then
				ContainerFrame_UpdateCooldown(button.bag, button);
			end
		end
	elseif ( event == "BAG_UPDATE" and not IsHeldBag(arg1) ) then
		return;
	elseif ( event == "UNIT_INVENTORY_CHANGED" and arg1 ~= "player" ) then
		return;
	else
		MarkDirty();
	end
end);

-- ------------------------------------------------------------------ Clean Up

local CLASS_ORDER;            -- localized item class -> sort rank
local SUBCLASS_ORDER = {};    -- localized class .. "\0" .. subclass -> rank
local CLASS_INDEX = {};       -- localized class -> GetAuctionItemClasses index

-- GetAuctionItemClasses (3.3.5): 1 Weapon, 2 Armor, 3 Container, 4 Consumable,
-- 5 Glyph, 6 Trade Goods, 7 Projectile, 8 Quiver, 9 Recipe, 10 Gem,
-- 11 Miscellaneous, 12 Quest. Clean Up order: consumables and quest items,
-- then gear, then the rest; anything not listed (Reagent, Key) after them.
local CLASS_RANKS = { [4] = 1, [12] = 2, [1] = 3, [2] = 4, [3] = 5, [10] = 6, [5] = 7,
	[9] = 8, [6] = 9, [7] = 10, [8] = 11, [11] = 12 };

local function BuildClassOrder()
	CLASS_ORDER = {};
	local classes = { GetAuctionItemClasses() };
	for index, class in ipairs(classes) do
		CLASS_ORDER[class] = CLASS_RANKS[index] or 20;
		CLASS_INDEX[class] = index;
		local subclasses = { GetAuctionItemSubClasses(index) };
		for subIndex, subclass in ipairs(subclasses) do
			SUBCLASS_ORDER[class .. "\0" .. subclass] = subIndex;
		end
	end
end

local function ItemCategory(item)
	if ( item.quality == 0 ) then
		return "junk";
	end
	local index = CLASS_INDEX[item.class];
	if ( index == 12 or item.quest ) then
		return "quest";
	elseif ( index == 1 or index == 2 ) then
		return "equipment";
	elseif ( index == 4 ) then
		return "consumables";
	elseif ( index == 6 or index == 9 or index == 10 ) then
		return "profession";
	end
	return nil;
end

local function SortBefore(a, b)
	local junkA, junkB = a.quality == 0, b.quality == 0;
	if ( junkA ~= junkB ) then
		return junkB;
	end
	local classA, classB = CLASS_ORDER[a.class] or 30, CLASS_ORDER[b.class] or 30;
	if ( classA ~= classB ) then
		return classA < classB;
	end
	local subA = SUBCLASS_ORDER[(a.class or "") .. "\0" .. (a.subclass or "")] or 99;
	local subB = SUBCLASS_ORDER[(b.class or "") .. "\0" .. (b.subclass or "")] or 99;
	if ( subA ~= subB ) then
		return subA < subB;
	end
	if ( a.equipLoc ~= b.equipLoc ) then
		return a.equipLoc < b.equipLoc;
	end
	if ( a.quality ~= b.quality ) then
		return a.quality > b.quality;
	end
	if ( a.level ~= b.level ) then
		return a.level > b.level;
	end
	if ( a.name ~= b.name ) then
		return a.name < b.name;
	end
	if ( a.id ~= b.id ) then
		return a.id < b.id;
	end
	if ( a.count ~= b.count ) then
		return a.count > b.count;
	end
	return a.link < b.link;
end

local function BagFamily(bag)
	if ( bag == 0 ) then
		return 0;
	end
	local _, family = GetContainerNumFreeSlots(bag);
	return family or 0;
end

local function Fits(item, family)
	if ( not item or family == 0 ) then
		return true;
	end
	return item.family and bit.band(item.family, family) ~= 0;
end

local function ReadSlot(bag, slot)
	local link = GetContainerItemLink(bag, slot);
	if ( not link ) then
		return nil;
	end
	local _, count, locked = GetContainerItemInfo(bag, slot);
	local name, _, quality, level, _, class, subclass, maxStack, equipLoc = GetItemInfo(link);
	local isQuestItem, questId = GetContainerItemQuestInfo(bag, slot);
	local item = {
		link = link, count = count or 1, locked = locked,
		id = tonumber(strmatch(link, "item:(%d+)")) or 0,
		name = name or link, quality = quality or 1, level = level or 0,
		class = class, subclass = subclass, maxStack = maxStack or 1,
		equipLoc = equipLoc or "", quest = isQuestItem or questId,
	};
	item.key = item.link .. "#" .. item.count;
	-- A bag can never go into a special bag, whatever its own family says.
	item.family = (CLASS_INDEX[class] == 3) and 0 or (GetItemFamily(link) or 0);
	return item;
end

local sorter = CreateFrame("Frame");
sorter:Hide();
local sort = nil;             -- the running Clean Up

local function SortSlots()
	local slots = {};
	local ignore = CharSettings().ignore;
	for bag = NUM_HELD, 0, -1 do
		if ( not ignore[bag] ) then
			local size = GetContainerNumSlots(bag);
			local family = BagFamily(bag);
			for slot = size, 1, -1 do
				tinsert(slots, { bag = bag, slot = slot, family = family, id = bag * 100 + slot });
			end
		end
	end
	return slots;
end

local function AnyLocked(slots)
	for _, s in ipairs(slots) do
		local _, _, locked = GetContainerItemInfo(s.bag, s.slot);
		if ( locked ) then
			return true;
		end
	end
	return false;
end

local function Move(from, to)
	PickupContainerItem(from.bag, from.slot);
	if ( CursorHasItem() ) then
		PickupContainerItem(to.bag, to.slot);
	end
	if ( CursorHasItem() ) then
		ClearCursor();
	end
end

-- Merge round: pair the fullest partial stack of each item with the emptiest.
local function MergeRound(slots)
	local partial = {};
	for _, s in ipairs(slots) do
		local item = ReadSlot(s.bag, s.slot);
		if ( item and not item.locked and item.maxStack > 1 and item.count < item.maxStack ) then
			partial[item.id] = partial[item.id] or {};
			tinsert(partial[item.id], { slot = s, count = item.count });
		end
	end
	local moves = 0;
	for _, list in pairs(partial) do
		if ( #list > 1 ) then
			table.sort(list, function(a, b)
				if ( a.count ~= b.count ) then return a.count > b.count; end
				return a.slot.id > b.slot.id;
			end);
			local i, j = 1, #list;
			while ( i < j ) do
				Move(list[j].slot, list[i].slot);
				moves = moves + 1;
				i, j = i + 1, j - 1;
			end
		end
	end
	return moves;
end

-- Where everything goes: special bags take what fits them, assigned bags
-- their categories, then every other item in order from the last bag's last
-- slot back to the backpack.
local function PlanTargets(slots)
	local items = {};
	for _, s in ipairs(slots) do
		local item = ReadSlot(s.bag, s.slot);
		if ( item ) then
			if ( item.locked ) then
				return nil;
			end
			item.category = ItemCategory(item);
			tinsert(items, item);
		end
	end
	table.sort(items, SortBefore);

	local want = {};
	local placed = {};
	local free = {};
	for _, s in ipairs(slots) do
		free[s] = true;
	end
	local function Fill(filter)
		for _, s in ipairs(slots) do
			if ( free[s] and filter(s) ) then
				for _, item in ipairs(items) do
					if ( not placed[item] and Fits(item, s.family) and filter(s, item) ) then
						want[s.id] = item.key;
						placed[item] = true;
						free[s] = nil;
						break;
					end
				end
			end
		end
	end
	local assign = CharSettings().assign;
	-- Special bags first, with only what fits them.
	Fill(function(s, item) return s.family ~= 0; end);
	-- Assigned bags with their categories.
	Fill(function(s, item)
		if ( s.family ~= 0 ) then return false; end
		if ( not item ) then return true; end
		return item.category and assign[item.category] == s.bag;
	end);
	-- Everything else into unassigned general bags, then what is left anywhere.
	local assignedBag = {};
	for _, bag in pairs(assign) do
		assignedBag[bag] = true;
	end
	Fill(function(s) return s.family == 0 and not assignedBag[s.bag]; end);
	Fill(function(s) return s.family == 0; end);
	for _, item in ipairs(items) do
		if ( not placed[item] ) then
			return nil;          -- no consistent layout (should not happen)
		end
	end
	return want;
end

-- Swap round: every slot not yet right pulls its item from a slot holding it,
-- no slot used twice, so the swaps of a round never touch each other.
local function SwapRound(slots, want)
	local current = {};
	local byId = {};
	for _, s in ipairs(slots) do
		local item = ReadSlot(s.bag, s.slot);
		current[s.id] = item;
		byId[s.id] = s;
	end
	local used = {};
	local moves = 0;
	for _, t in ipairs(slots) do
		local wanted = want[t.id];
		local have = current[t.id];
		if ( wanted and not used[t.id] and (not have or have.key ~= wanted) ) then
			for _, s in ipairs(slots) do
				local source = current[s.id];
				if ( s.id ~= t.id and not used[s.id] and source and source.key == wanted
						and want[s.id] ~= source.key and Fits(have, s.family) ) then
					Move(s, t);
					used[s.id], used[t.id] = true, true;
					moves = moves + 1;
					break;
				end
			end
		end
	end
	return moves;
end

local MAX_ROUNDS = 60;
local ROUND_TIMEOUT = 3;

sorter:SetScript("OnUpdate", function(self, elapsed)
	sort.wait = sort.wait + elapsed;
	if ( sort.wait < 0.05 or (AnyLocked(sort.slots) and sort.wait < ROUND_TIMEOUT) ) then
		return;
	end
	sort.wait = 0;
	sort.rounds = sort.rounds + 1;
	if ( sort.rounds > MAX_ROUNDS ) then
		self:Hide();
		sort = nil;
		return;
	end
	if ( sort.phase == "merge" ) then
		if ( MergeRound(sort.slots) > 0 ) then
			return;
		end
		sort.phase = "swap";
		sort.want = PlanTargets(sort.slots);
		if ( not sort.want ) then
			self:Hide();
			sort = nil;
			return;
		end
	end
	if ( SwapRound(sort.slots, sort.want) == 0 ) then
		self:Hide();
		sort = nil;
	end
end);

-- C_Container.SortBags for the 3.3.5 client.
function CenturionSortBags()
	if ( sort or CursorHasItem() ) then
		return;
	end
	if ( not CLASS_ORDER ) then
		BuildClassOrder();
	end
	local slots = SortSlots();
	sort = { slots = slots, phase = "merge", rounds = 0, wait = 1 };
	sorter:Show();
end

-- ------------------------------------------------------------------ bag functions

local Original = {
	ToggleBackpack = ToggleBackpack, ToggleBag = ToggleBag, OpenBag = OpenBag,
	CloseBag = CloseBag, OpenBackpack = OpenBackpack, CloseBackpack = CloseBackpack,
	IsBagOpen = IsBagOpen, OpenAllBags = OpenAllBags,
};

local function ShowCombined()
	if ( not frame:IsShown() ) then
		frame:Show();
	end
end

local function CanOpen()
	if ( CanOpenPanels and not CanOpenPanels() ) then
		if ( UnitIsDead("player") and NotWhileDeadError ) then
			NotWhileDeadError();
		end
		return false;
	end
	return true;
end

function ToggleBackpack()
	if ( not IsCombined() ) then
		return Original.ToggleBackpack();
	end
	if ( IsOptionFrameOpen() ) then
		return;
	end
	if ( frame:IsShown() ) then
		frame:Hide();
	else
		ShowCombined();
	end
end

function ToggleBag(id)
	if ( not IsCombined() or not IsHeldBag(id) ) then
		return Original.ToggleBag(id);
	end
	if ( IsOptionFrameOpen() ) then
		return;
	end
	if ( id == 0 or GetContainerNumSlots(id) > 0 ) then
		ToggleBackpack();
	end
end

function OpenBag(id)
	if ( not IsCombined() or not IsHeldBag(id) ) then
		return Original.OpenBag(id);
	end
	if ( CanOpen() ) then
		ShowCombined();
	end
end

function CloseBag(id)
	if ( not IsCombined() or not IsHeldBag(id) ) then
		return Original.CloseBag(id);
	end
	if ( id == 0 ) then
		frame:Hide();
	end
end

-- Merchants and mail open the backpack and close it again only if they opened it.
function OpenBackpack()
	if ( not IsCombined() ) then
		return Original.OpenBackpack();
	end
	if ( not CanOpen() ) then
		return;
	end
	if ( frame:IsShown() ) then
		frame.backpackWasOpen = 1;
		return 1;
	end
	frame.backpackWasOpen = nil;
	ShowCombined();
	return nil;
end

function CloseBackpack()
	if ( not IsCombined() ) then
		return Original.CloseBackpack();
	end
	if ( frame:IsShown() and not frame.backpackWasOpen ) then
		frame:Hide();
	end
end

function IsBagOpen(id)
	if ( not IsCombined() or not IsHeldBag(id) ) then
		return Original.IsBagOpen(id);
	end
	return frame:IsShown() and 1 or nil;
end

function OpenAllBags(forceOpen)
	if ( not IsCombined() ) then
		return Original.OpenAllBags(forceOpen);
	end
	if ( not UIParent:IsShown() ) then
		return;
	end
	local bank = BankFrame and BankFrame:IsShown();
	if ( frame:IsShown() and not forceOpen ) then
		frame:Hide();
		if ( bank ) then
			for bag = NUM_HELD + 1, NUM_HELD + (NUM_BANKBAGSLOTS or 7) do
				Original.CloseBag(bag);
			end
		end
		return;
	end
	if ( not CanOpen() ) then
		return;
	end
	ShowCombined();
	if ( bank ) then
		for bag = NUM_HELD + 1, NUM_HELD + (NUM_BANKBAGSLOTS or 7) do
			Original.OpenBag(bag);
		end
	end
end

-- Switching modes reopens whatever was open in the new form.
function SetCombined(combined)
	local wasOpen = frame:IsShown();
	for bag = 0, NUM_HELD do
		if ( Original.IsBagOpen(bag) ) then
			wasOpen = true;
		end
	end
	frame:Hide();
	for bag = 0, NUM_HELD do
		Original.CloseBag(bag);
	end
	if ( type(CENTURION_COMBINED_BAGS) ~= "table" ) then
		CENTURION_COMBINED_BAGS = {};
	end
	CENTURION_COMBINED_BAGS.separate = (not combined) or nil;
	if ( wasOpen ) then
		OpenAllBags(true);
	end
end

if ( BackpackTokenFrame_Update ) then
	hooksecurefunc("BackpackTokenFrame_Update", MarkDirty);
end

-- ------------------------------------------------------------------ separate bags

-- Forever keeps the Clean Up button on the backpack and the settings menu on
-- every bag's portrait when bags are separate.
-- On the 3.3.5 backpack it sits in the gap between the title bar and the
-- first row: flush with the grid's right edge (items end 12 px in), under
-- the close button, square so Forever's icon keeps its shape.
local backpackSort = MakeSortButton("ContainerFrameBackpackSortButton", UIParent, 20, 20);
backpackSort:Hide();

hooksecurefunc("ContainerFrame_GenerateFrame", function(containerFrame, size, id)
	if ( id == 0 ) then
		backpackSort:SetParent(containerFrame);
		backpackSort:ClearAllPoints();
		backpackSort:SetPoint("TOPRIGHT", containerFrame, "TOPRIGHT", -12, -28);
		backpackSort:SetFrameLevel(containerFrame:GetFrameLevel() + 5);
		backpackSort:Show();
	elseif ( backpackSort:GetParent() == containerFrame ) then
		backpackSort:Hide();
	end
end);

for i = 1, (NUM_CONTAINER_FRAMES or 13) do
	local button = _G["ContainerFrame" .. i .. "PortraitButton"];
	if ( button ) then
		button:HookScript("OnClick", function(self)
			local bag = self:GetParent():GetID();
			if ( IsHeldBag(bag) ) then
				OpenMenu(self, bag);
			end
		end);
		button:HookScript("OnEnter", function(self)
			local bag = self:GetParent():GetID();
			if ( IsHeldBag(bag) and GameTooltip:IsOwned(self) ) then
				local filters = AssignedFilters(bag);
				if ( filters ) then
					GameTooltip:AddLine(format(BAG_FILTER_ASSIGNED_TO, filters), NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
				end
				GameTooltip:AddLine(CLICK_BAG_SETTINGS);
				GameTooltip:Show();
			end
		end);
	end
end

-- Bag bar tooltips name what each bag is assigned to.
for i = 0, NUM_HELD - 1 do
	local slot = _G["CharacterBag" .. i .. "Slot"];
	if ( slot ) then
		slot:HookScript("OnEnter", function(self)
			local filters = AssignedFilters(i + 1);
			if ( filters and GameTooltip:IsOwned(self) ) then
				GameTooltip:AddLine(format(BAG_FILTER_ASSIGNED_TO, filters), NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
				GameTooltip:Show();
			end
		end);
	end
end
