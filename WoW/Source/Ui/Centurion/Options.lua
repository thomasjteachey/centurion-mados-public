-- The options pages: which page a setting is on, and the tools modules use to add theirs.
--
-- Interface window, in the order of its list (LAYOUT below; indented pages sit under the one
-- above them). Stock pages keep their frames, but settings have moved between them, and there
-- is no "Centurion" group: a setting is on the page named for what it changes.
--
--   Controls            looting, dismounting, interacting
--     Mouse             stock
--     Camera            stock, and keeping your character opaque when zoomed in
--     Gamepad           GamePadOptions.lua
--     Gamepad Bindings  GamePadOptions.lua
--   Combat              attacking, targeting, casting, threat warnings, alerts
--     Timers and Meters Cooldown Manager, swing timer, damage meter
--     Combat Text       stock
--   Action Bars         stock, and the countdown on cooldowns
--   Unit Frames         party, raid, arena, target, focus, your cast bar, numbers on the bars
--     Buffs and Debuffs stock
--     Combo Points and DR  combo points, diminishing returns icons
--   Nameplates          their look, and who has one
--     Names             the names over heads
--   Display             Edit Mode, your character, bags and tooltips, what is on screen
--   Quests and Map      quests, tracker, map, minimap
--   PvP                 the kill announcer, the kill cam, and what you see and hear during and after a match
--   Chat and Social     stock, and trades and loot messages
--   Auction House       CENTURION_Options.lua
--   Accessibility       color blind mode, subtitles, target tooltip
--   Help                tutorials, tips, Lua errors
--   Presets             CENTURION_Options.lua
--
-- Video window: Resolution, Frame Rate, Effects, Lighting and Distance, Centurion Graphics
-- (HD packs, HD interface; built here), Characters and Combat (cloth, wear, hits, deaths; built
-- here), Stereo. CenturionGraphicsOptions.h orders it.
--
-- Rules for anything added later:
--   * One setting, one place, on the page a player would open to look for it. What the 3D world
--     looks like belongs in the Video window; how the game plays or the interface looks, here.
--   * A page is named for what it changes, and holds only that. A page that is full gets a page
--     under it; nothing spills onto an unrelated page.
--   * A page is made of sections. Each section has a slot, and the page lists its slots in
--     order, so where a section sits does not depend on which module loads first. A module
--     fills its section with CenturionOptions.Section(page, slot, heading) and the section's
--     own methods (Check, CVarCheck, Slider, DropDown, Button, Note, Row; Stock for a control
--     of the stock pages). A slot the page does not list goes under the first column.
--   * A module with a page of its own makes it with CenturionOptions.Page (or builds the frame
--     itself and hands it to CenturionOptions.Register) and adds it to LAYOUT.
--
-- The stock panel container is 413 x 428: every page is laid out to fit it.

CenturionOptions = {}
local O = CenturionOptions

local LEFT = 16            -- page margin
local WIDTH = 381          -- 413 less both margins
local COLUMN_WIDTH = 186   -- a page with two columns
local COLUMN_STEP = 195
local SECTION_GAP = 14

-- { frame, name in the list, the pages under it }
local LAYOUT = {
    { "InterfaceOptionsControlsPanel", "Controls", {
        { "InterfaceOptionsMousePanel", "Mouse" },
        { "InterfaceOptionsCameraPanel", "Camera" },
        { "CenturionGamePadPanel", "Gamepad" },
        { "CenturionGamePadButtonsPanel", "Gamepad Bindings" },
    } },
    { "InterfaceOptionsCombatPanel", "Combat", {
        { "CenturionCombatOptionsPanel", "Timers and Meters" },
        { "InterfaceOptionsCombatTextPanel", "Combat Text" },
    } },
    { "InterfaceOptionsActionBarsPanel", "Action Bars" },
    { "InterfaceOptionsUnitFramePanel", "Unit Frames", {
        { "InterfaceOptionsBuffsPanel", "Buffs and Debuffs" },
        { "CenturionUnitFrameOptionsPanel", "Combo Points and DR" },
    } },
    { "CenturionNameplateOptionsPanel", "Nameplates", {
        { "InterfaceOptionsNamesPanel", "Names" },
    } },
    { "InterfaceOptionsDisplayPanel", "Display", {
        { "CenturionCharacterScreenOptionsPanel", "Character Screen" },
    } },
    { "InterfaceOptionsObjectivesPanel", "Quests and Map" },
    { "CenturionMatchOptionsPanel", "PvP" },
    { "InterfaceOptionsSocialPanel", "Chat and Social", {
        { "InterfaceOptionsBattlenetPanel", "Battle.net" },
    } },
    { "CenturionAuctionOptionsPanel", "Auction House" },
    { "CenturionAccessibilityOptionsPanel", "Accessibility" },
    { "InterfaceOptionsHelpPanel", "Help" },
    { "CenturionInterfaceOptionsPanel", "Presets" },
    { "InterfaceOptionsLanguagesPanel", "Languages" },
}
-- stock pages whose settings are all on other pages now, and the page that opens instead
local EMPTIED = {
    InterfaceOptionsFeaturesPanel = "InterfaceOptionsDisplayPanel",
    InterfaceOptionsStatusTextPanel = "InterfaceOptionsUnitFramePanel",
}

-- ------------------------------------------------------------------ pages
local queued = {}          -- pages made before the list is put together
local listed = false       -- true once it is
local renamed = {}         -- a stock page's old name -> its frame
local moved = {}           -- stock controls that changed pages, until their page has set them up

-- The stock pages' own handlers: each walks self.controls, so they serve any page.
local stock = {}
for _, method in ipairs({ "okay", "cancel", "default", "refresh" }) do
    stock[method] = InterfaceOptionsUnitFramePanel[method]
end

-- The stock pages settings move between.
local StockPanels = {}
for _, name in ipairs({ "Controls", "Combat", "Display", "Objectives", "Names", "UnitFrame", "StatusText", "Features", "Help" }) do
    table.insert(StockPanels, _G["InterfaceOptions" .. name .. "Panel"])
