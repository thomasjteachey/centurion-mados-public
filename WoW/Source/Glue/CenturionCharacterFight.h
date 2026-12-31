#pragma once

namespace CenturionClient {

// Claude FIGHT: the scripts' part of CharacterFight.cpp: a black picture until the battleground is there, and the names of
// the player's own characters over their heads. Both lie on the character screen's model, below its lists and buttons.
inline constexpr char CharacterFightScript[] = R"lua(
local CLASS_COLOURS = {
    {0.78, 0.61, 0.43}, {0.96, 0.55, 0.73}, {0.67, 0.83, 0.45}, {1.00, 0.96, 0.41}, {1.00, 1.00, 1.00}, {0.77, 0.12, 0.23},
    {0.00, 0.44, 0.87}, {0.41, 0.80, 0.94}, {0.58, 0.51, 0.79}, [11] = {1.00, 0.49, 0.04},
}
local cover = CharacterSelect:CreateTexture("CharacterFightCover", "OVERLAY")
cover:SetTexture(0, 0, 0)
-- The battleground fills the whole window, the character screen on a very wide one only its middle.
cover:SetPoint("TOPLEFT", CharacterSelect, "TOPLEFT", -4000, 0)
cover:SetPoint("BOTTOMRIGHT", CharacterSelect, "BOTTOMRIGHT", 4000, 0)
cover:Hide()
local reading = CharacterSelect:CreateFontString("CharacterFightLoading", "OVERLAY", "GlueFontNormalLarge")
reading:SetPoint("CENTER", CharacterSelect, "CENTER", -120, 0)
reading:SetText("Loading the battleground...")
reading:Hide()
local names = {}

local function ShowFight(black, ...)
    if black and black > 0 then
        cover:SetAlpha(black)
        cover:Show()
    else
        cover:Hide()
    end
    if black == 1 then
        reading:Show()
    else
        reading:Hide()
    end
    -- Not GetWidth and GetHeight: this frame's are hundreds of times too large.
    local _, _, width, height = CharacterSelect:GetRect()
    local used = 0
    for i = 1, select("#", ...), 4 do
        local index, class, x, y = select(i, ...)
        used = used + 1
        local name = names[used]
        if not name then
            name = CharacterSelect:CreateFontString("CharacterFightName" .. used, "OVERLAY", "GlueFontNormalSmall")
            names[used] = name
        end
        local colour = CLASS_COLOURS[class] or CLASS_COLOURS[5]
        name:SetText((GetCharacterInfo(index)))
        name:SetTextColor(colour[1], colour[2], colour[3])
        name:SetAlpha(1 - black)
        name:ClearAllPoints()
        name:SetPoint("BOTTOM", CharacterSelect, "BOTTOMLEFT", x * (width or 0), y * (height or 0))
        name:Show()
    end
    for i = used + 1, #names do
        names[i]:Hide()
    end
end

local stockUpdate = CharacterSelectFrame_OnUpdate
function CharacterSelectFrame_OnUpdate(...)
    stockUpdate(...)
    ShowFight(CharacterFight())
end

local stockShow = CharacterSelect_OnShow
function CharacterSelect_OnShow(...)
    ShowFight(CharacterFight())
    stockShow(...)
end
)lua";

}
