-- CenturionSoftTarget.lua - what WoW Forever shows and plays for its soft targets when you
-- play with mouse and keyboard.
--
-- Ui/CombatInput.cpp keeps the soft interact target (softTargetInteract: the NPC or object in
-- front of you that the Interact With Target key would use) and the soft enemy target
-- (softTargetEnemy, "action targeting"), with Forever's unit tokens softinteract / softenemy and
-- its events. This module is the rest:
--   * the icon over a soft target: the cursor its hover would show, as Forever's nameplate
--     SoftTargetFrame does (SoftTargetIconInteract / Enemy / GameObject, SoftTargetLowPriorityIcons);
--   * the sound cue when something becomes or stops being usable (softTargettingInteractKeySound);
--   * the soft target's tooltip (SoftTargetTooltipInteract / Enemy, SoftTargetTooltipDurationMs).
-- A gamepad keeps its own prompt (CenturionGamePadInteract.lua): GetInfo("interact") answers nil
-- while one is in use.

local GetCVarBool = GetCVarBool;

local function Number(cvar, fallback)
	return tonumber(GetCVar(cvar)) or fallback;
end

--------------------------------------------------------------------------------------------
-- Icons
--------------------------------------------------------------------------------------------
local function NewIcon(name)
	local frame = CreateFrame("Frame", name, UIParent);
	frame:SetFrameStrata("BACKGROUND");
	frame:EnableMouse(false);
	frame:Hide();
	frame.Icon = frame:CreateTexture(nil, "ARTWORK");
	frame.Icon:SetAllPoints();
	return frame;
end

local icons = {
	interact = NewIcon("CenturionSoftTargetInteractIcon"),
	enemy = NewIcon("CenturionSoftTargetEnemyIcon"),
};

local function SetCursorIcon(frame, cursor, unable)
	local custom = string.find(cursor, "\\", 1, true);
	local path = custom and cursor or ("Interface\\Cursor\\" .. (unable and ("Unable" .. cursor) or cursor));
	if ( path ~= frame.path ) then
		frame.path = path;
		frame.Icon:SetTexture(path);
	end
	if ( unable and custom ) then
		frame.Icon:SetVertexColor(1, 0.3, 0.3);
	else
		frame.Icon:SetVertexColor(1, 1, 1);
	end
end

-- Whether Forever would draw the icon: SoftTargetIconGameObject for objects,
-- SoftTargetIconInteract for NPCs, and for either only
-- with SoftTargetLowPriorityIcons when a quest mark or loot sparkles already point it out.
local function WantsIcon(kind, isGameObject, lowPriority)
	if ( kind == "enemy" ) then
		return GetCVarBool("SoftTargetIconEnemy");
	end
	if ( lowPriority and not GetCVarBool("SoftTargetLowPriorityIcons") ) then
		return false;
	end
	if ( isGameObject ) then
		return GetCVarBool("SoftTargetIconGameObject");
	end
	return GetCVarBool("SoftTargetIconInteract");
end

local function UpdateIcon(kind)
	local frame = icons[kind];
	local cursor, x, y, unable, isGameObject, lowPriority;
	if ( UIParent:IsShown() ) then
		cursor, x, y, unable, isGameObject, lowPriority = CenturionSoftTarget_GetInfo(kind);
	end
	if ( not cursor or not WantsIcon(kind, isGameObject, lowPriority) ) then
		if ( frame:IsShown() ) then
			frame:Hide();
		end
		return;
	end
	-- 24 over a nameplate in Forever (SoftTargetNameplateSize 0 turns those off),
	-- SoftTargetWorldtextSize for what has no nameplate
	local size = isGameObject and Number("SoftTargetWorldtextSize", 32) or 24;
	if ( size <= 0 or (not isGameObject and Number("SoftTargetNameplateSize", 19) <= 0) ) then
		frame:Hide();
		return;
	end
	if ( size ~= frame.size ) then
		frame.size = size;
		frame:SetWidth(size);
		frame:SetHeight(size);
	end
	SetCursorIcon(frame, cursor, unable);
	local scale = WorldFrame:GetEffectiveScale() / frame:GetEffectiveScale();
	frame:ClearAllPoints();
	frame:SetPoint("BOTTOM", WorldFrame, "BOTTOMLEFT",
		x * WorldFrame:GetWidth() * scale, y * WorldFrame:GetHeight() * scale);
	if ( not frame:IsShown() ) then
		frame:Show();
	end
