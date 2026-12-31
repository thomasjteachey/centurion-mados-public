-- CenturionSwingTimer.lua - WoW Forever's swing timer on the 3.3.5 API.
--
-- A port of Forever's Blizzard_SwingTimer (Blizzard_SwingTimer.lua / .xml, build 1.60.1.71542):
-- three bars, Main Hand, Off Hand and Ranged, that fill from one auto attack to the next. A bar
-- shows only while its weapon is equipped, dims and turns its text red while the target is out of
-- that attack's range, and is moved and set up in Edit Mode (scale, opacity, width, height, title,
-- time, visibility), with Forever's defaults.
--
-- SwingTimerManagerMixin and SwingTimerMixin below are Forever's code. What had to change:
--   * the client sends PLAYER_SWING and PLAYER_SWING_RANGE_UPDATE and answers the two
--     C_SwingTimer calls from Ui/SwingTimer.cpp;
--   * PLAYER_IN_COMBAT_CHANGED and WEAPON_SLOT_CHANGED do not exist here: the manager makes
--     them from PLAYER_REGEN_* and PLAYER_EQUIPMENT_CHANGED;
--   * there is no CVar callback registry: the manager looks at showSwingTimer four times a second;
--   * UnitAttackSpeed has no ranged speed: PlayerAttackSpeeds adds it;
--   * the frames are built in Lua (no XML here), the status bar is a cropped texture, and Edit
--     Mode is Centurion's (CenturionEditMode.lua) in place of EditModeSwingTimerSystemTemplate;
--   * Forever stacks the bars under its cast bar in the bottom managed frame container. This HUD
--     has no room there, so unmoved bars stack above the cast bar.
--
-- Not in Forever: the hunter's shot lines on the Ranged bar ("shot lines" below), after the
-- Classic swing timer addons.
--
-- Options > Interface > Combat > Timers and Meters: "Enable Swing Timer" (CVar showSwingTimer, off by default).

local Art = CenturionSwingTimerArt;
CenturionSwingTimerArt = nil;
if ( not Art or not CenturionSwingTimer_EnableRangeCheck ) then
	return;
end

local MEDIA = "Interface\\Centurion\\SwingTimer\\";
local OUT_OF_RANGE_ALPHA = 0.4;

SWING_TIMER_MAIN_HAND = SWING_TIMER_MAIN_HAND or "Main Hand";
SWING_TIMER_OFF_HAND = SWING_TIMER_OFF_HAND or "Off Hand";
SWING_TIMER_RANGED = SWING_TIMER_RANGED or "Ranged";

local Enum = {
	PlayerSwingType = { MainHand = 0, OffHand = 1, Ranged = 2 },
	EditModeSwingTimerVisibility = { Always = 0, InCombat = 1, Hidden = 2 },
};

local C_SwingTimer = {
	EnableRangeCheck = CenturionSwingTimer_EnableRangeCheck,
	IsTargetWithinSwingRange = CenturionSwingTimer_IsTargetWithinSwingRange,
};

-- Forever's defaults (EditModePresetLayouts.lua, Modern and Classic): twice the art's own size.
local DEFAULT_WIDTH, DEFAULT_HEIGHT = 426, 30;
local RANGED_SLOT = 18;
local FIRST_WEAPON_SLOT, LAST_WEAPON_SLOT = 16, 18;

local showSwingTimer = false;   -- CVar showSwingTimer, as last read
local inCombat = false;

local function ReadShowSwingTimer()
	return GetCVar("showSwingTimer") == "1";
end

local function SetShown(region, shown)
	if ( shown ) then
		region:Show();
	else
		region:Hide();
	end
end

-- UnitAttackSpeed with Forever's third value, the ranged attack speed. Relics sit in the
-- ranged slot too and are no weapon.
local function PlayerAttackSpeeds()
	local mainHandAttackSpeed, offHandAttackSpeed = UnitAttackSpeed("player");
	local rangedAttackSpeed;
	if ( GetInventoryItemTexture("player", RANGED_SLOT) and not (UnitHasRelicSlot and UnitHasRelicSlot("player")) ) then
		rangedAttackSpeed = UnitRangedDamage("player");
	end
	return mainHandAttackSpeed, offHandAttackSpeed, rangedAttackSpeed;
end

local SHARED_EVENTS = {
	"PLAYER_REGEN_DISABLED",      -- PLAYER_IN_COMBAT_CHANGED
	"PLAYER_REGEN_ENABLED",
	"PLAYER_TARGET_CHANGED",
	"PLAYER_EQUIPMENT_CHANGED",   -- WEAPON_SLOT_CHANGED
	"PLAYER_ENTERING_WORLD",
	"PLAYER_SWING_RANGE_UPDATE",
	"UNIT_ATTACK_SPEED",
	"UNIT_INVENTORY_CHANGED",
};

local SwingTimerManagerFrame;
local LayoutManagedFrames;

-- ====================================================================
-- SwingTimerManagerMixin
-- ====================================================================

local SwingTimerManagerMixin = {};

