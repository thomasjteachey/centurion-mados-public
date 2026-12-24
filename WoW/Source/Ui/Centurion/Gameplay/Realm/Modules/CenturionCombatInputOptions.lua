-- CenturionCombatInputOptions.lua - WoW Forever's combat input options, where Forever has them.
--
-- Forever's Options > Gameplay (Blizzard_SettingsDefinitions_Frame):
--   Combat:        Mouseover Cast + Mouseover Cast Key, Press and Hold Casting,
--                  Enable Action Targeting
--   Controls:      Interact On Left Click, Enable Interact Key, the Interact With Target key,
--                  Interact Key Sound Cue
--   Accessibility: Press and Hold Casting (the same setting again), Show Target Tooltip,
--                  Interact Key Icons
-- Here those are Interface > Combat and Interface > Controls (the stock 3.3.5 pages, in their
-- free space) and a new Interface > Accessibility page. The option names are Forever's; the
-- tooltips are written here. Like Forever's, the options apply as they are clicked.
-- Forever has no checkbox for ActionButtonUseKeyDown (cast on key press); it is a cvar only.

--------------------------------------------------------------------------------------------
-- Option names as Forever has them, and our own tooltips, under Forever's string names
--------------------------------------------------------------------------------------------
local strings = {
	ENABLE_MOUSEOVER_CAST = "Mouseover Cast",
	OPTION_TOOLTIP_ENABLE_MOUSEOVER_CAST = "A spell cast with an action bar key goes to whoever is under the mouse pointer, in the world or on a unit frame, without targeting them first. Helpful spells go to friends, harmful spells to anyone else.",
	MOUSEOVER_CAST_KEY = "Mouseover Cast Key",
	OPTION_TOOLTIP_ENABLE_MOUSEOVER_CAST_KEY_TEXT = "Mouseover casting only happens while this key is held.",
	OPTION_TOOLTIP_MOUSEOVER_CAST_ALT_KEY = "Hold ALT to cast on whoever is under the mouse pointer.",
	OPTION_TOOLTIP_MOUSEOVER_CAST_CTRL_KEY = "Hold CTRL to cast on whoever is under the mouse pointer.",
	OPTION_TOOLTIP_MOUSEOVER_CAST_SHIFT_KEY = "Hold SHIFT to cast on whoever is under the mouse pointer.",
	OPTION_TOOLTIP_MOUSEOVER_CAST_NONE_KEY = "No key needed.",
	PRESS_AND_HOLD_CASTING_OPTION = "Press and Hold Casting",
	PRESS_AND_HOLD_CASTING_OPTION_TOOLTIP = "Hold an action bar key down and its spell is cast again and again until you let go. Keys only: a mouse click on the button still casts once.",
	ACTION_TARGETING_OPTION = "Enable Action Targeting",
	OPTION_TOOLTIP_ACTION_TARGETING = "Targets the enemy you turn to face. Picking targets yourself still works as before.",
	INTERACT_ON_LEFT_CLICK_TEXT = "Interact On Left Click",
	OPTION_TOOLTIP_INTERACT_ON_LEFT_CLICK = "A left click on an object or a friendly NPC uses it, the way a right click does.",
	ENABLE_INTERACT_TEXT = "Enable Interact Key",
	OPTION_TOOLTIP_ENABLE_INTERACT = "One key talks to the NPC or uses the object in front of you.",
	ENABLE_INTERACT_SOUND_OPTION = "Interact Key Sound Cue",
	ENABLE_INTERACT_SOUND_OPTION_TOOLTIP = "A short sound when something comes within the Interact Key's reach, and another when it leaves.",
	TARGET_TOOLTIP_OPTION = "Show Target Tooltip",
	OPTION_TOOLTIP_TARGET_TOOLTIP = "Shows the tooltip of what you are facing, without pointing the mouse at it.",
	INTERACT_ICONS_OPTION = "Interact Key Icons",
	OPTION_TOOLTIP_INTERACT_ICONS = "Which NPCs and objects get an icon over them while the Interact Key is on.",
	INTERACT_ICONS_DEFAULT = "NPCs Only (Default)",
	INTERACT_ICONS_SHOW_ALL = "Show All",
	INTERACT_ICONS_SHOW_NONE = "Show None",
	ACCESSIBILITY_LABEL = "Accessibility",
	ACCESSIBILITY_SUBTEXT = "Options that make the game easier to see, hear and control.",
	ACCESSIBILITY_GENERAL_LABEL = "General",
};
for name, text in pairs(strings) do
	if ( _G[name] == nil ) then
		_G[name] = text;
	end
