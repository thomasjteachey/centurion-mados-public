-- CENTURION: Cooldown Viewer, the "Cooldown Settings" window.
--
-- Opened from Edit Mode ("Advanced Cooldown Settings"), from Interface > Centurion > Cooldown
-- Manager, with the key binding "Toggle Cooldown Settings" or with /cdm.
--
--   tabs (right edge)   Spells, Buffs, Group Buffs
--   top                 a search box and the Options menu (Show Unlearned, Reset to Default)
--   middle              one section per category, each a grid of 38 px icons, seven to a row;
--                       Tracked Bars lists its buffs as rows
--   bottom              the layout drop-down and Revert
--
-- Drag an icon to another place or section to reorder it or change its category; right-click it
-- for the same choices and for its alerts. Changes show on the HUD at once and are saved when the
-- window closes; Revert goes back to the last save.

local M = CenturionCooldownViewer;
local Data, Layouts, Alerts, GroupBuffs = M.Data, M.Layouts, M.Alerts, M.GroupBuffs;
local Category = Enum.CooldownViewerCategory;
local AlertType = Enum.CooldownViewerAlertType;
local Status = Enum.CooldownLayoutStatus;
local AlertStatus = Enum.CooldownViewerAddAlertStatus;

local WIDTH, HEIGHT = 399, 609;
local ICON, PAD, PER_ROW = 38, 8, 7;
local ROW_WIDTH = 317;
local GRID_WIDTH = PER_ROW * ICON + (PER_ROW - 1) * PAD;
local QUESTION_MARK = "Interface\\Icons\\INV_Misc_QuestionMark";

local TABS = {
	{ key = "spells", name = "Spells", icon = "Interface\\Icons\\INV_Misc_Book_09",
		sections = { Category.Essential, Category.Utility, Category.HiddenActive, Category.EquipSlotEssential } },
	{ key = "buffs", name = "Buffs", icon = "Interface\\Icons\\Spell_Holy_WordFortitude",
		sections = { Category.TrackedBuff, Category.TrackedBar, Category.HiddenPassive, Category.EquipSlotTracked } },
	{ key = "group", name = "Group Buffs", icon = "Interface\\Icons\\Spell_Holy_PrayerOfFortitude",
		sections = { "groupShown", "groupHidden" } },
};
local SECTION_NAMES = { groupShown = "Group Frame Buffs", groupHidden = "Not Displayed" };

local function SetShown(region, shown)
	if ( shown ) then
		region:Show();
	else
		region:Hide();
	end
end

local function Complain(text)
	if ( text and UIErrorsFrame ) then
		UIErrorsFrame:AddMessage(text, 1.0, 0.1, 0.1, 1.0);
	end
end

local function Announce(text)
	if ( DEFAULT_CHAT_FRAME ) then
		DEFAULT_CHAT_FRAME:AddMessage(text, 1.0, 0.82, 0.0);
	end
end

local function Report(status)
	if ( status and status ~= Status.Success ) then
		Complain(M.STATUS_TEXT[status] or "That cannot be done.");
		return false;
	end
	return true;
end

-- ====================================================================
-- the window
-- ====================================================================

local frame = CreateFrame("Frame", "CooldownViewerSettings", UIParent);
frame:SetSize(WIDTH, HEIGHT);
frame:SetPoint("LEFT", UIParent, "LEFT", 40, 40);   -- clear of the viewers in the middle of the screen
frame:SetFrameStrata("HIGH");
frame:SetToplevel(true);
frame:EnableMouse(true);
frame:SetMovable(true);
frame:SetClampedToScreen(true);
frame:RegisterForDrag("LeftButton");
frame:SetScript("OnDragStart", frame.StartMoving);
frame:SetScript("OnDragStop", frame.StopMovingOrSizing);
frame:SetBackdrop({
	bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background-Dark",
	edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
	tile = true, tileSize = 32, edgeSize = 32,
	insets = { left = 11, right = 12, top = 12, bottom = 11 },
});
frame:Hide();
tinsert(UISpecialFrames, "CooldownViewerSettings");

local header = frame:CreateTexture(nil, "ARTWORK");
header:SetTexture("Interface\\DialogFrame\\UI-DialogBox-Header");
header:SetSize(300, 64);
header:SetPoint("TOP", frame, "TOP", 0, 12);
local title = frame:CreateFontString(nil, "OVERLAY", "GameFontNormal");
title:SetPoint("TOP", header, "TOP", 0, -14);
title:SetText("Cooldown Settings");

local close = CreateFrame("Button", nil, frame, "UIPanelCloseButton");
close:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -4, -4);

frame.tab = "spells";
frame.search = "";

-- ---------------- search and options ----------------

local search = CreateFrame("EditBox", "CooldownViewerSettingsSearchBox", frame, "InputBoxTemplate");
search:SetSize(170, 20);
search:SetPoint("TOPLEFT", frame, "TOPLEFT", 30, -36);
search:SetAutoFocus(false);
search:SetMaxLetters(40);
local searchHint = search:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall");
searchHint:SetPoint("LEFT", search, "LEFT", 2, 0);
searchHint:SetText("Enter search text");
search:SetScript("OnEscapePressed", function(self)
	self:SetText("");
	self:ClearFocus();
end);
search:SetScript("OnEnterPressed", function(self)
	self:ClearFocus();
end);

local optionsButton = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate");
optionsButton:SetSize(90, 22);
optionsButton:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -28, -35);
optionsButton:SetText("Options");
local menuFrame = CreateFrame("Frame", "CooldownViewerSettingsMenu", UIParent, "UIDropDownMenuTemplate");

-- ---------------- the scrolling list ----------------

local scroll = CreateFrame("ScrollFrame", "CooldownViewerSettingsScroll", frame, "UIPanelScrollFrameTemplate");
scroll:SetPoint("TOPLEFT", frame, "TOPLEFT", 26, -64);
scroll:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -42, 52);
local content = CreateFrame("Frame", nil, scroll);
content:SetSize(GRID_WIDTH + 6, 10);
scroll:SetScrollChild(content);

local marker = content:CreateTexture(nil, "OVERLAY");
marker:SetTexture(1.0, 0.82, 0.1, 0.95);
marker:Hide();

-- ---------------- bottom row ----------------