function SwingTimerManagerMixin:OnLoad()
	self.swingTimerFrames = {};

	self:UpdateSharedEventRegistration();
end

function SwingTimerManagerMixin:RegisterFrame(frame)
	table.insert(self.swingTimerFrames, frame);
end

function SwingTimerManagerMixin:OnEvent(event, ...)
	if ( event == "PLAYER_REGEN_DISABLED" or event == "PLAYER_REGEN_ENABLED" ) then
		inCombat = (event == "PLAYER_REGEN_DISABLED");
		event = "PLAYER_IN_COMBAT_CHANGED";
	elseif ( event == "PLAYER_EQUIPMENT_CHANGED" ) then
		local slot = ...;
		if ( not slot or slot < FIRST_WEAPON_SLOT or slot > LAST_WEAPON_SLOT ) then
			return;
		end
		event = "WEAPON_SLOT_CHANGED";
	elseif ( event == "PLAYER_ENTERING_WORLD" ) then
		inCombat = UnitAffectingCombat("player") and true or false;
	end

	for _, frame in ipairs(self.swingTimerFrames) do
		frame:OnEvent(event, ...);
	end

	-- Certain types of events can cause individual frames to change their swing handling state, which
	-- may require the manager to register or unregister for PLAYER_SWING.
	if ( event == "WEAPON_SLOT_CHANGED" or event == "PLAYER_ENTERING_WORLD" or event == "UNIT_ATTACK_SPEED"
			or event == "UNIT_INVENTORY_CHANGED" ) then
		self:UpdateSwingEventRegistration();
	end
end

function SwingTimerManagerMixin:OnShowSwingTimerCVarChanged()
	self:UpdateSharedEventRegistration();

	for _, frame in ipairs(self.swingTimerFrames) do
		frame:UpdateFrameState();
	end

	self:UpdateSwingEventRegistration();

	-- Edit Mode draws a box for the bars only while the timer is enabled, and a saved layout
	-- is applied only then.
	if ( CenturionEditMode_Refresh ) then
		for _, frame in ipairs(self.swingTimerFrames) do
			CenturionEditMode_Refresh(frame.systemKey);
		end
	end
end

function SwingTimerManagerMixin:UpdateSharedEventRegistration()
	if ( showSwingTimer ) then
		inCombat = UnitAffectingCombat("player") and true or false;
		for _, event in ipairs(SHARED_EVENTS) do
			self:RegisterEvent(event);
		end
	else
		for _, event in ipairs(SHARED_EVENTS) do
			self:UnregisterEvent(event);
		end

		if ( self:IsEventRegistered("PLAYER_SWING") ) then
			self:UnregisterEvent("PLAYER_SWING");
		end
	end
end

function SwingTimerManagerMixin:ShouldRegisterSwingEvent()
	if ( not showSwingTimer ) then
		return false;
	end

	-- If any of the registered frames are currently handling swings, the manager needs to register for PLAYER_SWING.
	for _, frame in ipairs(self.swingTimerFrames) do
		if ( frame:ShouldHandleSwing() ) then
			return true;
		end
	end

	return false;
end

function SwingTimerManagerMixin:UpdateSwingEventRegistration()
	local shouldRegister = self:ShouldRegisterSwingEvent();
	if ( shouldRegister ) then
		if ( not self:IsEventRegistered("PLAYER_SWING") ) then
			self:RegisterEvent("PLAYER_SWING");
		end
	elseif ( self:IsEventRegistered("PLAYER_SWING") ) then
		self:UnregisterEvent("PLAYER_SWING");
	end
end

-- ====================================================================
-- SwingTimerMixin
-- ====================================================================

local SwingTimerMixin = {};

function SwingTimerMixin:GetBackground()
	return self.Background;
end

function SwingTimerMixin:GetBorder()
	return self.Border;
end

function SwingTimerMixin:GetStatusBar()
	return self.StatusBar;
end

function SwingTimerMixin:GetStatusBarPip()
	local statusBar = self:GetStatusBar();
	return statusBar.Pip;
end

function SwingTimerMixin:GetTypeLabel()
	local statusBar = self:GetStatusBar();
	return statusBar.TypeLabel;
end

function SwingTimerMixin:GetTypeLabelShadow()
	local statusBar = self:GetStatusBar();
	return statusBar.TypeLabelShadow;
end

function SwingTimerMixin:GetTimeLabel()
	local statusBar = self:GetStatusBar();
	return statusBar.TimeLabel;
end

function SwingTimerMixin:OnLoad()
	SwingTimerManagerFrame:RegisterFrame(self);

	self:InitializeBarPresentation();
	self:ClearSwingTimer();
	self:UpdateShownStateAndRegistration();
end

function SwingTimerMixin:OnHide()
	self:ClearSwingTimer();
end

