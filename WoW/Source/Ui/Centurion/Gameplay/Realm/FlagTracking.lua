-- Centurion CTF flag-color override.
-- Real architecture used here:
--   * MSG_BATTLEGROUND_PLAYER_POSITIONS stays stock and provides live X/Y.
--   * CWSG addon sync provides physical flag identity/state only.
--   * FrameXML draws the stock moving marker position, but replaces only the token.
--
-- Stock position order is deterministic, but the client reverses the packet:
--   the server writes the physical Alliance flag carrier first and the Horde
--   flag carrier second (HandleBattlegroundPlayerPositionsOpcode, picker slots
--   indexed by flag identity), and the client's MSG_BATTLEGROUND_PLAYER_POSITIONS
--   handler stores N carriers from slot N-1 down to slot 0.
--   GetBattlefieldFlagPosition(i) reads slot i-1, so with both flags carried:
--     marker 1 = physical Horde flag carrier
--     marker 2 = physical Alliance flag carrier
--   With one flag carried it is always marker 1, and CWSG says which flag.
-- When both flags are carried, this lets us know without proximity guessing.
local CENTURION_CTF_BGS = {
	["Warsong Gulch"] = true,
	["Twin Peaks"] = true,
};

CENTURION_WSG_AUTH = CENTURION_WSG_AUTH or {
	Prefix = "CWSG",
	AllianceCarrier = nil,
	HordeCarrier = nil,
	AllianceState = "BASE",
	HordeState = "BASE",
	AllianceX = nil,
	AllianceY = nil,
	HordeX = nil,
	HordeY = nil,
	HasFull = false,
	LastRequest = 0,
};

local function CenturionCTF_NormalizeState(state)
	if ( state == "PLAYER" or state == "GROUND" or state == "WAIT" or state == "BASE" ) then
		return state;
	end
	return "BASE";
end

local function CenturionCTF_ParseFloat(value)
	if ( not value or value == "" ) then
		return nil;
	end
	return tonumber(value);
end

local function CenturionCTF_Split(message, delimiter)
	local result = {};
	local start = 1;
	local delimStart, delimEnd = string.find(message or "", delimiter, start, true);

	while delimStart do
		table.insert(result, string.sub(message, start, delimStart - 1));
		start = delimEnd + 1;
		delimStart, delimEnd = string.find(message, delimiter, start, true);
	end

	table.insert(result, string.sub(message or "", start));
	return result;
end

local function CenturionCTF_IsActive()
	local instanceName, instanceType = GetInstanceInfo();
	if ( instanceType == "pvp" and instanceName and CENTURION_CTF_BGS[instanceName] ) then
		return true;
	end

	local realZone = GetRealZoneText and GetRealZoneText();
	if ( realZone and CENTURION_CTF_BGS[realZone] ) then
		return true;
	end

	local zone = GetZoneText and GetZoneText();
	if ( zone and CENTURION_CTF_BGS[zone] ) then
		return true;
	end

	return false;
end

local function CenturionCTF_IsAuthReady()
	return CENTURION_WSG_AUTH and CENTURION_WSG_AUTH.HasFull and CenturionCTF_IsActive();
end

local function CenturionCTF_NormalizeIconPath(icon)
	icon = string.lower(tostring(icon or ""));
	icon = string.gsub(icon, "\\", "/");
	return icon;
end

local function CenturionCTF_TokenFromPath(value)
	local path = CenturionCTF_NormalizeIconPath(value);
	if ( string.find(path, "allianceflag") ) then
		return "AllianceFlag";
	end
	if ( string.find(path, "hordeflag") ) then
		return "HordeFlag";
	end
	return nil;
end

local function CenturionCTF_IsFlagOut(state)
	return state == "PLAYER" or state == "GROUND";
end

