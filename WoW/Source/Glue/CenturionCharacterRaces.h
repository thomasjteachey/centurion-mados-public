#pragma once

namespace CenturionClient {

inline constexpr char CharacterRacesScript[] = R"lua(
local hiddenRace = {BLOODELF = true, DRAENEI = true}
local hordeRace = {ORC = true, SCOURGE = true, TAUREN = true, TROLL = true, WINDSHAPER = true}

-- Eternity has two races more: the High Order (23, token SKYBORNE) and the Windshapers (24). Whether they are offered is up to the
-- realm's own tables; everywhere else these buttons stay hidden. Their art is in the realm's pack.
local stockRaces = MAX_RACES
MAX_RACES = stockRaces + 2
for index = stockRaces + 1, MAX_RACES do
    local before = _G["CharacterCreateRaceButton" .. index - 1]
    local button = CreateFrame("CheckButton", "CharacterCreateRaceButton" .. index, before:GetParent(), "CharacterCreateRaceButtonTemplate")
    button:SetID(index)
    button:SetPoint("TOPLEFT", before, "BOTTOMLEFT", 0, -21)
    button:Hide()
end

local stockIcons = "Interface\\Glues\\CharacterCreate\\UI-CharacterCreate-Races"
local ownIcons = "Interface\\Glues\\CharacterCreate\\UI-CharacterCreate-Skyborne"
RACE_ICON_TCOORDS.SKYBORNE_MALE = {0, 0.5, 0, 0.5}
RACE_ICON_TCOORDS.SKYBORNE_FEMALE = {0.5, 1, 0, 0.5}
RACE_ICON_TCOORDS.WINDSHAPER_MALE = {0, 0.5, 0.5, 1}
RACE_ICON_TCOORDS.WINDSHAPER_FEMALE = {0.5, 1, 0.5, 1}
local function IconsOf(race)
    return (race == "SKYBORNE" or race == "WINDSHAPER") and ownIcons or stockIcons
end

RACE_INFO_SKYBORNE = "The High Order are the heirs of the Highborne scholars of Eldre'Thalas. For thousands of years their people lived hidden among the clouds, on an island the spirits of the wind kept aloft. When the spirits vanished, the High Order saw how helpless the Skyborne had become without them. Now a new generation returns to Azeroth to win back the arcane knowledge its ancestors lost, so that the Skyborne may one day stand on their own."
RACE_INFO_WINDSHAPER = "The Windshapers descend from the first high elves to receive the gift of skysight from the spirits of the wind. For thousands of years those spirits carried their island home, Zephras Isle, through the skies of Skywall. Then they fell silent, and were gone. Now a new generation of Windshapers comes down to Azeroth to find out what became of its lost teachers, and to keep alive the ways they taught."
ABILITY_INFO_SKYBORNE1 = "- May draw on leylines to recover health and mana faster."
ABILITY_INFO_WINDSHAPER1 = "- May draw on the elements to move faster."
for _, race in ipairs({"SKYBORNE", "WINDSHAPER"}) do
    _G["ABILITY_INFO_" .. race .. "2"] = "- May glide down through the air."
    _G["ABILITY_INFO_" .. race .. "3"] = "- Attacks and casts spells faster."
    _G["ABILITY_INFO_" .. race .. "4"] = "- Deals more damage to elementals."
end

-- The backdrop of both; the character list uses it as well.
GlueAmbienceTracks.SKYBORNE = GlueAmbienceTracks.NIGHTELF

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
    for arg = 1, select("#", ...), 3 do
        local _, fileString = select(arg, ...)
        local icons = IconsOf(fileString:upper())
        local name = "CharacterCreateRaceButton" .. (arg + 2) / 3
        _G[name .. "NormalTexture"]:SetTexture(icons)
        _G[name .. "PushedTexture"]:SetTexture(icons)
    end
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

hooksecurefunc("SetCharacterRace", function()
    -- this one sits in a ring: each sheet has a second copy with round pictures
    local _, race = GetNameForRace()
    CharacterCreateRaceIcon:SetTexture(IconsOf((race or ""):upper()) .. "Round")
end)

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
