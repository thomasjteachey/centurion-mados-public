#pragma once

namespace CenturionClient {
inline constexpr char CharacterBodyScript[] = R"lua(
local labels = { CHEST = "Chest Size: %d", BULGE = "Bulge: %d" }
local randomize = CharCreateRandomizeButton
local function Row(id)
    local frame = CreateFrame("Frame", "CharacterCustomizationButtonFrame" .. id, randomize:GetParent(), "CharacterCustomizationFrameTemplate")
    frame:SetID(id)
    frame:Hide()
    return frame
end
local body, eyes = Row(6), Row(7)

local function Paint(tile, rgb, other, selected)
    tile.edge:SetTexture(1, 0.84, 0.42, selected and 1 or 0.22)
    local function Color(tex, value)
        tex:SetTexture(math.floor(value / 65536) / 255, math.floor(value / 256) % 256 / 255, value % 256 / 255, 1)
    end
    Color(tile.left, rgb)
    Color(tile.right, other)
end

local function Tile(parent, size)
    local tile = CreateFrame("Button", nil, parent)
    tile:SetSize(size, size)
    tile.edge = tile:CreateTexture(nil, "BACKGROUND")
    tile.edge:SetAllPoints()
    for _, side in ipairs({"LEFT", "RIGHT"}) do
        local tex = tile:CreateTexture(nil, "ARTWORK")
        tex:SetSize(size / 2 - 2, size - 4)
        tex:SetPoint(side, side == "LEFT" and 2 or -2, 0)
        if side == "LEFT" then tile.left = tex else tile.right = tex end
    end
    local hover = tile:CreateTexture(nil, "HIGHLIGHT")
    hover:SetAllPoints()
    hover:SetTexture(1, 1, 1, 0.25)
    return tile
end

local chip = Tile(eyes, 18)
chip:SetPoint("LEFT", eyes, "LEFT", 9, 1)
local panel = CreateFrame("Frame", nil, eyes)
panel:SetFrameStrata("DIALOG")
panel:SetPoint("BOTTOMLEFT", eyes, "TOPLEFT", 0, 0)
panel:SetWidth(172)
panel:EnableMouse(true)
local bg = panel:CreateTexture(nil, "BACKGROUND")
bg:SetAllPoints()
bg:SetTexture(0.04, 0.03, 0.02, 0.97)
panel:Hide()
chip:SetScript("OnClick", function()
    if panel:IsShown() then panel:Hide() else panel:Show() end
end)
local tiles = {}
local function Refresh()
    panel:Hide()
    local kind, size, most = GetCharBodyShape()
    local current, count, rgb, other = GetCharEyeColor()
    if kind then
        body:Show()
        CharacterCustomizationButtonFrame6Text:SetFormattedText(labels[kind], size)
        local left, right = CharacterCustomizationButtonFrame6LeftButton, CharacterCustomizationButtonFrame6RightButton
        if size > 0 then left:Enable() else left:Disable() end
        if size < most then right:Enable() else right:Disable() end
        left:SetAlpha(size > 0 and 1 or 0.4)
        right:SetAlpha(size < most and 1 or 0.4)
    else
        body:Hide()
    end
    if current then
        eyes:Show()
        CharacterCustomizationButtonFrame7Text:SetFormattedText("Eye Color %d/%d", current, count)
        Paint(chip, rgb, other, true)
        panel:SetHeight(12 + 26 * math.ceil(count / 6))
        for i = 1, math.max(count, #tiles) do
            if i > count then
                tiles[i]:Hide()
            else
                if not tiles[i] then
                    local tile = Tile(panel, 24)
                    tile:SetPoint("TOPLEFT", panel, "TOPLEFT", 9 + 26 * ((i-1) % 6), -7 - 26 * math.floor((i-1) / 6))
                    tile:SetID(i)
                    tile:SetScript("OnClick", function(self) CycleCharCustomization(7, 1, self:GetID()) end)
                    tiles[i] = tile
                end
                local _, _, first, second = GetCharEyeColor(i)
                Paint(tiles[i], first, second, i == current)
                tiles[i]:Show()
            end
        end
    else
        eyes:Hide()
    end

    -- Keep the original 160 pixels clear of the class buttons. Reduce arrow
    -- hit areas with the pitch so the next control cannot intercept a click.
    local rows = 5 + (kind and 1 or 0) + (current and 1 or 0)
    local below = randomize
    for i = 7, 1, -1 do
        local name = "CharacterCustomizationButtonFrame" .. i
        local frame = _G[name]
        if i <= 5 or frame:IsShown() then
            frame:ClearAllPoints()
            if below == randomize then
                frame:SetPoint("BOTTOM", randomize, "TOP", -6, 3)
            else
                frame:SetPoint("BOTTOM", below, "TOP", 0, 128 / (rows - 1) - 32)
            end
            local side = math.floor(128 / (rows - 1))
            _G[name .. "LeftButton"]:SetSize(side, side)
            _G[name .. "RightButton"]:SetSize(side, side)
            below = frame
        end
    end
end
hooksecurefunc("CharacterCreate_UpdateHairCustomization", Refresh)
hooksecurefunc("SetSelectedClass", Refresh)
hooksecurefunc("CycleCharCustomization", Refresh)
hooksecurefunc("RandomizeCharCustomization", Refresh)
)lua";
}
