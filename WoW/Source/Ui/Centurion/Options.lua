local function NewPanel(globalName, name, parent)
    local panel = CreateFrame("Frame", globalName, UIParent)
    panel.name = name
    panel.parent = parent
    panel:Hide()

    local title = panel:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge")
    title:SetPoint("TOPLEFT", 16, -16)
    title:SetText(name)
    panel.title = title
    InterfaceOptions_AddCategory(panel)
    return panel
end

local function Heading(panel, text, anchor, offset)
    local line = panel:CreateFontString(nil, "ARTWORK", "GameFontNormal")
    line:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", 0, offset)
    line:SetText(text)
    return line
end

local function Check(panel, name, label, anchor, y, tooltip)
    local check = CreateFrame("CheckButton", name, panel, "InterfaceOptionsCheckButtonTemplate")
    check:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", 0, y)
    _G[name .. "Text"]:SetText(label)
    check.tooltipText = tooltip
    return check
end

local function BindCVar(panel, name, cvar, label, anchor, y, tooltip, onChange)
    local check = Check(panel, name, label, anchor, y, tooltip)
    check:SetScript("OnClick", function(self)
        local on = self:GetChecked() and "1" or "0"
        SetCVar(cvar, on)
        PlaySound(on == "1" and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff")
        if onChange then onChange(on == "1") end
    end)
    panel:HookScript("OnShow", function()
        local ok, value = pcall(GetCVar, cvar)
        check:SetChecked(ok and value == "1")
        if ok and value ~= nil then
            check:Enable()
        else
            check:Disable()
        end
    end)
    return check
end

local home = NewPanel("CenturionOptionsPanel", "Centurion")
NewPanel("CenturionUnitFrameOptionsPanel", "Unit Frames", home.name)
local controls = NewPanel("CenturionControlOptionsPanel", "Controls", home.name)

local clientOptions = {
    { "CenturionNameTagsCheck", "centurionNameTags", "Show World, Tournament and Bot above player names" },
    { "CenturionOutlineCheck", "centurionOutline", "Outline your target and the unit under the cursor" },
    { "CenturionSolidZoomCheck", "centurionSolidZoom", "Keep your character opaque when zoomed in" },
    { "CenturionHDPortraitsCheck", "centurionHDPortraits", "HD portraits (restart required)" },
    { "CenturionHDFontsCheck", "centurionHDFonts", "HD fonts" },
    { "CenturionIconSnapCheck", "centurionIconSnap", "Sharp icons in text" },
}
local anchor, offset = home.title, -9
for _, option in ipairs(clientOptions) do
    local name, cvar, label = unpack(option)
    anchor = BindCVar(home, name, cvar, label, anchor, offset)
    offset = -2
end

local function OpenPage(pageName)
    local page = _G[pageName]
    if not page then return end
    InterfaceOptionsFrame_OpenToCategory(page)
    -- The stock opener only checks the rows currently in the category list.
    if InterfaceOptionsFramePanelContainer.displayedPanel ~= page then
        InterfaceOptionsList_DisplayPanel(page)
        InterfaceOptionsFrameCategories.selection = page
        InterfaceCategoryList_Update()
    end
end

local function PageButton(parent, label, pageName, column, row, top)
    local button = CreateFrame("Button", nil, parent, "UIPanelButtonTemplate")
    button:SetSize(178, 22)
    button:SetPoint("TOPLEFT", parent, "TOPLEFT", 16 + column * 190, top - row * 28)
    button:SetText(label)
    button:SetScript("OnClick", function() OpenPage(pageName) end)
    parent:HookScript("OnShow", function()
        if _G[pageName] then button:Enable() else button:Disable() end
    end)
    return button
end

local function HasPack(selection, index)
    return math.floor(selection / 2 ^ (index - 1)) % 2 == 1
end

local activePacks, _, _, supportedPacks
if CenturionGetGraphicsPacks then
    activePacks, _, _, supportedPacks = CenturionGetGraphicsPacks()
end
local hasPacks = activePacks ~= nil
local pages = {
    {"Unit Frames", "CenturionUnitFrameOptionsPanel"},
    {"Controls", "CenturionControlOptionsPanel"},
    {"Gamepad", "CenturionGamePadPanel"},
    {"Gamepad Bindings", "CenturionGamePadButtonsPanel"},
    {"Auction House", "CenturionAuctionOptionsPanel"},
    {"PvP", "CenturionPvPOptionsPanel"},
    {"Interface Presets", "CenturionInterfaceOptionsPanel"},
}
if hasPacks then table.insert(pages, 1, {"Graphics Packs", "CenturionGraphicsPacksPanel"}) end
local more = home:CreateFontString(nil, "ARTWORK", "GameFontNormal")
more:SetPoint("TOPLEFT", 16, -298)
more:SetText("More settings")
for index, page in ipairs(pages) do
    PageButton(home, page[1], page[2], (index - 1) % 2, math.floor((index - 1) / 2), -315)
end

PageButton(controls, "Gamepad Settings", "CenturionGamePadPanel", 0, 2, -54)
PageButton(controls, "Gamepad Bindings", "CenturionGamePadButtonsPanel", 1, 2, -54)

-- Combat: WoW Forever's swing timer (CenturionSwingTimer.lua; the bars are set up in Edit Mode)
-- and Auto Shot for hunters. autoRangedCombat is the stock CVar behind Interface > Combat >
-- "Auto Attack/Auto Shot"; the client only acts on it since Auto Shot counts as its ranged attack.
local combat = controls:CreateFontString(nil, "ARTWORK", "GameFontNormal")
combat:SetPoint("TOPLEFT", 16, -150)
combat:SetText("Combat")
local swingTimer = BindCVar(controls, "CenturionSwingTimerCheck", "showSwingTimer", "Enable Swing Timer", combat, -6,
    "Show timing bars for your equipped weapon auto attacks, helping you see when your next swing or shot will occur. Move and resize the bars in Edit Mode.",
    function() if CenturionSwingTimer_Refresh then CenturionSwingTimer_Refresh() end end)
local rightClickShot = BindCVar(controls, "CenturionRightClickAutoShotCheck", "rightClickAutoShot",
    "Right-click starts Auto Shot", swingTimer, -2,
    "Right-clicking an enemy that is out of melee range starts Auto Shot. Up close it starts Auto Attack as before.")
BindCVar(controls, "CenturionAutoRangedCombatCheck", "autoRangedCombat",
    "Switch between Auto Attack and Auto Shot", rightClickShot, -2,
    "While you are attacking, switch to Auto Attack when your target comes into melee range and back to Auto Shot when it leaves.",
    function(on)
        -- keep the stock Combat page's own box in step
        local stock = InterfaceOptionsCombatPanelAutoRange
        if stock and stock.SetValue then
            pcall(function()
                stock:SetValue(on and "1" or "0")
                stock.newValue = nil
                BlizzardOptionsPanel_CheckButton_Refresh(stock)
            end)
        end
    end)

if hasPacks then
    local packs = NewPanel("CenturionGraphicsPacksPanel", "Graphics Packs", home.name)
    local groups = {
        { "Characters & effects", {
            { 1, "HD Creatures", "Use the higher-detail creature models and textures." },
            { 6, "HD Player Models", "Use the higher-detail player character models." },
            { 3, "HD Spells", "Use the higher-detail spell effects." },
        } },
        { "World", {
            { 2, "HD Textures", "Use the higher-resolution environment textures." },
            { 4, "HD Battlegrounds", "Use higher-detail battleground maps. Turns off Alt World." },
            { 7, "Alt World", "Use alternate terrain, environment art and skyboxes. Turns off HD Battlegrounds and Forever Skyboxes." },
        } },
    }

    if HasPack(supportedPacks or 0, 8) then
        table.insert(groups[2][2], 2, { 8, "Forever Weather",
            "Use Forever textures for rain, splashes, snow mist and sandstorm mist." })
    end

    if HasPack(supportedPacks or 0, 9) then
        table.insert(groups[2][2], { 9, "Forever Skyboxes",
            "Use available WoW Forever zone skyboxes. Turns off Alt World." })
    end

    local boxes = {}
    local anchor = packs.title
    local refresh
    for _, section in ipairs(groups) do
        anchor = Heading(packs, section[1], anchor, -13)
        for _, item in ipairs(section[2]) do
            local index, label, tip = unpack(item)
            local box = Check(packs, "CenturionGraphicsPack" .. index, label, anchor, -2, tip)
            box.index = index
            box:SetScript("OnClick", function(self)
                local enabled = self:GetChecked() and true or false
                local accepted = CenturionSetGraphicsPack(self.index, enabled)
                if accepted then
                    PlaySound(enabled and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff")
                end
                refresh(true)
            end)
            boxes[index] = box
            anchor = box
        end
    end

    local status = packs:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall")
    status:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", 4, -12)
    status:SetPoint("RIGHT", packs, "RIGHT", -20, 0)
    status:SetHeight(32)
    status:SetJustifyH("LEFT")
    status:SetJustifyV("TOP")
    status:SetNonSpaceWrap(true)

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
    packs:SetScript("OnShow", function() refresh(true) end)
    packs:SetScript("OnUpdate", function()
        local now = GetTime()
        if now >= nextRefresh then
            nextRefresh = now + 0.15
            refresh(false)
        end
    end)
end