end

local function LoadWidgets(panel)
    for _, widget in ipairs(panel.widgets) do
        widget:Load()
    end
end

-- Gives a frame what sections need. A stock page keeps its own handlers.
local function Prepare(panel)
    panel.widgets = {}
    panel.sections = {}
    panel.slots = {}
    panel.controls = panel.controls or {}
    for method, handler in pairs(stock) do
        panel[method] = panel[method] or handler
    end
    -- the Defaults button also resets the boxes and sliders that follow a CVar
    local default = panel.default
    panel.default = function(self, ...)
        default(self, ...)
        for _, widget in ipairs(self.widgets) do
            if widget.Default then widget:Default() end
        end
        LoadWidgets(self)
    end
    panel:HookScript("OnShow", LoadWidgets)
end

local function NewPanel(globalName, name, subtitle, subtitleLines, parent)
    local panel = CreateFrame("Frame", globalName, parent or UIParent)
    panel.name = name
    panel:Hide()

    local title = panel:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge")
    title:SetPoint("TOPLEFT", LEFT, -16)
    title:SetText(name)
    panel.title = title
    panel.contentTop = -44

    if subtitle then
        subtitleLines = subtitleLines or 1
        local text = panel:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
        text:SetPoint("TOPLEFT", title, "BOTTOMLEFT", 0, -8)
        text:SetPoint("RIGHT", panel, "RIGHT", -32, 0)
        text:SetJustifyH("LEFT")
        text:SetJustifyV("TOP")
        text:SetHeight(12 * subtitleLines) -- a FontString only wraps when it has a height
        text:SetText(subtitle)
        panel.subtitle = text
        panel.contentTop = -(40 + 12 * subtitleLines + 12)
    end

    Prepare(panel)
    return panel
end

-- Lays a stock page out in sections. Without a subtitle it keeps its stock layout, and only
-- slots that hang under one of its controls make sense on it.
local function UseStock(panel, subtitle)
    Prepare(panel)
    panel.rowGap = -2 -- the stock pages hold more boxes than ours
    if subtitle then
        local text = _G[panel:GetName() .. "SubText"]
        text:SetHeight(12)
        text:SetText(subtitle)
        panel.contentTop = -62
    end
    return panel
end

-- A page built elsewhere joins the list here. order: only for a page LAYOUT does not name.
function O.Register(panel, order)
    panel.centurionOrder = order or 1000
    if listed then
        InterfaceOptions_AddCategory(panel)
    else
        table.insert(queued, panel)
    end
    return panel
end

-- A new page: title, optional subtitle, panel.widgets loaded whenever it shows.
function O.Page(globalName, name, order, subtitle, subtitleLines)
    return O.Register(NewPanel(globalName, name, subtitle, subtitleLines), order)
end

-- Opens the right options window on a page, also when the list has not drawn its row yet.
function O.Open(page)
    if type(page) == "string" then page = _G[page] end
    if not page then return end
    if page.videoPage then
        if InterfaceOptionsFrame:IsShown() then
            InterfaceOptionsFrame.lastFrame = nil
            HideUIPanel(InterfaceOptionsFrame)
        end
        OptionsFrame_OpenToCategory(VideoOptionsFrame, page.name)
        return
    end
    InterfaceOptionsFrame_OpenToCategory(page)
    if InterfaceOptionsFramePanelContainer.displayedPanel ~= page then
        InterfaceOptionsList_DisplayPanel(page)
        InterfaceOptionsFrameCategories.selection = page
        InterfaceCategoryList_Update()
    end
end

-- Stock code and addons open pages by the names they had.
local OpenToCategory = InterfaceOptionsFrame_OpenToCategory
function InterfaceOptionsFrame_OpenToCategory(panel)
    return OpenToCategory(renamed[panel] or panel)
end

-- Leave options without returning to the game menu. A raw Hide leaves the
-- center panel registered, so Escape keeps trying to close a hidden window.
function O.Close(apply)
    if InterfaceOptionsFrame and InterfaceOptionsFrame:IsShown() then
        InterfaceOptionsFrame.lastFrame = nil
        if apply then
            InterfaceOptionsFrameOkay_OnClick(InterfaceOptionsFrameOkay, "LeftButton", true)
        end
        HideUIPanel(InterfaceOptionsFrame)
    end
    if VideoOptionsFrame and VideoOptionsFrame:IsShown() then
        VideoOptionsFrame.lastFrame = nil
        HideUIPanel(VideoOptionsFrame)
    end
    if GameMenuFrame and GameMenuFrame:IsShown() then
        HideUIPanel(GameMenuFrame)
    end
end

-- ------------------------------------------------------------------ sections
local function Restack(panel)
    local bottoms = {}
    local lowest = panel.contentTop
    for _, slot in ipairs(panel.slots) do
        local section = panel.sections[slot.key]
        if section and section.used > 0 then
            section:ClearAllPoints()
            if slot.under then
                section:SetPoint("TOPLEFT", slot.under, "BOTTOMLEFT", slot.x or 0, slot.y or 0)
            else
                local column = slot.column or 1
                local above = bottoms[column]
                if column == 0 then
                    -- across the page: under whatever is lowest, and everything after goes under it
                    for index = 1, 2 do
                        if bottoms[index] and (not above or bottoms[index] < above) then above = bottoms[index] end
                    end
                end
                local y = above and (above - SECTION_GAP) or panel.contentTop
                section:SetPoint("TOPLEFT", panel, "TOPLEFT", LEFT + (max(column, 1) - 1) * COLUMN_STEP, y)
                local bottom = y - section.used
                bottoms[column] = bottom
                if column == 0 then bottoms[1], bottoms[2] = bottom, bottom end
                if bottom < lowest then lowest = bottom end
            end
        end
    end
    if panel.footer then
        panel.footer:ClearAllPoints()
        panel.footer:SetPoint("TOPLEFT", panel, "TOPLEFT", LEFT + 4, lowest - 12)
        panel.footer:SetPoint("RIGHT", panel, "RIGHT", -20, 0)
    end
