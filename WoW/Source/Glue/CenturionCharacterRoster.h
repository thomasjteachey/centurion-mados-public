#pragma once

namespace CenturionClient {

// Claude ROSTER: the scripts' part of CharacterRoster.cpp: the room's light and sound, choosing a character in the
// scene, and the button that goes back to one.
inline constexpr char CharacterRosterScript[] = R"lua(
-- Down and away from the camera: the soft light of the room, the main light from the front, a rim from the flag.
RaceLights.FLAGROOMHORDE = {
    {1, 0,  0.00, 0.00, -1.00, 1.0, 0.42, 0.37, 0.34, 1.0, 0.00, 0.00, 0.00},
    {1, 0, -0.68, 0.42, -0.60, 1.0, 0.00, 0.00, 0.00, 1.0, 0.80, 0.70, 0.58},
    {1, 0,  0.80, 0.45, -0.40, 1.0, 0.00, 0.00, 0.00, 1.0, 0.45, 0.17, 0.10},
}
RaceLights.FLAGROOMALLIANCE = {
    {1, 0,  0.00, 0.00, -1.00, 1.0, 0.36, 0.38, 0.45, 1.0, 0.00, 0.00, 0.00},
    {1, 0, -0.68, 0.42, -0.60, 1.0, 0.00, 0.00, 0.00, 1.0, 0.76, 0.74, 0.70},
    {1, 0,  0.80, 0.45, -0.40, 1.0, 0.00, 0.00, 0.00, 1.0, 0.12, 0.26, 0.48},
}
CharModelGlowInfo.FLAGROOMHORDE = 0.15
CharModelGlowInfo.FLAGROOMALLIANCE = 0.15
GlueAmbienceTracks.FLAGROOMHORDE = GlueAmbienceTracks.ORC
GlueAmbienceTracks.FLAGROOMALLIANCE = GlueAmbienceTracks.NIGHTELF

local name = CharacterSelectUI:CreateFontString("CharacterGroupName", "OVERLAY", "GlueFontNormal")
name:Hide()

-- Selecting takes a click: a press that moves on turns the selected character, as it always did.
local pressed, pressedAt
local stockDown = CharacterSelectFrame_OnMouseDown
function CharacterSelectFrame_OnMouseDown(button)
    stockDown(button)
    if button == "LeftButton" then
        pressed = CharacterGroupAt()
        pressedAt = GetCursorPosition()
    end
end

local stockUp = CharacterSelectFrame_OnMouseUp
function CharacterSelectFrame_OnMouseUp(button)
    stockUp(button)
    if button == "LeftButton" then
        local index = pressed
        pressed = nil
        if index and index ~= CharacterSelect.selectedIndex and index == CharacterGroupAt()
            and math.abs(GetCursorPosition() - pressedAt) < 8 then
            CharacterSelect_SelectCharacter(index)
        end
    end
end

local stockUpdate = CharacterSelectFrame_OnUpdate
function CharacterSelectFrame_OnUpdate()
    stockUpdate()
    local index, x, y = CharacterGroupAt()
    if index and index ~= CharacterSelect.selectedIndex then
        name:SetText((GetCharacterInfo(index)))
        name:ClearAllPoints()
        local ui = CharacterSelectUI
        name:SetPoint("BOTTOM", ui, "BOTTOMLEFT", x * (ui:GetRight() - ui:GetLeft()), y * (ui:GetTop() - ui:GetBottom()) + 4)
        name:Show()
    else
        name:Hide()
    end
end

local switch = CreateFrame("Button", "CharacterGroupButton", CharacterSelectUI, "GlueButtonSmallTemplate")
switch:SetWidth(150)
switch:SetHeight(35)
switch:SetPoint("BOTTOMLEFT", CharacterSelectUI, "BOTTOMLEFT", 30, 62)
switch:Hide()

local function DrawSwitch()
    local choice, group = GetCharacterGroup()
    switch:SetText(group and "Show One" or "Show All")
    if choice then switch:Show() else switch:Hide() end
end

switch:SetScript("OnClick", function()
    local _, group = GetCharacterGroup()
    PlaySound("igMainMenuOptionCheckBoxOn")
    SetCharacterGroup(not group)
    CharacterSelect_SelectCharacter(CharacterSelect.selectedIndex, 1)
    DrawSwitch()
end)

local stockUpdateCharacterList = UpdateCharacterList
function UpdateCharacterList()
    stockUpdateCharacterList()
    DrawSwitch()
end
)lua";

}
