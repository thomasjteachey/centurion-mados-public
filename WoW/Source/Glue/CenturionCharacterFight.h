#pragma once

namespace CenturionClient {

// Claude FIGHT: the scripts' part of CharacterFight.cpp: the place's own loading picture until the battleground is there, and
// the names of the player's own characters over their heads. Both lie on the character screen's model, below its lists and buttons.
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
-- In the order they are drawn: the picture, a shade under the name, and the game's loading bar.
local picture = CharacterSelect:CreateTexture("CharacterFightPicture", "OVERLAY")
picture:SetPoint("CENTER", CharacterSelect, "CENTER", 0, 0)
local shade = CharacterSelect:CreateTexture("CharacterFightShade", "OVERLAY")
shade:SetTexture(1, 1, 1)
shade:SetPoint("BOTTOM", CharacterSelect, "BOTTOM", 0, 0)
local fill = CharacterSelect:CreateTexture("CharacterFightBarFill", "OVERLAY")
fill:SetTexture("Interface\\Glues\\LoadingBar\\Loading-BarFill")
fill:SetHeight(14)
local border = CharacterSelect:CreateTexture("CharacterFightBarBorder", "OVERLAY")
border:SetTexture("Interface\\Glues\\LoadingBar\\Loading-BarBorder")
border:SetWidth(430)
border:SetHeight(28)
border:SetPoint("BOTTOM", CharacterSelect, "BOTTOM", -120, 176)
local BAR = 376
fill:SetPoint("LEFT", border, "CENTER", -BAR / 2, 0)
local place = CharacterSelect:CreateFontString("CharacterFightPlace", "OVERLAY", "GlueFontNormalLarge")
place:SetFont("Fonts\\MORPHEUS.TTF", 36)
place:SetShadowColor(0, 0, 0, 1)
place:SetShadowOffset(2, -2)
place:SetPoint("BOTTOM", border, "TOP", 0, 6)
local LOADING = {picture, shade, fill, border, place}
local shownFile
local names = {}

local function ShowLoading(black)
    local progress, title, file, aspect = CharacterFightLoading()
    local _, _, _, height = CharacterSelect:GetRect()
    if black <= 0 or not progress or not height then
        for _, region in ipairs(LOADING) do region:Hide() end
        return
    end
    if file ~= shownFile then
        shownFile = file
        picture:SetTexture(file)
    end
    -- The pictures are made for 4:3. They fill the window, what is too high for it is cut off, and they come a little nearer.
    local width = height * aspect
    picture:SetWidth(width)
    picture:SetHeight(height)
    local near = 0.5 - 0.02 * progress
    local across, down = near * math.min(1, aspect * 3 / 4), near * math.min(1, 4 / 3 / aspect)
    picture:SetTexCoord(0.5 - across, 0.5 + across, 0.5 - down, 0.5 + down)
    shade:SetWidth(width)
    shade:SetHeight(height * 0.5)
    shade:SetGradientAlpha("VERTICAL", 0, 0, 0, 0.85 * black, 0, 0, 0, 0)
    fill:SetWidth(math.max(1, BAR * progress))
    fill:SetTexCoord(0, math.max(0.01, progress), 0, 1)
    place:SetText(title)
    for _, region in ipairs(LOADING) do
        if region ~= shade then region:SetAlpha(black) end
        region:Show()
    end
    if not file then picture:Hide() end
end

local function ShowFight(black, ...)
    if black and black > 0 then
        cover:SetAlpha(black)
        cover:Show()
    else
        cover:Hide()
    end
    ShowLoading(black or 0)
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
