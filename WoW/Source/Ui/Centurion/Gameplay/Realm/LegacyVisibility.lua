-- The stock UI uses these levels for the bindings and the Glyphs tab refresh.
SHOW_LFD_LEVEL = math.huge
SHOW_INSCRIPTION_LEVEL = math.huge

local dungeonFinder = LFDMicroButton
dungeonFinder.minLevel = SHOW_LFD_LEVEL
dungeonFinder:Disable()
dungeonFinder:EnableMouse(false)
dungeonFinder:HookScript("OnShow", dungeonFinder.Hide)
dungeonFinder:Hide()

-- Close the gap where Dungeon Finder sat in the stock micro menu.
MainMenuMicroButton:ClearAllPoints()
MainMenuMicroButton:SetPoint("BOTTOMLEFT", PVPMicroButton, "BOTTOMRIGHT", -3, 0)

-- The minimap eye belongs to Raid Browser listings on the old client.
local updateMinimapEye = MiniMapLFG_UpdateIsShown
function MiniMapLFG_UpdateIsShown()
    if GetLFGMode() == "listed" then
        return updateMinimapEye()
    end
    EyeTemplate_StopAnimating(MiniMapLFGFrame.eye)
    MiniMapLFGFrame:Hide()
end

local function UpdateRaidBrowserMenu()
    local mode, submode = GetLFGMode()
    if mode == "listed" then
        local entry = UIDropDownMenu_CreateInfo()
        entry.text = (GetNumPartyMembers() > 0 or GetNumRaidMembers() > 0) and UNLIST_MY_GROUP or UNLIST_ME
        entry.func = LeaveLFG
        entry.disabled = submode == "unempowered"
        UIDropDownMenu_AddButton(entry)
    end
end

UIDropDownMenu_Initialize(MiniMapLFGFrameDropDown, UpdateRaidBrowserMenu, "MENU")
MiniMapLFGFrame:SetScript("OnClick", function()
    if GetLFGMode() == "listed" then
        ToggleLFRParentFrame()
    end
end)
MiniMapLFGFrame:SetScript("OnEnter", function(self)
    if GetLFGMode() == "listed" then
        GameTooltip:SetOwner(self, "ANCHOR_LEFT")
        GameTooltip:SetText(LOOKING_FOR_RAID)
        GameTooltip:AddLine(YOU_ARE_LISTED_IN_LFR, NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1)
        GameTooltip:Show()
    end
end)
MiniMapLFGFrame:SetScript("OnLeave", GameTooltip_Hide)
