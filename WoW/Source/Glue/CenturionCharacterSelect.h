#pragma once

namespace CenturionClient {

inline constexpr char CharacterSelectScript[] = R"lua(
local panel = CharacterSelectCharacterFrame
local create = CharSelectCreateCharacterButton
local rowCount = MAX_CHARACTERS_DISPLAYED
local rows = {}
for i = 1, rowCount do
    local prefix = "CharSelectCharacterButton" .. i
    local textFrame = _G[prefix .. "ButtonText"]
    local zone = _G[prefix .. "ButtonTextLocation"]
    local mode = textFrame:CreateFontString(nil, "BORDER", "GlueFontNormalSmall")
    mode:SetWidth(90)
    mode:SetHeight(12)
    mode:SetJustifyH("LEFT")
    mode:SetPoint("LEFT", zone, "LEFT")
    mode:SetText("Tournament")
    mode:SetTextColor(1.0, 0.55, 0.2)
    mode:Hide()
    rows[i] = {
        button = _G[prefix],
        name = _G[prefix .. "ButtonTextName"],
        info = _G[prefix .. "ButtonTextInfo"],
        zone = zone,
        mode = mode,
        customize = _G["CharSelectCharacterCustomize" .. i],
        raceChange = _G["CharSelectRaceChange" .. i],
        factionChange = _G["CharSelectFactionChange" .. i],
    }
end

local scroll = CreateFrame("Slider", "CharSelectCharacterScrollBar", panel)
scroll:SetOrientation("VERTICAL")
scroll:SetWidth(16)
scroll:SetPoint("TOPRIGHT", panel, "TOPRIGHT", -10, -84)
scroll:SetPoint("BOTTOMRIGHT", panel, "BOTTOMRIGHT", -10, 84)
scroll:SetFrameLevel(rows[1].button:GetFrameLevel() + 2)
scroll:SetValueStep(1)
local thumb = scroll:CreateTexture(nil, "ARTWORK")
thumb:SetWidth(18)
thumb:SetHeight(24)
thumb:SetTexture("Interface\\Buttons\\UI-ScrollBar-Knob")
thumb:SetTexCoord(0.20, 0.80, 0.125, 0.875)
scroll:SetThumbTexture(thumb)
local scrollUp = CreateFrame("Button", "CharSelectCharacterScrollBarScrollUpButton", scroll, "GlueScrollUpButtonTemplate")
scrollUp:SetPoint("BOTTOM", scroll, "TOP")
local scrollDown = CreateFrame("Button", "CharSelectCharacterScrollBarScrollDownButton", scroll, "GlueScrollDownButtonTemplate")
scrollDown:SetPoint("TOP", scroll, "BOTTOM")
scroll:Hide()

local moveUp = CreateFrame("Button", "CharSelectMoveUpButton", panel, "GlueScrollUpButtonTemplate")
local moveDown = CreateFrame("Button", "CharSelectMoveDownButton", panel, "GlueScrollDownButtonTemplate")
moveDown:SetPoint("TOP", moveUp, "BOTTOM", 0, 2)
local function SetupMoveTooltip(button, label)
    button:SetFrameStrata("HIGH")
    button:SetScript("OnEnter", function(self)
        GlueTooltip_SetOwner(self)
        GlueTooltip_SetText(label)
    end)
    button:SetScript("OnLeave", function() GlueTooltip:Hide() end)
    button:Hide()
end
SetupMoveTooltip(moveUp, "Move up\n(Shift+Up)")
SetupMoveTooltip(moveDown, "Move down\n(Shift+Down)")

-- Display slots refer to the native character indices used by selection and services.
local order = {}
local offset = 0
local settingScroll = false
local usingCenturionList = false

local function VisibleRows()
    return create:IsShown() and rowCount - 1 or rowCount
end

local function SelectedPosition()
    for position, index in ipairs(order) do
        if index == CharacterSelect.selectedIndex then
            return position
        end
    end
end

local function DrawRows()
    local visible = VisibleRows()
    local maxOffset = math.max(0, #order - visible)
    offset = math.min(math.max(0, offset), maxOffset)
    local selectedRow
    for i, row in ipairs(rows) do
        row.customize:Hide()
        row.raceChange:Hide()
        row.factionChange:Hide()
        row.mode:Hide()
        row.button:UnlockHighlight()
        local index = i <= visible and order[offset + i]
        local name, race, class, level, zone, sex, ghost, customize, raceChange, factionChange, tournament
        if index then
            name, race, class, level, zone, sex, ghost, customize, raceChange, factionChange, tournament = GetCharacterInfo(index, true)
        end
        if name then
            row.button:SetText("")
            row.button:SetID(index)
            row.name:SetText(name)
            row.info:SetFormattedText(ghost and CHARACTER_SELECT_INFO_GHOST or CHARACTER_SELECT_INFO, level, class)
            if tournament then
                row.name:SetTextColor(1.0, 0.82, 0.0)
                row.zone:SetText("")
                row.mode:Show()
            else
                row.name:SetTextColor(0.45, 0.75, 1.0)
                row.zone:SetText(zone or "")
            end
            row.button:Show()
            if index == CharacterSelect.selectedIndex then
                row.button:LockHighlight()
                selectedRow = row.button
            end
            local service = factionChange and row.factionChange or raceChange and row.raceChange or customize and row.customize
            if service then
                service:SetID(index)
                service:Show()
            end
        else
            row.button:Hide()
        end
    end

    if maxOffset > 0 then
        settingScroll = true
        scroll:SetMinMaxValues(0, maxOffset)
        scroll:SetValue(offset)
        settingScroll = false
        if offset > 0 then scrollUp:Enable() else scrollUp:Disable() end
        if offset < maxOffset then scrollDown:Enable() else scrollDown:Disable() end
        scroll:Show()
    else
        scroll:Hide()
    end

    local position = SelectedPosition()
    if selectedRow and position and #order > 1 and IsConnectedToServer() then
        moveUp:ClearAllPoints()
        moveUp:SetPoint("TOPRIGHT", selectedRow, "TOPRIGHT", -52, -21)
        if position > 1 then moveUp:Enable() else moveUp:Disable() end
        if position < #order then moveDown:Enable() else moveDown:Disable() end
        moveUp:Show()
        moveDown:Show()
    else
        moveUp:Hide()
        moveDown:Hide()
    end
end

local function RevealSelection()
    local position = SelectedPosition()
    if position then
        offset = math.max(position - VisibleRows(), math.min(position - 1, offset))
    end
    DrawRows()
end

local function MoveSelected(delta)
    local position = SelectedPosition()
    local target = position and position + delta
    if not target or target < 1 or target > #order then
        return
    end

    local names = {}
    for i, index in ipairs(order) do
        local name = GetCharacterInfo(index)
        if not name then
            return
        end
        -- The server looks up the base character name. The label can include a surname.
        names[i] = name:match("^%S+")
    end
    names[position], names[target] = names[target], names[position]
    if CenturionGlueRequest("ORDER\t" .. table.concat(names, ",")) then
        order[position], order[target] = order[target], order[position]
        PlaySound("igMainMenuOptionCheckBoxOn")
        RevealSelection()
    end
end

moveUp:SetScript("OnClick", function() MoveSelected(-1) end)
moveDown:SetScript("OnClick", function() MoveSelected(1) end)
local function ScrollBy(delta)
    offset = offset + delta
    DrawRows()
end
scrollUp:SetScript("OnClick", function()
    ScrollBy(-1)
    PlaySound("UChatScrollButton")
end)
scrollDown:SetScript("OnClick", function()
    ScrollBy(1)
    PlaySound("UChatScrollButton")
end)
scroll:SetScript("OnValueChanged", function(_, value)
    if not settingScroll then
        offset = math.floor(value + 0.5)
        DrawRows()
    end
end)
local function OnMouseWheel(_, delta)
    if usingCenturionList and scroll:IsShown() then
        ScrollBy(-delta)
    end
end
local function SetCenturionRowLayout(enabled)
    panel:EnableMouseWheel(enabled)
    for _, row in ipairs(rows) do
        row.button:EnableMouseWheel(enabled)
        row.info:SetWidth(enabled and 180 or 217)
        row.zone:SetWidth(enabled and 180 or 217)
        if not enabled then
            row.name:SetTextColor(1.0, 0.82, 0.0)
            row.mode:Hide()
        end
    end
end
panel:HookScript("OnMouseWheel", OnMouseWheel)
scroll:EnableMouseWheel(true)
scroll:SetScript("OnMouseWheel", OnMouseWheel)
for _, row in ipairs(rows) do
    row.button:HookScript("OnMouseWheel", OnMouseWheel)
end

local stockUpdateCharacterList = UpdateCharacterList
function UpdateCharacterList()
    local limit = GetCenturionCharacterLimit()
    if not limit then
        if usingCenturionList then
            usingCenturionList = false
            order = {}
            offset = 0
            SetCenturionRowLayout(false)
            scroll:Hide()
            moveUp:Hide()
            moveDown:Hide()
            for i, row in ipairs(rows) do
                row.button:SetID(i)
                row.customize:SetID(i)
                row.raceChange:SetID(i)
                row.factionChange:SetID(i)
            end
        end
        return stockUpdateCharacterList()
    end
    if not usingCenturionList then
        usingCenturionList = true
        SetCenturionRowLayout(true)
    end

    local count = GetNumCharacters()
    order = {}
    for i = 1, count do
        order[i] = i
    end

    CharacterSelect.createIndex = count < limit and count + 1 or 0
    if CharacterSelect.createIndex > 0 and IsConnectedToServer() then
        create:SetID(CharacterSelect.createIndex)
        create:Show()
    else
        create:Hide()
    end

    local selected = CharacterSelect.selectedIndex
    if count == 0 then
        CharacterSelectDeleteButton:Disable()
        CharSelectEnterWorldButton:Disable()
        selected = 0
    else
        CharacterSelectDeleteButton:Enable()
        CharSelectEnterWorldButton:Enable()
        if CharacterSelect.selectLast == 1 then
            selected = count
        elseif selected < 1 or selected > count then
            selected = 1
        end
    end
    CharacterSelect.selectLast = 0
    CharacterSelect.selectedIndex = selected
    CharacterSelect_SelectCharacter(selected, 1)
end

local stockUpdateCharacterSelection = UpdateCharacterSelection
function UpdateCharacterSelection(self)
    if usingCenturionList and GetCenturionCharacterLimit() then
        if GetNumCharacters() == 0 then
            self.selectedIndex = 0
        end
        RevealSelection()
    else
        stockUpdateCharacterSelection(self)
    end
end

local stockOnKeyDown = CharacterSelect_OnKeyDown
function CharacterSelect_OnKeyDown(self, key)
    if usingCenturionList and GetCenturionCharacterLimit()
        and (key == "UP" or key == "DOWN" or key == "LEFT" or key == "RIGHT") then
        local delta = (key == "UP" or key == "LEFT") and -1 or 1
        if (key == "UP" or key == "DOWN") and IsShiftKeyDown() then
            MoveSelected(delta)
        elseif #order > 1 then
            local position = SelectedPosition() or 1
            CharacterSelect_SelectCharacter(order[(position - 1 + delta) % #order + 1])
        end
    else
        stockOnKeyDown(self, key)
    end
end
)lua";

}