local layoutDropDown = CreateFrame("Frame", "CooldownViewerSettingsLayoutDropDown", frame, "UIDropDownMenuTemplate");
layoutDropDown:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", 6, 14);
UIDropDownMenu_SetWidth(layoutDropDown, 150);

local revert = CreateFrame("Button", "CooldownViewerSettingsRevertButton", frame, "UIPanelButtonTemplate");
revert:SetSize(164, 22);
revert:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -22, 20);
revert:SetText("Revert");
revert:SetScript("OnEnter", function(self)
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	GameTooltip:SetText("Undo every change made since the layout was last saved.", nil, nil, nil, nil, 1);
	GameTooltip:Show();
end);
revert:SetScript("OnLeave", function() GameTooltip:Hide(); end);

-- ====================================================================
-- entries: one icon (or bar row) of the list
-- ====================================================================

local entries, usedEntries = {}, 0;
local sections, usedSections = {}, 0;
local drag = {};          -- id / spellID of what is being dragged, and where it would land
local Refresh;            -- below

local function EntryTooltip(self)
	if ( drag.entry ) then
		return;
	end
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	if ( self.empty ) then
		GameTooltip:SetText("Empty Slot");
		GameTooltip:Show();
		return;
	end
	if ( self.inventorySlot ) then
		if ( not GameTooltip:SetInventoryItem("player", self.inventorySlot) ) then
			GameTooltip:SetText(self.label or "Empty Slot");
		end
	elseif ( self.tooltipSpell ) then
		GameTooltip:SetHyperlink("spell:"..self.tooltipSpell);
	end
	if ( self.label and self.label ~= GameTooltipTextLeft1:GetText() ) then
		GameTooltip:AddLine(self.label, 1, 0.82, 0);
	end
	if ( self.unlearned ) then
		GameTooltip:AddLine("Not learned", 1, 0.3, 0.3);
	end
	if ( self.id ) then
		for _, alert in ipairs(Alerts:Get(self.id)) do
			GameTooltip:AddLine(Alerts:Describe(alert), 0.6, 0.8, 1);
		end
	elseif ( self.spellID and GroupBuffs:GetAlert(self.spellID) ) then
		local visual = M.VISUAL_BY_KEY[GroupBuffs:GetAlert(self.spellID)];
		GameTooltip:AddLine("Visual: "..(visual and visual.name or "?"), 0.6, 0.8, 1);
	end
	GameTooltip:AddLine("Drag to move. Right-click for more.", 0.5, 0.5, 0.5);
	GameTooltip:Show();
end

local function MakeEntry()
	local entry = CreateFrame("Button", nil, content);
	entry:SetSize(ICON, ICON);
	entry.icon = entry:CreateTexture(nil, "BACKGROUND");
	entry.icon:SetSize(ICON - 4, ICON - 4);
	entry.icon:SetPoint("LEFT", entry, "LEFT", 2, 0);
	entry.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93);
	entry.border = entry:CreateTexture(nil, "ARTWORK");
	entry.border:SetSize(ICON + 6, ICON + 6);
	entry.border:SetPoint("CENTER", entry.icon, "CENTER", 0, 0);
	M.SetArt(entry.border, "IconBorder");
	entry.emptyArt = entry:CreateTexture(nil, "BORDER");
	entry.emptyArt:SetAllPoints(entry.icon);
	if ( not M.SetArt(entry.emptyArt, "SlotEmpty") ) then
		entry.emptyArt:SetTexture(0, 0, 0, 0.4);
	end
	entry.bell = entry:CreateTexture(nil, "OVERLAY");
	entry.bell:SetSize(12, 12);
	entry.bell:SetPoint("TOPRIGHT", entry.icon, "TOPRIGHT", 1, 1);
	if ( not M.SetArt(entry.bell, "AlertMark") ) then
		entry.bell:SetTexture(1.0, 0.82, 0.1, 1);
	end
	-- only the Tracked Bars rows use these
	entry.barBack = entry:CreateTexture(nil, "BORDER");
	entry.barBack:SetPoint("LEFT", entry.icon, "RIGHT", 6, 0);
	entry.barBack:SetSize(ROW_WIDTH - ICON - 8, 20);
	if ( not M.SetArt(entry.barBack, "BarFill") ) then
		entry.barBack:SetTexture(1, 1, 1, 1);
	end
	entry.barBack:SetVertexColor(0.55, 0.28, 0.14);
	entry.barName = entry:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
	entry.barName:SetPoint("LEFT", entry.barBack, "LEFT", 6, 0);
	entry.barName:SetPoint("RIGHT", entry.barBack, "RIGHT", -6, 0);
	entry.barName:SetJustifyH("LEFT");
	entry.highlight = entry:CreateTexture(nil, "HIGHLIGHT");
	entry.highlight:SetAllPoints(entry.icon);
	entry.highlight:SetTexture(1, 1, 1, 0.18);
	entry:RegisterForClicks("LeftButtonUp", "RightButtonUp");
	entry:RegisterForDrag("LeftButton");
	entry:SetScript("OnEnter", EntryTooltip);
	entry:SetScript("OnLeave", function() GameTooltip:Hide(); end);
	return entry;
end

local function AcquireEntry()
	usedEntries = usedEntries + 1;
	local entry = entries[usedEntries];
	if ( not entry ) then
		entry = MakeEntry();
		entries[usedEntries] = entry;
	end
	entry.id, entry.spellID, entry.category, entry.empty, entry.unlearned = nil, nil, nil, nil, nil;
	entry.inventorySlot, entry.tooltipSpell, entry.label, entry.nextKey = nil, nil, nil, nil;
	entry:SetAlpha(1);
	entry:Show();
	return entry;
end

local function AcquireSection()
	usedSections = usedSections + 1;
	local section = sections[usedSections];
	if ( not section ) then
		section = CreateFrame("Frame", nil, content);
		section.title = section:CreateFontString(nil, "ARTWORK", "GameFontNormal");
		section.title:SetPoint("TOPLEFT", section, "TOPLEFT", 0, 0);
		section.line = section:CreateTexture(nil, "ARTWORK");
		section.line:SetTexture(1, 0.82, 0, 0.25);
		section.line:SetHeight(1);
		section.line:SetPoint("TOPLEFT", section.title, "BOTTOMLEFT", 0, -3);
		section.line:SetPoint("RIGHT", section, "RIGHT", 0, 0);
		sections[usedSections] = section;
	end
	section:Show();
	return section;
