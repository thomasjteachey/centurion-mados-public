#pragma once

namespace CenturionClient {

inline constexpr char CharacterRacesScript[] = R"lua(
local hiddenRace = {BLOODELF = true, DRAENEI = true}
local hordeRace = {ORC = true, SCOURGE = true, TAUREN = true, TROLL = true}
local raceButtons = {}
local stockPoints = {}
for index = 1, MAX_RACES do
    local button = _G["CharacterCreateRaceButton" .. index]
    raceButtons[index] = button
    stockPoints[index] = {button:GetPoint()}
end

local stockDecorations = {CharacterCreateBanners, CharacterCreateAllianceLabel, CharacterCreateHordeLabel}
local usingClassicGrid = false
local stockEnumerateRaces = CharacterCreateEnumerateRaces
function CharacterCreateEnumerateRaces(...)
    stockEnumerateRaces(...)
    if not GetCenturionCharacterLimit() then
        if usingClassicGrid then
            usingClassicGrid = false
            for index, button in ipairs(raceButtons) do
                button:ClearAllPoints()
                button:SetPoint(unpack(stockPoints[index]))
            end
            for _, region in pairs(stockDecorations) do
                region:Show()
            end
        end
        return
    end

    usingClassicGrid = true
    for _, region in pairs(stockDecorations) do
        region:Hide()
    end

    -- Centurion's faction templates group all classic races as Alliance. Use
    -- the race tokens for the legacy columns and keep each button's native ID.
    local nextRow = {[-50] = 0, [50] = 0}
    for arg = 1, select("#", ...), 3 do
        local _, fileString = select(arg, ...)
        local race = fileString:upper()
        local index = (arg + 2) / 3
        local button = raceButtons[index]
        if hiddenRace[race] then
            button:Hide()
        else
            local column = hordeRace[race] and 50 or -50
            local row = nextRow[column]
            button:ClearAllPoints()
            button:SetPoint("TOP", button:GetParent(), "TOP", column, -61 - row * 59)
            nextRow[column] = row + 1
        end
    end
end

local stockEnumerateClasses = CharacterCreateEnumerateClasses
function CharacterCreateEnumerateClasses(...)
    stockEnumerateClasses(...)
    if GetCenturionCharacterLimit() then
        for arg = 1, select("#", ...), 3 do
            local _, fileString = select(arg, ...)
            if fileString:upper() == "DEATHKNIGHT" then
                _G["CharacterCreateClassButton" .. ((arg + 2) / 3)]:Hide()
            end
        end
    end
end

local stockResetCustomization = ResetCharCustomize
function ResetCharCustomize(...)
    stockResetCustomization(...)
    if not GetCenturionCharacterLimit() then
        return
    end

    local _, race = GetNameForRace()
    if not hiddenRace[(race or ""):upper()] then
        return
    end

    local available = {GetAvailableRaces()}
    local _, _, class = GetSelectedClass()
    local matching = {}
    local firstEnabled
    for arg = 1, #available, 3 do
        if available[arg + 2] == 1 and not hiddenRace[available[arg + 1]:upper()] then
            local index = (arg + 2) / 3
            firstEnabled = firstEnabled or index
            if class and IsRaceClassValid(index, class) then
                matching[#matching + 1] = index
            end
        end
    end
    if #matching > 0 then
        SetSelectedRace(matching[math.random(#matching)])
    elseif firstEnabled then
        SetSelectedRace(firstEnabled)
    end
end
)lua";

}