local function CenturionCTF_ResetAuthIfNotCTF()
	if ( CenturionCTF_IsActive() ) then
		return;
	end

	if ( CENTURION_WSG_AUTH ) then
		CENTURION_WSG_AUTH.AllianceCarrier = nil;
		CENTURION_WSG_AUTH.HordeCarrier = nil;
		CENTURION_WSG_AUTH.AllianceState = "BASE";
		CENTURION_WSG_AUTH.HordeState = "BASE";
		CENTURION_WSG_AUTH.AllianceX = nil;
		CENTURION_WSG_AUTH.AllianceY = nil;
		CENTURION_WSG_AUTH.HordeX = nil;
		CENTURION_WSG_AUTH.HordeY = nil;
		CENTURION_WSG_AUTH.HasFull = false;
		CENTURION_WSG_AUTH.LastSingleSide = nil;
	end
end

local function CenturionCTF_ShouldClearWorldStateUI()
	if ( CenturionCTF_IsActive() ) then
		return false;
	end

	-- Do not clear generic BG worldstate UI such as AB/AV/EotS.
	local _, instanceType = IsInInstance();
	if ( instanceType == "pvp" ) then
		return false;
	end

	-- Do not clear outdoor/world-PvP objective UI.
	if ( GetNumWorldStateUI and GetNumWorldStateUI() > 0 ) then
		return false;
	end

	return true;
end

local function CenturionCTF_ClearWorldStateUIIfInactive()
	if ( not CenturionCTF_ShouldClearWorldStateUI() ) then
		return;
	end

	-- Do not hide WorldStateAlwaysUpFrame itself here.  The stock update path
	-- does not reliably re-show the parent after it has been force-hidden, which
	-- can suppress AB/AV/WSG/etc worldstate UI until reload.
	for i = 1, NUM_ALWAYS_UP_UI_FRAMES or 0 do
		local frame = _G["AlwaysUpFrame"..i];
		if ( frame ) then
			frame:Hide();
		end

		local dynamicButton = _G["AlwaysUpFrame"..i.."DynamicIconButton"];
		if ( dynamicButton ) then
			dynamicButton:Hide();
		end

		local dynamicIcon = _G["AlwaysUpFrame"..i.."DynamicIconButtonIcon"];
		if ( dynamicIcon ) then
			dynamicIcon:SetTexture(nil);
			dynamicIcon:Hide();
		end

		local flash = _G["AlwaysUpFrame"..i.."Flash"];
		if ( flash ) then
			UIFrameFlashStop(flash);
			flash:Hide();
		end

		local flashTexture = _G["AlwaysUpFrame"..i.."FlashTexture"];
		if ( flashTexture ) then
			flashTexture:SetTexture(nil);
		end
	end

	for i = 1, NUM_EXTENDED_UI_FRAMES or 0 do
		local frame = _G["WorldStateCaptureBar"..i];
		if ( frame ) then
			frame:Hide();
		end
	end
end

local function CenturionCTF_RequestFull()
	if ( not SendAddonMessage or not CenturionCTF_IsActive() ) then
		return;
	end

	local now = GetTime and GetTime() or 0;
	if ( CENTURION_WSG_AUTH.LastRequest and (now - CENTURION_WSG_AUTH.LastRequest) < 2.0 ) then
		return;
	end

	CENTURION_WSG_AUTH.LastRequest = now;
	SendAddonMessage("CWSGREQ", "FULL", "BATTLEGROUND");
end

local function CenturionCTF_RefreshFlagFrames()
	if ( WorldStateAlwaysUpFrame_Update ) then
		WorldStateAlwaysUpFrame_Update();
	end
	if ( WorldMapFrame and WorldMapFrame:IsShown() and WorldMapFrame_UpdateBattlefieldFlags ) then
		WorldMapFrame_UpdateBattlefieldFlags();
	end
	if ( BattlefieldMinimap and BattlefieldMinimap:IsShown() and BattlefieldMinimap_UpdateFlags ) then
		BattlefieldMinimap_UpdateFlags();
	end
end