end

-- Names a page's sections in the order they sit. A slot is a key, or { key, column } on a
-- page with two columns (column 0: across both), or { key, under = control, x =, y =, width = }
-- to hang under a control of a page that keeps its stock layout.
function O.Slots(panel, slots)
    for _, slot in ipairs(slots) do
        if type(slot) == "table" then
            table.insert(panel.slots, { key = slot[1], column = slot[2], under = slot.under,
                x = slot.x, y = slot.y, width = slot.width })
            panel.columns = true
        else
            table.insert(panel.slots, { key = slot })
        end
    end
end

local Section = {}

-- Puts a frame or font string under what the section already holds.
function Section:Place(region, height, x, gap)
    gap = gap or 0
    region:ClearAllPoints()
    region:SetPoint("TOPLEFT", self, "TOPLEFT", x or 0, -(self.used + gap))
    self.used = self.used + gap + height
    self:SetHeight(self.used)
    Restack(self.panel)
    return region
end

-- An empty strip of the section, for a module that lays out a row itself.
function Section:Row(height, gap)
    local row = CreateFrame("Frame", nil, self)
    row:SetWidth(self:GetWidth())
    row:SetHeight(height)
    return self:Place(row, height, 0, gap or 2)
end

function Section:Widget(widget)
    table.insert(self.panel.widgets, widget)
    return widget
end

