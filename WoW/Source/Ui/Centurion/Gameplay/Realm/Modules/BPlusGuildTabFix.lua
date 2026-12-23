-- BPlusGuildTabFix.lua
-- Keeps the FriendsFrame Guild tab enabled after login/teleports when the
-- client already knows the player is in a guild, but the tab was left disabled.

local BPLUS_GUILD_TAB_INDEX = 3;
local BPlusGuildTabFix_EventFrame = CreateFrame("Frame");

local function BPlusGuildTabFix_IsPlayerInGuild()
    return IsInGuild and IsInGuild();
end

local function BPlusGuildTabFix_EnableGuildTab()
    if ( not BPlusGuildTabFix_IsPlayerInGuild() ) then
        return;
    end

    if ( not FriendsFrame or not FriendsFrameTab3 ) then
        return;
    end

    if ( PanelTemplates_EnableTab ) then
        PanelTemplates_EnableTab(FriendsFrame, BPLUS_GUILD_TAB_INDEX);
    end

    FriendsFrameTab3:Enable();
    FriendsFrameTab3:Show();

    if ( FriendsFrameTab3Text and NORMAL_FONT_COLOR ) then
        FriendsFrameTab3Text:SetTextColor(NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b);
    end
end

local function BPlusGuildTabFix_OnEvent(self, event, ...)
    BPlusGuildTabFix_EnableGuildTab();
end

BPlusGuildTabFix_EventFrame:RegisterEvent("PLAYER_ENTERING_WORLD");
BPlusGuildTabFix_EventFrame:RegisterEvent("PLAYER_GUILD_UPDATE");
BPlusGuildTabFix_EventFrame:RegisterEvent("GUILD_ROSTER_UPDATE");
BPlusGuildTabFix_EventFrame:SetScript("OnEvent", BPlusGuildTabFix_OnEvent);

if ( FriendsFrame ) then
    FriendsFrame:HookScript("OnShow", BPlusGuildTabFix_EnableGuildTab);
end

if ( hooksecurefunc and FriendsFrame_Update ) then
    hooksecurefunc("FriendsFrame_Update", BPlusGuildTabFix_EnableGuildTab);
elseif ( FriendsFrame_Update and not BPlusGuildTabFix_Original_FriendsFrame_Update ) then
    BPlusGuildTabFix_Original_FriendsFrame_Update = FriendsFrame_Update;
    FriendsFrame_Update = function(...)
        BPlusGuildTabFix_Original_FriendsFrame_Update(...);
        BPlusGuildTabFix_EnableGuildTab();
    end
end

BPlusGuildTabFix_EnableGuildTab();
