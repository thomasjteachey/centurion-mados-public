-- Centurion options: Interface > Game > Centurion.
--
-- The pages, in the order of the list (what a player reaches for first comes first):
--
--   Centurion          Edit Mode; WoW Forever style windows; what is drawn in the world
--     Combat           timers and meters for a fight: swing timer, Auto Shot; how hits feel; kill cam
--                      (the Cooldown Manager and Damage Meter switches belong here too)
--     Battlegrounds    what a match brings with it: its music, Play of the Game, the victory podium
--     Unit Frames      what is drawn on unit frames: combo points, diminishing returns icons
--     Graphics         the HD packs and the HD interface switches
--     Sprays           CenturionSprays.lua, on a realm that has them (it joins the list after login)
--     Gamepad          GamePadOptions.lua
--     Gamepad Bindings GamePadOptions.lua
--     Auction House    CENTURION_Options.lua
--     Presets          CENTURION_Options.lua
--
-- Rules for anything added later:
--   * One setting, one place. If a stock Interface page already has the box, do not add a
--     second one here.
--   * A page is named for what the player is doing, and holds only that. A page that is
--     full gets a sibling; nothing spills onto an unrelated page.
--   * A page is a column of sections. Each section has a slot, and the page lists its slots
--     in order, so where a section sits does not depend on which module loads first. A
--     module fills its section with CenturionOptions.Section(page, slot, heading) and the
--     section's own methods (Check, CVarCheck, Slider, DropDown, Button, Note, Row).
--   * A module with a page of its own makes it with CenturionOptions.Page (or builds the
--     frame itself and hands it to CenturionOptions.Register) with a place in the order.
--     Pages go into the list at login, sorted, whatever order the modules loaded in.
--
-- The stock panel container is 413 x 428: every page is laid out to fit it.

CenturionOptions = {}
local O = CenturionOptions

local LEFT = 16            -- page margin
local WIDTH = 381          -- 413 less both margins
local COLUMN_WIDTH = 186   -- a page with two columns
local COLUMN_STEP = 195
local SECTION_GAP = 14

-- ------------------------------------------------------------------ pages
local home
local children = {}        -- the pages under Centurion
local listed = false       -- true once they are in the Interface list

local function LoadWidgets(panel)
    for _, widget in ipairs(panel.widgets) do
        widget:Load()
    end
end

local function NewPanel(globalName, name, subtitle, subtitleLines)
    local panel = CreateFrame("Frame", globalName, UIParent)
    panel.name = name
    panel:Hide()
    panel.widgets = {}
    panel.sections = {}
    panel.slots = {}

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

    panel:SetScript("OnShow", LoadWidgets)
    return panel
end

-- Selecting Centurion, or landing on one of its pages, opens its part of the list; the
-- stock list keeps a parent's pages folded away until its + is clicked.
local expander = CreateFrame("Frame")
expander:Hide()
expander:SetScript("OnUpdate", function(self)
    self:Hide()
    if not home.collapsed or not InterfaceOptionsFrameCategories then return end
    local toggled = false
    if InterfaceOptionsListButton_ToggleSubCategories then
        for _, button in ipairs(InterfaceOptionsFrameCategories.buttons or {}) do
            if button.element == home and button:IsShown() then
                InterfaceOptionsListButton_ToggleSubCategories(button)
                toggled = true
                break
            end
        end
    end
    if not toggled then
        -- its row is scrolled out of the list
        home.collapsed = false
        for _, page in ipairs(children) do
            page.hidden = false
        end
        InterfaceCategoryList_Update()
    end
    -- Centurion is the last group of the list: scroll to its end so every page shows
    local bar = InterfaceOptionsFrameCategoriesListScrollBar
    if bar and InterfaceOptionsFrameCategoriesList and InterfaceOptionsFrameCategoriesList:IsShown() then
        local _, last = bar:GetMinMaxValues()
        bar:SetValue(last)
    end
end)

local function Expand()
    expander:Show()
end

