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
-- A frame of its own, over the model and below the character screen's buttons. Pictures in one layer have no order among
-- themselves, so what lies over something else is one layer up: the picture, the shade, the loading bar, its border and the name.
local screen = CreateFrame("Frame", "CharacterFightLoadingScreen", CharacterSelect)
screen:SetAllPoints(CharacterSelect)
screen:Hide()
local picture = screen:CreateTexture("CharacterFightPicture", "BACKGROUND")
picture:SetPoint("CENTER", screen, "CENTER", 0, 0)
local shade = screen:CreateTexture("CharacterFightShade", "BORDER")
shade:SetTexture(1, 1, 1)
shade:SetGradientAlpha("VERTICAL", 0, 0, 0, 0.9, 0, 0, 0, 0)
shade:SetPoint("BOTTOM", screen, "BOTTOM", 0, 0)
local fill = screen:CreateTexture("CharacterFightBarFill", "ARTWORK")
fill:SetTexture("Interface\\Glues\\LoadingBar\\Loading-BarFill")
fill:SetHeight(14)
local border = screen:CreateTexture("CharacterFightBarBorder", "OVERLAY")
border:SetTexture("Interface\\Glues\\LoadingBar\\Loading-BarBorder")
border:SetWidth(430)
border:SetHeight(28)
border:SetPoint("BOTTOM", screen, "BOTTOM", 0, 176)
local BAR = 376
fill:SetPoint("LEFT", border, "CENTER", -BAR / 2, 0)
local place = screen:CreateFontString("CharacterFightPlace", "OVERLAY", "GlueFontNormalLarge")
place:SetFont("Fonts\\MORPHEUS.TTF", 44)
place:SetShadowColor(0, 0, 0, 1)
place:SetShadowOffset(2, -2)
place:SetPoint("BOTTOM", border, "TOP", 0, 8)
-- The part of the 4:3 pictures below the game's logo and above the empty band.
local TOP, BOTTOM = 0.28, 0.87
local names = {}

local function ShowLoading(black)
    local progress, title, file, aspect = CharacterFightLoading()
    local _, _, _, height = CharacterSelect:GetRect()
    if black <= 0 or not progress or not height then
        screen:Hide()
        return
    end
    picture:SetTexture(file)
    -- It fills the window, and comes a little nearer while it loads.
    local width = height * aspect
    picture:SetWidth(width)
    picture:SetHeight(height)
    local down = (BOTTOM - TOP) / 2
    local across = down * aspect * 3 / 4
    local near = math.min(1, 0.5 / across) * (1 - 0.04 * progress)
    local middle = (TOP + BOTTOM) / 2
    across, down = across * near, down * near
    picture:SetTexCoord(0.5 - across, 0.5 + across, middle - down, middle + down)
    shade:SetWidth(width)
    shade:SetHeight(height * 0.6)
    fill:SetWidth(math.max(1, BAR * progress))
    fill:SetTexCoord(0, math.max(0.01, progress), 0, 1)
    place:SetText(title)
    screen:SetAlpha(black)
    screen:Show()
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
