#pragma once

// Centurion (WoW Forever parity): the Monitor drop-down of the Resolution page, above Resolution as in Forever.
// "Primary" (gxMonitor 0) follows the Windows primary monitor; the rest are the monitors by name. A pick shows that
// monitor's resolutions and refresh rates at once and moves the game when Apply or Okay restarts the graphics.
// Runs at login and in game, on the stock page of each.
namespace CenturionClient {
inline constexpr const char* MonitorOptionScript = R"lua(
local frame, panel = VideoOptionsFrame, VideoOptionsResolutionPanel
local resolution, refresh = VideoOptionsResolutionPanelResolutionDropDown, VideoOptionsResolutionPanelRefreshDropDown
if not frame or not panel or not panel.controls or not resolution or not refresh
    or not GetMonitorCount or VideoOptionsResolutionPanelMonitorDropDown then return end
local login = frame:GetParent() == GlueParent

-- The login screen has its own copy of the drop-down code, which takes some arguments the other way round.
local prefix = login and "GlueDropDownMenu_" or "UIDropDownMenu_"
local Initialize, SetSelectedValue, SetSelectedID = _G[prefix.."Initialize"], _G[prefix.."SetSelectedValue"], _G[prefix.."SetSelectedID"]
local CreateInfo, AddButton = _G[prefix.."CreateInfo"], _G[prefix.."AddButton"]
local function Swapped(name)
    local call = _G[prefix..name]
    return function(menu, value)
        if login then call(value, menu) else call(menu, value) end
    end
end
local SetWidth, SetText, JustifyText = Swapped("SetWidth"), Swapped("SetText"), Swapped("JustifyText")

local PRIMARY = "Primary"

local menu = CreateFrame("Frame", "VideoOptionsResolutionPanelMonitorDropDown", panel,
    login and "GlueDropDownMenuTemplate" or "UIDropDownMenuTemplate")
-- The page is full. The general sentence under its title makes room; every other control stays where it was.
VideoOptionsResolutionPanelSubText:Hide()
menu:SetPoint("BOTTOMLEFT", resolution, "TOPLEFT", 0, 13)
menu:EnableMouse(true)
local label = menu:CreateFontString("VideoOptionsResolutionPanelMonitorDropDownLabel", "BACKGROUND", login and "OptionsFontSmall" or "GameFontNormalSmall")
label:SetPoint("BOTTOMLEFT", menu, "TOPLEFT", 21, 0)
label:SetText("Monitor")
SetWidth(menu, 300)
JustifyText(menu, "LEFT")
VideoOptionsResolutionPanelMonitorDropDownText:SetJustifyH("LEFT")  -- the login copy only moves the text

local tooltip = login and OptionsTooltip or GameTooltip
menu:SetScript("OnEnter", function(self)
    tooltip:SetOwner(self, "ANCHOR_RIGHT")
    tooltip:SetText("The monitor the game plays on. Primary follows the main display set in Windows.", nil, nil, nil, nil, 1)
end)
menu:SetScript("OnLeave", function() tooltip:Hide() end)

-- { [gxMonitor value] = text }, and the highest value
local function Monitors()
    local texts, last, seen = {[0] = PRIMARY}, GetMonitorCount() - 1, {}
    local names, primary = {}, {}
    for value = 1, last do
        local name, isPrimary = GetMonitorName(value + 1)
        names[value], primary[value] = name or "Monitor "..value, isPrimary
        seen[names[value]] = (seen[names[value]] or 0) + 1
    end
    for value = 1, last do
        local text = names[value]
        -- Two of the same model: their number tells them apart.
        if seen[text] > 1 then text = value..": "..text end
        if primary[value] then text = text.." ["..PRIMARY.."]" end
        texts[value] = text
    end
    return texts, last
end

-- The monitor in use. One that is not connected now counts as the primary one, as the client treats it.
local function Current()
    local value = tonumber(GetCVar("gxMonitor")) or 0
    return value < GetMonitorCount() and value or 0
end
local function Shown()
    return menu.newValue or menu.value
end

local Pick
local function Fill()
    local texts, last = Monitors()
    for value = 0, last do
        local info = CreateInfo()
        info.text, info.value, info.func = texts[value], value, Pick
        info.checked = value == Shown() and 1 or nil
        AddButton(info)
    end
end
local function Show()
    Initialize(menu, Fill)
    SetSelectedValue(menu, Shown())
    SetText(menu, Monitors()[Shown()] or PRIMARY)
end

local function Find(wanted, ...)
    for index = 1, select("#", ...) do
        if select(index, ...) == wanted then return index end
    end
end
local function NativeSize(monitor)
    local width, height, rate = GetMonitorDesktopMode(monitor)
    return width and width.."x"..height, rate
end

-- newValue equal to value is how the stock page marks "not changed"; with newValue nil it writes value back, and
-- the place of a resolution that is in no list is 1, the smallest.
-- The two lists under it, for the monitor now shown. A resolution the player chose stays if the new monitor has it;
-- one that was just the old monitor's own size becomes the new one's.
local function Follow(before)
    local size = select(resolution.newValue or resolution.value or 1, GetScreenResolutions())
    local rate = tonumber(refresh.newValue or refresh.value)
    local saved = menu.newValue == nil
    SetResolutionListMonitor(Shown())