-- A page built elsewhere joins the list here. order: see the list at the top of this file.
function O.Register(panel, order)
    panel.parent = home.name
    panel.centurionOrder = order or 1000
    table.insert(children, panel)
    panel:HookScript("OnShow", Expand)
    if listed then
        -- The stock list puts a page straight under the one it names as its parent. To land in its
        -- place it names the page before it for that moment.
        local before
        for _, page in ipairs(children) do
            if page ~= panel and page.centurionOrder <= panel.centurionOrder
                and (not before or page.centurionOrder > before.centurionOrder) then
                before = page
            end
        end
        if before then
            local name = before.name
            before.name, panel.parent = "CenturionPageBefore", "CenturionPageBefore"
            InterfaceOptions_AddCategory(panel)
            before.name, panel.parent = name, home.name
            before.hasChildren, before.collapsed = nil, nil
            panel.hidden = home.collapsed
            InterfaceCategoryList_Update()
        else
            InterfaceOptions_AddCategory(panel)
        end
    end
    return panel
end

-- A page under Centurion: title, optional subtitle, panel.widgets loaded whenever it shows.
function O.Page(globalName, name, order, subtitle, subtitleLines)
    return O.Register(NewPanel(globalName, name, subtitle, subtitleLines), order)
end

-- Opens the options window on a page, also when the list has not drawn its row yet.
function O.Open(page)
    if type(page) == "string" then page = _G[page] end
    if not page then return end
    InterfaceOptionsFrame_OpenToCategory(page)
    if InterfaceOptionsFramePanelContainer.displayedPanel ~= page then
        InterfaceOptionsList_DisplayPanel(page)
        InterfaceOptionsFrameCategories.selection = page
        InterfaceCategoryList_Update()
    end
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
            local column = slot.column or 1
            local y = bottoms[column] and (bottoms[column] - SECTION_GAP) or panel.contentTop
            section:ClearAllPoints()
            section:SetPoint("TOPLEFT", panel, "TOPLEFT", LEFT + (column - 1) * COLUMN_STEP, y)
            bottoms[column] = y - section.used
            if bottoms[column] < lowest then lowest = bottoms[column] end
        end
    end
    if panel.footer then
        panel.footer:ClearAllPoints()
        panel.footer:SetPoint("TOPLEFT", panel, "TOPLEFT", LEFT + 4, lowest - 12)
        panel.footer:SetPoint("RIGHT", panel, "RIGHT", -20, 0)
    end
end

-- Names a page's sections in the order they sit. A slot is a key, or { key, column } on a
-- page with two columns.
function O.Slots(panel, slots)
    for _, slot in ipairs(slots) do
        if type(slot) == "table" then
            table.insert(panel.slots, { key = slot[1], column = slot[2] })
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
    self:Place(check, 26, (indent or 0) - 2, 2)
    return self:Widget(check)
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
function O.Section(panel, key, heading)
    local section = panel.sections[key]
    if section then return section end
    local known = false
    for _, slot in ipairs(panel.slots) do
        if slot.key == key then known = true end
    end
    if not known then
        table.insert(panel.slots, { key = key })
    end
    section = CreateFrame("Frame", nil, panel)
    section:SetWidth(panel.columns and COLUMN_WIDTH or WIDTH)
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

-- ------------------------------------------------------------------ Centurion (home)
home = NewPanel("CenturionOptionsPanel", "Centurion", "More pages are listed under Centurion on the left.")
home:HookScript("OnShow", Expand)
InterfaceOptions_AddCategory(home)
O.home = home
-- forever: the character window, nameplates and player cast bar modules add their boxes
O.Slots(home, { "editMode", "forever", "world" })

do
    local section = O.Section(home, "editMode")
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
end

O.Section(home, "forever", "WoW Forever style")

do
    local section = O.Section(home, "world", "In the world")
    section:CVarCheck("CenturionNameTagsCheck", "centurionNameTags",
        "Show World, Tournament and Bot above player names")
    section:CVarCheck("CenturionOutlineCheck", "centurionOutline",
        "Outline your target and the unit under the cursor")
    section:CVarCheck("CenturionSolidZoomCheck", "centurionSolidZoom",
        "Keep your character opaque when zoomed in")
end