function SwingTimerMixin:OnEvent(event, ...)
	if ( event == "PLAYER_SWING" ) then
		local swingDuration, swingType = ...;
		if ( self.swingType == swingType and self:ShouldDisplaySwing() ) then
			self:ResetSwingTimer(swingDuration);
		end
	elseif ( event == "PLAYER_IN_COMBAT_CHANGED" ) then
		self:UpdateShownState();
	elseif ( event == "PLAYER_TARGET_CHANGED" ) then
		self:UpdateRangeState();
	elseif ( event == "WEAPON_SLOT_CHANGED" ) then
		self:UpdateFrameState();
		self:ResetSwingTimerForEquippedWeapon();
	elseif ( event == "PLAYER_ENTERING_WORLD" ) then
		self:UpdateFrameState();
	elseif ( event == "UNIT_INVENTORY_CHANGED" or event == "UNIT_ATTACK_SPEED" ) then
		-- We should be using `WEAPON_SLOT_CHANGED` but that doesn't trigger reliably on enter world
		-- so using `UNIT_INVENTORY_CHANGED` as a workaround.
		local unitToken = ...;
		if ( unitToken == "player" ) then
			self:UpdateFrameState();
		end
	elseif ( event == "PLAYER_SWING_RANGE_UPDATE" ) then
		local swingType, isInRange, checksRange = ...;
		if ( self.swingType == swingType ) then
			self:SetOutOfRange(checksRange and not isInRange);
		end
	end
end

function SwingTimerMixin:HasOffHandWeapon()
	local _mainHandAttackSpeed, offHandAttackSpeed = PlayerAttackSpeeds();
	return offHandAttackSpeed ~= nil and offHandAttackSpeed > 0;
end

function SwingTimerMixin:HasRangedWeapon()
	local _mainHandAttackSpeed, _offHandAttackSpeed, rangedAttackSpeed = PlayerAttackSpeeds();
	return rangedAttackSpeed ~= nil and rangedAttackSpeed > 0;
end

function SwingTimerMixin:HasAppropriateWeapon()
	if ( self.swingType == Enum.PlayerSwingType.OffHand ) then
		return self:HasOffHandWeapon();
	elseif ( self.swingType == Enum.PlayerSwingType.Ranged ) then
		return self:HasRangedWeapon();
	end

	return true;
end

function SwingTimerMixin:GetEquippedSwingDuration()
	local mainHandAttackSpeed, offHandAttackSpeed, rangedAttackSpeed = PlayerAttackSpeeds();
	if ( self.swingType == Enum.PlayerSwingType.OffHand ) then
		return offHandAttackSpeed;
	elseif ( self.swingType == Enum.PlayerSwingType.Ranged ) then
		return rangedAttackSpeed;
	end

	return mainHandAttackSpeed;
end

function SwingTimerMixin:ShouldDisplaySwing()
	-- Rather than using OnShow/OnHide, the event needs to be handled when visibility is set to InCombat
	-- so the first swing when entering combat is captured.
	return self.visibility == Enum.EditModeSwingTimerVisibility.Always or self.visibility == Enum.EditModeSwingTimerVisibility.InCombat;
end

function SwingTimerMixin:ShouldHandleSwing()
	if ( not self:HasAppropriateWeapon() ) then
		return false;
	end

	return self:ShouldDisplaySwing();
end

function SwingTimerMixin:ShouldCheckRange()
	if ( not showSwingTimer ) then
		return false;
	end

	return self:ShouldHandleSwing();
end

function SwingTimerMixin:ShouldClearSwing()
	if ( not self:HasSwingTimer() ) then
		return false;
	end

	if ( not showSwingTimer ) then
		return true;
	end

	if ( not self:ShouldHandleSwing() ) then
		return true;
	end

	return false;
end

function SwingTimerMixin:ShouldBeShown()
	if ( self.isInEditMode ) then
		return true;
	end

	if ( not showSwingTimer ) then
		return false;
	end

	if ( not self:HasAppropriateWeapon() ) then
		return false;
	end

	if ( self.visibility == Enum.EditModeSwingTimerVisibility.Always ) then
		return true;
	elseif ( self.visibility == Enum.EditModeSwingTimerVisibility.InCombat ) then
		return inCombat;
	elseif ( self.visibility == Enum.EditModeSwingTimerVisibility.Hidden ) then
		return false;
	end

	return true;
end

function SwingTimerMixin:InitializeBarPresentation()
	local typeLabel = self:GetTypeLabel();
	typeLabel:SetText(self.typeText);

	local statusBar = self:GetStatusBar();
	statusBar:SetStatusBarTexture(self.barTexture);

	local statusBarTexture = statusBar:GetStatusBarTexture();
	local statusBarPip = self:GetStatusBarPip();
	statusBarPip:ClearAllPoints();
	statusBarPip:SetPoint("RIGHT", statusBarTexture, "RIGHT", 0, 0);
end

function SwingTimerMixin:UpdateShownState()
	local shouldShow = self:ShouldBeShown();
	if ( shouldShow ~= (self:IsShown() and true or false) ) then
		SetShown(self, shouldShow);
		-- the managed stack closes up around a hidden bar
		LayoutManagedFrames();
	end
	self:UpdateRangeState();
end