-- Remembers which flag was carried alone, so that while a second pickup has not
-- reached the client's carrier slots the one marker there keeps its flag.
local function CenturionCTF_NoteSingleCarrier()
	local aPlayer = CENTURION_WSG_AUTH.AllianceState == "PLAYER";
	local hPlayer = CENTURION_WSG_AUTH.HordeState == "PLAYER";
	if ( aPlayer and not hPlayer ) then
		CENTURION_WSG_AUTH.LastSingleSide = "A";
	elseif ( hPlayer and not aPlayer ) then
		CENTURION_WSG_AUTH.LastSingleSide = "H";
	elseif ( not aPlayer and not hPlayer ) then
		CENTURION_WSG_AUTH.LastSingleSide = nil;
	end
end

local function CenturionCTF_ApplyFullPayload(payload)
	local parts = CenturionCTF_Split(payload, ":");
	if ( parts[1] ~= "FULL" ) then
		return false;
	end

	local allianceCarrier = parts[2];
	local hordeCarrier = parts[3];

	if ( allianceCarrier == "" ) then allianceCarrier = nil; end
	if ( hordeCarrier == "" ) then hordeCarrier = nil; end

	CENTURION_WSG_AUTH.AllianceCarrier = allianceCarrier;
	CENTURION_WSG_AUTH.HordeCarrier = hordeCarrier;
	CENTURION_WSG_AUTH.AllianceState = CenturionCTF_NormalizeState(parts[4]);
	CENTURION_WSG_AUTH.HordeState = CenturionCTF_NormalizeState(parts[5]);
	CENTURION_WSG_AUTH.AllianceX = CenturionCTF_ParseFloat(parts[6]);
	CENTURION_WSG_AUTH.AllianceY = CenturionCTF_ParseFloat(parts[7]);
	CENTURION_WSG_AUTH.HordeX = CenturionCTF_ParseFloat(parts[8]);
	CENTURION_WSG_AUTH.HordeY = CenturionCTF_ParseFloat(parts[9]);
	CENTURION_WSG_AUTH.HasFull = true;

	CenturionCTF_NoteSingleCarrier();
	CenturionCTF_RefreshFlagFrames();
	return true;
end

local function CenturionCTF_ApplySidePayload(payload)
	local parts = CenturionCTF_Split(payload, ":");
	local side = parts[1];
	local action = parts[2];

	if ( side ~= "A" and side ~= "H" ) then
		return false;
	end
	if ( not action or action == "" ) then
		return false;
	end

	local state;
	if ( action == "PICKUP" ) then
		state = "PLAYER";
	elseif ( action == "DROP" ) then
		state = "GROUND";
	elseif ( action == "RETURN" ) then
		state = "BASE";
	elseif ( action == "CAPTURE" or action == "WAIT" ) then
		state = "WAIT";
	else
		return false;
	end

	if ( side == "A" ) then
		if ( action == "PICKUP" ) then
			CENTURION_WSG_AUTH.AllianceCarrier = parts[3] ~= "" and parts[3] or nil;
			CENTURION_WSG_AUTH.AllianceX = CenturionCTF_ParseFloat(parts[4]);
			CENTURION_WSG_AUTH.AllianceY = CenturionCTF_ParseFloat(parts[5]);
		elseif ( action == "DROP" ) then
			CENTURION_WSG_AUTH.AllianceCarrier = nil;
			CENTURION_WSG_AUTH.AllianceX = CenturionCTF_ParseFloat(parts[3]);
			CENTURION_WSG_AUTH.AllianceY = CenturionCTF_ParseFloat(parts[4]);
		else
			CENTURION_WSG_AUTH.AllianceCarrier = nil;
			CENTURION_WSG_AUTH.AllianceX = nil;
			CENTURION_WSG_AUTH.AllianceY = nil;
		end
		CENTURION_WSG_AUTH.AllianceState = state;
	else
		if ( action == "PICKUP" ) then
			CENTURION_WSG_AUTH.HordeCarrier = parts[3] ~= "" and parts[3] or nil;
			CENTURION_WSG_AUTH.HordeX = CenturionCTF_ParseFloat(parts[4]);
			CENTURION_WSG_AUTH.HordeY = CenturionCTF_ParseFloat(parts[5]);
		elseif ( action == "DROP" ) then
			CENTURION_WSG_AUTH.HordeCarrier = nil;
			CENTURION_WSG_AUTH.HordeX = CenturionCTF_ParseFloat(parts[3]);
			CENTURION_WSG_AUTH.HordeY = CenturionCTF_ParseFloat(parts[4]);
		else
			CENTURION_WSG_AUTH.HordeCarrier = nil;
			CENTURION_WSG_AUTH.HordeX = nil;
			CENTURION_WSG_AUTH.HordeY = nil;
		end
		CENTURION_WSG_AUTH.HordeState = state;
	end

	CENTURION_WSG_AUTH.HasFull = true;
	CenturionCTF_NoteSingleCarrier();
	CenturionCTF_RefreshFlagFrames();
	return true;
