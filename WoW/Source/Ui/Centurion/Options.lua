local panel = CreateFrame("Frame", "CenturionOptionsPanel", UIParent)
panel.name = "Centurion"
panel:Hide()

local title = panel:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge")
title:SetPoint("TOPLEFT", 16, -16)
title:SetText(panel.name)

local options = {
    { "centurionNameTags", "CenturionNameTagsCheck", "Show World, Tournament and Bot above player names" },
    { "centurionOutline", "CenturionOutlineCheck", "Outline your target and the unit under the cursor" },
    { "centurionSolidZoom", "CenturionSolidZoomCheck", "Keep your character solid when the camera is close" },
    { "centurionHDPortraits", "CenturionHDPortraitsCheck", "HD portraits (restart required)" },
    { "centurionHDFonts", "CenturionHDFontsCheck", "HD fonts" },
    { "centurionIconSnap", "CenturionIconSnapCheck", "Sharp icons in text" },
}

local checks = {}
local anchor = title
for _, option in ipairs(options) do
    local cvar, name, label = unpack(option)
    local check = CreateFrame("CheckButton", name, panel, "InterfaceOptionsCheckButtonTemplate")
    check:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", 0, anchor == title and -12 or -2)
    _G[name .. "Text"]:SetText(label)
    check.cvar = cvar
    check:SetScript("OnClick", function(self)
        local on = self:GetChecked() and "1" or "0"
        SetCVar(self.cvar, on)
        PlaySound(on == "1" and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff")
    end)
    checks[#checks + 1] = check
    anchor = check
end

panel:SetScript("OnShow", function()
    for _, check in ipairs(checks) do
        local ok, value = pcall(GetCVar, check.cvar)
        check:SetChecked(ok and value == "1")
        if ok and value ~= nil then
            check:Enable()
        else
            check:Disable()
        end
    end
end)

InterfaceOptions_AddCategory(panel)
