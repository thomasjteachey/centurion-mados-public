#pragma once

namespace CenturionClient {

// Claude ROSTER: the scripts' part of CharacterRoster.cpp: the light and sound of each place, and choosing a character
// in the scene.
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
RaceLights.GROUPTWINPEAKSHORDE = RaceLights.FLAGROOMHORDE
RaceLights.GROUPTWINPEAKSALLIANCE = RaceLights.FLAGROOMALLIANCE
-- Outdoors: the sky, the sun from the left (behind clouds in Gilneas), and what the ground throws back.
RaceLights.GROUPARATHIHORDE = {
    {1, 0,  0.00, 0.00, -1.00, 1.0, 0.40, 0.42, 0.44, 1.0, 0.00, 0.00, 0.00},
    {1, 0, -0.60, 0.50, -0.70, 1.0, 0.00, 0.00, 0.00, 1.0, 0.92, 0.86, 0.72},
    {1, 0,  0.80, 0.20, -0.45, 1.0, 0.00, 0.00, 0.00, 1.0, 0.24, 0.28, 0.22},
}
RaceLights.GROUPARATHIALLIANCE = RaceLights.GROUPARATHIHORDE
RaceLights.GROUPGILNEASHORDE = {
    {1, 0,  0.00, 0.00, -1.00, 1.0, 0.40, 0.42, 0.46, 1.0, 0.00, 0.00, 0.00},
    {1, 0, -0.60, 0.50, -0.70, 1.0, 0.00, 0.00, 0.00, 1.0, 0.62, 0.64, 0.68},
    {1, 0,  0.80, 0.20, -0.45, 1.0, 0.00, 0.00, 0.00, 1.0, 0.20, 0.22, 0.28},
}
RaceLights.GROUPGILNEASALLIANCE = RaceLights.GROUPGILNEASHORDE

for _, room in ipairs({"FLAGROOM", "GROUPARATHI", "GROUPGILNEAS", "GROUPTWINPEAKS"}) do
    CharModelGlowInfo[room .. "HORDE"] = 0.15
    CharModelGlowInfo[room .. "ALLIANCE"] = 0.15
    GlueAmbienceTracks[room .. "HORDE"] = GlueAmbienceTracks.ORC
    GlueAmbienceTracks[room .. "ALLIANCE"] = GlueAmbienceTracks.NIGHTELF
end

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
)lua";

}