    local native, nativeRate = NativeSize(Shown())
    local index
    if size ~= NativeSize(before) then index = Find(size, GetScreenResolutions()) end
    index = index or Find(native, GetScreenResolutions()) or select("#", GetScreenResolutions())
    if saved then
        -- Back on the monitor in use: what is set now, as if nothing had been touched.
        index = GetCurrentResolution()
        resolution.value, resolution.newValue = index, index
    else
        -- A place in another monitor's list: 0 is no place in any, so this always counts as a change.
        resolution.value, resolution.newValue = 0, index
    end
    Initialize(resolution, VideoOptionsResolutionPanelResolutionDropDown_Initialize)
    SetSelectedID(resolution, index, 1)

    if saved then
        rate = tonumber(GetCVar("gxRefresh"))
        refresh.value = rate
    elseif not Find(rate, GetRefreshRates()) then
        local count = select("#", GetRefreshRates())
        rate = Find(nativeRate, GetRefreshRates()) and nativeRate
            or count > 0 and (select(count, GetRefreshRates())) or rate
    end
    refresh.newValue = rate
    SetSelectedValue(refresh, rate)
    Initialize(refresh, VideoOptionsResolutionPanelRefreshDropDown_Initialize)
    SetSelectedValue(refresh, rate)
end

function Pick(button)
    local before, value = Shown(), button.value
    if value == before then return end
    menu.newValue = value ~= menu.value and value or nil
    Show()
    Follow(before)
    VideoOptionsFrameApply:Enable()
end

menu.type = CONTROLTYPE_DROPDOWN
menu.restart = true
menu.defaultValue = 0
menu.value = Current()
menu.GetValue = Current
function menu:SetValue(value)
    -- The page also writes back what has not changed: a monitor that is unplugged today must stay saved.
    if value ~= Current() then SetCVar("gxMonitor", value) end
end
function menu:RefreshValue()
    self.value, self.newValue = Current(), nil
    Show()
end
-- First, so that the resolution and the refresh rate after it are checked against the new monitor.
table.insert(panel.controls, 1, menu)

local okay, cancel, reload = panel.okay, panel.cancel, panel.refresh
panel.okay = function(...)
    okay(...)
    SetResolutionListMonitor()
end
panel.cancel = function(...)
    SetResolutionListMonitor()
    if menu.newValue then
        menu.newValue = nil
        resolution.value = GetCurrentResolution()
        resolution.newValue, refresh.newValue = resolution.value, refresh.value
    end
    cancel(...)
end
panel.refresh = function(...)
    SetResolutionListMonitor()
    reload(...)
end
Show()
)lua";
}