end

local function CenturionCTF_HandlePayload(payload)
	if ( not payload or payload == "" ) then
		return false;
	end

	if ( string.sub(payload, 1, 5) == "FULL:" ) then
		return CenturionCTF_ApplyFullPayload(payload);
	end

	return CenturionCTF_ApplySidePayload(payload);
end

function CenturionCTF_HandleAddonMessage(prefix, message, channel, sender)
	if ( prefix == "CWSG" ) then
		return CenturionCTF_HandlePayload(message);
	end

	-- Some server builds deliver the prefix and payload as one tab-delimited chat body.
	if ( type(prefix) == "string" ) then
		local pfx, payload = string.match(prefix, "^(CWSG)\t(.+)$");
		if ( pfx and payload ) then
			return CenturionCTF_HandlePayload(payload);
		end
	end

	return false;
end

function CenturionCTF_HandleChatMessage(message, sender)
	if ( type(message) ~= "string" ) then
		return false;
	end

	local pfx, payload = string.match(message, "^(CWSG)\t(.+)$");
	if ( pfx and payload ) then
		return CenturionCTF_HandlePayload(payload);
	end

	return false;
end

local function CenturionCTF_GetAlwaysUpRowTeam(rowIndex, icon)
	local lowerIcon = CenturionCTF_NormalizeIconPath(icon);

	if ( string.find(lowerIcon, "pvp%-alliance") ) then
		return "ALLIANCE_TEAM";
	end
	if ( string.find(lowerIcon, "pvp%-horde") ) then
		return "HORDE_TEAM";
	end

	if ( rowIndex == 1 ) then
		return "ALLIANCE_TEAM";
	elseif ( rowIndex == 2 ) then
		return "HORDE_TEAM";
	end

	return nil;
end

local function CenturionWSG_GetAlwaysUpToken(rowIndex, icon, state, dynamicIcon)
	local rowTeam = CenturionCTF_GetAlwaysUpRowTeam(rowIndex, icon);
	if ( not rowTeam ) then
		return nil;
	end

	local lowerDynamicIcon = CenturionCTF_NormalizeIconPath(dynamicIcon);
	local isFlagDynamicIcon = string.find(lowerDynamicIcon, "hordeflag") or string.find(lowerDynamicIcon, "allianceflag");

	if ( not CenturionCTF_IsActive() and not isFlagDynamicIcon ) then
		return nil;
	end

	if ( tonumber(state) == 2 ) then
		if ( rowTeam == "ALLIANCE_TEAM" ) then
			return "HordeFlag";
		elseif ( rowTeam == "HORDE_TEAM" ) then
			return "AllianceFlag";
		end
	end

	if ( CenturionCTF_IsAuthReady() ) then
		if ( rowTeam == "ALLIANCE_TEAM" and CENTURION_WSG_AUTH.HordeState == "PLAYER" ) then
			return "HordeFlag";
		elseif ( rowTeam == "HORDE_TEAM" and CENTURION_WSG_AUTH.AllianceState == "PLAYER" ) then
			return "AllianceFlag";
		end
	end

	return "";