function Section:Check(name, label, tooltip, get, set, indent)
    local check = CreateFrame("CheckButton", name, self, "InterfaceOptionsCheckButtonTemplate")
    _G[name .. "Text"]:SetText(label)
    check.tooltipText = tooltip
    check:SetScript("OnClick", function(self)
        local on = self:GetChecked() and true or false
        PlaySound(on and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff")
        set(on)
    end)
    check.Load = function(self)
        self:SetChecked(get() and true or false)
    end
    self:Place(check, 26, (indent or 0) - 2, self.panel.rowGap or 2)
    return self:Widget(check)
end

-- Moves a control of the stock pages here, with everything it does. label and tooltip replace
-- its own; a label that made sense under a heading of its old page may not on the new one.
function Section:Stock(name, indent, label, tooltip)
    local control = _G[name]
    if not control then return end
    indent = indent or 0
    for _, element in ipairs(StockPanels) do
        for _, owned in ipairs(element.controls or {}) do
            if owned == control then
                table.insert(moved, { control = control, from = element, panel = self.panel })
                local entry = (label or tooltip) and element.options and element.options[control.cvar or control.label]
                if entry then
                    -- the old text also names the event the setting sends, and its tooltip
                    entry.event = entry.event or entry.text
                    entry.tooltip = tooltip or _G["OPTION_TOOLTIP_" .. gsub(entry.text, "_TEXT$", "")] or entry.tooltip
                    entry.text = label or _G[entry.text] or entry.text
                end
            end
        end
    end
    control:SetParent(self)
    -- some stock boxes have small labels, some yellow ones: beside others they all look the same
    local text = indent == 0 and control.type == CONTROLTYPE_CHECKBOX and _G[name .. "Text"]
    if text then
        text:SetFontObject(GameFontHighlight)
        self.panel:HookScript("OnShow", function()
            if control:IsEnabled() == 1 then text:SetTextColor(HIGHLIGHT_FONT_COLOR.r, HIGHLIGHT_FONT_COLOR.g, HIGHLIGHT_FONT_COLOR.b) end
        end)
    end
    if control.type == CONTROLTYPE_DROPDOWN then
        -- its label, when it has one, stands above it; its art starts 16 px left of the box
        return self:Place(control, 32, indent - 16, _G[name .. "Label"] and 18 or 0)
    end
    return self:Place(control, 26, indent - 2, self.panel.rowGap or 2)
end

-- A box for a 0/1 CVar. It is greyed out when this client does not have the CVar.
function Section:CVarCheck(name, cvar, label, tooltip, onChange, indent)
    local function Read()
        local ok, value = pcall(GetCVar, cvar)
        if ok then return value end
    end
    local check = self:Check(name, label, tooltip,
        function() return Read() == "1" end,
        function(on)
            SetCVar(cvar, on and "1" or "0")
            if onChange then onChange(on) end
        end, indent)
    check.cvar = cvar
    check.Load = function(self)
        local value = Read()
        self:SetChecked(value == "1")
        if value ~= nil then self:Enable() else self:Disable() end
    end
    check.Default = function()
        local ok, value = pcall(GetCVarDefault, cvar)
        if ok and value and value ~= Read() then
            SetCVar(cvar, value)
            if onChange then onChange(value == "1") end
        end
    end
    return check
end

function Section:Note(text, lines, indent)
    lines = lines or 1
    indent = indent or 2
    local note = self:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall")
    note:SetWidth(self:GetWidth() - indent)
    note:SetHeight(12 * lines)
    note:SetJustifyH("LEFT")
    note:SetJustifyV("TOP")
    note:SetText(text)
    -- straight under the section's heading it needs a little more room
    return self:Place(note, 12 * lines, indent, self.used == self.headingEnd and 5 or 2)
end

function Section:Button(name, label, width, onClick)
    local button = CreateFrame("Button", name, self, "UIPanelButtonTemplate")
    button:SetWidth(width)
    button:SetHeight(22)
    button:SetText(label)
    button:SetScript("OnClick", onClick)
    return self:Place(button, 22, 0, 4)
end

-- Sliders sit two to a row: column 0 starts a row, column 1 joins it. fmt: a format string, or a
-- function that turns a value into its text.
function Section:Slider(name, label, lo, hi, step, fmt, get, set, column)
    local slider = CreateFrame("Slider", name, self, "OptionsSliderTemplate")
    slider:SetWidth(165)
    slider:SetMinMaxValues(lo, hi)
    slider:SetValueStep(step)
    local function Shown(value)
        if type(fmt) == "function" then return fmt(value) end
        return format(fmt, value)
    end
    _G[name .. "Low"]:SetText(Shown(lo))
    _G[name .. "High"]:SetText(Shown(hi))
    local function Label(value)
        _G[name .. "Text"]:SetText(label .. ": |cffffffff" .. Shown(value) .. "|r")
    end
    slider:SetScript("OnValueChanged", function(self, value)
        value = math.floor(value / step + 0.5) * step
        Label(value)
        if not self.loading then set(value) end
    end)
    slider.Load = function(self)
        local value = tonumber(get()) or lo
        self.loading = true
        self:SetValue(value)
        self.loading = nil
        Label(value)
    end
    if column == 1 and self.sliderRow then
        slider:SetPoint("TOPLEFT", self, "TOPLEFT", 8 + 195, -self.sliderRow)
    else
        -- its caption sits above the bar, the range below it
        self.sliderRow = self.used + 20
        -- (clear of the left column's longest line on a page with two)
        self:Place(slider, 17, self.panel.columns and 14 or 8, 20)
        self.used = self.used + 12
        self:SetHeight(self.used)
        Restack(self.panel)
    end
    return self:Widget(slider)
end

-- choices: { { value, text }, ... }. Not placed: the caller anchors it (see DropDown).
function O.MakeDropDown(section, name, width, choices, get, set)
    local drop = CreateFrame("Frame", name, section, "UIDropDownMenuTemplate")
    UIDropDownMenu_SetWidth(drop, width)
    local function Text(value)
        for _, choice in ipairs(choices) do
            if choice[1] == value then return choice[2] end
        end
        return choices[1][2]
    end
    drop.Load = function(self)
        local value = get()
        UIDropDownMenu_SetSelectedValue(self, value)
        UIDropDownMenu_SetText(self, Text(value))
    end
    UIDropDownMenu_Initialize(drop, function()
        local current = get()
        for _, choice in ipairs(choices) do
            local info = UIDropDownMenu_CreateInfo()
            info.text = choice[2]
            info.value = choice[1]
            info.checked = (choice[1] == current)
            info.func = function(button)
                set(button.value)
                drop:Load()
            end
            UIDropDownMenu_AddButton(info)
        end
    end)
    return section:Widget(drop)
end

function Section:DropDown(name, width, choices, get, set)
    local drop = O.MakeDropDown(self, name, width, choices, get, set)
    -- the template's art starts 16 px left of the box it draws
    return self:Place(drop, 32, -16, 2)
end

-- The section in a page's slot, made on first use. A slot the page did not list goes last.
-- panel.routes[key] is the page a slot has moved to, for modules that still name the old one.
function O.Section(panel, key, heading)
    panel = panel.routes and panel.routes[key] or panel
    local section = panel.sections[key]
    if section then return section end
    local known
    for _, slot in ipairs(panel.slots) do
        if slot.key == key then known = slot end
    end
    if not known then
        known = { key = key }
        table.insert(panel.slots, known)
    end
    section = CreateFrame("Frame", nil, panel)
    section:SetWidth(known.width or (panel.columns and known.column ~= 0 and COLUMN_WIDTH) or WIDTH)
    section:SetHeight(1)
    section.panel, section.key, section.used = panel, key, 0
    for name, method in pairs(Section) do
        section[name] = method
    end
    panel.sections[key] = section
    if heading then
        local text = section:CreateFontString(nil, "ARTWORK", "GameFontNormal")
        text:SetText(heading)
        section.heading = text
        section:Place(text, 12, 0, 0)
        section.used = section.used + 5 -- the heading's letters hang below its 12 px
        section.headingEnd = section.used
    end
    return section
end

-- Something under the lowest section, whatever the sections' heights turn out to be.
function O.Footer(panel, region)
    panel.footer = region
    Restack(panel)
end

-- ------------------------------------------------------------------ Controls
local controls = UseStock(InterfaceOptionsControlsPanel, "How you loot, and how you interact with the world.")
-- interact: CenturionCombatInputOptions.lua
O.Slots(controls, { { "looting", 1 }, { "general", 1 }, { "interact", 2 } })
do
    local section = O.Section(controls, "looting", "Looting")
    section:Stock("InterfaceOptionsControlsPanelAutoLootCorpse")
    section:Stock("InterfaceOptionsControlsPanelLootAtMouse", 0, "Loot Window at Mouse")
    section:Stock("InterfaceOptionsControlsPanelAutoLootKeyDropDown")

    section = O.Section(controls, "general", "General")
    section:Stock("InterfaceOptionsControlsPanelAutoDismount")
    section:Stock("InterfaceOptionsControlsPanelAutoClearAFK")
end

-- ------------------------------------------------------------------ Camera
local camera = UseStock(InterfaceOptionsCameraPanel)
O.Slots(camera, { { "character", under = InterfaceOptionsCameraPanelSmartPivot, x = 2, y = -8 } })
O.Section(camera, "character"):CVarCheck("CenturionSolidZoomCheck", "centurionSolidZoom", "Solid When Zoomed In",
    "Keep your character opaque when the camera is close to it.")

-- ------------------------------------------------------------------ Combat
local combat = UseStock(InterfaceOptionsCombatPanel, "How you attack, target and cast.")
-- casting, targeting: CenturionCombatInputOptions.lua adds to them. alerts: CenturionButtonVisuals.lua
O.Slots(combat, { { "attacking", 1 }, { "targeting", 1 }, { "threat", 1 }, { "casting", 2 }, { "alerts", 2 } })
InterfaceOptionsCombatPanelEnemyCastBars:Hide() -- its two boxes are on Unit Frames and Nameplates
do
    local section = O.Section(combat, "attacking", "Attacking")
    section:Stock("InterfaceOptionsCombatPanelAttackOnAssist")
    section:Stock("InterfaceOptionsCombatPanelAutoRange")
    section:Stock("InterfaceOptionsCombatPanelStopAutoAttack")
    section:CVarCheck("CenturionRightClickAutoShotCheck", "rightClickAutoShot", "Right-Click Auto Shot",
        "Right-clicking an enemy that is out of melee range starts Auto Shot. Up close it starts Auto Attack as before.")

    section = O.Section(combat, "targeting", "Targeting")
    section:Stock("InterfaceOptionsControlsPanelStickyTargeting")

    section = O.Section(combat, "threat", "Threat")
    section:Stock("InterfaceOptionsDisplayPanelAggroWarningDisplay")
    section:Stock("InterfaceOptionsDisplayPanelShowAggroPercentage")
    section:Stock("InterfaceOptionsDisplayPanelPlayAggroSounds")

    section = O.Section(combat, "casting", "Casting")
    section:Stock("InterfaceOptionsCombatPanelAutoSelfCast")
    section:Stock("InterfaceOptionsCombatPanelSelfCastKeyDropDown")
    section:Stock("InterfaceOptionsCombatPanelFocusCastKeyDropDown")
end

-- ------------------------------------------------------------------ Combat > Timers and Meters
-- Forever keeps these switches on one page ("Advanced Options"), in this order. The Cooldown
-- Manager and the damage meter add theirs from their own files.
local timers = O.Page("CenturionCombatOptionsPanel", "Timers and Meters", 10,
    "Timers and meters for a fight. Place them in Edit Mode.")
O.Slots(timers, { "cooldownViewer", "swingTimer", "damageMeter" })
do
    -- WoW Forever's swing timer (CenturionSwingTimer.lua)
    local section = O.Section(timers, "swingTimer", "Swing timer")
    section:CVarCheck("CenturionSwingTimerCheck", "showSwingTimer", "Enable Swing Timer",
        "Show timing bars for your equipped weapon auto attacks, helping you see when your next swing or shot will occur. Move and resize the bars in Edit Mode.",
        function() if CenturionSwingTimer_Refresh then CenturionSwingTimer_Refresh() end end)
end

-- ------------------------------------------------------------------ Unit Frames
local unitFrames = UseStock(InterfaceOptionsUnitFramePanel, "What the frames of players, targets and groups show.")
-- player: PlayerCastBar.lua
O.Slots(unitFrames, { { "player", 1 }, { "target", 1 }, { "text", 1 }, { "group", 2 }, { "arena", 2 } })
do
    local section = O.Section(unitFrames, "target", "Target and focus")
    section:Stock("InterfaceOptionsCombatPanelEnemyCastBarsOnPortrait", 0, "Target Cast Bar")
    section:Stock("InterfaceOptionsUnitFramePanelFullSizeFocusFrame")
    section:Stock("InterfaceOptionsCombatPanelTargetOfTarget")
    section:Stock("InterfaceOptionsCombatPanelTOTDropDown")

    section = O.Section(unitFrames, "text", "Numbers on the bars of")
    for _, name in ipairs({ "Player", "Pet", "Party", "Target", "XP", "Percentages" }) do
        section:Stock("InterfaceOptionsStatusTextPanel" .. name, 0, name == "XP" and "Experience" or nil)
    end

    section = O.Section(unitFrames, "group", "Party and raid")
    section:Stock("InterfaceOptionsUnitFramePanelPartyBackground")
    section:Stock("InterfaceOptionsUnitFramePanelPartyPets")
    section:Stock("InterfaceOptionsUnitFramePanelPartyInRaid", 0, "Hide Party in Raid")
    section:Stock("InterfaceOptionsUnitFramePanelRaidRange")

    section = O.Section(unitFrames, "arena", "Arena")
    section:Stock("InterfaceOptionsUnitFramePanelArenaEnemyFrames")
    section:Stock("InterfaceOptionsUnitFramePanelArenaEnemyCastBar", 14)
    section:Stock("InterfaceOptionsUnitFramePanelArenaEnemyPets", 14)
end

-- comboPoints: ComboPoints.lua. diminish: CENTURION_Options.lua (the Diminish module).
O.Slots(O.Page("CenturionUnitFrameOptionsPanel", "Combo Points and DR", 20,
    "Extras on your frame and your target's frame."), { "comboPoints", "diminish" })

-- ------------------------------------------------------------------ Nameplates
local nameplates = O.Page("CenturionNameplateOptionsPanel", "Nameplates", 25,
    "The health bars over units in the world.")
nameplates.rowGap = -2
-- look: Nameplates.lua adds the WoW Forever style
O.Slots(nameplates, { { "look", 0 }, { "show", 0 }, { "friendly", 1 }, { "enemy", 2 } })
do
    local section = O.Section(nameplates, "look", "Look")
    section:Stock("InterfaceOptionsCombatPanelNameplateClassColors", 0, "Class Colors")
    section:Stock("InterfaceOptionsCombatPanelEnemyCastBarsOnNameplates", 0, "Enemy Cast Bars")
    section:Stock("InterfaceOptionsNamesPanelUnitNameplatesAllowOverlap", 0, "Allow Overlapping")

    O.Section(nameplates, "show", "Show nameplates for")
    for slot, names in pairs({
        friendly = { "Friends", "FriendlyPets", "FriendlyGuardians", "FriendlyTotems" },
        enemy = { "Enemies", "EnemyPets", "EnemyGuardians", "EnemyTotems" },
    }) do
        section = O.Section(nameplates, slot)
        for index, name in ipairs(names) do
            section:Stock("InterfaceOptionsNamesPanelUnitNameplates" .. name, index > 1 and 10 or 0)
        end
    end
end

-- ------------------------------------------------------------------ Nameplates > Names
local names = UseStock(InterfaceOptionsNamesPanel)
InterfaceOptionsNamesPanelUnitNameplates:Hide() -- its boxes are on the Nameplates page
O.Slots(names, { { "tags", under = InterfaceOptionsNamesPanelFriendly, x = 2, y = -6, width = 340 } })
O.Section(names, "tags"):CVarCheck("CenturionNameTagsCheck", "centurionNameTags", "World, Tournament, Bot and Wildforged Tags",
    "Show World, Tournament or Bot above the names of players, and Wildforged above monsters with a rarity.")

-- ------------------------------------------------------------------ Display
local display = UseStock(InterfaceOptionsDisplayPanel, "Which windows, frames and effects you see.")
-- character: ExpandedCharacterPane.lua adds the WoW Forever window. paint: CenturionGearPaint.lua. sprays: CenturionSprays.lua, on a
-- realm that has them. screen: CenturionArenaScreen.lua adds the Context Window
O.Slots(display, { { "editMode", 0 }, { "character", 1 }, { "bags", 2 }, { "screen", 2 }, { "paint", 0 }, { "sprays", 0 } })
O.home = display -- where a module puts a setting that has no better page
do
    local section = O.Section(display, "editMode")
    local button = section:Button("CenturionOptionsEditMode", "Edit Mode", 120, function()
        PlaySound("igMainMenuOption")
        O.Close(true)
        if CenturionEditMode_Open then CenturionEditMode_Open() end
    end)
    local note = section:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall")
    note:SetPoint("LEFT", button, "RIGHT", 10, 0)
    note:SetText("Move, resize and hide frames, bars and timers.")
    button.Load = function(self)
        if CenturionEditMode_Open then self:Enable() else self:Disable() end
    end
    section:Widget(button)

    section = O.Section(display, "character", "Your character")
    section:Stock("InterfaceOptionsDisplayPanelShowHelm")
    section:Stock("InterfaceOptionsDisplayPanelShowCloak")
    section:Stock("InterfaceOptionsFeaturesPanelEquipmentManager", 0, "Equipment Manager",
        OPTION_USE_EQUIPMENT_MANAGER_DESCRIPTION)
    section:Stock("InterfaceOptionsFeaturesPanelPreviewTalentChanges", 0, nil,
        OPTION_PREVIEW_TALENT_CHANGES_DESCRIPTION)

    section = O.Section(display, "bags", "Bags and tooltips")
    section:Stock("InterfaceOptionsDisplayPanelShowFreeBagSpace")
    section:Stock("InterfaceOptionsDisplayPanelShowItemLevel")
    section:Stock("InterfaceOptionsHelpPanelEnhancedTooltips")
    section:Stock("InterfaceOptionsHelpPanelBeginnerTooltips")

    section = O.Section(display, "screen", "On screen")
    section:Stock("InterfaceOptionsDisplayPanelScreenEdgeFlash")
    section:CVarCheck("CenturionOutlineCheck", "centurionOutline", "Outline Your Target",
        "Outline your target and the unit under the cursor.")
end
-- their descriptions are tooltips now
InterfaceOptionsFeaturesPanelEquipmentManagerDescription:Hide()
InterfaceOptionsFeaturesPanelPreviewTalentChangesDescription:Hide()

-- ------------------------------------------------------------------ Quests and Map
local quests = UseStock(InterfaceOptionsObjectivesPanel, "Quest text, the objectives tracker and the maps.")
O.Slots(quests, { { "quests", 1 }, { "tracker", 1 }, { "map", 2 }, { "minimap", 2 } })
do
    local section = O.Section(quests, "quests", "Quests")
    section:Stock("InterfaceOptionsObjectivesPanelInstantQuestText")
    section:Stock("InterfaceOptionsObjectivesPanelAutoQuestTracking", 0, "Track New Quests")
    section:Stock("InterfaceOptionsObjectivesPanelAutoQuestProgress", 0, "Track Quest Progress")

    section = O.Section(quests, "tracker", "Objectives tracker")
    section:Stock("InterfaceOptionsObjectivesPanelWatchFrameWidth", 0, "Wider Tracker")
    section:Stock("InterfaceOptionsDisplayPanelWorldPVPObjectiveDisplay")

    section = O.Section(quests, "map", "World map")
    section:Stock("InterfaceOptionsObjectivesPanelAdvancedWorldMap")
    section:Stock("InterfaceOptionsObjectivesPanelMapQuestDifficulty")

    section = O.Section(quests, "minimap", "Minimap")
    section:Stock("InterfaceOptionsDisplayPanelRotateMinimap")
    section:Stock("InterfaceOptionsDisplayPanelShowClock")
end

-- ------------------------------------------------------------------ PvP
-- kills: CenturionKillAnnouncer.lua. killCam: CenturionKillCam.lua, which asks for its section on Timers and Meters.
-- match: CenturionMatchMusic.lua,
-- CenturionPlayOfTheGame.lua, CenturionVictoryPodium.lua. arenaScreen: CenturionArenaScreen.lua
local pvp = O.Page("CenturionMatchOptionsPanel", "PvP", 55,
    "When you kill or are killed, and during a battleground or arena.")
O.Slots(pvp, { "kills", "killCam", "match", "arenaScreen" })
O.Section(pvp, "match", "In battlegrounds and arenas")
display.routes = { match = pvp }
timers.routes = { killCam = pvp }

-- ------------------------------------------------------------------ Chat and Social
local social = UseStock(InterfaceOptionsSocialPanel)
O.Slots(social, { { "more", under = InterfaceOptionsSocialPanelChatMouseScroll, x = 2, y = -4 } })
do
    local section = O.Section(social, "more")
    section:Stock("InterfaceOptionsDisplayPanelDetailedLootInfo")
    section:Stock("InterfaceOptionsControlsPanelBlockTrades")
end

-- ------------------------------------------------------------------ Accessibility
local access = O.Page("CenturionAccessibilityOptionsPanel", "Accessibility", 65,
    "Options that make the game easier to see, hear and control.")
-- target: CenturionCombatInputOptions.lua
O.Slots(access, { "seeing", "target" })
do
    local section = O.Section(access, "seeing", "Seeing and hearing")
    section:Stock("InterfaceOptionsDisplayPanelColorblindMode")
    section:Stock("InterfaceOptionsDisplayPanelCinematicSubtitles")
end

-- ------------------------------------------------------------------ Help
local help = UseStock(InterfaceOptionsHelpPanel, "Tutorials, tips and error messages.")
O.Slots(help, { "help" })
do
    local section = O.Section(help, "help")
    section:Stock("InterfaceOptionsHelpPanelShowTutorials")
    section:Stock("InterfaceOptionsHelpPanelLoadingScreenTips")
    section:Stock("InterfaceOptionsHelpPanelShowLuaErrors")
    section:Place(InterfaceOptionsHelpPanelResetTutorials, 22, 0, 12)
end

-- ------------------------------------------------------------------ Video > Centurion Graphics
local function HasPack(selection, index)
    return math.floor(selection / 2 ^ (index - 1)) % 2 == 1
end

local activePacks, _, _, supportedPacks
if CenturionGetGraphicsPacks then
    activePacks, _, _, supportedPacks = CenturionGetGraphicsPacks()
end

local graphics = NewPanel("CenturionGraphicsPacksPanel", "Centurion Graphics",
    "HD art and a sharper interface. Changes apply at once.", 1, VideoOptionsFrame.panelContainer)
graphics.videoPage = true
OptionsFrame_AddCategory(VideoOptionsFrame, graphics)
O.Slots(graphics, { { "characters", 1 }, { "interface", 1 }, { "world", 2 }, { "silly", 2 } })

if activePacks ~= nil then
    local groups = {
        { "characters", "Characters & effects", {
            { 1, "HD Creatures", "Use the higher-detail creature models and textures." },
            { 6, "HD Player Models", "Use the higher-detail player character models." },
            { 3, "HD Spells", "Use the higher-detail spell effects." },
        } },
        { "world", "World", {
            { 2, "HD Textures", "Use the higher-resolution environment textures." },
            { 4, "HD Battlegrounds", "Use higher-detail battleground maps. Turns off Alt World." },
            { 7, "Alt World", "Use alternate terrain, environment art and skyboxes. Turns off HD Battlegrounds and Forever Skyboxes." },
        } },
    }

    if HasPack(supportedPacks or 0, 8) then
        table.insert(groups[2][3], 2, { 8, "Forever Weather",
            "Use Forever textures for rain, splashes, snow mist and sandstorm mist." })
    end

    if HasPack(supportedPacks or 0, 9) then
        table.insert(groups[2][3], { 9, "Forever Skyboxes",
            "Use available WoW Forever zone skyboxes. Turns off Alt World." })
    end

    local boxes = {}
    local refresh
    for _, group in ipairs(groups) do
        local section = O.Section(graphics, group[1], group[2])
        for _, item in ipairs(group[3]) do
            local index, label, tip = unpack(item)
            local box = section:Check("CenturionGraphicsPack" .. index, label, tip,
                function() return false end, function() end)
            box.index = index
            box.Load = function() end -- refresh sets every box from the client's answer
            box:SetScript("OnClick", function(self)
                local enabled = self:GetChecked() and true or false
                local accepted = CenturionSetGraphicsPack(self.index, enabled)
                if accepted then
                    PlaySound(enabled and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff")
                end
                refresh(true)
            end)
            boxes[index] = box
        end
    end

    local status = graphics:CreateFontString("CenturionGraphicsPacksStatus", "ARTWORK", "GameFontHighlightSmall")
    status:SetHeight(32)
    status:SetJustifyH("LEFT")
    status:SetJustifyV("TOP")
    status:SetNonSpaceWrap(true)
    O.Footer(graphics, status)

    local shownSelection, shownStatus, shownPending
    refresh = function(force)
        local active, message, requested = CenturionGetGraphicsPacks()
        if active == nil then return end
        requested = requested or active
        local pending = requested ~= active
        if not force and requested == shownSelection and message == shownStatus and pending == shownPending then return end
        shownSelection, shownStatus, shownPending = requested, message, pending
        for index, box in pairs(boxes) do
            box:SetChecked(HasPack(requested, index))
            if pending then box:Disable() else box:Enable() end
        end
        status:SetText(pending and "Applying graphics packs..." or message or "")
    end

    local nextRefresh = 0
    graphics:HookScript("OnShow", function() refresh(true) end)
    graphics:SetScript("OnUpdate", function()
        local now = GetTime()
        if now >= nextRefresh then
            nextRefresh = now + 0.15
            refresh(false)
        end
    end)
end

do
    local section = O.Section(graphics, "interface", "Interface")
    section:CVarCheck("CenturionHDFontsCheck", "centurionHDFonts", "HD fonts")
    section:CVarCheck("CenturionIconSnapCheck", "centurionIconSnap", "Sharp icons in text")
    section:CVarCheck("CenturionHDPortraitsCheck", "centurionHDPortraits", "HD portraits")
    section:Note("Takes effect after a restart.", 1, 24) -- in the label it ran into the Filters box

    -- SillyGraphics.cpp
    section = O.Section(graphics, "silly", "Filters")
    local silly = section:DropDown("CenturionSillyGraphicsDropDown", 130, {
        { "0", "Off" },
        { "1", "PlayStation 1" },
        { "2", "Game Boy" },
        { "3", "Pencil sketch" },
        { "4", "Toy world" },
    }, function() return GetCVar("sillyGraphics") end, function(value) SetCVar("sillyGraphics", value) end)
    silly.Default = function() SetCVar("sillyGraphics", GetCVarDefault("sillyGraphics")) end
end

-- ------------------------------------------------------------------ Video > Characters and Combat
local effects = NewPanel("CenturionEffectsPanel", "Characters and Combat",
    "How characters move, and how fights look and feel.", 1, VideoOptionsFrame.panelContainer)
effects.videoPage = true
OptionsFrame_AddCategory(VideoOptionsFrame, effects)
O.Slots(effects, { { "cloth", 1 }, { "sillymove", 1 }, { "fights", 2 } })
do
    -- A CVar from 0 (off) to 1 (the most), which the client reads as it goes
    local function Amount(section, name, label, cvar, tooltip)
        local slider = section:Slider(name, label, 0, 100, 5,
            function(value) return value < 1 and "Off" or format("%d%%", value) end,
            function() return (tonumber(GetCVar(cvar)) or 0) * 100 end,
            function(value) SetCVar(cvar, format("%.2f", value / 100)) end)
        slider.Default = function() SetCVar(cvar, GetCVarDefault(cvar)) end
        slider.tooltipText = tooltip
    end

    local section = O.Section(effects, "cloth", "Cloth & hair")
    Amount(section, "CenturionClothPhysicsSlider", "Swing", "clothPhysics", -- UnitCloth.cpp
        "How freely capes, robes, tabards and long hair swing with movement and wind.")
    -- BodyShape.cpp: the size is picked on the character creation screen
    Amount(section, "CenturionBodyJiggleSlider", "Body jiggle", "bodyJiggle",
        "How much the chest size or bulge that characters were created with moves by itself.")

    -- UnitSilly.cpp: only on this screen
    section = O.Section(effects, "sillymove", "Silly movement")
    local clowns = section:DropDown("CenturionSillyMovementDropDown", 130, {
        { "0", "Off" },
        { "2", "Silly run and fight" },
    }, function() return GetCVar("sillyMovement") == "0" and "0" or "2" end, function(value) SetCVar("sillyMovement", value) end)
    clowns.Default = function() SetCVar("sillyMovement", GetCVarDefault("sillyMovement")) end

    section = O.Section(effects, "fights", "Fights")
    Amount(section, "CenturionBattleWearSlider", "Battle Wear", "battleWear", -- UnitBattleWear.cpp
        "Blood, mud and snow on characters after a fight, a run over bare ground or a snowfall. Water washes it off.")
    -- UnitBloodSpray.cpp: works with Battle Wear at 0 too, the drops then leave no stains
    section:CVarCheck("CenturionBloodSprayCheck", "bloodSpray", "Blood Spray",
        "Blood flies out of whoever is hit in close combat. With Battle Wear on, it stains the characters it lands on.")
    Amount(section, "CenturionCrunchSlider", "Crunch", "crunch", -- UnitCrunch.cpp
        "How heavy critical hits for more than 1000 feel: a melee hit stands still for an instant, one you deal or take nudges the camera, and metal on metal sparks. The more damage, the heavier.")
    Amount(section, "CenturionDeathPhysicsSlider", "Death Physics", "ragdollDeaths", -- UnitRagdoll.cpp
        "How many bodies may go limp and drop their weapons at the same time. Lower is lighter on your computer; deaths beyond that play the usual animation. A body always ends up in the same place.")
end

-- ------------------------------------------------------------------ the list
-- The stock list is a local table of InterfaceOptionsFrame.lua, which can only be added to.
-- Its own refresh hands the table to the global securecall, so a stand-in for that one call
-- (which also ends the loop before it does anything) gets hold of it.
local function StockList()
    local list
    local real = securecall
    securecall = function(_, elements) list = list or elements end
    InterfaceOptionsOptionsFrame_RefreshCategories()
    securecall = real
    return list
end

local function Arrange()
    local list = StockList()
    if type(list) ~= "table" then return end

    -- what there is: the stock pages that registered, then ours
    local known, rest = {}, {}
    for _, page in ipairs(list) do
        known[page] = true
        table.insert(rest, page)
    end
    for index, page in ipairs(queued) do
        page.centurionIndex = index
    end
    table.sort(queued, function(a, b)
        if a.centurionOrder ~= b.centurionOrder then return a.centurionOrder < b.centurionOrder end
        return a.centurionIndex < b.centurionIndex
    end)
    for _, page in ipairs(queued) do
        if not known[page] then
            known[page] = true
            table.insert(rest, page)
        end
    end

    local placed, order = {}, {}
    local function Put(entry, parent)
        local page = _G[entry[1]]
        if not page or not known[page] then return end
        if page.name and page.name ~= entry[2] then renamed[page.name] = page end
        page.name = entry[2]
        page.parent = parent and parent.name or nil
        page.hidden = false
        local title = page.title or _G[entry[1] .. "Title"]
        if title and title.SetText then title:SetText(entry[2]) end
        placed[page] = true
        table.insert(order, page)
        return page
    end
    for _, entry in ipairs(LAYOUT) do
        local page = Put(entry)
        for _, child in ipairs(entry[3] or {}) do
            if Put(child, page) and page then
                page.hasChildren = true
                page.collapsed = false -- the whole list fits: nothing starts folded away
            end
        end
    end
    for name, instead in pairs(EMPTIED) do
        local page = _G[name]
        if page then
            page.hidden = true
            renamed[page], renamed[page.name] = _G[instead], _G[instead]
        end
    end
    -- a page LAYOUT does not name keeps its place among its kind, after the others
    for _, page in ipairs(rest) do
        if not placed[page] then table.insert(order, page) end
    end

    for index in ipairs(list) do list[index] = nil end
    for index, page in ipairs(order) do list[index] = page end
    InterfaceCategoryList_Update()
end

-- A stock control is set up by the page it was made on, at the first PLAYER_ENTERING_WORLD.
-- After that the page it is on now takes it over: its Defaults, Okay and Cancel.
local function HandOver()
    local target = {}
    for _, move in ipairs(moved) do target[move.control] = move.panel end
    local pages = {}
    for _, move in ipairs(moved) do pages[move.from] = true end
    for page in pairs(pages) do
        local kept = {}
        for _, control in ipairs(page.controls) do
            local panel = target[control]
            if panel and panel ~= page then
                table.insert(panel.controls, control)
            else
                table.insert(kept, control)
            end
        end
        page.controls = kept
    end
    moved = {}
end

local lister = CreateFrame("Frame")
lister:Hide()
lister:RegisterEvent("PLAYER_LOGIN")
lister:RegisterEvent("PLAYER_ENTERING_WORLD")
lister:SetScript("OnEvent", function(self, event)
    self:UnregisterEvent(event)
    if event == "PLAYER_LOGIN" then
        -- every module has loaded
        Arrange()
        listed = true
    else
        self:Show() -- one frame later every stock page has had the event
    end
end)
lister:SetScript("OnUpdate", function(self)
    self:Hide()
    HandOver()
end)