function SwingTimerMixin:SetIsInEditMode(isInEditMode)
	self.isInEditMode = isInEditMode;
	self:UpdateShownState();

	-- Edit mode suppresses the out of range visuals without changing the underlying range state.
	self:ApplyRangePresentation();
end

function SwingTimerMixin:UpdateFrameState()
	self:UpdateRangeCheckRegistration();
	self:UpdateShownState();

	if ( self:ShouldClearSwing() ) then
		self:ClearSwingTimer();
	end
end

function SwingTimerMixin:UpdateShownStateAndRegistration()
	self:UpdateFrameState();
	SwingTimerManagerFrame:UpdateSwingEventRegistration();
end

function SwingTimerMixin:HasSwingTimer()
	return self.swingDuration ~= nil;
end

function SwingTimerMixin:ClearSwingTimer()
	self.swingDuration = nil;
	self.swingEndTime = nil;
	self:SetScript("OnUpdate", nil);

	local statusBar = self:GetStatusBar();
	statusBar:SetValue(0);

	local statusBarPip = self:GetStatusBarPip();
	statusBarPip:Hide();

	local timeLabel = self:GetTimeLabel();
	timeLabel:SetText("0.0");

	self:ApplyRangePresentation();
end

function SwingTimerMixin:ResetSwingTimerForEquippedWeapon()
	if ( not self:HasSwingTimer() ) then
		return;
	end

	if ( not self:ShouldHandleSwing() ) then
		return;
	end

	local equippedSwingDuration = self:GetEquippedSwingDuration();
	self:ResetSwingTimer(equippedSwingDuration);
end

function SwingTimerMixin:ResetSwingTimer(duration)
	if ( not duration or duration <= 0 ) then
		return;
	end

	self.swingDuration = duration;
	self.swingEndTime = GetTime() + duration;
	self:SetScript("OnUpdate", self.OnUpdate);

	local statusBar = self:GetStatusBar();
	statusBar:SetValue(0);

	local statusBarPip = self:GetStatusBarPip();
	statusBarPip:Show();

	local timeLabel = self:GetTimeLabel();
	timeLabel:SetFormattedText("%.1f", duration);

	self:ApplyRangePresentation();
end

function SwingTimerMixin:OnUpdate(_elapsed)
	if ( not self:HasSwingTimer() ) then
		return;
	end

	local remaining = self.swingEndTime - GetTime();
	if ( remaining <= 0 ) then
		self:ClearSwingTimer();
		return;
	end

	local statusBar = self:GetStatusBar();
	statusBar:SetValue((self.swingDuration - remaining) / self.swingDuration);

	local timeLabel = self:GetTimeLabel();
	timeLabel:SetFormattedText("%.1f", remaining);
end

function SwingTimerMixin:IsOutOfRange()
	if ( self.isInEditMode ) then
		return false;
	end

	-- Out of range visuals wait for an in-progress swing to finish.
	if ( self:HasSwingTimer() ) then
		return false;
	end

	return self.isOutOfRange == true;
end

function SwingTimerMixin:IsRangeCheckEnabled()
	return self.isRangeCheckEnabled == true;
end

function SwingTimerMixin:UpdateRangeCheckRegistration()
	local shouldCheckRange = self:ShouldCheckRange();
	if ( shouldCheckRange == self:IsRangeCheckEnabled() ) then
		return;
	end

	self.isRangeCheckEnabled = shouldCheckRange;
	C_SwingTimer.EnableRangeCheck(self.swingType, shouldCheckRange);
end

function SwingTimerMixin:SetOutOfRange(isOutOfRange)
	if ( self.isOutOfRange == isOutOfRange ) then
		return;
	end

	self.isOutOfRange = isOutOfRange;
	self:ApplyRangePresentation();
end

function SwingTimerMixin:UpdateRangeState()
	if ( not self:IsRangeCheckEnabled() ) then
		self:SetOutOfRange(false);
		return;
	end

	local isInRange = C_SwingTimer.IsTargetWithinSwingRange(self.swingType);
	self:SetOutOfRange(isInRange == false);
end

function SwingTimerMixin:ApplyRangePresentation()
	local isOutOfRange = self:IsOutOfRange();

	local alpha = isOutOfRange and OUT_OF_RANGE_ALPHA or 1;

	local background = self:GetBackground();
	background:SetAlpha(alpha);

	local border = self:GetBorder();
	border:SetAlpha(alpha);

	-- Dims the pip, labels and title shadow along with it, as they are all regions of the status bar.
	local statusBar = self:GetStatusBar();
	statusBar:SetAlpha(alpha);

	local textColor = isOutOfRange and RED_FONT_COLOR or HIGHLIGHT_FONT_COLOR;
	local r, g, b = textColor.r, textColor.g, textColor.b;

	local typeLabel = self:GetTypeLabel();
	typeLabel:SetTextColor(r, g, b);

	local timeLabel = self:GetTimeLabel();
	timeLabel:SetTextColor(r, g, b);
end

-- ====================================================================
-- frames (Blizzard_SwingTimer.xml)
-- ====================================================================