end

-- the key an entry is moved by: a cooldown id, or a group buff's spell id
local function EntryKey(entry)
	return entry.id or entry.spellID;
end

-- ====================================================================
-- context menus
-- ====================================================================

local alertDialog;   -- below

local function MoveTo(id, category)
	Report(Data:SetCategory(id, category));
end

local function CooldownMenu(entry)
	local item = Data:GetItem(entry.id);
	if ( not item ) then
		return;
	end
	local id = entry.id;
	local menu = { { text = entry.label or "", isTitle = true, notCheckable = true } };
	local targets = item.kind == "active" and { Category.Essential, Category.Utility }
		or { Category.TrackedBuff, Category.TrackedBar };
	for _, category in ipairs(targets) do
		if ( category ~= item.category ) then
			table.insert(menu, { text = string.format("Assign to %s", M.CATEGORY_NAMES[category]), notCheckable = true,
				func = function() MoveTo(id, category); end });
		end
	end
	local hidden = item.kind == "active" and Category.HiddenActive or Category.HiddenPassive;
	if ( item.category ~= hidden and item.category ~= Category.EquipSlotEssential and item.category ~= Category.EquipSlotTracked ) then
		table.insert(menu, { text = "Remove from Bar", notCheckable = true, func = function() MoveTo(id, hidden); end });
	end
	local alerts = Alerts:Get(id);
	table.insert(menu, { text = string.format("Add Alert (%d/%d)", #alerts, M.MAX_ALERTS), notCheckable = true,
		disabled = #alerts >= M.MAX_ALERTS or #Alerts:ValidEvents(id) == 0,
		func = function() alertDialog:Open(id, nil); end });
	for index, alert in ipairs(alerts) do
		table.insert(menu, { text = Alerts:Describe(alert), notCheckable = true, hasArrow = true, menuList = {
			{ text = "Edit Alert", notCheckable = true, func = function() alertDialog:Open(id, index); CloseDropDownMenus(); end },
			{ text = "Play Sample", notCheckable = true, func = function()
				if ( alert.type == AlertType.Sound ) then
					Alerts:PlaySound(alert.payload);
				else
					M.PlayVisual(entry, alert.payload);
				end
			end },
			{ text = "Delete Alert", notCheckable = true, func = function() Alerts:Remove(id, index); CloseDropDownMenus(); end },
		} });
	end
	if ( #alerts > 0 ) then
		table.insert(menu, { text = "Clear all Alerts", notCheckable = true, func = function() Alerts:ClearAll(id); end });
	end
	table.insert(menu, { text = CANCEL or "Cancel", notCheckable = true });
	EasyMenu(menu, menuFrame, "cursor", 0, 0, "MENU");
end

local function GroupBuffMenu(entry)
	local spellID = entry.spellID;
	local hidden = GroupBuffs:IsHidden(spellID);
	local current = GroupBuffs:GetAlert(spellID);
	local visuals = {};
	for _, visual in ipairs(M.VISUALS) do
		table.insert(visuals, { text = visual.name, checked = current == visual.key, func = function()
			Report(GroupBuffs:SetAlert(spellID, visual.key));
			M.PlayVisual(entry, visual.key);
			CloseDropDownMenus();
		end });
	end
	local menu = {
		{ text = entry.label or "", isTitle = true, notCheckable = true },
		{ text = string.format("Assign to %s", hidden and SECTION_NAMES.groupShown or SECTION_NAMES.groupHidden),
			notCheckable = true, func = function() Report(GroupBuffs:SetHidden(spellID, not hidden)); end },
		{ text = "New Visual Alert", notCheckable = true, hasArrow = true, menuList = visuals },
	};
	if ( current ) then
		table.insert(menu, { text = "Clear all Alerts", notCheckable = true, func = function()
			Report(GroupBuffs:SetAlert(spellID, nil));
		end });
	end
	table.insert(menu, { text = CANCEL or "Cancel", notCheckable = true });
	EasyMenu(menu, menuFrame, "cursor", 0, 0, "MENU");
end

local function EntryClick(self, button)
	if ( self.empty ) then
		return;
	end
	if ( button == "RightButton" ) then
		PlaySound("igMainMenuOptionCheckBoxOn");
		if ( self.id ) then
			CooldownMenu(self);
		else
			GroupBuffMenu(self);
		end
	end
end

-- ====================================================================
-- dragging
-- ====================================================================

local cursorIcon = CreateFrame("Frame", nil, UIParent);
cursorIcon:SetSize(ICON, ICON);
cursorIcon:SetFrameStrata("TOOLTIP");
cursorIcon.texture = cursorIcon:CreateTexture(nil, "ARTWORK");
cursorIcon.texture:SetAllPoints(cursorIcon);
cursorIcon.texture:SetTexCoord(0.07, 0.93, 0.07, 0.93);
cursorIcon:SetAlpha(0.85);
cursorIcon:Hide();

-- Where the dragged entry would land: the section, and the entry it would go in front of.
local function FindDropTarget()
	local x, y = GetCursorPosition();
	local scale = content:GetEffectiveScale();
	x, y = x / scale, y / scale;
	for index = 1, usedEntries do
		local entry = entries[index];
		if ( entry ~= drag.entry and entry:IsShown() and entry.section and entry:IsMouseOver() ) then
			if ( entry.empty ) then
				return entry.section, nil, entry, true;
			end
			-- the near half of an entry means "in front of it", the far half "behind it"
			local inFront;
			if ( entry.category == Category.TrackedBar ) then
				inFront = y > (entry:GetBottom() + entry:GetHeight() / 2);
			else
				inFront = x < (entry:GetLeft() + entry:GetWidth() / 2);
			end
			if ( inFront ) then
				return entry.section, EntryKey(entry), entry, true;
			end
			return entry.section, entry.nextKey, entry, false;
		end
	end
	for index = 1, usedSections do
		local section = sections[index];
		if ( section:IsShown() and section:IsMouseOver() ) then
			return section, nil, nil, false;
		end
	end
	return nil;
end

local function ValidDrop(section)
	if ( not section or not drag.entry ) then
		return false;
	end
	if ( drag.entry.spellID ) then
		return section.key == "groupShown" or section.key == "groupHidden";
	end
	local item = Data:GetItem(drag.entry.id);
	return item ~= nil and type(section.key) == "number" and Data:IsValidCategory(item, section.key);
end

cursorIcon:SetScript("OnUpdate", function(self)
	local x, y = GetCursorPosition();
	local scale = UIParent:GetEffectiveScale();
	self:ClearAllPoints();
	self:SetPoint("CENTER", UIParent, "BOTTOMLEFT", x / scale, y / scale);
	local section, beforeKey, over, inFront = FindDropTarget();
	drag.section, drag.beforeKey = nil, nil;
	marker:Hide();
	if ( not ValidDrop(section) ) then
		return;
	end
	drag.section, drag.beforeKey = section, beforeKey;
	if ( over and not over.empty ) then
		marker:ClearAllPoints();
		if ( over.category == Category.TrackedBar ) then
			marker:SetSize(ROW_WIDTH, 3);
			marker:SetPoint("CENTER", over, inFront and "TOP" or "BOTTOM", (ROW_WIDTH - ICON) / 2, inFront and 3 or -3);
		else
			marker:SetSize(3, ICON);
			marker:SetPoint("CENTER", over, inFront and "LEFT" or "RIGHT", inFront and -PAD / 2 or PAD / 2, 0);
		end
		marker:Show();
	end
end);

local function EntryDragStart(self)
	if ( self.empty ) then
		return;
	end
	GameTooltip:Hide();
	CloseDropDownMenus();
	drag.entry = self;
	cursorIcon.texture:SetTexture(self.icon:GetTexture());
	cursorIcon:Show();
	self:SetAlpha(0.35);
end

local function EntryDragStop(self)
	if ( drag.entry ~= self ) then
		return;
	end
	local section, beforeKey = drag.section, drag.beforeKey;
	drag.entry, drag.section, drag.beforeKey = nil, nil, nil;
	cursorIcon:Hide();
	marker:Hide();
	self:SetAlpha(1);
	if ( not section ) then
		return;
	end
	if ( self.spellID ) then
		Report(GroupBuffs:SetHidden(self.spellID, section.key == "groupHidden"));
	elseif ( beforeKey ~= self.id ) then
		Report(Data:Move(self.id, section.key, beforeKey));
	end
	PlaySound("igMainMenuOptionCheckBoxOn");
end

-- ====================================================================
-- filling the list
-- ====================================================================

local function Matches(name)
	if ( frame.search == "" ) then
		return true;
	end
	return name ~= nil and string.find(strlower(name), frame.search, 1, true) ~= nil;
end

-- The entries of one section, as { key fields... } tables.
local function SectionRows(key)
	local rows = {};
	local showUnlearned = M.ShowUnlearned();
	if ( type(key) == "number" ) then
		for _, id in ipairs(Data:GetOrderedIDs(key, showUnlearned)) do
			local item = Data:GetItem(id);
			local name, texture = M.ItemSource(item);
			if ( item.info.equipSlot ) then
				local slot = M.InventorySlot(item.info);
				name = name or (slot == 13 and "Trinket 1" or slot == 14 and "Trinket 2" or "Equipment");
			end
			if ( Matches(name) ) then
				table.insert(rows, { id = id, category = key, label = name, texture = texture,
					unlearned = not item.info.isKnown,
					inventorySlot = item.info.equipSlot and M.InventorySlot(item.info) or nil,
					tooltipSpell = item.info.overrideTooltipSpellID or item.info.overrideSpellID or item.info.spellID });
			end
		end
	else
		local wantHidden = key == "groupHidden";
		for _, buff in ipairs(GroupBuffs:GetItems()) do
			if ( (buff.isKnown or showUnlearned) and GroupBuffs:IsHidden(buff.spellID) == wantHidden and Matches(buff.name) ) then
				table.insert(rows, { spellID = buff.spellID, category = key, label = buff.name, texture = buff.iconID,
					unlearned = not buff.isKnown, tooltipSpell = buff.displaySpellID });
			end
		end
	end
	return rows;
end

local function TabDef()
	for _, tab in ipairs(TABS) do
		if ( tab.key == frame.tab ) then
			return tab;
		end
	end
	return TABS[1];
end

Refresh = function()
	if ( not frame:IsShown() ) then
		return;
	end
	for index = 1, usedEntries do
		entries[index]:Hide();
		entries[index].section = nil;
	end
	for index = 1, usedSections do
		sections[index]:Hide();
	end
	usedEntries, usedSections = 0, 0;

	local y = 0;
	for _, key in ipairs(TabDef().sections) do
		local rows = SectionRows(key);
		-- the Items sections only appear when there is an item to list
		local optional = key == Category.EquipSlotEssential or key == Category.EquipSlotTracked;
		if ( #rows > 0 or not optional ) then
			local section = AcquireSection();
			section.key = key;
			section.title:SetText(SECTION_NAMES[key] or M.CATEGORY_NAMES[key] or "");
			local asRows = key == Category.TrackedBar;
			local top = 22;
			local count = math.max(#rows, 1);
			local height;
			if ( asRows ) then
				height = top + count * ICON + (count - 1) * PAD;
			else
				local lines = math.ceil(count / PER_ROW);
				height = top + lines * ICON + (lines - 1) * PAD;
			end
			section:ClearAllPoints();
			section:SetPoint("TOPLEFT", content, "TOPLEFT", 2, -y);
			section:SetSize(GRID_WIDTH, height);

			if ( #rows == 0 ) then
				rows[1] = { empty = true, category = key };
			end
			for index, row in ipairs(rows) do
				local entry = AcquireEntry();
				for field, value in pairs(row) do
					entry[field] = value;
				end
				entry.section = section;
				entry.nextKey = rows[index + 1] and (rows[index + 1].id or rows[index + 1].spellID) or nil;
				entry:ClearAllPoints();
				if ( asRows ) then
					entry:SetSize(ROW_WIDTH, ICON);
					entry:SetPoint("TOPLEFT", section, "TOPLEFT", 0, -(top + (index - 1) * (ICON + PAD)));
				else
					entry:SetSize(ICON, ICON);
					entry:SetPoint("TOPLEFT", section, "TOPLEFT", ((index - 1) % PER_ROW) * (ICON + PAD),
						-(top + math.floor((index - 1) / PER_ROW) * (ICON + PAD)));
				end
				SetShown(entry.icon, not row.empty);
				SetShown(entry.border, not row.empty);
				SetShown(entry.emptyArt, row.empty and true or false);
				SetShown(entry.barBack, asRows and not row.empty);
				SetShown(entry.barName, asRows and not row.empty);
				if ( not row.empty ) then
					entry.icon:SetTexture(row.texture or QUESTION_MARK);
					entry.icon:SetDesaturated(row.unlearned and 1 or nil);
					entry.barName:SetText(row.label or "");
				end
				local marked = (row.id and #Alerts:Get(row.id) > 0) or (row.spellID and GroupBuffs:GetAlert(row.spellID) ~= nil);
				SetShown(entry.bell, marked and true or false);
				entry:SetScript("OnClick", EntryClick);
				entry:SetScript("OnDragStart", EntryDragStart);
				entry:SetScript("OnDragStop", EntryDragStop);
			end
			y = y + height + 14;
		end
	end
	content:SetHeight(math.max(y, 10));

	UIDropDownMenu_SetText(layoutDropDown, Layouts:GetActiveName());
	if ( Layouts:IsDirty() ) then
		revert:Enable();
	else
		revert:Disable();
	end
	for _, tab in ipairs(frame.tabs) do
		local open = tab.key == frame.tab;
		SetShown(tab.selected, open);
		tab.icon:SetVertexColor(open and 1 or 0.55, open and 1 or 0.55, open and 1 or 0.55);
	end
end
M.RefreshSettings = Refresh;

search:SetScript("OnTextChanged", function(self)
	local text = strlower(strtrim(self:GetText() or ""));
	SetShown(searchHint, text == "" and not self:HasFocus());
	if ( text ~= frame.search ) then
		frame.search = text;
		Refresh();
	end
end);
search:SetScript("OnEditFocusGained", function() searchHint:Hide(); end);
search:SetScript("OnEditFocusLost", function(self) SetShown(searchHint, (self:GetText() or "") == ""); end);

-- ---------------- tabs ----------------

frame.tabs = {};
for index, def in ipairs(TABS) do
	local tab = CreateFrame("Button", "CooldownViewerSettingsTab"..index, frame);
	tab.key = def.key;
	tab:SetSize(36, 36);
	tab:SetPoint("TOPLEFT", frame, "TOPRIGHT", -4, -40 - (index - 1) * 44);
	tab.back = tab:CreateTexture(nil, "BACKGROUND");
	tab.back:SetPoint("TOPLEFT", tab, "TOPLEFT", -3, 3);
	tab.back:SetPoint("BOTTOMRIGHT", tab, "BOTTOMRIGHT", 3, -3);
	if ( not M.SetArt(tab.back, "SlotEmpty") ) then
		tab.back:SetTexture(0, 0, 0, 0.7);
	end
	tab.icon = tab:CreateTexture(nil, "ARTWORK");
	tab.icon:SetAllPoints(tab);
	tab.icon:SetTexture(def.icon);
	tab.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93);
	-- a halo behind the open tab's icon
	tab.selected = tab:CreateTexture(nil, "BORDER");
	tab.selected:SetPoint("TOPLEFT", tab, "TOPLEFT", -7, 7);
	tab.selected:SetPoint("BOTTOMRIGHT", tab, "BOTTOMRIGHT", 7, -7);
	if ( M.SetArt(tab.selected, "IconFlash") ) then
		tab.selected:SetVertexColor(1, 0.82, 0.1);
	else
		tab.selected:SetTexture(1, 0.82, 0.1, 0.3);
	end
	tab.selected:SetBlendMode("ADD");
	tab.highlight = tab:CreateTexture(nil, "HIGHLIGHT");
	tab.highlight:SetAllPoints(tab);
	tab.highlight:SetTexture(1, 1, 1, 0.2);
	tab:SetScript("OnClick", function(self)
		PlaySound("igCharacterInfoTab");
		frame.tab = self.key;
		scroll:SetVerticalScroll(0);
		Refresh();
	end);
	tab:SetScript("OnEnter", function(self)
		GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
		GameTooltip:SetText(def.name);
		if ( def.key == "group" ) then
			GameTooltip:AddLine("Which of your group buffs the group frames may show, and a mark for each.", 1, 1, 1, 1);
		end
		GameTooltip:Show();
	end);
	tab:SetScript("OnLeave", function() GameTooltip:Hide(); end);
	frame.tabs[index] = tab;
end

-- ====================================================================
-- a small dialog with one or two text boxes (layout names, import, export)
-- ====================================================================

local dialog = CreateFrame("Frame", "CooldownViewerLayoutDialog", UIParent);
dialog:SetSize(340, 150);
dialog:SetPoint("CENTER", UIParent, "CENTER", 0, 120);
dialog:SetFrameStrata("DIALOG");
dialog:SetToplevel(true);
dialog:EnableMouse(true);
dialog:SetBackdrop({
	bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background",
	edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
	tile = true, tileSize = 32, edgeSize = 32,
	insets = { left = 11, right = 12, top = 12, bottom = 11 },
});
dialog:Hide();
tinsert(UISpecialFrames, "CooldownViewerLayoutDialog");
dialog.title = dialog:CreateFontString(nil, "ARTWORK", "GameFontNormal");
dialog.title:SetPoint("TOP", dialog, "TOP", 0, -18);
dialog.title:SetWidth(300);

local function DialogBox(name)
	local label = dialog:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall");
	local box = CreateFrame("EditBox", name, dialog, "InputBoxTemplate");
	box:SetSize(280, 20);
	box:SetAutoFocus(false);
	box.label = label;
	label:SetPoint("BOTTOMLEFT", box, "TOPLEFT", -2, 2);
	box:SetScript("OnEscapePressed", function() dialog:Hide(); end);
	box:SetScript("OnEnterPressed", function() dialog.accept:Click(); end);
	return box;
end
dialog.first = DialogBox("CooldownViewerLayoutDialogFirst");
dialog.second = DialogBox("CooldownViewerLayoutDialogSecond");
dialog.note = dialog:CreateFontString(nil, "ARTWORK", "GameFontRedSmall");
dialog.note:SetPoint("BOTTOM", dialog, "BOTTOM", 0, 46);
dialog.note:SetWidth(300);
dialog.accept = CreateFrame("Button", nil, dialog, "UIPanelButtonTemplate");
dialog.accept:SetSize(110, 22);
dialog.accept:SetPoint("BOTTOMRIGHT", dialog, "BOTTOM", -6, 18);
dialog.cancel = CreateFrame("Button", nil, dialog, "UIPanelButtonTemplate");
dialog.cancel:SetSize(110, 22);
dialog.cancel:SetPoint("BOTTOMLEFT", dialog, "BOTTOM", 6, 18);
dialog.cancel:SetText(CANCEL or "Cancel");
dialog.cancel:SetScript("OnClick", function() dialog:Hide(); end);
dialog.accept:SetScript("OnClick", function()
	local problem = dialog.onAccept and dialog.onAccept(dialog.first:GetText(), dialog.second:GetText());
	if ( problem ) then
		dialog.note:SetText(problem);
	else
		dialog:Hide();
	end
end);

-- spec: { title, firstLabel, firstText, secondLabel, secondText, acceptText, onAccept(first, second) -> problem }
local function OpenDialog(spec)
	dialog.title:SetText(spec.title);
	dialog.note:SetText("");
	dialog.onAccept = spec.onAccept;
	dialog.accept:SetText(spec.acceptText or OKAY or "Okay");
	SetShown(dialog.cancel, spec.onAccept ~= nil);
	dialog.first.label:SetText(spec.firstLabel or "");
	dialog.first:SetText(spec.firstText or "");
	dialog.first:ClearAllPoints();
	dialog.first:SetPoint("TOP", dialog, "TOP", 0, -58);
	local two = spec.secondLabel ~= nil;
	SetShown(dialog.second, two);
	SetShown(dialog.second.label, two);
	if ( two ) then
		dialog.second.label:SetText(spec.secondLabel);
		dialog.second:SetText(spec.secondText or "");
		dialog.second:ClearAllPoints();
		dialog.second:SetPoint("TOP", dialog.first, "BOTTOM", 0, -24);
	end
	dialog:SetHeight(two and 196 or 150);
	dialog:Show();
	dialog.first:SetFocus();
	dialog.first:HighlightText();
end

local function NameProblem(status)
	if ( status == Status.Success ) then
		return nil;
	elseif ( status == Status.InvalidLayoutName ) then
		return "Pick a different name.";
	end
	return M.STATUS_TEXT[status] or "That cannot be done.";
end

-- ====================================================================
-- layout drop-down, options menu, confirmations
-- ====================================================================

StaticPopupDialogs["CENTURION_COOLDOWN_VIEWER_DELETE"] = {
	text = "Delete the layout|n%s?",
	button1 = YES, button2 = NO,
	OnAccept = function(self, data) Layouts:Delete(data); end,
	timeout = 0, whileDead = 1, hideOnEscape = 1,
};
StaticPopupDialogs["CENTURION_COOLDOWN_VIEWER_REVERT"] = {
	text = "Undo every change since the layout was last saved?",
	button1 = YES, button2 = NO,
	OnAccept = function() Layouts:Revert(); end,
	timeout = 0, whileDead = 1, hideOnEscape = 1,
};
StaticPopupDialogs["CENTURION_COOLDOWN_VIEWER_RESET"] = {
	text = "Put this layout back to the starter order, categories and alerts?",
	button1 = YES, button2 = NO,
	OnAccept = function() Layouts:ResetActive(); end,
	timeout = 0, whileDead = 1, hideOnEscape = 1,
};

revert:SetScript("OnClick", function()
	StaticPopup_Show("CENTURION_COOLDOWN_VIEWER_REVERT");
end);

local function LayoutMenu(self, level)
	local info;
	if ( level == 2 ) then
		local active = Layouts:GetActive();
		info = UIDropDownMenu_CreateInfo();
		info.text, info.notCheckable = "Change Name", true;
		info.func = function()
			CloseDropDownMenus();
			OpenDialog({ title = string.format("Enter New Name for Layout %s", active.name), firstLabel = "Name",
				firstText = active.name, onAccept = function(name) return NameProblem(Layouts:Rename(active.id, name)); end });
		end;
		UIDropDownMenu_AddButton(info, level);
		info = UIDropDownMenu_CreateInfo();
		info.text, info.notCheckable = "Copy Layout", true;
		info.func = function()
			CloseDropDownMenus();
			OpenDialog({ title = "Name the New Layout", firstLabel = "Name", firstText = active.name.." 2",
				onAccept = function(name) return NameProblem(Layouts:Create(name, active)); end });
		end;
		UIDropDownMenu_AddButton(info, level);
		return;
	end

	local activeID = Layouts:GetActiveID();
	info = UIDropDownMenu_CreateInfo();
	info.text = M.STARTER_LAYOUT_NAME;
	info.checked = activeID == M.STARTER_LAYOUT_ID;
	info.func = function() Layouts:SetActive(M.STARTER_LAYOUT_ID); end;
	UIDropDownMenu_AddButton(info, level);
	local mine = Layouts:ForTag();
	if ( #mine > 0 ) then
		info = UIDropDownMenu_CreateInfo();
		info.text = string.format("%s Specific", (UnitClass("player")) or "Class");
		info.isTitle, info.notCheckable = true, true;
		UIDropDownMenu_AddButton(info, level);
	end
	for _, layout in ipairs(mine) do
		info = UIDropDownMenu_CreateInfo();
		info.text = layout.name;
		info.checked = activeID == layout.id;
		info.func = function() Layouts:SetActive(layout.id); end;
		UIDropDownMenu_AddButton(info, level);
	end

	local active = Layouts:GetActive();
	local full = #mine >= M.MAX_LAYOUTS;
	local function Action(text, disabled, func, arrow)
		info = UIDropDownMenu_CreateInfo();
		info.text, info.notCheckable, info.disabled, info.func, info.hasArrow = text, true, disabled, func, arrow;
		UIDropDownMenu_AddButton(info, level);
	end
	Action("New Layout", full, function()
		OpenDialog({ title = "Name the New Layout", firstLabel = "Name", firstText = "",
			onAccept = function(name) return NameProblem(Layouts:Create(name, nil)); end });
	end);
	Action("Rename/Copy Layout", not active, nil, active ~= nil);
	Action("Delete Layout", not active, function()
		local popup = StaticPopup_Show("CENTURION_COOLDOWN_VIEWER_DELETE", active.name);
		if ( popup ) then
			popup.data = active.id;
		end
	end);
	Action("Import", full, function()
		OpenDialog({ title = "Import Layout", firstLabel = "New Layout Name:", firstText = "",
			secondLabel = "Import Text:", secondText = "", acceptText = "Import",
			onAccept = function(name, text)
				if ( strtrim(name) == "" or strtrim(text) == "" ) then
					return "Enter a layout name and the import text.";
				end
				-- line ends do not survive a one-line box: the export uses "~" in their place
				local status = Layouts:Import(string.gsub(text, "~", "\n"), name);
				if ( status ~= Status.Success ) then
					return status == Status.InvalidLayoutName and "The name or the import text cannot be used."
						or NameProblem(status);
				end
				return nil;
			end });
	end);
	Action("Copy To Clipboard |cffffd100(to share online)|r", not active, function()
		local text = string.gsub(Layouts:Serialize(active), "\n", "~");
		OpenDialog({ title = string.format("Layout \"%s\": press Ctrl+C to copy", active.name),
			firstLabel = "Layout text", firstText = text });
	end);
end
UIDropDownMenu_Initialize(layoutDropDown, LayoutMenu);

optionsButton:SetScript("OnClick", function(self)
	PlaySound("igMainMenuOptionCheckBoxOn");
	local menu = {
		{ text = "Show Unlearned", checked = M.ShowUnlearned(), keepShownOnClick = true, func = function()
			SetCVar("cooldownViewerShowUnlearned", M.ShowUnlearned() and "0" or "1");
			Refresh();
		end },
		{ text = "Reset to Default", notCheckable = true, disabled = Layouts:GetActive() == nil, func = function()
			StaticPopup_Show("CENTURION_COOLDOWN_VIEWER_RESET");
		end },
	};
	EasyMenu(menu, menuFrame, self, 0, 0, "MENU");
end);

-- ====================================================================
-- the alert editor
-- ====================================================================

alertDialog = CreateFrame("Frame", "CooldownViewerAlertDialog", frame);
alertDialog:SetSize(310, 385);
alertDialog:SetPoint("TOPLEFT", frame, "TOPRIGHT", 44, 0);
alertDialog:SetFrameStrata("HIGH");
alertDialog:EnableMouse(true);
alertDialog:SetBackdrop({
	bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background-Dark",
	edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
	tile = true, tileSize = 32, edgeSize = 32,
	insets = { left = 11, right = 12, top = 12, bottom = 11 },
});
alertDialog:Hide();
alertDialog.title = alertDialog:CreateFontString(nil, "ARTWORK", "GameFontNormal");
alertDialog.title:SetPoint("TOP", alertDialog, "TOP", 0, -18);
alertDialog.icon = alertDialog:CreateTexture(nil, "ARTWORK");
alertDialog.icon:SetSize(40, 40);
alertDialog.icon:SetPoint("TOPLEFT", alertDialog, "TOPLEFT", 28, -44);
alertDialog.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93);
alertDialog.spell = alertDialog:CreateFontString(nil, "ARTWORK", "GameFontHighlight");
alertDialog.spell:SetPoint("LEFT", alertDialog.icon, "RIGHT", 10, 0);
alertDialog.spell:SetPoint("RIGHT", alertDialog, "RIGHT", -24, 0);
alertDialog.spell:SetJustifyH("LEFT");
local alertClose = CreateFrame("Button", nil, alertDialog, "UIPanelCloseButton");
alertClose:SetPoint("TOPRIGHT", alertDialog, "TOPRIGHT", -4, -4);

local function AlertDropDown(name, label, y)
	local text = alertDialog:CreateFontString(nil, "ARTWORK", "GameFontNormalSmall");
	text:SetPoint("TOPLEFT", alertDialog, "TOPLEFT", 30, y);
	text:SetText(label);
	local dropDown = CreateFrame("Frame", name, alertDialog, "UIDropDownMenuTemplate");
	dropDown:SetPoint("TOPLEFT", alertDialog, "TOPLEFT", 12, y - 14);
	UIDropDownMenu_SetWidth(dropDown, 230);
	dropDown.label = text;
	return dropDown;
end
local typeDropDown = AlertDropDown("CooldownViewerAlertTypeDropDown", "Type", -100);
local eventDropDown = AlertDropDown("CooldownViewerAlertEventDropDown", "When", -160);
local payloadDropDown = AlertDropDown("CooldownViewerAlertPayloadDropDown", "Sound Alert", -220);

local sample = CreateFrame("Button", nil, alertDialog, "UIPanelButtonTemplate");
sample:SetSize(120, 22);
sample:SetPoint("BOTTOMLEFT", alertDialog, "BOTTOMLEFT", 26, 22);
sample:SetText("Play Sample");
local apply = CreateFrame("Button", nil, alertDialog, "UIPanelButtonTemplate");
apply:SetSize(130, 22);
apply:SetPoint("BOTTOMRIGHT", alertDialog, "BOTTOMRIGHT", -26, 22);
alertDialog.note = alertDialog:CreateFontString(nil, "ARTWORK", "GameFontRedSmall");
alertDialog.note:SetPoint("BOTTOM", alertDialog, "BOTTOM", 0, 52);
alertDialog.note:SetWidth(260);

local function PayloadName()
	if ( alertDialog.alertType == AlertType.Sound ) then
		return M.SOUNDS[alertDialog.payload] and M.SOUNDS[alertDialog.payload].name or "";
	end
	return M.VISUAL_BY_KEY[alertDialog.payload] and M.VISUAL_BY_KEY[alertDialog.payload].name or "";
end

local function PlaySample()
	if ( alertDialog.alertType == AlertType.Sound ) then
		Alerts:PlaySound(alertDialog.payload);
	else
		M.PlayVisual(alertDialog.iconFrame, alertDialog.payload);
	end
end
sample:SetScript("OnClick", PlaySample);

local function UpdateAlertDialog()
	UIDropDownMenu_SetText(typeDropDown, M.ALERT_TYPE_NAMES[alertDialog.alertType]);
	UIDropDownMenu_SetText(eventDropDown, M.ALERT_EVENT_NAMES[alertDialog.event] or "");
	payloadDropDown.label:SetText(alertDialog.alertType == AlertType.Sound and "Sound Alert" or "Visual Alert");
	UIDropDownMenu_SetText(payloadDropDown, PayloadName());
	alertDialog.note:SetText("");
end

UIDropDownMenu_Initialize(typeDropDown, function()
	for _, alertType in ipairs({ AlertType.Sound, AlertType.Visual }) do
		local info = UIDropDownMenu_CreateInfo();
		info.text = M.ALERT_TYPE_NAMES[alertType];
		info.checked = alertDialog.alertType == alertType;
		info.func = function()
			if ( alertDialog.alertType ~= alertType ) then
				alertDialog.alertType = alertType;
				alertDialog.payload = alertType == AlertType.Sound and M.DEFAULT_SOUND or M.DEFAULT_VISUAL;
			end
			UpdateAlertDialog();
		end;
		UIDropDownMenu_AddButton(info);
	end
end);

UIDropDownMenu_Initialize(eventDropDown, function()
	for _, event in ipairs(Alerts:ValidEvents(alertDialog.id)) do
		local info = UIDropDownMenu_CreateInfo();
		info.text = M.ALERT_EVENT_NAMES[event];
		info.checked = alertDialog.event == event;
		info.func = function()
			alertDialog.event = event;
			UpdateAlertDialog();
		end;
		UIDropDownMenu_AddButton(info);
	end
end);

UIDropDownMenu_Initialize(payloadDropDown, function(self, level)
	local function Pick(key)
		alertDialog.payload = key;
		UpdateAlertDialog();
		PlaySample();
		CloseDropDownMenus();
	end
	if ( alertDialog.alertType ~= AlertType.Sound ) then
		for _, visual in ipairs(M.VISUALS) do
			local info = UIDropDownMenu_CreateInfo();
			info.text, info.checked = visual.name, alertDialog.payload == visual.key;
			info.func = function() Pick(visual.key); end;
			UIDropDownMenu_AddButton(info, level);
		end
	elseif ( level == 2 ) then
		for _, category in ipairs(M.SOUND_CATEGORIES) do
			if ( category.name == UIDROPDOWNMENU_MENU_VALUE ) then
				for _, sound in ipairs(category.sounds) do
					local info = UIDropDownMenu_CreateInfo();
					info.text, info.checked = sound[2], alertDialog.payload == sound[1];
					info.func = function() Pick(sound[1]); end;
					UIDropDownMenu_AddButton(info, level);
				end
			end
		end
	else
		for _, category in ipairs(M.SOUND_CATEGORIES) do
			local info = UIDropDownMenu_CreateInfo();
			info.text, info.notCheckable, info.hasArrow, info.value = category.name, true, true, category.name;
			UIDropDownMenu_AddButton(info, level);
		end
	end
end);

alertDialog.iconFrame = CreateFrame("Frame", nil, alertDialog);
alertDialog.iconFrame:SetAllPoints(alertDialog.icon);

-- index: the alert to change, or nil for a new one
function alertDialog:Open(id, index)
	local item = Data:GetItem(id);
	if ( not item ) then
		return;
	end
	local existing = index and Alerts:Get(id)[index] or nil;
	local name, texture = M.ItemSource(item);
	self.id, self.index = id, existing and index or nil;
	self.title:SetText(existing and "Edit Alert" or "New Alert");
	self.icon:SetTexture(texture or QUESTION_MARK);
	self.spell:SetText(name or "");
	self.alertType = existing and existing.type or AlertType.Sound;
	self.event = existing and existing.event or Alerts:ValidEvents(id)[1];
	self.payload = existing and existing.payload or M.DEFAULT_SOUND;
	apply:SetText(existing and "Apply Changes" or "Add Alert");
	UpdateAlertDialog();
	self:Show();
end

apply:SetScript("OnClick", function()
	local alertStatus, layoutStatus;
	if ( alertDialog.index ) then
		alertStatus, layoutStatus = Alerts:Update(alertDialog.id, alertDialog.index, alertDialog.alertType,
			alertDialog.event, alertDialog.payload);
	else
		alertStatus, layoutStatus = Alerts:Add(alertDialog.id, alertDialog.alertType, alertDialog.event, alertDialog.payload);
	end
	if ( alertStatus == AlertStatus.DuplicateAlert ) then
		alertDialog.note:SetText("This item already has that alert.");
	elseif ( alertStatus ~= AlertStatus.Success ) then
		alertDialog.note:SetText("That alert cannot be used here.");
	elseif ( layoutStatus ~= Status.Success ) then
		alertDialog.note:SetText(M.STATUS_TEXT[layoutStatus] or "That cannot be done.");
	else
		PlaySound("igMainMenuOptionCheckBoxOn");
		alertDialog:Hide();
	end
end);

-- ====================================================================
-- open, close, save
-- ====================================================================

frame:SetScript("OnShow", function()
	PlaySound("igCharacterInfoOpen");
	Refresh();
	if ( CenturionCooldownViewer_Refresh ) then
		CenturionCooldownViewer_Refresh();
	end
end);

frame:SetScript("OnHide", function()
	PlaySound("igCharacterInfoClose");
	if ( drag.entry ) then
		EntryDragStop(drag.entry);
	end
	alertDialog:Hide();
	dialog:Hide();
	CloseDropDownMenus();
	if ( Layouts:Save() ) then
		Announce("Cooldown Manager Layout Saved");
	end
	if ( CenturionCooldownViewer_Refresh ) then
		CenturionCooldownViewer_Refresh();
	end
end);

M:On("data", Refresh);
M:On("alerts", Refresh);
M:On("groupbuffs", Refresh);

function CooldownViewerSettings_Show()
	frame:Show();
end

function ToggleCooldownViewerSettings()
	SetShown(frame, not frame:IsShown());
end

BINDING_HEADER_COOLDOWNVIEWER = "Cooldown Manager";
BINDING_NAME_TOGGLECOOLDOWNVIEWERSETTINGS = "Toggle Cooldown Settings";

SLASH_CENTURIONCOOLDOWNVIEWER1 = "/cdm";
SLASH_CENTURIONCOOLDOWNVIEWER2 = "/cooldownmanager";
SlashCmdList["CENTURIONCOOLDOWNVIEWER"] = ToggleCooldownViewerSettings;
