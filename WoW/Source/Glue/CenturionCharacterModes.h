#pragma once

namespace CenturionClient {

inline constexpr char CharacterModesScript[] = R"lua(
local tournamentTooltip = "Tournament character\n\nStarts at level 60 on the tournament grounds with a full kit, and queues for battlegrounds and arenas with other tournament characters.\n\nTournament characters stay on the tournament grounds. They cannot trade or mail world characters, or use the auction house, dungeons or flight masters, and they cannot take challenges.\n\nLeave unchecked for a world character."

local challenges = {
    { bit = 0, label = "Hardcore", partner = 1, 
        tooltip = "Hardcore\n\nOne life. Dying finishes the character: you are disconnected at once, and every later login kills and disconnects you again. There is no way back.\n\nCannot be combined with Semi-Hardcore." },
    { bit = 1, label = "Semi-Hardcore", partner = 0, 
        tooltip = "Semi-Hardcore\n\nDeath costs everything you are wearing. However you die, every equipped item except your shirt and tabard is deleted and your gold is set to zero. Nothing is left behind to loot. Your bags are left alone, and the character survives.\n\nCannot be combined with Hardcore." },
    { bit = 2, label = "Self Crafted", partner = 7, 
        tooltip = "Self Crafted\n\nYou may only equip items you crafted yourself. Anything looted, bought or given to you cannot be worn.\n\nCannot be combined with Iron Man." },
    { bit = 7, label = "Iron Man", partner = 2, 
        tooltip = "Iron Man\n\nAll of these together: no talent points ever, no resurrection, grey and white gear only, no potions, elixirs, flasks or food that heals over time, no enchantments, and no professions (Runeforging, Poisons and Beast Training are allowed).\n\nCannot be combined with Self Crafted." },
    { bit = 3, label = "Poor/Normal Gear Only", 
        tooltip = "Poor/Normal Gear Only\n\nYou may only equip grey and white items. Nothing green or better, however it was obtained." },
    { bit = 4, label = "Slow XP", partner = 5, 
        tooltip = "Slow XP\n\nYou earn half of the normal experience from everything.\n\nCannot be combined with Very Slow XP." },
    { bit = 5, label = "Very Slow XP", partner = 4, 
        tooltip = "Very Slow XP\n\nYou earn a quarter of the normal experience from everything.\n\nCannot be combined with Slow XP." },
    { bit = 6, label = "Quest XP Only", 
        tooltip = "Quest XP Only\n\nKills give you no experience at all; only quests do. A pet with you still earns its own share." },
}

local tooltip = CreateFrame("Frame", "CharacterCreateCenturionTooltip", GlueParent, "GlueTooltipTemplate")
tooltip:Hide()
tooltip:SetFrameStrata("TOOLTIP")
GlueTooltip_SetFont(tooltip, CharacterCreateTooltipFont)
tooltip:SetBackdropBorderColor(1, 1, 1)
tooltip:SetBackdropColor(0.09, 0.09, 0.19)
local tooltipText = CharacterCreateCenturionTooltipTextLeft1
tooltipText:SetWidth(300)
tooltipText:SetJustifyH("LEFT")

local function CreateCheckbox(name, parent, size, hitWidth, label, description)
    local button = CreateFrame("CheckButton", name, parent)
    button:SetSize(size, size)
    button:SetHitRectInsets(0, -hitWidth, 0, 0)
    button:SetNormalTexture("Interface\\Buttons\\UI-CheckBox-Up")
    button:SetPushedTexture("Interface\\Buttons\\UI-CheckBox-Down")
    button:SetHighlightTexture("Interface\\Buttons\\UI-CheckBox-Highlight", "ADD")
    button:SetCheckedTexture("Interface\\Buttons\\UI-CheckBox-Check")
    button:SetDisabledCheckedTexture("Interface\\Buttons\\UI-CheckBox-Check-Disabled")
    local text = button:CreateFontString(name .. "Text", "ARTWORK", "GlueFontNormalSmall")
    text:SetPoint("LEFT", button, "RIGHT", 0, 1)
    text:SetJustifyH("LEFT")
    text:SetText(label)
    button:SetScript("OnEnter", function(self)
        GlueTooltip_SetOwner(self, tooltip, -3, -5)
        GlueTooltip_SetText(description, tooltip)
    end)
    button:SetScript("OnLeave", function() tooltip:Hide() end)
    return button, text
end

local tournament = CreateCheckbox(
    "CharacterCreateTournamentMode", CharacterCreateFrame, 26, 120, "Tournament character", tournamentTooltip)
tournament:Hide()

local panel = CreateFrame("Frame", "CharacterCreateChallengesFrame", CharacterCreateFrame)
panel:Hide()
panel:SetSize(190, 212)
panel:SetPoint("BOTTOMLEFT", tournament, "TOPLEFT", 0, 4)
panel:SetBackdrop({
    bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
    edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    tile = true, tileSize = 16, edgeSize = 16,
    insets = {left = 4, right = 4, top = 4, bottom = 4},
})
panel:SetBackdropBorderColor(0.6, 0.6, 0.6)
panel:SetBackdropColor(0.09, 0.09, 0.19, 0.85)

local title = panel:CreateFontString(nil, "ARTWORK", "GlueFontNormal")
title:SetPoint("TOPLEFT", panel, "TOPLEFT", 10, -8)
title:SetText("Challenges")

local buttonsByBit = {}
local function RefreshChallengeAvailability()
    for _, challenge in ipairs(challenges) do
        if challenge.partner and buttonsByBit[challenge.partner]:GetChecked() then
            challenge.button:Disable()
            challenge.text:SetTextColor(0.5, 0.5, 0.5)
        else
            challenge.button:Enable()
            challenge.text:SetTextColor(1, 0.82, 0)
        end
    end
end

local function PlayCheckboxSound(checkbox)
    PlaySound(checkbox:GetChecked() and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff")
end

for index, challenge in ipairs(challenges) do
    local button, text = CreateCheckbox("CharacterCreateChallenge" .. challenge.bit, panel,
        24, 140, challenge.label, challenge.tooltip)
    button:SetID(challenge.bit)
    button:SetMotionScriptsWhileDisabled(true)
    if index == 1 then
        button:SetPoint("TOPLEFT", panel, "TOPLEFT", 6, -26)
    else
        button:SetPoint("TOPLEFT", challenges[index - 1].button, "BOTTOMLEFT", 0, 2)
    end
    button:SetScript("OnClick", function(self)
        PlayCheckboxSound(self)
        if self:GetChecked() then
            tournament:SetChecked(nil)
        end
        RefreshChallengeAvailability()
    end)
    challenge.button = button
    challenge.text = text
    buttonsByBit[challenge.bit] = button
end

tournament:SetScript("OnClick", function(self)
    PlayCheckboxSound(self)
    if self:GetChecked() then
        for _, challenge in ipairs(challenges) do
            challenge.button:SetChecked(nil)
        end
    end
    RefreshChallengeAvailability()
end)

local originalCreateOnShow = CharacterCreate_OnShow
function CharacterCreate_OnShow(...)
    originalCreateOnShow(...)
    tournament:SetChecked(nil)
    for _, challenge in ipairs(challenges) do
        challenge.button:SetChecked(nil)
    end
    RefreshChallengeAvailability()
    if not PAID_SERVICE_TYPE and GetCenturionCharacterLimit() then
        tournament:ClearAllPoints()
        tournament:SetPoint("LEFT", CharacterCreateSurnameEdit or CharacterCreateNameEdit, "RIGHT", -2, -2)
        tournament:Show()
        panel:Show()
    else
        tournament:Hide()
        panel:Hide()
    end
end

local originalCreateOkay = CharacterCreate_Okay
function CharacterCreate_Okay(...)
    if tournament:IsShown() and not PAID_SERVICE_TYPE and GetCenturionCharacterLimit() then
        local name = CharacterCreateNameEdit:GetText()
        local mask = 0
        if not tournament:GetChecked() then
            for _, challenge in ipairs(challenges) do
                if challenge.button:GetChecked() and challenge.button:IsEnabled() == 1 then
                    mask = mask + 2 ^ challenge.bit
                end
            end
        end
        -- Zero clears the selections from an earlier attempt with the same name.
        CenturionGlueRequest("CREATE\t" .. name .. "\t" .. mask)
        if tournament:GetChecked() then
            if #name >= 2 then
                name = name:sub(1, 1):lower() .. name:sub(2):upper()
            end
            CreateCharacter(name)
            PlaySound("gsCharacterCreationCreateChar")
            return
        end
    end
    return originalCreateOkay(...)
end

CharacterCreate:HookScript("OnHide", function() tooltip:Hide() end)
)lua";

}