local function SetArt(texture, name)
	local a = Art[name];
	texture:SetTexture(MEDIA .. a[1]);
	texture:SetTexCoord(a[2] / a[6], a[3] / a[6], a[4] / a[7], a[5] / a[7]);
	return a;
end

-- <StatusBar minValue="0" maxValue="1"> with an atlas filling: the stock status bar cannot fill
-- from part of a texture, so this crops the piece itself.
local function CreateStatusBar(parent)
	local bar = CreateFrame("Frame", nil, parent);
	bar:SetPoint("TOPLEFT", parent, "TOPLEFT", 5, -4);
	bar:SetPoint("BOTTOMRIGHT", parent, "BOTTOMRIGHT", -5, 4);
	bar.value = 0;

	local fill = bar:CreateTexture(nil, "BORDER");
	fill:SetPoint("TOPLEFT", bar, "TOPLEFT", 0, 0);
	fill:SetPoint("BOTTOMLEFT", bar, "BOTTOMLEFT", 0, 0);
	fill:SetWidth(0.01);

	function bar:SetStatusBarTexture(name)
		self.piece = Art[name];
		fill:SetTexture(MEDIA .. self.piece[1]);
		self:SetValue(self.value);
	end

	function bar:GetStatusBarTexture()
		return fill;
	end

	function bar:GetValue()
		return self.value;
	end

	function bar:SetValue(value)
		value = math.max(0, math.min(1, value or 0));
		self.value = value;
		local a = self.piece;
		if ( not a ) then
			return;
		end
		-- never zero wide: the pip hangs off its right edge
		fill:SetWidth(math.max((parent:GetWidth() - 10) * value, 0.01));
		local left, right = a[2] / a[6], a[3] / a[6];
		fill:SetTexCoord(left, left + (right - left) * value, a[4] / a[7], a[5] / a[7]);
		SetShown(fill, value > 0);
	end

	local pip = bar:CreateTexture(nil, "OVERLAY");
	local pipArt = SetArt(pip, "Pip");
	pip:SetWidth(pipArt[8]);
	pip:SetHeight(pipArt[9]);
	bar.Pip = pip;

	local shadow = bar:CreateTexture(nil, "ARTWORK");
	SetArt(shadow, "TextShadowLeft");
	shadow:SetWidth(171);
	shadow:SetPoint("TOPLEFT", bar, "TOPLEFT", 0, 0);
	shadow:SetPoint("BOTTOMLEFT", bar, "BOTTOMLEFT", 0, 0);
	bar.TypeLabelShadow = shadow;

	-- Text on its own frame level: this client sorts the regions of one draw layer itself.
	local text = CreateFrame("Frame", nil, bar);
	text:SetAllPoints(bar);

	local typeLabel = text:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
	typeLabel:SetJustifyH("LEFT");
	typeLabel:SetPoint("LEFT", bar, "LEFT", 10, 0);
	bar.TypeLabel = typeLabel;

	local timeLabel = text:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
	timeLabel:SetJustifyH("RIGHT");
	timeLabel:SetPoint("RIGHT", bar, "RIGHT", -10, 0);
	bar.TimeLabel = timeLabel;

	return bar;
end

local function CreateSwingTimerFrame(name, keys)
	local frame = CreateFrame("Frame", name, UIParent);
	frame:Hide();
	frame:SetWidth(DEFAULT_WIDTH);
	frame:SetHeight(DEFAULT_HEIGHT);
	for key, value in pairs(SwingTimerMixin) do
		frame[key] = value;
	end
	for key, value in pairs(keys) do
		frame[key] = value;
	end
	frame.visibility = Enum.EditModeSwingTimerVisibility.Always;

	local background = frame:CreateTexture(nil, "BACKGROUND");
	SetArt(background, "Background");
	background:SetAllPoints(frame);
	frame.Background = background;

	local border = frame:CreateTexture(nil, "BORDER");
	SetArt(border, "Frame");
	border:SetAllPoints(frame);
	frame.Border = border;

	frame.StatusBar = CreateStatusBar(frame);

	frame:SetScript("OnHide", frame.OnHide);
	return frame;
end

showSwingTimer = ReadShowSwingTimer();

SwingTimerManagerFrame = CreateFrame("Frame", "SwingTimerManagerFrame", UIParent);
for key, value in pairs(SwingTimerManagerMixin) do
	SwingTimerManagerFrame[key] = value;
end
SwingTimerManagerFrame:SetScript("OnEvent", SwingTimerManagerFrame.OnEvent);