end

local function CenturionCTF_GetSingleHeldTokenFromWorldStates()
	local found = nil;
	local count = 0;
	local numUI = GetNumWorldStateUI and GetNumWorldStateUI() or 0;

	for i = 1, numUI do
		local uiType, state, text, icon, dynamicIcon = GetWorldStateUIInfo(i);
		local token = CenturionCTF_TokenFromPath(dynamicIcon);
		if ( token and tonumber(state) == 2 ) then
			found = token;
			count = count + 1;
		end
	end

	if ( count == 1 ) then
		return found;
	end
	return nil;
end

-- Which physical flag each stock carrier marker shows: "A", "H" or nil when it
-- cannot be told. Stock markers come in client slot order (see the note at the
-- top): with two carriers the first is the Horde flag's, the second the
-- Alliance flag's. A single marker is whichever flag CWSG says is carried.
local function CenturionCTF_GetStockSides(stockCount)
	local sides = {};
	if ( stockCount >= 2 ) then
		sides[1] = "H";
		sides[2] = "A";
		return sides;
	end
	if ( stockCount ~= 1 ) then
		return sides;
	end

	if ( CenturionCTF_IsAuthReady() ) then
		local aPlayer = CENTURION_WSG_AUTH.AllianceState == "PLAYER";
		local hPlayer = CENTURION_WSG_AUTH.HordeState == "PLAYER";
		if ( aPlayer and not hPlayer ) then
			sides[1] = "A";
			return sides;
		elseif ( hPlayer and not aPlayer ) then
			sides[1] = "H";
			return sides;
		elseif ( aPlayer and hPlayer and CENTURION_WSG_AUTH.LastSingleSide ) then
			-- The second pickup has not reached the client's slots yet, so the
			-- one marker is still the flag that was carried alone before it.
			sides[1] = CENTURION_WSG_AUTH.LastSingleSide;
			return sides;
		end
	end

	local singleHeldToken = CenturionCTF_GetSingleHeldTokenFromWorldStates();
	if ( singleHeldToken == "AllianceFlag" ) then
		sides[1] = "A";
	elseif ( singleHeldToken == "HordeFlag" ) then
		sides[1] = "H";
	end
	return sides;
end

function CenturionWSG_GetFixedTokens(battlefieldFlags)
	local fixed = {};
	if ( not battlefieldFlags or not CenturionCTF_IsActive() ) then
		return fixed;
	end

	local stockCount = 0;
	for _, rawInfo in ipairs(battlefieldFlags) do
		if ( rawInfo.stock ) then
			stockCount = stockCount + 1;
		end
	end
	local sides = CenturionCTF_GetStockSides(stockCount);

	-- The client refreshes its carrier slots at most once every 5 seconds
	-- (Wow.exe 0x54CF60 throttles RequestBattlefieldPositions), but CWSG arrives
	-- the moment a flag changes hands. A stock marker whose flag CWSG no longer
	-- has on a player is the old carrier, so it is dropped instead of drawn.
	local authReady = CenturionCTF_IsAuthReady();
	local aPlayer = authReady and CENTURION_WSG_AUTH.AllianceState == "PLAYER";
	local hPlayer = authReady and CENTURION_WSG_AUTH.HordeState == "PLAYER";

	local kept = {};
	local seenStock = 0;
	for _, rawInfo in ipairs(battlefieldFlags) do
		local keep = true;
		local token = nil;
		if ( rawInfo.stock ) then
			seenStock = seenStock + 1;
			local side = sides[seenStock];
			if ( authReady ) then
				if ( side == "A" ) then
					keep = aPlayer;
				elseif ( side == "H" ) then
					keep = hPlayer;
				else
					keep = aPlayer or hPlayer;
				end
			end
			if ( side == "A" ) then
				token = "AllianceFlag";
			elseif ( side == "H" ) then
				token = "HordeFlag";
			else
				token = CenturionCTF_TokenFromPath(rawInfo.token) or rawInfo.token;
			end
		elseif ( rawInfo.authoritative and rawInfo.token ) then
			-- Authoritative CWSG entries are only used for dropped flags. Their
			-- token is already the physical flag identity.
			token = rawInfo.token;
		end
		if ( keep ) then
			table.insert(kept, { info = rawInfo, token = token });
		end
	end

	-- The map and minimap read this same list again right after the call, so a
	-- dropped stock marker is removed from it in place; the dropped-flag markers
	-- behind it move up into the two flag frames that get drawn.
	for i = #battlefieldFlags, 1, -1 do
		battlefieldFlags[i] = nil;
	end
	for i, entry in ipairs(kept) do
		battlefieldFlags[i] = entry.info;
		fixed[i] = entry.token;
	end
	return fixed;