-- ------------------------------------------------------------------ Combat
-- Forever keeps these switches on one page ("Advanced Options"), in this order: Cooldown
-- Manager, Swing Timer, Damage Meter. Auto Shot is ours.
local combat = O.Page("CenturionCombatOptionsPanel", "Combat", 10,
    "Timers and meters for a fight. Place them in Edit Mode.")
O.Slots(combat, { "cooldownViewer", "swingTimer", "damageMeter", "autoShot", "crunch", "killCam" })

do
    -- WoW Forever's swing timer (CenturionSwingTimer.lua)
    local section = O.Section(combat, "swingTimer", "Swing timer")
    section:CVarCheck("CenturionSwingTimerCheck", "showSwingTimer", "Enable Swing Timer",
        "Show timing bars for your equipped weapon auto attacks, helping you see when your next swing or shot will occur. Move and resize the bars in Edit Mode.",
        function() if CenturionSwingTimer_Refresh then CenturionSwingTimer_Refresh() end end)
end

do
    -- The other Auto Shot switch, autoRangedCombat, is the stock box on Interface > Combat
    -- (the client acts on it since Auto Shot counts as its ranged attack). It is not
    -- repeated here.
    local section = O.Section(combat, "autoShot", "Auto Shot")
    section:CVarCheck("CenturionRightClickAutoShotCheck", "rightClickAutoShot", "Right-click starts Auto Shot",
        "Right-clicking an enemy that is out of melee range starts Auto Shot. Up close it starts Auto Attack as before.")
    section:Note("Switching to Auto Attack when the target closes in is Interface > Combat > "
        .. (AUTO_RANGED_COMBAT_TEXT or "Auto Attack/Auto Shot") .. ".", 2, 26)
end

do
    -- UnitCrunch.cpp reads the CVar at every hit: 0 is off, 1 the most
    local section = O.Section(combat, "crunch", "Hits")
    local slider = section:Slider("CenturionCrunchSlider", "Crunch", 0, 100, 5,
        function(value) return value < 1 and "Off" or format("%d%%", value) end,
        function() return (tonumber(GetCVar("crunch")) or 0) * 100 end,
        function(value) SetCVar("crunch", format("%.2f", value / 100)) end)
    slider.tooltipText = "How heavy critical hits for more than 1000 feel: a melee hit stands still for an instant, one you deal or take nudges the camera, and metal on metal sparks. The more damage, the heavier."
end

-- ------------------------------------------------------------------ Battlegrounds
-- match: CenturionMatchMusic.lua, CenturionPlayOfTheGame.lua, CenturionVictoryPodium.lua.
local match = O.Page("CenturionMatchOptionsPanel", "Battlegrounds", 15,
    "What battlegrounds and arenas bring with them.")
O.Slots(match, { "match" })

-- ------------------------------------------------------------------ Unit Frames
-- comboPoints: ComboPoints.lua. diminish: CENTURION_Options.lua (the Diminish module).
local unitFrames = O.Page("CenturionUnitFrameOptionsPanel", "Unit Frames", 20,
    "Extras on your frame and your target's frame.")
O.Slots(unitFrames, { "comboPoints", "diminish" })

-- ------------------------------------------------------------------ Graphics
local function HasPack(selection, index)
    return math.floor(selection / 2 ^ (index - 1)) % 2 == 1
end

local activePacks, _, _, supportedPacks
if CenturionGetGraphicsPacks then
    activePacks, _, _, supportedPacks = CenturionGetGraphicsPacks()
end

local graphics = O.Page("CenturionGraphicsPacksPanel", "Graphics", 30,
    "HD art packs and a sharper interface.")