end

local Flags = Enum.SoftTargetEnableFlags;

--------------------------------------------------------------------------------------------
-- Controls
--------------------------------------------------------------------------------------------
-- Every option: refresh() shows the stored value, reset() puts Forever's default back.
local pages = {};

local function Page(panel)
	local page = pages[panel];
	if ( not page ) then
		page = {};
		pages[panel] = page;
		panel:HookScript("OnShow", function()
			for _, option in ipairs(page) do
				option.refresh();
			end
		end);
		-- the page's Defaults button
		local stockDefault = panel.default;
		panel.default = function(self, ...)
			if ( stockDefault ) then
				stockDefault(self, ...);
			end
			for _, option in ipairs(page) do
				option.reset();
				option.refresh();
			end
		end;
	end
	return page;
end

local function Check(panel, name, label, tooltip, get, set, default)
	local check = CreateFrame("CheckButton", name, panel, "InterfaceOptionsCheckButtonTemplate");
	_G[name .. "Text"]:SetText(label);
	check.tooltipText = tooltip;
	check:SetScript("OnClick", function(self)
		local on = self:GetChecked() and true or false;
		PlaySound(on and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff");
		set(on);
		if ( self.onChange ) then
			self.onChange(on);
		end
	end);
	table.insert(Page(panel), {
		refresh = function()
			local on = get() and true or false;
			check:SetChecked(on);
			if ( check.onChange ) then
				check.onChange(on);
			end
		end,
		reset = function() set(default); end,
	});
	return check;
end

local function CVarCheck(panel, name, cvar, label, tooltip, default)
	return Check(panel, name, label, tooltip,
		function() return GetCVarBool(cvar); end,
		function(on) SetCVar(cvar, on and "1" or "0"); end,
		default);
end

-- choices: { { value, text, tooltip }, ... }
local function DropDown(panel, name, label, tooltip, choices, get, set, default)
	local drop = CreateFrame("Frame", name, panel, "UIDropDownMenuTemplate");
	drop.Label = drop:CreateFontString(name .. "Label", "BACKGROUND", "GameFontHighlight");
	drop.Label:SetPoint("BOTTOMLEFT", drop, "TOPLEFT", 16, 3);
	drop.Label:SetText(label);
	drop:EnableMouse(true);
	drop:SetScript("OnEnter", function(self)
		if ( tooltip ) then
			GameTooltip:SetOwner(self, "ANCHOR_TOPRIGHT");
			GameTooltip:SetText(tooltip, nil, nil, nil, nil, 1);
		end
	end);
	drop:SetScript("OnLeave", GameTooltip_Hide);

	local function Select(value)
		UIDropDownMenu_SetSelectedValue(drop, value);
		for _, choice in ipairs(choices) do
			if ( choice[1] == value ) then
				UIDropDownMenu_SetText(drop, choice[2]);
			end
		end
	end
	local function Initialize()
		local selected = get();
		for _, choice in ipairs(choices) do
			local info = UIDropDownMenu_CreateInfo();
			info.text = choice[2];
			info.value = choice[1];
			info.checked = (choice[1] == selected) and 1 or nil;
			info.tooltipTitle = choice[2];
			info.tooltipText = choice[3];
			info.func = function(self)
				set(self.value);
				Select(self.value);
			end;
			UIDropDownMenu_AddButton(info);
		end
	end
	UIDropDownMenu_SetWidth(drop, 130);
	table.insert(Page(panel), {
		refresh = function()
			UIDropDownMenu_Initialize(drop, Initialize);
			Select(get());
		end,
		reset = function() set(default); end,
	});
	return drop;
end

--------------------------------------------------------------------------------------------
-- Combat
--------------------------------------------------------------------------------------------
local combat = InterfaceOptionsCombatPanel;
local pressAndHoldGet = function() return GetCVarBool("ActionButtonUseKeyHeldSpell"); end;
local pressAndHoldSet = function(on) SetCVar("ActionButtonUseKeyHeldSpell", on and "1" or "0"); end;

if ( combat ) then
	-- Mouseover Cast, and the key that has to be held for it (NONE: no key needed)
	local mouseover = CVarCheck(combat, "CenturionMouseoverCastCheck", "enableMouseoverCast",
		ENABLE_MOUSEOVER_CAST, OPTION_TOOLTIP_ENABLE_MOUSEOVER_CAST, false);
	mouseover:SetPoint("TOPLEFT", InterfaceOptionsCombatPanelSelfCastKeyDropDown, "BOTTOMLEFT", 13, -6);

	local key = DropDown(combat, "CenturionMouseoverCastKeyDropDown", MOUSEOVER_CAST_KEY, nil, {
			{ "ALT", ALT_KEY, OPTION_TOOLTIP_MOUSEOVER_CAST_ALT_KEY },
			{ "CTRL", CTRL_KEY, OPTION_TOOLTIP_MOUSEOVER_CAST_CTRL_KEY },
			{ "SHIFT", SHIFT_KEY, OPTION_TOOLTIP_MOUSEOVER_CAST_SHIFT_KEY },
			{ "NONE", NONE_KEY, OPTION_TOOLTIP_MOUSEOVER_CAST_NONE_KEY },
		},
		function() return GetModifiedClick("MOUSEOVERCAST") or "NONE"; end,
		function(value)
			SetModifiedClick("MOUSEOVERCAST", value);
			SaveBindings(GetCurrentBindingSet());
		end,
		"NONE");
	key:SetPoint("TOPLEFT", InterfaceOptionsCombatPanelFocusCastKeyDropDown, "BOTTOMLEFT", 0, -24);
	mouseover.onChange = function(on)
		if ( on ) then
			UIDropDownMenu_EnableDropDown(key);
		else
			UIDropDownMenu_DisableDropDown(key);
		end
	end;

	local hold = Check(combat, "CenturionPressAndHoldCastingCheck", PRESS_AND_HOLD_CASTING_OPTION,
		PRESS_AND_HOLD_CASTING_OPTION_TOOLTIP, pressAndHoldGet, pressAndHoldSet, false);
	hold:SetPoint("TOPLEFT", mouseover, "BOTTOMLEFT", 0, -4);

	local actionTargeting = Check(combat, "CenturionActionTargetingCheck", ACTION_TARGETING_OPTION,
		OPTION_TOOLTIP_ACTION_TARGETING,
		function() return tonumber(GetCVar("softTargetEnemy")) == Flags.Any; end,
		function(on) SetCVar("softTargetEnemy", on and Flags.Any or Flags.Gamepad); end,
		false);
	actionTargeting:SetPoint("TOPLEFT", hold, "BOTTOMLEFT", 0, -4);
end

--------------------------------------------------------------------------------------------
-- Controls
--------------------------------------------------------------------------------------------
local INTERACT = "INTERACTTARGET";
local MODIFIER_KEYS = { LSHIFT = true, RSHIFT = true, LCTRL = true, RCTRL = true, LALT = true, RALT = true, UNKNOWN = true };

-- One of the two keys of Interact With Target: click and press a key to set it, right-click to
-- clear it, Escape to leave it as it was.
local function KeyButton(parent, name, index, refreshAll)
	local button = CreateFrame("Button", name, parent, "UIPanelButtonTemplate");
	button:SetWidth(86);
	button:SetHeight(22);
	button:RegisterForClicks("LeftButtonUp", "RightButtonUp");

	local function Stop()
		button.waiting = nil;
		button:EnableKeyboard(false);
		button:UnlockHighlight();
		refreshAll();
	end
	button.Refresh = function()
		local key = select(index, GetBindingKey(INTERACT));
		if ( button.waiting ) then
			button:SetText("...");
		elseif ( key ) then
			button:SetText(GetBindingText(key, "KEY_"));
		else
			button:SetText(NOT_BOUND);
		end
	end;
	button:SetScript("OnClick", function(self, mouseButton)
		if ( mouseButton == "RightButton" ) then
			local key = select(index, GetBindingKey(INTERACT));
			if ( key ) then
				SetBinding(key);
				SaveBindings(GetCurrentBindingSet());
			end
			Stop();
		elseif ( self.waiting ) then
			Stop();
		else
			self.waiting = true;
			self:EnableKeyboard(true);
			self:LockHighlight();
			self.Refresh();
		end
	end);
	button:SetScript("OnKeyDown", function(self, key)
		if ( not self.waiting or MODIFIER_KEYS[key] ) then
			return;
		end
		if ( key ~= "ESCAPE" ) then
			if ( IsShiftKeyDown() ) then key = "SHIFT-" .. key; end
			if ( IsControlKeyDown() ) then key = "CTRL-" .. key; end
			if ( IsAltKeyDown() ) then key = "ALT-" .. key; end
			local old = select(index, GetBindingKey(INTERACT));
			if ( old ) then
				SetBinding(old);
			end
			SetBinding(key, INTERACT);
			SaveBindings(GetCurrentBindingSet());
		end
		Stop();
	end);
	button:SetScript("OnHide", function(self)
		if ( self.waiting ) then
			Stop();
		end
	end);
	return button;
end

local controls = InterfaceOptionsControlsPanel;
if ( controls ) then
	local leftClick = CVarCheck(controls, "CenturionInteractOnLeftClickCheck", "interactOnLeftClick",
		INTERACT_ON_LEFT_CLICK_TEXT, OPTION_TOOLTIP_INTERACT_ON_LEFT_CLICK, true);
	-- the page's right half is empty in 3.3.5
	leftClick:SetPoint("TOPLEFT", InterfaceOptionsControlsPanelSubText, "BOTTOMLEFT", 203, -8);

	local interactKey = Check(controls, "CenturionEnableInteractKeyCheck", ENABLE_INTERACT_TEXT,
		OPTION_TOOLTIP_ENABLE_INTERACT,
		function() return tonumber(GetCVar("softTargetInteract")) == Flags.Any; end,
		function(on) SetCVar("softTargetInteract", on and Flags.Any or Flags.Gamepad); end,
		false);
	interactKey:SetPoint("TOPLEFT", leftClick, "BOTTOMLEFT", 0, -8);

	-- the Interact With Target key binding, as Forever lists it here
	local label = controls:CreateFontString("CenturionInteractKeyLabel", "ARTWORK", "GameFontHighlight");
	label:SetPoint("TOPLEFT", interactKey, "BOTTOMLEFT", 4, -10);
	label:SetText(BINDING_NAME_INTERACTTARGET);
	local keys = {};
	local function RefreshKeys()
		for _, button in ipairs(keys) do
			button.Refresh();
		end
	end
	keys[1] = KeyButton(controls, "CenturionInteractKeyButton1", 1, RefreshKeys);
	keys[1]:SetPoint("TOPLEFT", label, "BOTTOMLEFT", 0, -6);
	keys[2] = KeyButton(controls, "CenturionInteractKeyButton2", 2, RefreshKeys);
	keys[2]:SetPoint("LEFT", keys[1], "RIGHT", 6, 0);
	table.insert(Page(controls), { refresh = RefreshKeys, reset = function() end });

	local sound = CVarCheck(controls, "CenturionInteractKeySoundCheck", "softTargettingInteractKeySound",
		ENABLE_INTERACT_SOUND_OPTION, ENABLE_INTERACT_SOUND_OPTION_TOOLTIP, false);
	sound:SetPoint("TOPLEFT", keys[1], "BOTTOMLEFT", -4, -10);
end

--------------------------------------------------------------------------------------------
-- Accessibility
--------------------------------------------------------------------------------------------
local access = CreateFrame("Frame", "CenturionAccessibilityOptionsPanel", UIParent);
access.name = ACCESSIBILITY_LABEL;
access:Hide();
access.okay = function() end;
access.cancel = function() end;
access.refresh = function() end;

local title = access:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge");
title:SetPoint("TOPLEFT", 16, -16);
title:SetText(ACCESSIBILITY_LABEL);
local subText = access:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall");
subText:SetPoint("TOPLEFT", title, "BOTTOMLEFT", 0, -8);
subText:SetText(ACCESSIBILITY_SUBTEXT);
local general = access:CreateFontString(nil, "ARTWORK", "GameFontNormal");
general:SetPoint("TOPLEFT", subText, "BOTTOMLEFT", 0, -16);
general:SetText(ACCESSIBILITY_GENERAL_LABEL);

-- Press and Hold Casting: the Combat page's setting again
local accessHold = Check(access, "CenturionAccessPressAndHoldCastingCheck", PRESS_AND_HOLD_CASTING_OPTION,
	PRESS_AND_HOLD_CASTING_OPTION_TOOLTIP, pressAndHoldGet, pressAndHoldSet, false);
accessHold:SetPoint("TOPLEFT", general, "BOTTOMLEFT", -2, -8);

local targetTooltip = Check(access, "CenturionTargetTooltipCheck", TARGET_TOOLTIP_OPTION,
	OPTION_TOOLTIP_TARGET_TOOLTIP,
	function() return GetCVarBool("SoftTargetTooltipEnemy") and GetCVarBool("SoftTargetTooltipInteract"); end,
	function(on)
		SetCVar("SoftTargetTooltipEnemy", on and "1" or "0");
		SetCVar("SoftTargetTooltipInteract", on and "1" or "0");
	end,
	false);
targetTooltip:SetPoint("TOPLEFT", accessHold, "BOTTOMLEFT", 0, -8);

local ICON_SETS = {
	-- enemy, interact, game object, low priority
	[1] = { "0", "1", "0", "0" },
	[2] = { "1", "1", "1", "1" },
	[3] = { "0", "0", "0", "0" },
};
local ICON_CVARS = { "SoftTargetIconEnemy", "SoftTargetIconInteract", "SoftTargetIconGameObject", "SoftTargetLowPriorityIcons" };
local interactIcons = DropDown(access, "CenturionInteractIconsDropDown", INTERACT_ICONS_OPTION,
	OPTION_TOOLTIP_INTERACT_ICONS, {
		{ 1, INTERACT_ICONS_DEFAULT },
		{ 2, INTERACT_ICONS_SHOW_ALL },
		{ 3, INTERACT_ICONS_SHOW_NONE },
	},
	function()
		-- anything but exactly "all" or "none" reads as the default
		for value = 2, 3 do
			local set, same = ICON_SETS[value], true;
			for index, cvar in ipairs(ICON_CVARS) do
				same = same and GetCVar(cvar) == set[index];
			end
			if ( same ) then
				return value;
			end
		end
		return 1;
	end,
	function(value)
		local set = ICON_SETS[value];
		if ( set ) then
			for index, cvar in ipairs(ICON_CVARS) do
				SetCVar(cvar, set[index]);
			end
		end
	end,
	1);
interactIcons:SetPoint("TOPLEFT", targetTooltip, "BOTTOMLEFT", -13, -30);
UIDropDownMenu_SetWidth(interactIcons, 170);

InterfaceOptions_AddCategory(access);