end

-- Kept only for compatibility with older patched files. We intentionally do not
-- draw separate authoritative markers here, because stock GetBattlefieldFlagPosition()
-- already provides the live moving X/Y. CWSG is identity/state only.
function CenturionWSG_GetAuthoritativeVisibleFlags()
	local flags = {};

	if ( not CenturionCTF_IsAuthReady() ) then
		return flags;
	end

	local function AddDropped(side, token, state, x, y)
		-- Use CWSG only for dropped flags. Live carrier movement comes from
		-- stock GetBattlefieldFlagPosition(), so we don't create stale duplicate
		-- CWSG markers while a player is moving with the flag.
		if ( state == "GROUND" and x and y ) then
			table.insert(flags, {
				side = side,
				token = token,
				state = state,
				x = x,
				y = y,
				authoritative = true,
			});
		end
	end

	AddDropped("A", "AllianceFlag", CENTURION_WSG_AUTH.AllianceState, CENTURION_WSG_AUTH.AllianceX, CENTURION_WSG_AUTH.AllianceY);
	AddDropped("H", "HordeFlag",    CENTURION_WSG_AUTH.HordeState,    CENTURION_WSG_AUTH.HordeX,    CENTURION_WSG_AUTH.HordeY);

	return flags;
end

function Centurion_GetFixedWSGFlagToken(markerX, markerY, defaultToken)
	local fixed = CenturionWSG_GetFixedTokens({ { x = markerX, y = markerY, token = defaultToken } });
	return fixed and fixed[1] or defaultToken;
end

