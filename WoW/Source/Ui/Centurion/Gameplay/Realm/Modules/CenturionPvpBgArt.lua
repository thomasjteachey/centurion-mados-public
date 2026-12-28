-- CENTURION: the map picture behind a custom battleground's description.
--
-- PVPBattlegroundFrame.lua picks that picture from a file-local table that
-- knows only the stock battlegrounds, so it cannot be extended from outside.
-- This wraps PVPBattleground_UpdateInfo (only ever called by its global name)
-- and sets the picture afterwards.
--
-- It also fixes the stale picture: the original sets a texture only when it
-- has one, so selecting an id neither table knows kept the previous
-- battleground's map. Those now fall back to the blank parchment the XML
-- starts with.

local CENTURION_PVPBG_TEXTURES = {
	[31]  = "Interface\\PVPFrame\\PvpBg-Battlefield",
	[100] = "Interface\\PVPFrame\\PvpBg-ScarletChapel",
	[101] = "Interface\\PVPFrame\\PvpBg-BlackrockThrone",
	[102] = "Interface\\PVPFrame\\PvpBg-ObsidianColosseum",
	[104] = "Interface\\PVPFrame\\PvpBg-Tanaris",
	[105] = "Interface\\PVPFrame\\PvpBg-VioletHold",
	[106] = "Interface\\PVPFrame\\PvpBg-TempleOfKotmogu",
	-- Twin Peaks uses Warsong Gulch's picture.
	[108] = "Interface\\PVPFrame\\PvpBg-WarsongGulch",
	[120] = "Interface\\PVPFrame\\PvpBg-Gilneas",
};

-- The ids PVPBattlegroundFrame.lua already has a picture for.
local CENTURION_PVPBG_STOCK = {
	[1] = true, [2] = true, [3] = true, [7] = true, [9] = true, [30] = true,
	[32] = true,
};

local CENTURION_PVPBG_BLANK = "Interface\\PVPFrame\\PvpRandomBg";

local CenturionPvpBg_OriginalUpdateInfo = PVPBattleground_UpdateInfo;
if ( CenturionPvpBg_OriginalUpdateInfo ) then
	function PVPBattleground_UpdateInfo(BGindex, ...)
		CenturionPvpBg_OriginalUpdateInfo(BGindex, ...);

		if ( type(BGindex) ~= "number" ) then
			BGindex = PVPBattlegroundFrame.selectedBG;
		end
		if ( not BGindex or not PVPBattlegroundFrameBGTex ) then
			return;
		end

		local _, _, _, _, battleGroundID = GetBattlegroundInfo(BGindex);
		if ( not battleGroundID or CENTURION_PVPBG_STOCK[battleGroundID] ) then
			return;
		end
		PVPBattlegroundFrameBGTex:SetTexture(CENTURION_PVPBG_TEXTURES[battleGroundID] or CENTURION_PVPBG_BLANK);
	end
end
