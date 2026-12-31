#pragma once

// Centurion (WoW Forever parity): the options screen for
//  - the frame rate rows of Forever's "Advanced" section: Max Foreground FPS, Max Background FPS, Target FPS;
//  - Forever's "Base" / "Raid and Battleground" switch over the graphics settings (CenturionGraphicsProfile).
// The settings carry Forever's names, so a player finds them under the same labels; the tooltips are ours.
// The script runs after VideoOptionsScript, at login and in game; the switch is offered in game only.
namespace CenturionClient {
inline constexpr const char* GraphicsOptionsScript = R"lua(
local frame, effects, hd = VideoOptionsFrame, VideoOptionsEffectsPanel, VideoOptionsMadosPanel
if not frame or not effects or CenturionGraphicsOptions then return end
CenturionGraphicsOptions = {}
local login = frame:GetParent() == GlueParent

-- The glue API throws for a missing CVar. In game it returns nil.
local function Get(name)
    local ok, value = pcall(GetCVar, name)
    if ok then return value end
end
local function Sound(name)
    pcall(PlaySound, name)
end

-- ---------------------------------------------------------------------------------------------------------
-- Frame Rate (Forever's "Advanced"): Max Foreground FPS, Max Background FPS, Target FPS. As in Forever each row is a check box and a
-- slider from 8 to 200 FPS, the slider works only while the box is ticked, and a change applies at once.
-- ---------------------------------------------------------------------------------------------------------
if frame.panelContainer and OptionsFrame_AddCategory and Get("useTargetFPS") ~= nil and Get("useMaxFPS") ~= nil then
    local page = CreateFrame("Frame", "VideoOptionsAdvancedPanel", frame.panelContainer)
    page:Hide()
    page.name = "Frame Rate"
    local title = page:CreateFontString(nil, "ARTWORK", login and "OptionsFontLarge" or "GameFontNormalLarge")
    title:SetPoint("TOPLEFT", 16, -16)
    title:SetText(page.name)

    local rows = {}
    local function AddRow(index, text, use, cvar, checkTip, sliderTip)
        local name = "VideoOptionsAdvancedPanel"..cvar
        local ok, check = pcall(CreateFrame, "CheckButton", name.."Check", page, "OptionsCheckButtonTemplate")
        if not ok or not check then return end
        local slider = CreateFrame("Slider", name, page, "OptionsSliderTemplate")
        local y = -64 - (index - 1) * 40
        local label = page:CreateFontString(nil, "ARTWORK", login and "OptionsFontHighlightSmall" or "GameFontNormal")
        label:SetPoint("TOPLEFT", 18, y - 6)
        label:SetText(text)
        check:SetPoint("TOPLEFT", 172, y)
        check.tooltipText = checkTip
        slider:SetPoint("TOPLEFT", 204, y - 6)
        slider:SetWidth(180)
        slider:SetMinMaxValues(8, 200)
        slider:SetValueStep(1)
        slider.tooltipText = sliderTip
        local value = _G[name.."High"]
        _G[name.."Low"]:Hide()
        _G[name.."Text"]:Hide()
        value:ClearAllPoints()
        value:SetPoint("BOTTOMRIGHT", slider, "TOPRIGHT", 0, 1)
        value:SetTextColor(1, .82, 0)

        local row = {check = check, slider = slider, use = use, cvar = cvar}
        function row:Refresh()
            local on = Get(use) == "1"
            local fps = math.max(8, math.min(200, tonumber(Get(cvar)) or 60))
            check:SetChecked(on)
            slider.loading = true
            slider:SetValue(fps)
            slider.loading = nil
            value:SetText(string.format("%d FPS", fps))
            if on then
                slider:Enable()
                slider:SetAlpha(1)
            else
                slider:Disable()
                slider:SetAlpha(.5)
            end
        end
        check:SetScript("OnClick", function(self)
            local on = self:GetChecked() and true or false
            Sound(on and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff")
            SetCVar(use, on and "1" or "0")
            row:Refresh()
        end)
        slider:SetScript("OnValueChanged", function(self, pos)
            if self.loading then return end
            pos = math.floor(pos + .5)
            value:SetText(string.format("%d FPS", pos))
            SetCVar(cvar, pos)
        end)
        rows[#rows + 1] = row
    end

    AddRow(1, "Max Foreground FPS", "useMaxFPS", "maxFPS",
        "Caps the frame rate while the game window is the one you are using.",
        "The highest frame rate the game draws at while its window is in front.")
    AddRow(2, "Max Background FPS", "useMaxFPSBk", "maxFPSBk",
        "Caps the frame rate while another window is in front of the game.",
        "The highest frame rate the game draws at while it sits behind another window.")
    AddRow(3, "Target FPS", "useTargetFPS", "targetFPS",
        "Lets the game draw the world at a lower resolution when the frame rate drops under your target. The interface stays sharp.",
        "The frame rate to hold. When your graphics card cannot keep up, the world's resolution drops until this rate is back, and rises again when there is room.")

    local function noop() end
    page.okay, page.cancel = noop, noop
    page.refresh = function()
        for _, row in ipairs(rows) do row:Refresh() end
    end
    page.default = function()
        for _, row in ipairs(rows) do
            for _, name in ipairs({row.use, row.cvar}) do
                local ok, value = pcall(GetCVarDefault, name)
                if ok and value then SetCVar(name, value) end
            end
        end
    end
    CenturionGraphicsOptions.advanced, CenturionGraphicsOptions.rows = page, rows
    OptionsFrame_AddCategory(frame, page)
end

-- The list: the screen first, then the picture from broad to fine, and 3D glasses last. A page not named
-- here keeps its place in front of those.
if frame.categoryList and frame.categoryFrame then
    local place = {}
    for index, name in ipairs({"VideoOptionsResolutionPanel", "VideoOptionsAdvancedPanel", "VideoOptionsEffectsPanel",
        "VideoOptionsMadosPanel", "CenturionGraphicsPacksPanel", "", "VideoOptionsStereoPanel"}) do
        if _G[name] then place[_G[name]] = index end
    end
    for index, category in ipairs(frame.categoryList) do
        category.centurionPlace = (place[category] or 6) * 100 + index
    end
    table.sort(frame.categoryList, function(a, b) return a.centurionPlace < b.centurionPlace end)
    frame.categoryFrame:update()
end
)lua"
R"lua(
-- ---------------------------------------------------------------------------------------------------------
-- Base / Raid and Battleground. Forever shows two tabs over its graphics settings; the second one edits a
-- second copy of every setting, used in raids and battlegrounds while "Raid Graphics Quality" is ticked.
-- Here the settings live on two pages (Effects, and Lighting and Distance): both carry the tabs and share the choice.
-- A setting "x" has its copy in the cvar "RAIDx"; a setting the client only applies at the next start has
-- no copy and is greyed on the second tab.
-- ---------------------------------------------------------------------------------------------------------
if login or not GetGraphicsProfile or not effects.controls or not hd or not hd.SetProfile
    or Get("RAIDsettingsEnabled") == nil or not PanelTemplates_SelectTab then return end

local RAID = "RAID"
local CUSTOM = 6
local quality = VideoOptionsEffectsPanelQualitySlider
local box, label = VideoOptionsEffectsPanelQuality, VideoOptionsEffectsPanelQualityLabel
local apply = VideoOptionsFrameApply
if not quality or not box or not label or not apply then return end

local raid = false          -- the tab shown
local enabledNew            -- a ticked or cleared "Raid Graphics Quality" box not yet applied ("0" / "1")
local stash = {[false] = {}, [true] = {}}   -- per tab, what each control showed: {value, newValue}
local twinned, single = {}, {}              -- controls with and without a raid and battleground copy
local wasEnabled                            -- how the base tab left each control
local baseLevels, raidLevels
local tabs = {}

for _, control in ipairs(effects.controls) do
    control.baseCvar = control.cvar
end

local function Enabled(widget)
    local on = widget:IsEnabled()
    return on == 1 or on == true
end
local function RaidOn()
    return (enabledNew or Get("RAIDsettingsEnabled")) == "1"
end

-- Shows what a tab holds for one control without that counting as an edit.
local function Load(control, saved)
    local value, newValue
    if saved then
        value, newValue = saved.value, saved.newValue
    elseif control.type == CONTROLTYPE_CHECKBOX then
        value = GetCVar(control.cvar)
    else
        value = BlizzardOptionsPanel_GetCVarSafe(control.cvar)
        newValue = value
    end
    local shown = newValue
    if shown == nil then shown = value end
    if control.type == CONTROLTYPE_CHECKBOX then
        control:SetChecked(shown == "1" or shown == 1)
    elseif control.SetDisplayValue and shown ~= nil then
        control:SetDisplayValue(shown)
    end
    control.value, control.newValue = value, newValue
end

local function Split()
    twinned, single = {}, {}
    for _, control in ipairs(effects.controls) do
        if control ~= quality then
            local copy = control.baseCvar and Get(RAID..control.baseCvar)
            if copy ~= nil and copy ~= "" then
                twinned[#twinned + 1] = control
            else
                single[#single + 1] = control
            end
        end
    end
    -- The preset slider of the second tab moves only the settings that have a copy.
    baseLevels = baseLevels or GraphicsQualityLevels
    raidLevels = {}
    local has = {}
    for _, control in ipairs(twinned) do has[control] = true end
    for level, controls in pairs(baseLevels) do
        raidLevels[level] = {}
        for name, value in pairs(controls) do
            if has[_G[name]] then raidLevels[level][name] = value end
        end
    end
end

local function Look()
    local on = RaidOn()
    for _, pair in ipairs(tabs) do
        PanelTemplates_SelectTab(raid and pair.raid or pair.base)
        PanelTemplates_DeselectTab(raid and pair.base or pair.raid)
    end
    label:ClearAllPoints()
    label:SetPoint("TOPLEFT", box, "TOPLEFT", raid and 38 or 16, -8)
    label:SetPoint("RIGHT", box, "RIGHT", -16, 0)
    VideoOptionsEffectsPanelQualitySubText:SetWidth(raid and 328 or 350)  -- beside the check box it starts 22 further in
    if raid then
        CenturionGraphicsOptions.check:SetChecked(on)
        CenturionGraphicsOptions.check:Show()
        for _, control in ipairs(twinned) do
            if on then control:Enable() else control:Disable() end
        end
        for _, control in ipairs(single) do control:Disable() end
        if on then quality:Enable() else quality:Disable() end
    else
        CenturionGraphicsOptions.check:Hide()
        if wasEnabled then
            for control, was in pairs(wasEnabled) do
                if was then control:Enable() else control:Disable() end
            end
            wasEnabled = nil
        end
    end
    hd:SetProfile(raid and RAID or "", raid and not on)
    -- Not before the page has worked out its level: that call also moves the preset slider.
    if effects.videoQuality then VideoOptionsEffectsPanel_SetVideoQualityLabels(effects.videoQuality) end
end

local function SetTab(want)
    want = want and true or false
    if want == raid then
        Look()
        return
    end
    local applyOn = Enabled(apply)
    if want then
        GetGraphicsProfile()   -- every copy that can exist by now does
        Split()
        wasEnabled = {}
        for _, control in ipairs(effects.controls) do wasEnabled[control] = Enabled(control) end
    end
    for _, control in ipairs(twinned) do
        stash[raid][control] = {value = control.value, newValue = control.newValue}
    end
    stash[raid][quality] = {value = quality.value}
    raid = want
    GraphicsQualityLevels = raid and raidLevels or baseLevels
    for _, control in ipairs(twinned) do
        control.cvar = raid and RAID..control.baseCvar or control.baseCvar
        Load(control, stash[raid][control])
        stash[raid][control] = nil
    end
    VideoOptionsEffectsPanel_UpdateVideoQuality()
    local saved = stash[raid][quality]
    stash[raid][quality] = nil
    quality.value = saved and saved.value or quality:GetValue()
    quality.newValue = quality:GetValue()
    Look()
    if applyOn then apply:Enable() else apply:Disable() end
end
CenturionGraphicsOptions.SetTab = SetTab
CenturionGraphicsOptions.IsRaidTab = function() return raid end

hooksecurefunc("VideoOptionsEffectsPanel_SetVideoQualityLabels", function(level)
    level = level or CUSTOM
    label:SetText((raid and "Raid Graphics Quality" or "Base Game Quality")..": "
        ..(_G["VIDEO_QUALITY_LABEL"..level] or ""))
end)

-- "Raid Graphics Quality" check box: Forever's RAIDsettingsEnabled.
local check = CreateFrame("CheckButton", "VideoOptionsEffectsPanelRaidEnabled", effects, "OptionsSmallCheckButtonTemplate")
CenturionGraphicsOptions.check = check
check:SetPoint("TOPLEFT", box, "TOPLEFT", 10, -1)
check:SetHitRectInsets(0, 0, 0, 0)
check:SetFrameLevel(box:GetFrameLevel() + 2)
check.tooltipText = "Use the settings on this tab while you are in a raid or a battleground. Everywhere else the Base settings apply."
check:Hide()
check:SetScript("OnClick", function(self)
    local on = self:GetChecked() and "1" or "0"
    Sound(on == "1" and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff")
    enabledNew = on ~= Get("RAIDsettingsEnabled") and on or nil
    Look()
    apply:Enable()
end)

local function AddTabs(page, key)
    local pair = {}
    pair.raid = CreateFrame("Button", "VideoOptions"..key.."RaidTab", page, "OptionsFrameTabButtonTemplate")
    pair.raid:SetText("Raid and Battleground")
    pair.raid:SetPoint("TOPRIGHT", page, "TOPRIGHT", -8, -8)
    pair.base = CreateFrame("Button", "VideoOptions"..key.."BaseTab", page, "OptionsFrameTabButtonTemplate")
    pair.base:SetText("Base")
    pair.base:SetPoint("TOPRIGHT", pair.raid, "TOPLEFT", 6, 0)
    for _, tab in pairs(pair) do
        PanelTemplates_TabResize(tab, 0)
        local highlight = _G[tab:GetName().."HighlightTexture"]
        if highlight then highlight:SetWidth(tab:GetTextWidth() + 30) end
    end
    pair.raid:SetScript("OnClick", function()
        Sound("igCharacterInfoTab")
        SetTab(true)
    end)
    pair.base:SetScript("OnClick", function()
        Sound("igCharacterInfoTab")
        SetTab(false)
    end)
    tabs[#tabs + 1] = pair
end
AddTabs(effects, "EffectsPanel")
AddTabs(hd, "MadosPanel")

-- Okay, Cancel: each tab in turn through the page's own code, so both sets are saved or put back.
local function Both(method)
    return function(self, ...)
        local shown = raid
        method(self, ...)
        if raid then SetCVar("raidGraphicsQuality", effects.videoQuality or CUSTOM) end
        SetTab(not shown)
        method(self, ...)
        if raid then SetCVar("raidGraphicsQuality", effects.videoQuality or CUSTOM) end
        SetTab(shown)
    end
end
local okay, cancel, default, refresh = effects.okay, effects.cancel, effects.default, effects.refresh
local okayBoth, cancelBoth = Both(okay), Both(cancel)
effects.okay = function(self, ...)
    okayBoth(self, ...)
    -- Last, so the copies hold their new values when the switch takes effect.
    if enabledNew then
        SetCVar("RAIDsettingsEnabled", enabledNew)
        enabledNew = nil
    end
    Look()
end
effects.cancel = function(self, ...)
    enabledNew = nil
    cancelBoth(self, ...)
end
effects.default = function(self, ...)
    stash = {[false] = {}, [true] = {}}
    enabledNew = nil
    default(self, ...)
    -- Forever's defaults: the second set switched off and equal to the first.
    GetGraphicsProfile()
    for _, control in ipairs(effects.controls) do
        local name = control.baseCvar
        if name and Get(RAID..name) ~= nil and Get(name) ~= nil then SetCVar(RAID..name, Get(name)) end
    end
    SetCVar("RAIDsettingsEnabled", "0")
end
effects.refresh = function(self, ...)
    stash = {[false] = {}, [true] = {}}
    refresh(self, ...)
    Look()
end

local hdDefault = hd.default
hd.default = function(self, ...)
    hdDefault(self, ...)
    for _, slider in ipairs(hd.sliders or {}) do
        for _, name in ipairs({slider.key, slider.toggle}) do
            if Get(RAID..name) ~= nil and Get(name) ~= nil then SetCVar(RAID..name, Get(name)) end
        end
    end
end

-- Auto Detect measures this computer for the base settings.
local detect = VideoOptionsFrameAutoDetect
local click = detect and detect:GetScript("OnClick")
if click then
    detect:SetScript("OnClick", function(...)
        SetTab(false)
        click(...)
    end)
end

-- As in Forever the tab goes back to Base when another category is opened, and when the window closes.
for _, category in ipairs(frame.categoryList or {}) do
    if category ~= effects and category ~= hd and category.HookScript then
        category:HookScript("OnShow", function() SetTab(false) end)
    end
end
effects:HookScript("OnShow", Look)
hd:HookScript("OnShow", Look)
frame:HookScript("OnHide", function()
    stash = {[false] = {}, [true] = {}}
    enabledNew = nil
    SetTab(false)
end)
Look()
)lua";
}
