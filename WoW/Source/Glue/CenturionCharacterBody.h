#pragma once

namespace CenturionClient {

// Claude SOFT: the body shape row of the character creation screen, a sixth under the five stock ones. The stock arrow
// handlers pass its number on to CycleCharCustomization.
inline constexpr char CharacterBodyScript[] = R"lua(
local labels = { CHEST = "Chest Size: %d", BULGE = "Bulge: %d" }
local last, randomize = CharacterCustomizationButtonFrame5, CharCreateRandomizeButton

local row = CreateFrame("Frame", "CharacterCustomizationButtonFrame6", randomize:GetParent(), "CharacterCustomizationFrameTemplate")
row:SetID(6)
row:SetPoint("BOTTOM", randomize, "TOP", -6, 3)
row:Hide()

-- Six rows take the height of five: anything taller would run into the class buttons.
local function Stack(gap)
    last:ClearAllPoints()
    if gap then
        last:SetPoint("BOTTOM", row, "TOP", 0, gap)
    else
        last:SetPoint("BOTTOM", randomize, "TOP", -6, 3)
    end
    for index = 4, 1, -1 do
        local frame = _G["CharacterCustomizationButtonFrame" .. index]
        frame:ClearAllPoints()
        frame:SetPoint("BOTTOM", _G["CharacterCustomizationButtonFrame" .. index + 1], "TOP", 0, gap or 0)
    end
end

local function Refresh()
    local kind, size, most = GetCharBodyShape()
    if not kind then
        if row:IsShown() then
            row:Hide()
            Stack(nil)
        end
        return
    end
    if not row:IsShown() then
        row:Show()
        Stack(-6.4)
    end
    CharacterCustomizationButtonFrame6Text:SetFormattedText(labels[kind], size)
    if size > 0 then CharacterCustomizationButtonFrame6LeftButton:Enable() else CharacterCustomizationButtonFrame6LeftButton:Disable() end
    if size < most then CharacterCustomizationButtonFrame6RightButton:Enable() else CharacterCustomizationButtonFrame6RightButton:Disable() end
    CharacterCustomizationButtonFrame6LeftButton:SetAlpha(size > 0 and 1 or 0.4)
    CharacterCustomizationButtonFrame6RightButton:SetAlpha(size < most and 1 or 0.4)
end

-- Everything that changes the race or the sex ends in this one; the arrows and Randomize do not.
hooksecurefunc("CharacterCreate_UpdateHairCustomization", Refresh)
hooksecurefunc("CycleCharCustomization", Refresh)
hooksecurefunc("RandomizeCharCustomization", Refresh)
)lua";

}