-- Both maps already draw their stock markers. Correct identity and add
-- dropped flags immediately after the regular map update.
local function DrawFlagMarkers(prefix, map)
    if not CenturionCTF_IsActive() then
        return
    end

    local positions = {}
    for i = 1, GetNumBattlefieldFlagPositions() do
        local x, y, token = GetBattlefieldFlagPosition(i)
        if x ~= 0 or y ~= 0 then
            positions[#positions + 1] = {x = x, y = y, token = token, stock = true}
        end
    end
    local dropped = CenturionWSG_GetAuthoritativeVisibleFlags()
    for _, flag in ipairs(dropped) do
        positions[#positions + 1] = flag
    end
    local tokens = CenturionWSG_GetFixedTokens(positions)
    for i = 1, NUM_WORLDMAP_FLAGS do
        local name = prefix .. i
        local marker = _G[name]
        local info = positions[i]
        local token = info and (tokens[i] or info.token)
        if token and token ~= "__HIDE__" then
            marker:SetPoint("CENTER", map, "TOPLEFT", info.x * map:GetWidth(), -info.y * map:GetHeight())
            _G[name .. "Texture"]:SetTexture("Interface\\WorldStateFrame\\" .. token)
            marker:Show()
        else
            marker:Hide()
        end
    end
end

function WorldMapFrame_UpdateBattlefieldFlags()
    DrawFlagMarkers("WorldMapFlag", WorldMapDetailFrame)
end

function BattlefieldMinimap_UpdateFlags()
    DrawFlagMarkers("BattlefieldMinimapFlag", BattlefieldMinimap)
end

WorldMapButton:HookScript("OnUpdate", WorldMapFrame_UpdateBattlefieldFlags)
local function InstallBattlegroundMinimapFlags()
    BattlefieldMinimap:HookScript("OnUpdate", BattlefieldMinimap_UpdateFlags)
    BattlefieldMinimap:HookScript("OnShow", function()
        if CenturionCTF_IsActive() then
            RequestBattlefieldPositions()
            BattlefieldMinimap_UpdateFlags()
        end
    end)
end

hooksecurefunc("WorldStateAlwaysUpFrame_Update", function()
    if GetNumWorldStateUI() > 0 then
        WorldStateAlwaysUpFrame:Show()
    end
    if not CenturionCTF_IsActive() then
        return
    end
    local alwaysUp = 0
    for i = 1, GetNumWorldStateUI() do
        local _, state, _, icon, dynamicIcon, _, tooltip, extended = GetWorldStateUIInfo(i)
        if state > 0 and extended == "" then
            alwaysUp = alwaysUp + 1
            local token = CenturionWSG_GetAlwaysUpToken(alwaysUp, icon, state, dynamicIcon)
            if token then
                local name = "AlwaysUpFrame" .. alwaysUp
                local dynamic = _G[name .. "DynamicIconButton"]
                local texture = _G[name .. "DynamicIconButtonIcon"]
                if dynamic and texture then
                    UIFrameFlashStop(_G[name .. "Flash"])
                    _G[name .. "FlashTexture"]:SetTexture(nil)
                    if token == "" then
                        dynamic.tooltip = nil
                        texture:SetTexture(nil)
                        texture:Hide()
                        dynamic:Hide()
                    else
                        dynamic.tooltip = tooltip
                        texture:SetTexture("Interface\\WorldStateFrame\\" .. token)
                        texture:Show()
                        dynamic:Show()
                    end
                end
            end
        end
    end
end)

local ctfEvents = CreateFrame("Frame")
for _, event in ipairs({
    "CHAT_MSG_ADDON", "CHAT_MSG_WHISPER", "PLAYER_ENTERING_WORLD", "PLAYER_ENTERING_BATTLEGROUND",
    "UPDATE_WORLD_STATES", "ZONE_CHANGED", "ZONE_CHANGED_INDOORS", "ZONE_CHANGED_NEW_AREA",
}) do
    ctfEvents:RegisterEvent(event)
end
if IsAddOnLoaded("Blizzard_BattlefieldMinimap") then
    InstallBattlegroundMinimapFlags()
else
    ctfEvents:RegisterEvent("ADDON_LOADED")
end
ctfEvents:SetScript("OnEvent", function(self, event, ...)
    if event == "ADDON_LOADED" then
        if ... == "Blizzard_BattlefieldMinimap" then
            self:UnregisterEvent(event)
            InstallBattlegroundMinimapFlags()
        end
    elseif event == "CHAT_MSG_ADDON" then
        CenturionCTF_HandleAddonMessage(...)
    elseif event == "CHAT_MSG_WHISPER" then
        CenturionCTF_HandleChatMessage(...)
    else
        CenturionCTF_ResetAuthIfNotCTF()
        CenturionCTF_ClearWorldStateUIIfInactive()
        if CenturionCTF_IsActive() then
            if event == "PLAYER_ENTERING_WORLD" then
                WorldStateAlwaysUpFrame_Update()
            end
            if not CENTURION_WSG_AUTH.HasFull then
                CenturionCTF_RequestFull()
            end
        end
    end
end)