local frames = {
	CreateSwingTimerFrame("SwingTimerMainHandFrame", {
		systemKey = "SwingTimerMainHand",
		systemNameString = SWING_TIMER_MAIN_HAND,
		swingType = Enum.PlayerSwingType.MainHand,
		typeText = SWING_TIMER_MAIN_HAND,
		barTexture = "FillMainHand",
		layoutIndex = 9,
		bottomPadding = -6,
	}),
	CreateSwingTimerFrame("SwingTimerOffHandFrame", {
		systemKey = "SwingTimerOffHand",
		systemNameString = SWING_TIMER_OFF_HAND,
		swingType = Enum.PlayerSwingType.OffHand,
		typeText = SWING_TIMER_OFF_HAND,
		barTexture = "FillOffHand",
		layoutIndex = 10,
		bottomPadding = -6,
	}),
	CreateSwingTimerFrame("SwingTimerRangedFrame", {
		systemKey = "SwingTimerRanged",
		systemNameString = SWING_TIMER_RANGED,
		swingType = Enum.PlayerSwingType.Ranged,
		typeText = SWING_TIMER_RANGED,
		barTexture = "FillRanged",
		layoutIndex = 11,
	}),
};

-- The managed stack: bars Edit Mode has not placed sit above the cast bar, Main Hand on top,
-- hidden ones taking no room (Forever's bottom managed frame container, bottomPadding included).
local MANAGED_BASE_Y = 22;

LayoutManagedFrames = function()
	local below;
	for index = #frames, 1, -1 do
		local frame = frames[index];
		if ( not frame.editModePlaced ) then
			frame:ClearAllPoints();
			if ( not frame:IsShown() ) then
				-- still somewhere sensible, for its Edit Mode box
				frame:SetPoint("BOTTOM", CastingBarFrame, "TOP", 0, MANAGED_BASE_Y);
			elseif ( below ) then
				frame:SetPoint("BOTTOM", below, "TOP", 0, frame.bottomPadding or 0);
				below = frame;
			else
				frame:SetPoint("BOTTOM", CastingBarFrame, "TOP", 0, MANAGED_BASE_Y);
				below = frame;
			end
		end
	end
end;

LayoutManagedFrames();
SwingTimerManagerFrame:OnLoad();
for _, frame in ipairs(frames) do
	frame:OnLoad();
end

-- ====================================================================
-- shot lines (not in Forever)
-- ====================================================================
-- Two marks on a hunter's Ranged bar, as the Classic swing timer addons draw them:
--   red   Auto Shot: from here to the end of the bar the shot is being aimed. Move, or have
--         another shot under way, past this line and the Auto Shot is late.
--   gold  Multi-Shot: a Multi-Shot started after this line makes the next Auto Shot late.
--
-- The numbers are this server's (Unit::_UpdateAutoRepeatSpell and SpellInfo::CalcCastTime;
-- measured on CenturionDev 2026-12-24 with qa/scenarios/auto_shot_clip.lua):
--   * The aim is 0.5 s at the weapon's own speed and ranged haste (quiver, Rapid Fire, slows)
--     scales it with the swing, so it is always the same share of the bar: 0.5 / weapon speed.
--     MaNGOS keeps it a flat 0.5 s whatever the haste.
--   * Multi-Shot is a hidden 0.5 s cast that haste does not shorten, and the aim comes after
--     it: the gold line is that cast ahead of the red one.
-- The lines mark the cast and the aim only, as the owner asked (2026-12-24). The server at that
-- date also holds Auto Shot back while a shot's arrow is still in the air, which the lines
-- leave out.
--
-- A hunter's Ranged bar also waits the way those addons do: it fills to the red line and stays
-- there while the shot cannot be aimed (moving, falling, casting, Auto Shot not running), runs
-- the aim once it can, and starts over when the shot goes. It never runs out and empties.
local AUTO_SHOT_SPELL, MULTI_SHOT_SPELL = 75, 2643;
local AIM_AT_WEAPON_SPEED = 0.5;    -- seconds
local MULTI_SHOT_CAST = 0.5;        -- seconds
local SHOT_LINE_WIDTH = 2;

local rangedFrame = frames[3];
local knowsAutoShot, knowsMultiShot = false, false;

local function MakeShotLine(red, green, blue)
	local statusBar = rangedFrame:GetStatusBar();
	local line = statusBar:CreateTexture(nil, "OVERLAY");
	line:SetTexture(red, green, blue, 0.9);
	line:SetWidth(SHOT_LINE_WIDTH);
	line:Hide();
	return line;
end

rangedFrame.AutoShotLine = MakeShotLine(1, 0.15, 0.15);
rangedFrame.MultiShotLine = MakeShotLine(1, 0.82, 0);
rangedFrame.showShotLines = true;

-- seconds before the end of the swing, or nil for no line
local function PlaceShotLine(line, secondsBeforeEnd, duration)
	if ( not secondsBeforeEnd ) then
		line:Hide();
		return;
	end
	local statusBar = rangedFrame:GetStatusBar();
	local width = rangedFrame:GetWidth() - 10;
	local share = math.max(0, math.min(1, 1 - secondsBeforeEnd / duration));
	line:ClearAllPoints();
	line:SetPoint("TOP", statusBar, "TOPLEFT", width * share, 0);
	line:SetPoint("BOTTOM", statusBar, "BOTTOMLEFT", width * share, 0);
	line:Show();
end

