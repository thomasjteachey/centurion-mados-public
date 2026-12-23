#pragma once

namespace CenturionClient {

inline constexpr const char* TutorialsScript = R"lua(
if not TutorialFrame or not TutorialFrame_Update then return end

local keys = {
    { command = "TURNLEFT", strafe = "STRAFELEFT", x = -86, y = -118 },
    { command = "MOVEBACKWARD", x = 0, y = -118 },
    { command = "TURNRIGHT", strafe = "STRAFERIGHT", x = 86, y = -118 },
    { command = "MOVEFORWARD", x = 0, y = -49 },
}

local movement = CreateFrame("Frame", "CenturionMovementTutorialKeys", TutorialFrame)
movement:SetAllPoints(TutorialFrame)
movement:Hide()

for _, key in ipairs(keys) do
    local cap = movement:CreateTexture(nil, "ARTWORK")
    cap:SetTexture("Interface\\TutorialFrame\\UI-TUTORIAL-FRAME")
    cap:SetTexCoord(0.1542969, 0.3007813, 0.8046875, 0.9433594)
    cap:SetSize(76, 68)
    cap:SetPoint("TOP", movement, "TOP", key.x, key.y)

    key.label = movement:CreateFontString(nil, "OVERLAY", "GameFontNormalHugeBlack")
    key.label:SetPoint("CENTER", cap, "CENTER", 0, 8)
    key.font, key.size, key.flags = key.label:GetFont()
end

local function BindingLabel(key)
    local binding, alternate = GetBindingKey(key.command)
    if key.strafe and (binding == "LEFT" or binding == "RIGHT") then
        local strafe = GetBindingKey(key.strafe)
        if alternate and #alternate == 1 then
            binding = alternate
        elseif strafe and #strafe == 1 then
            binding = strafe
        end
    elseif not binding and key.strafe then
        binding = GetBindingKey(key.strafe)
    end
    return binding and GetBindingText(binding, "KEY_") or NOT_BOUND or ""
end

local function ShowMovement()
    if not TutorialFrameKey4 then return end
    for index, key in ipairs(keys) do
        _G["TutorialFrameKey"..index]:Hide()
        _G["TutorialFrameKeyString"..index]:Hide()
        key.label:SetFont(key.font, key.size, key.flags)
        key.label:SetText(BindingLabel(key))
        local width = key.label:GetStringWidth()
        if width > 62 then
            key.label:SetFont(key.font, key.size * 62 / width, key.flags)
        end
    end
    TutorialFrameArrowUp:Hide()
    TutorialFrameArrowDown:Hide()
    TutorialFrameArrowLeft:Hide()
    TutorialFrameArrowRight:Hide()
    if GetLocale() == "enUS" or GetLocale() == "enGB" then
        TutorialFrameText:SetText("Use the keys shown above to move your character.")
    end
    movement:Show()
end

local lookAroundArt = {
    { region = TutorialFrameArrowUp, x = 0, y = -33, width = 22, height = 29 },
    { region = TutorialFrameArrowDown, x = 0, y = -134, width = 22, height = 29 },
    { region = TutorialFrameArrowLeft, x = -59, y = -87, width = 29, height = 22 },
    { region = TutorialFrameArrowRight, x = 59, y = -87, width = 29, height = 22 },
    { region = TutorialFrameMouseRightClick, x = 0, y = -64, width = 52, height = 69, layer = "OVERLAY" },
}

local function LayoutLookAround()
    for _, part in ipairs(lookAroundArt) do
        local region = part.region
        if region then
            region:ClearAllPoints()
            region:SetPoint("TOP", TutorialFrame, "TOP", part.x, part.y)
            region:SetSize(part.width, part.height)
            region:SetDrawLayer(part.layer or "ARTWORK")
        end
    end
end

local function UpdateReplyText()
    local key = GetBindingKey("REPLY")
    local tellCommand = "|cffffd200/tell <name> <message>|r"
    local reply = BINDING_NAME_REPLY or "Reply"
    if not key then
        TutorialFrameText:SetText(reply .. "  " .. tellCommand)
        return
    end

    local label = "|cffffd200" .. GetBindingText(key, "KEY_") .. "|r"
    local tip, count = (TUTORIAL17 or ""):gsub("%f[%a]R%f[%A]", function() return label end, 1)
    if count == 0 then
        tip = reply .. "  " .. label .. "\n\n" .. tellCommand
    end
    TutorialFrameText:SetText(tip)
end

hooksecurefunc("TutorialFrame_Update", function(id)
    movement:Hide()
    if id ~= 3 and TutorialFrameMouseRightClick then
        TutorialFrameMouseRightClick:SetDrawLayer("ARTWORK")
    end

    if id == 2 then
        ShowMovement()
    elseif id == 3 then
        LayoutLookAround()
        if GetLocale() == "enUS" or GetLocale() == "enGB" then
            TutorialFrameText:SetText("Hold the |cffffd200right mouse button|r and drag to turn your character.\n\nHold the |cffffd200left mouse button|r and drag to look around.")
        end
    elseif id == 17 then
        UpdateReplyText()
    end
end)

local bindingUpdates = CreateFrame("Frame")
bindingUpdates:RegisterEvent("UPDATE_BINDINGS")
bindingUpdates:SetScript("OnEvent", function()
    if TutorialFrame:IsShown() and TutorialFrame.id == 17 then
        UpdateReplyText()
    end
end)
)lua";

}