end

--------------------------------------------------------------------------------------------
-- Tooltip
--------------------------------------------------------------------------------------------
local tooltipKind, tooltipUntil;

local function HideTooltip()
	if ( tooltipKind ) then
		tooltipKind, tooltipUntil = nil, nil;
		local focus = GetMouseFocus();
		if ( not UnitExists("mouseover") and (not focus or focus == WorldFrame) ) then
			GameTooltip:FadeOut();
		end
	end
end

local function ShowTooltip(kind)
	local cvar = kind == "enemy" and "SoftTargetTooltipEnemy" or "SoftTargetTooltipInteract";
	if ( not GetCVarBool(cvar) or not UIParent:IsShown() ) then
		return;
	end
	-- the mouse comes first: its own tooltip stays
	local focus = GetMouseFocus();
	if ( UnitExists("mouseover") or (focus and focus ~= WorldFrame) ) then
		return;
	end
	-- SoftTargetTooltipLocked 0: not for a target you picked yourself
	if ( kind == "enemy" and not GetCVarBool("SoftTargetTooltipLocked")
		and UnitIsUnit("softenemy", "target") and not IsTargetLoose() ) then
		return;
	end
	if ( CenturionSoftTarget_SetTooltip(kind) ) then
		tooltipKind = kind;
		local duration = Number("SoftTargetTooltipDurationMs", 2000);
		tooltipUntil = duration > 0 and (GetTime() + duration / 1000) or nil;
	end
end

--------------------------------------------------------------------------------------------
-- Events
--------------------------------------------------------------------------------------------
-- The target select and deselect clicks, 3.3.5's own files; Forever cues with the same pair.
local SOUND_AVAILABLE = "Sound\\Interface\\iSelectTarget.wav";
local SOUND_NOT_AVAILABLE = "Sound\\Interface\\iDeselectTarget.wav";

local driver = CreateFrame("Frame");
driver:RegisterEvent("PLAYER_SOFT_INTERACT_CHANGED");
driver:RegisterEvent("PLAYER_SOFT_ENEMY_CHANGED");
driver:RegisterEvent("PLAYER_SOFT_TARGET_INTERACTION");
driver:SetScript("OnEvent", function(_, event, previousTarget, currentTarget)
	if ( event == "PLAYER_SOFT_INTERACT_CHANGED" ) then
		if ( GetCVarBool("softTargettingInteractKeySound") ) then
			if ( currentTarget ~= previousTarget ) then
				PlaySoundFile(currentTarget and SOUND_AVAILABLE or SOUND_NOT_AVAILABLE);
			end
		end
		if ( currentTarget ) then
			ShowTooltip("interact");
		elseif ( tooltipKind == "interact" ) then
			HideTooltip();
		end
	elseif ( event == "PLAYER_SOFT_ENEMY_CHANGED" ) then
		if ( currentTarget ) then
			ShowTooltip("enemy");
		elseif ( tooltipKind == "enemy" ) then
			HideTooltip();
		end
	elseif ( event == "PLAYER_SOFT_TARGET_INTERACTION" ) then
		-- Forever counts these for its Interact Key tutorial
		local count = Number("softTargetInteractionTutorialTotalInteractions", 0);
		if ( count < 100 ) then
			SetCVar("softTargetInteractionTutorialTotalInteractions", count + 1);
		end
	end
end);

driver:SetScript("OnUpdate", function()
	UpdateIcon("interact");
	UpdateIcon("enemy");
	if ( tooltipUntil and GetTime() >= tooltipUntil ) then
		HideTooltip();
	end
end);