-- Seconds of aim at the end of the swing shown, and that swing's length; nil when the bar is
-- not a hunter's.
function rangedFrame:GetAimTime()
	if ( not knowsAutoShot or not CenturionSwingTimer_GetRangedWeaponSpeed ) then
		return nil, nil;
	end
	local weaponSpeed = CenturionSwingTimer_GetRangedWeaponSpeed();
	local duration = self.swingDuration or self:GetEquippedSwingDuration();
	if ( not weaponSpeed or weaponSpeed <= 0 or not duration or duration <= 0 ) then
		return nil, nil;
	end
	return duration * AIM_AT_WEAPON_SPEED / weaponSpeed, duration;
end

-- Seconds before the next Auto Shot at which its aim starts, and at which a Multi-Shot has to
-- have been started; nil for a line that does not apply.
function rangedFrame:GetShotLineTimes()
	if ( not self.showShotLines ) then
		return nil, nil, nil;
	end
	local aim, duration = self:GetAimTime();
	if ( not aim ) then
		return nil, nil, nil;
	end
	return aim, knowsMultiShot and (aim + MULTI_SHOT_CAST) or nil, duration;
end

-- A cast the client has sent and not yet heard the end of. Multi-Shot's hidden cast has no
-- cast bar, so UnitCastingInfo does not see it.
local CAST_SENT_TIMEOUT = 1.5;
local castSentAt;

-- Whether the server cannot be aiming the next Auto Shot right now.
local function ShotHeldBack()
	if ( GetUnitSpeed("player") > 0 or IsFalling() ) then
		return true;
	end
	if ( UnitCastingInfo("player") or UnitChannelInfo("player") ) then
		return true;
	end
	if ( castSentAt and GetTime() - castSentAt < CAST_SENT_TIMEOUT ) then
		return true;
	end
	local autoShot = GetSpellInfo(AUTO_SHOT_SPELL);
	return not (autoShot and IsAutoRepeatSpell(autoShot));
end

-- The hunter's bar in place of SwingTimerMixin.OnUpdate: see "waits" above.
function rangedFrame:OnUpdate(elapsed)
	if ( not self:HasSwingTimer() ) then
		return;
	end
	local aim = self:GetAimTime();
	if ( not aim ) then
		SwingTimerMixin.OnUpdate(self, elapsed);
		return;
	end

	local now = GetTime();
	local remaining = self.swingEndTime - now;
	if ( remaining < aim and ShotHeldBack() ) then
		-- the aim starts over once the shot is free
		self.swingEndTime = now + aim;
		remaining = aim;
	elseif ( remaining < 0 ) then
		-- aimed and waiting (range, facing): it goes the moment it can
		remaining = 0;
	end

	local statusBar = self:GetStatusBar();
	statusBar:SetValue((self.swingDuration - remaining) / self.swingDuration);

	local timeLabel = self:GetTimeLabel();
	timeLabel:SetFormattedText("%.1f", remaining);
end

function rangedFrame:UpdateShotLines()
	local aim, multiShot, duration = self:GetShotLineTimes();
	PlaceShotLine(self.AutoShotLine, aim, duration);
	PlaceShotLine(self.MultiShotLine, multiShot, duration);
end

local shotLines = CreateFrame("Frame", nil, rangedFrame);
rangedFrame.shotLines = shotLines;
local shotLinesElapsed = 0;
shotLines:SetScript("OnUpdate", function(self, elapsed)
	-- haste moves the Multi-Shot line, and a new weapon both
	shotLinesElapsed = shotLinesElapsed + elapsed;
	if ( shotLinesElapsed >= 0.25 ) then
		shotLinesElapsed = 0;
		rangedFrame:UpdateShotLines();
	end
end);
shotLines:SetScript("OnShow", function() rangedFrame:UpdateShotLines(); end);
shotLines:RegisterEvent("PLAYER_ENTERING_WORLD");
shotLines:RegisterEvent("SPELLS_CHANGED");
shotLines:RegisterEvent("UNIT_SPELLCAST_SENT");
shotLines:RegisterEvent("UNIT_SPELLCAST_SUCCEEDED");
shotLines:RegisterEvent("UNIT_SPELLCAST_FAILED");
shotLines:RegisterEvent("UNIT_SPELLCAST_FAILED_QUIET");
shotLines:RegisterEvent("UNIT_SPELLCAST_INTERRUPTED");
shotLines:SetScript("OnEvent", function(self, event, unit, spellName)
	if ( event ~= "PLAYER_ENTERING_WORLD" and event ~= "SPELLS_CHANGED" ) then
		-- Auto Shot's own casts are the shots the bar is waiting for
		if ( unit == "player" and spellName ~= GetSpellInfo(AUTO_SHOT_SPELL) ) then
			castSentAt = (event == "UNIT_SPELLCAST_SENT") and GetTime() or nil;
		end
		return;
	end
	knowsAutoShot = IsSpellKnown(AUTO_SHOT_SPELL) and true or false;
	-- any rank: a name only resolves while it is in the spellbook
	local multiShot = GetSpellInfo(MULTI_SHOT_SPELL);
	knowsMultiShot = (multiShot and GetSpellInfo(multiShot)) and true or false;
	rangedFrame:UpdateShotLines();
end);