O.Slots(graphics, { { "characters", 1 }, { "interface", 1 }, { "world", 2 }, { "cloth", 2 } })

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
    -- UnitCloth.cpp reads the CVar every frame: 0 is off, 1 the most
    local section = O.Section(graphics, "cloth", "Cloth & hair")
    local slider = section:Slider("CenturionClothPhysicsSlider", "Swing", 0, 100, 5,
        function(value) return value < 1 and "Off" or format("%d%%", value) end,
        function() return (tonumber(GetCVar("clothPhysics")) or 0) * 100 end,
        function(value) SetCVar("clothPhysics", format("%.2f", value / 100)) end)
    slider.tooltipText = "How freely capes, robes, tabards and long hair swing with movement and wind."

    -- BodyShape.cpp: the size is picked on the character creation screen
    local jiggle = section:Slider("CenturionBodyJiggleSlider", "Body jiggle", 0, 100, 5,
        function(value) return value < 1 and "Off" or format("%d%%", value) end,
        function() return (tonumber(GetCVar("bodyJiggle")) or 0) * 100 end,
        function(value) SetCVar("bodyJiggle", format("%.2f", value / 100)) end)
    jiggle.tooltipText = "How much the chest size or bulge that characters were created with moves by itself."
end

do
    -- UnitBattleWear.cpp reads the CVar every frame: 0 is off, 1 the most
    local section = O.Section(graphics, "characters", "Characters & effects")
    local slider = section:Slider("CenturionBattleWearSlider", "Battle Wear", 0, 100, 5,
        function(value) return value < 1 and "Off" or format("%d%%", value) end,
        function() return (tonumber(GetCVar("battleWear")) or 0) * 100 end,
        function(value) SetCVar("battleWear", format("%.2f", value / 100)) end)
    slider.tooltipText = "Blood, mud and snow on characters after a fight, a run over bare ground or a snowfall. Water washes it off."
    -- UnitBloodSpray.cpp: works with Battle Wear at 0 too, the drops then leave no stains
    section.used = section.used - 4 -- close under its slider; the page has no room for more either
    section:CVarCheck("CenturionBloodSprayCheck", "bloodSpray", "Blood Spray",
        "Blood flies out of whoever is hit in close combat. With Battle Wear on, it stains the characters it lands on.")
end

do
    local section = O.Section(graphics, "interface", "Interface")
    section:CVarCheck("CenturionHDFontsCheck", "centurionHDFonts", "HD fonts")
    section:CVarCheck("CenturionIconSnapCheck", "centurionIconSnap", "Sharp icons in text")
    section:CVarCheck("CenturionHDPortraitsCheck", "centurionHDPortraits", "HD portraits (restart required)")

    local video = graphics:CreateFontString(nil, "ARTWORK", "GameFontDisableSmall")
    video:SetPoint("BOTTOMLEFT", graphics, "BOTTOMLEFT", LEFT, 16)
    video:SetText("Lighting, shadows and view distance are under Video > Mados HD.")
end

do
    -- UnitRagdoll.cpp reads the CVar at every death: 0 is off, 1 all of it. Down here because it shares a row with
    -- what else is under Hits.
    local section = O.Section(combat, "crunch", "Hits")
    local slider = section:Slider("CenturionDeathPhysicsSlider", "Death Physics", 0, 100, 5,
        function(value) return value < 1 and "Off" or format("%d%%", value) end,
        function() return (tonumber(GetCVar("ragdollDeaths")) or 0) * 100 end,
        function(value) SetCVar("ragdollDeaths", format("%.2f", value / 100)) end, 1)
    slider.tooltipText = "How many bodies may go limp and drop their weapons at the same time. Lower is lighter on your computer; deaths beyond that play the usual animation. A body always ends up in the same place."
end

-- ------------------------------------------------------------------ into the list
-- A page goes straight under its parent, so the last one added ends up first: add them
-- from the bottom of the order up. Every module has loaded by PLAYER_LOGIN. A page that a
-- module adds to the list by itself (parent "Centurion") lands below these.
local lister = CreateFrame("Frame")
lister:RegisterEvent("PLAYER_LOGIN")
lister:SetScript("OnEvent", function(self)
    self:UnregisterEvent("PLAYER_LOGIN")
    if listed then return end
    listed = true
    local sorted = {}
    for index, page in ipairs(children) do
        page.centurionIndex = index
        sorted[index] = page
    end
    table.sort(sorted, function(a, b)
        if a.centurionOrder ~= b.centurionOrder then return a.centurionOrder > b.centurionOrder end
        return a.centurionIndex > b.centurionIndex
    end)
    for _, page in ipairs(sorted) do
        InterfaceOptions_AddCategory(page)
    end
end)