-- showSwingTimer has no change event here.
local cvarElapsed = 0;
SwingTimerManagerFrame:SetScript("OnUpdate", function(self, elapsed)
	cvarElapsed = cvarElapsed + elapsed;
	if ( cvarElapsed < 0.25 ) then
		return;
	end
	cvarElapsed = 0;
	local show = ReadShowSwingTimer();
	if ( show ~= showSwingTimer ) then
		showSwingTimer = show;
		self:OnShowSwingTimerCVarChanged();
	end
end);

-- Options calls this right after it sets the CVar, so the bars answer the click at once.
function CenturionSwingTimer_Refresh()
	local show = ReadShowSwingTimer();
	if ( show ~= showSwingTimer ) then
		showSwingTimer = show;
		SwingTimerManagerFrame:OnShowSwingTimerCVarChanged();
	end
end

-- ====================================================================
-- Edit Mode (EditModeSwingTimerSystemMixin; CenturionEditMode.lua loads after this file)
-- ====================================================================

local VISIBILITY = {
	always = Enum.EditModeSwingTimerVisibility.Always,
	combat = Enum.EditModeSwingTimerVisibility.InCombat,
	hidden = Enum.EditModeSwingTimerVisibility.Hidden,
};

-- EditModeSettingDisplayInfo.lua, [Enum.EditModeSystem.SwingTimer]
local SETTINGS = {
	{ type = "slider", key = "scale", label = "Scale", min = 50, max = 200, step = 10, default = 1,
		percent = true, format = "%d%%" },
	{ type = "slider", key = "opacity", label = "Opacity", min = 50, max = 100, step = 1, default = 100,
		format = "%d%%" },
	{ type = "slider", key = "width", label = "Width", min = 213, max = 852, step = 10,
		default = DEFAULT_WIDTH, format = "%d" },
	{ type = "slider", key = "height", label = "Height", min = 15, max = 60, step = 1,
		default = DEFAULT_HEIGHT, format = "%d" },
	{ type = "check", key = "showTitle", label = "Show Bar Title", default = true },
	{ type = "check", key = "showTime", label = "Show Time", default = true },
	{ type = "choice", key = "visibility", label = "Visibility", default = "always",
		choices = { { "always", "Always Visible" }, { "combat", "In Combat" }, { "hidden", "Hidden" } } },
};

-- data is the bar's saved Edit Mode settings, or nil for Forever's defaults
local function ApplySettings(frame, data)
	data = data or {};
	frame:SetAlpha((data.opacity or 100) / 100);
	frame:SetWidth(data.width or DEFAULT_WIDTH);
	frame:SetHeight(data.height or DEFAULT_HEIGHT);

	local showBarTitle = data.showTitle ~= false;
	SetShown(frame:GetTypeLabel(), showBarTitle);
	SetShown(frame:GetTypeLabelShadow(), showBarTitle);
	SetShown(frame:GetTimeLabel(), data.showTime ~= false);

	-- the filling is cut to the bar's width
	local statusBar = frame:GetStatusBar();
	statusBar:SetValue(statusBar:GetValue());

	if ( frame == rangedFrame ) then
		frame.showShotLines = data.showShotLines ~= false;
		frame:UpdateShotLines();
	end

	frame.visibility = VISIBILITY[data.visibility or "always"] or Enum.EditModeSwingTimerVisibility.Always;
	frame:UpdateShownStateAndRegistration();
	LayoutManagedFrames();
end

local editMode = CreateFrame("Frame");
editMode:RegisterEvent("PLAYER_LOGIN");
editMode:SetScript("OnEvent", function(self)
	self:UnregisterAllEvents();
	if ( not CenturionEditMode_RegisterSystem ) then
		return;
	end
	-- the hunter's Ranged bar has one more box
	local rangedSettings = SETTINGS;
	if ( select(2, UnitClass("player")) == "HUNTER" ) then
		rangedSettings = {};
		for index, setting in ipairs(SETTINGS) do
			rangedSettings[index] = setting;
		end
		table.insert(rangedSettings, #rangedSettings, { type = "check", key = "showShotLines",
			label = "Show Shot Lines", default = true });
	end
	for _, frame in ipairs(frames) do
		CenturionEditMode_RegisterSystem({
			key = frame.systemKey, name = "Swing Timer: " .. frame.systemNameString, frame = frame,
			required = true,   -- Visibility has its own "Hidden"
			settings = frame == rangedFrame and rangedSettings or SETTINGS,
			Available = function() return showSwingTimer; end,
			Home = function(sys)
				sys.frame.editModePlaced = nil;
				LayoutManagedFrames();
			end,
			Restore = function(sys)
				sys.frame.editModePlaced = nil;
				ApplySettings(sys.frame, nil);
			end,
			OnApply = function(sys, data)
				sys.frame.editModePlaced = (data.point ~= nil) or nil;
				ApplySettings(sys.frame, data);
			end,
			OnEditMode = function(sys, editing)
				sys.frame:SetIsInEditMode(editing and showSwingTimer);
			end,
		});
	end
end);
