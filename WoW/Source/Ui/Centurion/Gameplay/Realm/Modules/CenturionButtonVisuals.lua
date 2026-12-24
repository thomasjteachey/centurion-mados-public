-- CenturionButtonVisuals.lua - three of WoW Forever's combat displays on the 3.3.5 API.
--
--   1. Cooldown numbers. The Cooldown frame itself draws the time left (Ui/CGCooldown.cpp) while
--      "Show Numbers for Cooldowns" (CVar countdownForCooldowns, off by default) is on. This file
--      makes the number's font and turns the number off on the frames Forever turns it off on.
--   2. Spell alerts. The art that appears round the character when a proc is up
--      (SpellActivationOverlayFrame) and the glow on the action buttons of the spells it empowers.
--      CVars displaySpellActivationOverlays (on) and spellActivationOverlayOpacity (0.65).
--   3. The loss-of-control alert (LossOfControlFrame): icon, what happened and the time left in
--      the middle of the screen while the player is stunned, feared, silenced and so on, and a
--      red cooldown sweep on the action buttons that control blocks. CVar lossOfControl (on).
--
-- Written for this client after Forever's behaviour (build 1.60.1.71619): the same events, API
-- names, sizes, timings, options and defaults. What is different here:
--   * a 3.3.5 server sends none of the events. Ui/SpellActivationOverlay.cpp and
--     Ui/LossOfControl.cpp work them out from the player's auras and send them;
--   * frames are built in Lua and animated in OnUpdate (no XML, no flipbook animations here);
--   * there is no CVar callback registry: a watcher looks at the CVars four times a second;
--   * Edit Mode is Centurion's (CenturionEditMode.lua);
--   * the art and the two sounds are drawn by tc-lplus clientedits/mados/build_button_visuals_art.py.
--
-- Options: Interface > Game > Action Bars "Show Numbers for Cooldowns"; Interface > Game > Combat
-- "Loss of Control Alerts" and "Spell Alert Opacity".

local Art = CenturionButtonVisualsArt;
CenturionButtonVisualsArt = nil;
local OverlayRows = CenturionSpellAlertData or {};
CenturionSpellAlertData = nil;
if ( not Art or not CenturionLossOfControl_GetData or not CenturionSpellAlert_AddOverlay ) then
	return;
end

local MEDIA = "Interface\\Centurion\\ButtonVisuals\\";
local floor, max, min, format = math.floor, math.max, math.min, string.format;

-- ====================================================================
-- text
-- ====================================================================

local function Text(name, value)
	if ( _G[name] == nil ) then
		_G[name] = value;
	end
end

Text("COUNTDOWN_FOR_COOLDOWNS_TEXT", "Show Numbers for Cooldowns");
Text("OPTION_TOOLTIP_COUNTDOWN_FOR_COOLDOWNS", "Show the time left on a cooldown as a number on the button.");
Text("LOSS_OF_CONTROL", "Loss of Control Alerts");
Text("OPTION_TOOLTIP_LOSS_OF_CONTROL", "Show an alert in the middle of the screen while your character is stunned, feared, silenced or otherwise out of your control.");
Text("SPELL_ALERT_OPACITY", "Spell Alert Opacity");
Text("OPTION_TOOLTIP_SPELL_ALERT_OPACITY", "How strongly the spell alerts around your character are drawn. At 0% they are off.");
Text("HUD_EDIT_MODE_LOSS_OF_CONTROL_LABEL", "Loss of Control");
Text("HUD_EDIT_MODE_SETTING_LOSS_OF_CONTROL_SIZE", "Size");
Text("LOSS_OF_CONTROL_SECONDS", "seconds");

local DISPLAY_TEXT = {
	BANISH = "Banished", CHARM = "Charmed", CONFUSE = "Confused", CYCLONE = "Cycloned", DAZE = "Dazed",
	DISARM = "Disarmed", DISORIENT = "Disoriented", DISTRACT = "Distracted", FEAR = "Feared",
	FEAR_MECHANIC = "Feared", FREEZE = "Frozen", HORROR = "Horrified", INCAPACITATE = "Incapacitated",
	INTERRUPT = "Interrupted", INTERRUPT_SCHOOL = "%s Locked", INVULNERABILITY = "Invulnerable",
	MAGICAL_IMMUNITY = "Pacified", PACIFY = "Pacified", PACIFYSILENCE = "Disabled",
	POLYMORPH = "Polymorphed", POSSESS = "Possessed", ROOT = "Rooted", SAP = "Sapped",
	SCHOOL_INTERRUPT = "Interrupted", SHACKLE_UNDEAD = "Shackled", SILENCE = "Silenced",
	SLEEP = "Asleep", SNARE = "Snared", STUN = "Stunned", STUN_MECHANIC = "Stunned",
	TAUNT = "Taunted", TURN_UNDEAD = "Feared",
};
for key, value in pairs(DISPLAY_TEXT) do
	Text("LOSS_OF_CONTROL_DISPLAY_" .. key, value);
end

-- school mask -> name; a mask with no name of its own is named after its lowest school
local SCHOOL_NAMES = {
	[1] = "Physical", [2] = "Holy", [4] = "Fire", [8] = "Nature", [16] = "Frost", [32] = "Shadow",
	[64] = "Arcane", [3] = "Holystrike", [5] = "Flamestrike", [6] = "Radiant", [9] = "Stormstrike",
	[10] = "Holystorm", [12] = "Volcanic", [17] = "Froststrike", [18] = "Holyfrost",
	[20] = "Frostfire", [24] = "Froststorm", [28] = "Elemental", [33] = "Shadowstrike",
	[34] = "Twilight", [36] = "Shadowflame", [40] = "Plague", [48] = "Shadowfrost",
	[65] = "Spellstrike", [66] = "Divine", [68] = "Spellfire", [72] = "Astral", [80] = "Spellfrost",
	[96] = "Spellshadow", [124] = "Chromatic", [126] = "Magic", [127] = "Chaos",
};

local function SchoolString(mask)
	mask = tonumber(mask) or 0;
	if ( SCHOOL_NAMES[mask] ) then
		return SCHOOL_NAMES[mask];
	end
	local bit = 1;
	while ( bit <= 64 ) do
		if ( mask % (bit * 2) >= bit ) then
			return SCHOOL_NAMES[bit];
		end
		bit = bit * 2;
	end
	return "Unknown";
end

-- ====================================================================
-- Forever's API names
-- ====================================================================

local ScreenLocation = {
	Center = 0, Left = 1, Right = 2, Top = 3, Bottom = 4, TopLeft = 5, TopRight = 6,
	LeftOutside = 7, RightOutside = 8, LeftRight = 9, TopBottom = 10, LeftRightOutside = 11,
};
local ACTIVE_INDEX = 1;
local DISPLAY_NONE, DISPLAY_ALERT, DISPLAY_FULL = 0, 1, 2;

Enum = Enum or {};
Enum.ScreenLocationType = Enum.ScreenLocationType or ScreenLocation;
Constants = Constants or {};
Constants.LossOfControlConsts = Constants.LossOfControlConsts or { LOSS_OF_CONTROL_ACTIVE_INDEX = ACTIVE_INDEX };

C_SpellActivationOverlay = C_SpellActivationOverlay or {};
C_SpellActivationOverlay.IsSpellOverlayed = CenturionSpellAlert_IsSpellOverlayed;

local function LossOfControlData(index)
	local locType, spellID, textKey, iconTexture, startTime, timeRemaining, duration, lockoutSchool,
		priority, displayType, auraInstanceID = CenturionLossOfControl_GetData(index);
	if ( not locType ) then
		return nil;
	end
	return {
		locType = locType, spellID = spellID, displayText = _G["LOSS_OF_CONTROL_DISPLAY_" .. textKey],
		iconTexture = iconTexture, startTime = startTime, timeRemaining = timeRemaining,
		duration = duration, lockoutSchool = lockoutSchool, priority = priority,
		displayType = displayType, auraInstanceID = auraInstanceID,
	};
end

C_LossOfControl = C_LossOfControl or {};
C_LossOfControl.GetActiveLossOfControlData = LossOfControlData;
C_LossOfControl.GetActiveLossOfControlDataCount = CenturionLossOfControl_GetCount;

-- The red sweep replaces the button's own cooldown when it would outlast it.
local REPLACE_SLACK = 0.5;

local function LossOfControlCooldownInfo(startTime, duration, normalStart, normalDuration, normalEnabled)
	local info = { startTime = 0, duration = 0, modRate = 1, isActive = false, shouldReplaceNormalCooldown = false };
	if ( startTime and duration and duration > 0 ) then
		info.startTime, info.duration, info.isActive = startTime, duration, true;
		local normalActive = normalEnabled and normalEnabled ~= 0 and (normalDuration or 0) > 0 and (normalStart or 0) > 0;
		info.shouldReplaceNormalCooldown = not normalActive
			or (startTime + duration >= normalStart + normalDuration - REPLACE_SLACK);
	end
	return info;
end

C_ActionBar = C_ActionBar or {};
function C_ActionBar.GetActionLossOfControlCooldownInfo(action)
	local startTime, duration = CenturionLossOfControl_GetActionCooldown(action);
	return LossOfControlCooldownInfo(startTime, duration, GetActionCooldown(action));
end

C_Spell = C_Spell or {};
function C_Spell.GetSpellLossOfControlCooldownInfo(spellID)
	local startTime, duration = CenturionLossOfControl_GetSpellCooldown(spellID);
	local name = GetSpellInfo(spellID);
	local normalStart, normalDuration, normalEnabled;
	if ( name ) then
		normalStart, normalDuration, normalEnabled = GetSpellCooldown(name);
	end
	return LossOfControlCooldownInfo(startTime, duration, normalStart, normalDuration, normalEnabled);
end
C_Spell.GetSchoolString = C_Spell.GetSchoolString or SchoolString;

-- ====================================================================
-- 1. cooldown numbers
-- ====================================================================

-- The number's font: 16 pt, outlined, with a one pixel shadow. Ui/CGCooldown.cpp looks it up by
-- this name.
if ( not SystemFont_Shadow_Large_Outline ) then
	local font = CreateFont("SystemFont_Shadow_Large_Outline");
	font:SetFont(STANDARD_TEXT_FONT or "Fonts\\FRIZQT__.TTF", 16, "OUTLINE");
	font:SetShadowColor(0, 0, 0);
	font:SetShadowOffset(1, -1);
	font:SetTextColor(1, 1, 1);
end

local ACTION_BARS = {
	"ActionButton", "BonusActionButton", "MultiBarBottomLeftButton", "MultiBarBottomRightButton",
	"MultiBarRightButton", "MultiBarLeftButton",
};

local function ForEachActionButton(func)
	for _, bar in ipairs(ACTION_BARS) do
		for index = 1, 12 do
			local button = _G[bar .. index];
			if ( button ) then
				func(button);
			end
		end
	end
end

local function HideNumbers(name)
	local cooldown = _G[name];
	if ( cooldown and cooldown.SetHideCountdownNumbers ) then
		cooldown:SetHideCountdownNumbers(true);
	end
end

-- Forever shows no number on these (hideCountdownNumbers in their templates): the spellbook, the
-- auras under the target and focus frames, totems and runes.
local function HideNumbersOnAuras(frame)
	local name = frame and frame.GetName and frame:GetName();
	if ( not name ) then
		return;
	end
	-- aura buttons are made as they are needed: only the new ones are looked at
	local done = frame.centurionNumbersHidden;
	if ( not done ) then
		done = { Buff = 0, Debuff = 0 };
		frame.centurionNumbersHidden = done;
	end
	for kind, count in pairs(done) do
		while ( _G[name .. kind .. (count + 1)] ) do
			count = count + 1;
			HideNumbers(name .. kind .. count .. "Cooldown");
		end
		done[kind] = count;
	end
end

local function HideStockNumbers()
	for index = 1, 12 do
		HideNumbers("SpellButton" .. index .. "Cooldown");
	end
	for index = 1, 4 do
		HideNumbers("TotemFrameTotem" .. index .. "IconCooldown");
	end
	for index = 1, 6 do
		HideNumbers("RuneButtonIndividual" .. index .. "Cooldown");
	end
	HideNumbersOnAuras(TargetFrame);
	HideNumbersOnAuras(FocusFrame);
end

if ( TargetFrame_UpdateAuras ) then
	hooksecurefunc("TargetFrame_UpdateAuras", HideNumbersOnAuras);
end

-- ====================================================================
-- 2. spell alerts: the art round the character
-- ====================================================================

local SIZE_SCALE = 0.8;
local LONG_SIDE = 256 * SIZE_SCALE;
local SHORT_SIDE = 128 * SIZE_SCALE;
local OVERLAY_FADE_IN, OVERLAY_FADE_OUT = 0.2, 0.1;
local PULSE_HALF, PULSE_SCALE = 0.5, 1.08;

-- one location that stands for two
local SPLIT_LOCATIONS = {
	[ScreenLocation.LeftRight] = { ScreenLocation.Left, ScreenLocation.Right },
	[ScreenLocation.TopBottom] = { ScreenLocation.Top, ScreenLocation.Bottom },
	[ScreenLocation.LeftRightOutside] = { ScreenLocation.LeftOutside, ScreenLocation.RightOutside },
};

-- location -> { width, height, point, relative point, x, y, mirrored left to right, upside down }
local OVERLAY_PLACES = {
	[ScreenLocation.Center] = { LONG_SIDE, LONG_SIDE, "CENTER", "CENTER", 0, 0 },
	[ScreenLocation.Left] = { SHORT_SIDE, LONG_SIDE, "RIGHT", "LEFT", 0, 0 },
	[ScreenLocation.LeftOutside] = { SHORT_SIDE, LONG_SIDE, "RIGHT", "LEFT", -SHORT_SIDE, 0 },
	[ScreenLocation.Right] = { SHORT_SIDE, LONG_SIDE, "LEFT", "RIGHT", 0, 0, true },
	[ScreenLocation.RightOutside] = { SHORT_SIDE, LONG_SIDE, "LEFT", "RIGHT", SHORT_SIDE, 0, true },
	[ScreenLocation.Top] = { LONG_SIDE, SHORT_SIDE, "BOTTOM", "TOP", 0, 0 },
	[ScreenLocation.Bottom] = { LONG_SIDE, SHORT_SIDE, "TOP", "BOTTOM", 0, 0, false, true },
	[ScreenLocation.TopRight] = { SHORT_SIDE, SHORT_SIDE, "BOTTOMLEFT", "TOPRIGHT", 0, 0 },
	[ScreenLocation.TopLeft] = { SHORT_SIDE, SHORT_SIDE, "BOTTOMRIGHT", "TOPLEFT", 0, 0 },
};

-- ease in and out, 0..1 -> 0..1
local function Smooth(t)
	return t * t * (3 - 2 * t);
end

-- The art breathes: out to PULSE_SCALE in half a second and back in the next, for as long as it
-- shows.
local function PulseScale(elapsed)
	local t = (elapsed % (PULSE_HALF * 2)) / PULSE_HALF;
	if ( t > 1 ) then
		t = 2 - t;
	end
	return 1 + (PULSE_SCALE - 1) * Smooth(t);
end

local SpellAlerts = CreateFrame("Frame", "SpellActivationOverlayFrame", UIParent);
SpellAlerts:SetWidth(LONG_SIDE);
SpellAlerts:SetHeight(LONG_SIDE);
SpellAlerts:SetPoint("CENTER", UIParent, "CENTER", 0, 0);
SpellAlerts.inUse = {};   -- spellID -> { location -> overlay }
SpellAlerts.free = {};

local function Overlay_OnUpdate(self, elapsed)
	self.time = self.time + elapsed;
	if ( self.state == "in" ) then
		if ( self.time < OVERLAY_FADE_IN ) then
			self:SetAlpha(self.time / OVERLAY_FADE_IN);
			return;
		end
		self:SetAlpha(1);
		self.state, self.time = "pulse", self.time - OVERLAY_FADE_IN;
	end
	if ( self.state == "pulse" ) then
		local scale = PulseScale(self.time);
		self.texture:SetWidth(self.width * scale);
		self.texture:SetHeight(self.height * scale);
	elseif ( self.state == "out" ) then
		if ( self.time < OVERLAY_FADE_OUT ) then
			self:SetAlpha(1 - self.time / OVERLAY_FADE_OUT);
		else
			SpellAlerts:Release(self);
		end
	end
end

function SpellAlerts:Acquire(spellID, location)
	local list = self.inUse[spellID];
	if ( not list ) then
		list = {};
		self.inUse[spellID] = list;
	end
	local overlay = list[location];
	if ( not overlay ) then
		overlay = tremove(self.free);
		if ( not overlay ) then
			overlay = CreateFrame("Frame", nil, self);
			overlay.texture = overlay:CreateTexture(nil, "ARTWORK");
			overlay.texture:SetPoint("CENTER", overlay, "CENTER", 0, 0);
			overlay:SetScript("OnUpdate", Overlay_OnUpdate);
			overlay:Hide();
		end
		list[location] = overlay;
	end
	return overlay;
end

function SpellAlerts:Release(overlay)
	local list = self.inUse[overlay.spellID];
	if ( list ) then
		list[overlay.location] = nil;
		if ( not next(list) ) then
			self.inUse[overlay.spellID] = nil;
		end
	end
	overlay:Hide();
	overlay.state = nil;
	tinsert(self.free, overlay);
end

function SpellAlerts:ShowOverlay(spellID, texture, location, scale, r, g, b)
	local place = OVERLAY_PLACES[location];
	if ( not place ) then
		return;
	end
	local overlay = self:Acquire(spellID, location);
	local alreadyShown = overlay:IsShown() and overlay.spellID == spellID and overlay.state ~= "out";
	overlay.spellID, overlay.location = spellID, location;

	scale = scale or 1;
	overlay.width, overlay.height = place[1] * scale, place[2] * scale;
	overlay:ClearAllPoints();
	overlay:SetPoint(place[3], self, place[4], place[5], place[6]);
	overlay:SetWidth(overlay.width);
	overlay:SetHeight(overlay.height);

	local left, right, top, bottom = 0, 1, 0, 1;
	if ( place[7] ) then
		left, right = 1, 0;
	end
	if ( place[8] ) then
		top, bottom = 1, 0;
	end
	overlay.texture:SetTexture(texture);
	overlay.texture:SetTexCoord(left, right, top, bottom);
	overlay.texture:SetVertexColor((r or 255) / 255, (g or 255) / 255, (b or 255) / 255);
	overlay.texture:SetWidth(overlay.width);
	overlay.texture:SetHeight(overlay.height);

	if ( not alreadyShown ) then
		overlay.state, overlay.time = "in", 0;
		overlay:SetAlpha(0);
		PlaySoundFile(MEDIA .. "SpellAlert.wav");
	end
	overlay:Show();
end

function SpellAlerts:ShowAllOverlays(spellID, texture, location, scale, r, g, b)
	local split = SPLIT_LOCATIONS[location];
	if ( split ) then
		for _, part in ipairs(split) do
			self:ShowOverlay(spellID, texture, part, scale, r, g, b);
		end
	else
		self:ShowOverlay(spellID, texture, location, scale, r, g, b);
	end
end

function SpellAlerts:HideOverlays(spellID)
	local list = self.inUse[spellID];
	if ( list ) then
		for _, overlay in pairs(list) do
			if ( overlay.state ~= "out" ) then
				overlay.state, overlay.time = "out", 0;
			end
		end
	end
end

function SpellAlerts:HideAllOverlays()
	for spellID in pairs(self.inUse) do
		self:HideOverlays(spellID);
	end
end

local alertsEnabled = true;   -- CVar displaySpellActivationOverlays, as last read

SpellAlerts:RegisterEvent("SPELL_ACTIVATION_OVERLAY_SHOW");
SpellAlerts:RegisterEvent("SPELL_ACTIVATION_OVERLAY_HIDE");
SpellAlerts:SetScript("OnEvent", function(self, event, spellID, texture, location, scale, r, g, b)
	if ( event == "SPELL_ACTIVATION_OVERLAY_SHOW" ) then
		if ( alertsEnabled ) then
			self:ShowAllOverlays(spellID, texture, location, scale, r, g, b);
		end
	elseif ( spellID ) then
		self:HideOverlays(spellID);
	else
		self:HideAllOverlays();
	end
end);

-- rows: { spellID, texture, location, scale, r, g, b, class set, class mask 1, 2, 3 }. A texture
-- with no folder is one of this feature's own, in Overlays\.
function CenturionSpellAlert_SetOverlays(rows)
	CenturionSpellAlert_ClearOverlays();
	for _, row in ipairs(rows) do
		local texture = row[2];
		if ( texture and texture ~= "" and not strfind(texture, "\\", 1, true) ) then
			texture = MEDIA .. "Overlays\\" .. texture;
		end
		CenturionSpellAlert_AddOverlay(row[1], texture, row[3], row[4], row[5], row[6], row[7],
			row[8], row[9], row[10], row[11]);
	end
	CenturionSpellAlert_Refresh();
end

-- ====================================================================
-- 2. spell alerts: the glow on action buttons
-- ====================================================================

local STOCK_BUTTON_SIZE = 45;           -- the button Forever's art was sized for
local ALERT_FRAME_SCALE = 1.4;          -- the glow frame, against its button
local START_SIZE = 150;                 -- the opening burst on a STOCK_BUTTON_SIZE button
local START_TIME, LOOP_TIME = 0.7, 1;

-- texture coordinates of one frame of a flipbook
local function FlipbookCoords(art, frame)
	local columns, frames = art[2], art[4];
	frame = max(0, min(frames - 1, frame));
	local column, row = frame % columns, floor(frame / columns);
	local left, top = column * art[5] / art[7], row * art[6] / art[8];
	return left, left + art[5] / art[7], top, top + art[6] / art[8];
end

local function Alert_OnUpdate(self, elapsed)
	self.time = self.time + elapsed;
	if ( self.state == "start" ) then
		if ( self.time < START_TIME ) then
			local frame = floor(self.time / START_TIME * Art.ProcStart[4]);
			if ( frame ~= self.frame ) then
				self.frame = frame;
				self.ProcStartFlipbook:SetTexCoord(FlipbookCoords(Art.ProcStart, frame));
			end
			return;
		end
		self.state, self.time, self.frame = "loop", self.time - START_TIME, nil;
		self.ProcStartFlipbook:Hide();
		self.ProcLoopFlipbook:Show();
	end
	local frame = floor((self.time % LOOP_TIME) / LOOP_TIME * Art.ProcLoop[4]);
	if ( frame ~= self.frame ) then
		self.frame = frame;
		self.ProcLoopFlipbook:SetTexCoord(FlipbookCoords(Art.ProcLoop, frame));
	end
end

local ButtonAlerts = { active = {} };   -- button -> true while its glow shows

local function AlertFrame(button)
	local alert = button.SpellActivationAlert;
	if ( not alert ) then
		local width, height = button:GetWidth(), button:GetHeight();
		alert = CreateFrame("Frame", nil, button);
		alert:SetWidth(width * ALERT_FRAME_SCALE);
		alert:SetHeight(height * ALERT_FRAME_SCALE);
		alert:SetPoint("CENTER", button, "CENTER", 0, 0);
		alert:SetFrameLevel(button:GetFrameLevel() + 6);

		alert.ProcStartFlipbook = alert:CreateTexture(nil, "ARTWORK");
		alert.ProcStartFlipbook:SetTexture(MEDIA .. Art.ProcStart[1]);
		alert.ProcStartFlipbook:SetWidth(START_SIZE * width / STOCK_BUTTON_SIZE);
		alert.ProcStartFlipbook:SetHeight(START_SIZE * height / STOCK_BUTTON_SIZE);
		alert.ProcStartFlipbook:SetPoint("CENTER", alert, "CENTER", 0, 0);

		alert.ProcLoopFlipbook = alert:CreateTexture(nil, "ARTWORK");
		alert.ProcLoopFlipbook:SetTexture(MEDIA .. Art.ProcLoop[1]);
		alert.ProcLoopFlipbook:SetAllPoints(alert);

		alert:SetScript("OnUpdate", Alert_OnUpdate);
		alert:Hide();
		button.SpellActivationAlert = alert;
	end
	return alert;
end

function ButtonAlerts:ShowAlert(button, skipBirth)
	if ( self.active[button] ) then
		return;
	end
	self.active[button] = true;
	local alert = AlertFrame(button);
	alert.time, alert.frame = 0, nil;
	alert.state = skipBirth and "loop" or "start";
	if ( skipBirth ) then
		alert.ProcStartFlipbook:Hide();
		alert.ProcLoopFlipbook:Show();
	else
		alert.ProcStartFlipbook:Show();
		alert.ProcLoopFlipbook:Hide();
	end
	Alert_OnUpdate(alert, 0);
	alert:Show();
end

function ButtonAlerts:HideAlert(button)
	if ( self.active[button] ) then
		self.active[button] = nil;
		button.SpellActivationAlert:Hide();
	end
end

function ButtonAlerts:HasAlert(button)
	return self.active[button] == true;
end

ActionButtonSpellAlertManager = ActionButtonSpellAlertManager or ButtonAlerts;

-- the spell a button casts, for a spell or a macro that casts one
local function ButtonSpell(button)
	return button.action and CenturionSpellAlert_GetActionSpell(button.action);
end

local function UpdateButtonAlert(button)
	local spellID = ButtonSpell(button);
	if ( spellID and CenturionSpellAlert_IsSpellOverlayed(spellID) ) then
		ButtonAlerts:ShowAlert(button);
	else
		ButtonAlerts:HideAlert(button);
	end
end

local glowEvents = CreateFrame("Frame");
glowEvents:RegisterEvent("SPELL_ACTIVATION_OVERLAY_GLOW_SHOW");
glowEvents:RegisterEvent("SPELL_ACTIVATION_OVERLAY_GLOW_HIDE");
glowEvents:SetScript("OnEvent", function(self, event, spellID)
	ForEachActionButton(function(button)
		if ( ButtonSpell(button) == spellID ) then
			if ( event == "SPELL_ACTIVATION_OVERLAY_GLOW_SHOW" ) then
				ButtonAlerts:ShowAlert(button);
			else
				ButtonAlerts:HideAlert(button);
			end
		end
	end);
end);

if ( ActionButton_Update ) then
	hooksecurefunc("ActionButton_Update", UpdateButtonAlert);
end

-- ====================================================================
-- 3. loss of control: the alert
-- ====================================================================

local LOC_WIDTH, LOC_HEIGHT = 256, 58;
local RED_LINE_WIDTH, RED_LINE_HEIGHT = 236, 27;
local ICON_SIZE = 48;
local TIME_LEFT_WIDTH = 200;
local TIME_OFFSET = 6;
local NAME_MIN_HEIGHT, NAME_MAX_HEIGHT = 22, 32;
local TIME_MIN_HEIGHT, TIME_MAX_HEIGHT = 20, 28;
local TEXT_GROW_TIME, TEXT_SETTLE_TIME = 0.1, 0.2;   -- grows until the first, is back by the second
local ALERT_FADE_DELAY, ALERT_FADE_TIME = 1, 0.5;
local INTRO_SQUEEZE, INTRO_STEP = 0.01, 0.1;
local STUN_ICON = "Interface\\Icons\\Spell_Frost_Stun";
local SWIPE_RED, SWIPE_ALPHA = 0.17, 0.64;

-- shown under another name than the spell's mechanic gives
local TEXT_OVERRIDE = {
	[33786] = LOSS_OF_CONTROL_DISPLAY_CYCLONE,
};

-- The opening: the red lines start as a sliver, shoot out past their length and settle; the icon
-- jumps left and swells, then comes back. Returns the lines' width factor, the icon's x offset
-- and its size factor at `elapsed` seconds, or nil once it is over.
local function IntroShape(elapsed)
	if ( elapsed < INTRO_SQUEEZE ) then
		return 1 + (0.1 - 1) * (elapsed / INTRO_SQUEEZE), 0, 1;
	end
	elapsed = elapsed - INTRO_SQUEEZE;
	if ( elapsed < INTRO_STEP ) then
		local t = elapsed / INTRO_STEP;
		return 0.1 + (1.4 - 0.1) * t, -20 * t, 1 + 0.33 * t;
	end
	elapsed = elapsed - INTRO_STEP;
	if ( elapsed < INTRO_STEP ) then
		local t = elapsed / INTRO_STEP;
		return 1.4 + (1 - 1.4) * t, -20 * (1 - t), 1.33 + (1 - 1.33) * t;
	end
	return nil;
end

-- A text that swells and settles when the alert appears: its height `elapsed` seconds in, or nil
-- once it is over.
local function TextHeight(minHeight, maxHeight, elapsed)
	if ( elapsed <= TEXT_GROW_TIME ) then
		return floor(minHeight + (maxHeight - minHeight) * elapsed / TEXT_GROW_TIME);
	elseif ( elapsed <= TEXT_SETTLE_TIME ) then
		return floor(maxHeight - (maxHeight - minHeight) * (elapsed - TEXT_GROW_TIME) / (TEXT_SETTLE_TIME - TEXT_GROW_TIME));
	end
	return nil;
end

-- the time left as the alert writes it, or nil to leave what is written
local function TimeText(timeRemaining)
	if ( timeRemaining >= 10 ) then
		return format("%d", timeRemaining);
	elseif ( timeRemaining < 9.95 ) then   -- 9.95 to 10 would read "10.0"
		return format("%.1f", timeRemaining);
	end
	return nil;
end

local LoC = CreateFrame("Frame", "LossOfControlFrame", UIParent);
LoC:SetWidth(LOC_WIDTH);
LoC:SetHeight(LOC_HEIGHT);
LoC:SetPoint("CENTER", UIParent, "CENTER", 0, 0);
LoC:SetFrameStrata("MEDIUM");
LoC:SetToplevel(true);
LoC:Hide();

LoC.blackBg = LoC:CreateTexture(nil, "BACKGROUND");
LoC.blackBg:SetTexture(MEDIA .. "LoCShadow.tga");
LoC.blackBg:SetWidth(LOC_WIDTH);
LoC.blackBg:SetHeight(LOC_HEIGHT);
LoC.blackBg:SetPoint("BOTTOM", LoC, "BOTTOM", 0, 0);
LoC.blackBg:SetVertexColor(1, 1, 1, 0.6);

LoC.RedLineTop = LoC:CreateTexture(nil, "BACKGROUND");
LoC.RedLineTop:SetTexture(MEDIA .. "LoCRedLine.tga");
LoC.RedLineTop:SetWidth(RED_LINE_WIDTH);
LoC.RedLineTop:SetHeight(RED_LINE_HEIGHT);
LoC.RedLineTop:SetPoint("BOTTOM", LoC, "TOP", 0, 0);

LoC.RedLineBottom = LoC:CreateTexture(nil, "BACKGROUND");
LoC.RedLineBottom:SetTexture(MEDIA .. "LoCRedLine.tga");
LoC.RedLineBottom:SetWidth(RED_LINE_WIDTH);
LoC.RedLineBottom:SetHeight(RED_LINE_HEIGHT);
LoC.RedLineBottom:SetPoint("TOP", LoC, "BOTTOM", 0, 0);
LoC.RedLineBottom:SetTexCoord(0, 1, 1, 0);

LoC.Icon = LoC:CreateTexture(nil, "ARTWORK");
LoC.Icon:SetWidth(ICON_SIZE);
LoC.Icon:SetHeight(ICON_SIZE);
LoC.Icon:SetPoint("CENTER", LoC, "CENTER", 0, 0);
LoC.iconX = 0;

LoC.AbilityName = LoC:CreateFontString(nil, "ARTWORK", MovieSubtitleFont and "MovieSubtitleFont" or "GameFontNormalHuge");
LoC.AbilityName:SetHeight(20);
LoC.AbilityName:SetPoint("CENTER", LoC, "CENTER", 0, 0);

LoC.Cooldown = CreateFrame("Cooldown", "LossOfControlFrameCooldown", LoC, "CooldownFrameTemplate");
LoC.Cooldown:SetAllPoints(LoC.Icon);
LoC.Cooldown:SetHideCountdownNumbers(true);
LoC.Cooldown:SetDrawEdge(true);
LoC.Cooldown:SetSwipeColor(SWIPE_RED, 0, 0, SWIPE_ALPHA);
LoC.Cooldown:SetEdgeTexture(MEDIA .. "LoCEdge.tga");

LoC.TimeLeft = CreateFrame("Frame", nil, LoC);
LoC.TimeLeft:SetWidth(TIME_LEFT_WIDTH);
LoC.TimeLeft:SetHeight(20);
LoC.TimeLeft:SetPoint("CENTER", LoC, "CENTER", 0, -12);

local function TimeLeftText(justify)
	local text = LoC.TimeLeft:CreateFontString(nil, "ARTWORK", "GameFontNormalHuge");
	text:SetHeight(20);
	text:SetShadowOffset(2, -2);
	text:SetShadowColor(0, 0, 0);
	text:SetTextColor(1, 1, 1);
	if ( justify ) then
		text:SetJustifyH(justify);
	end
	return text;
end

LoC.TimeLeft.NumberText = TimeLeftText("LEFT");
LoC.TimeLeft.NumberText:SetPoint("LEFT", LoC.TimeLeft, "LEFT", 0, 0);
LoC.TimeLeft.NumberText:SetText("8.8");
LoC.TimeLeft.SecondsText = TimeLeftText();
LoC.TimeLeft.SecondsText:SetPoint("LEFT", LoC.TimeLeft, "CENTER", -64, 0);
LoC.TimeLeft.SecondsText:SetText(LOSS_OF_CONTROL_SECONDS);

-- widths for a time under ten seconds, which nearly every loss of control is
LoC.TimeLeft.baseNumberWidth = LoC.TimeLeft.NumberText:GetStringWidth() + TIME_OFFSET;
LoC.TimeLeft.secondsWidth = LoC.TimeLeft.SecondsText:GetStringWidth();
LoC.TimeLeft.numberWidth = LoC.TimeLeft.baseNumberWidth;

local function ClearCooldown(cooldown)
	cooldown:Clear();
end

function LoC:SetTime(timeRemaining)
	local timeLeft = self.TimeLeft;
	if ( timeRemaining ) then
		local text = TimeText(timeRemaining);
		if ( text ) then
			timeLeft.NumberText:SetText(text);
		end
		timeLeft:Show();
		timeLeft.timeRemaining = timeRemaining;
		timeLeft.numberWidth = timeLeft.NumberText:GetStringWidth() + TIME_OFFSET;
	else
		timeLeft:Hide();
		timeLeft.numberWidth = 0;
	end
end

function LoC:ApplyIntro()
	local lines, iconX, iconScale = 1, 0, 1;
	if ( self.introTime ) then
		lines, iconX, iconScale = IntroShape(self.introTime);
		if ( not lines ) then
			-- over: the sweep on the icon comes in
			self.introTime = nil;
			lines, iconX, iconScale = 1, 0, 1;
			if ( self.Cooldown:GetCooldownDuration() > 0 ) then
				self.Cooldown:Show();
			end
		end
	end
	self.RedLineTop:SetWidth(RED_LINE_WIDTH * lines);
	self.RedLineBottom:SetWidth(RED_LINE_WIDTH * lines);
	self.Icon:SetWidth(ICON_SIZE * iconScale);
	self.Icon:SetHeight(ICON_SIZE * iconScale);
	self.Icon:SetPoint("CENTER", self, "CENTER", self.iconX + iconX, 0);
end

function LoC:ApplyTextScaling(elapsed)
	if ( not self.textTime ) then
		return;
	end
	self.textTime = self.textTime + elapsed;
	local name = TextHeight(NAME_MIN_HEIGHT, NAME_MAX_HEIGHT, self.textTime);
	local number = TextHeight(TIME_MIN_HEIGHT, TIME_MAX_HEIGHT, self.textTime);
	if ( not name ) then
		name, number, self.textTime = NAME_MIN_HEIGHT, TIME_MIN_HEIGHT, nil;
	end
	self.AbilityName:SetTextHeight(name);
	self.TimeLeft.NumberText:SetTextHeight(number);
	self.TimeLeft.SecondsText:SetTextHeight(number);
end

-- data: a C_LossOfControl.GetActiveLossOfControlData table; nil for the one that is active
function LoC:SetUpDisplay(animate, data)
	data = data or LossOfControlData(ACTIVE_INDEX);
	if ( not data or not data.displayText or data.displayType == DISPLAY_NONE ) then
		return;
	end

	local text = TEXT_OVERRIDE[data.spellID] or data.displayText;
	if ( data.locType == "SCHOOL_INTERRUPT" and data.lockoutSchool and data.lockoutSchool ~= 0 ) then
		text = format(LOSS_OF_CONTROL_DISPLAY_INTERRUPT_SCHOOL, SchoolString(data.lockoutSchool));
	end
	self.AbilityName:SetText(text);
	self.Icon:SetTexture(data.iconTexture);

	local timeRemaining = data.timeRemaining;
	if ( data.displayType == DISPLAY_ALERT ) then
		timeRemaining = data.duration;
		ClearCooldown(self.Cooldown);
	elseif ( not data.startTime ) then
		ClearCooldown(self.Cooldown);
	else
		self.Cooldown:SetCooldown(data.startTime, data.duration);
	end
	self:SetTime(timeRemaining);

	-- the icon, then the name over the time, the two lines starting at the same place
	local timeLeft = self.TimeLeft;
	local nameWidth = self.AbilityName:GetStringWidth();
	local widest = max(nameWidth, timeLeft.numberWidth + timeLeft.secondsWidth);
	local x = (nameWidth - widest) / 2 + 27;
	self.AbilityName:SetPoint("CENTER", self, "CENTER", x, 11);
	self.iconX = -((6 + widest) / 2);
	timeLeft:SetPoint("CENTER", self, "CENTER", x + (TIME_LEFT_WIDTH - nameWidth) / 2, -12);

	if ( animate ) then
		if ( data.displayType == DISPLAY_ALERT ) then
			self.fadeDelayTime = ALERT_FADE_DELAY;
			self.fadeTime = ALERT_FADE_TIME;
		end
		self.introTime, self.textTime = 0, 0;
		self.Cooldown:Hide();
		PlaySoundFile(MEDIA .. "LossOfControl.wav");
	end
	self:ApplyIntro();
	self.priority = data.priority;
	self.spellID = data.spellID;
	self.startTime = data.startTime;
	self:Show();
end

function LoC:UpdateDisplay()
	if ( self.isInEditMode ) then
		-- something to move about
		self:SetUpDisplay(false, { displayText = LOSS_OF_CONTROL_DISPLAY_STUN, iconTexture = STUN_ICON, timeRemaining = 67 });
		return;
	end
	if ( self.fadeTime ) then
		return;   -- a short alert goes away by itself
	end
	local data = LossOfControlData(ACTIVE_INDEX);
	if ( data and data.displayText and data.displayType == DISPLAY_FULL ) then
		if ( data.spellID ~= self.spellID or data.startTime ~= self.startTime ) then
			self:SetUpDisplay(false, data);
		end
		if ( not self.introTime and data.startTime ) then
			self.Cooldown:SetCooldown(data.startTime, data.duration);
		end
		self:SetTime(data.timeRemaining);
	else
		self:Hide();
	end
end

function LoC:SetIsInEditMode(isInEditMode)
	self.isInEditMode = isInEditMode or nil;
	if ( self.isInEditMode ) then
		self.introTime, self.textTime, self.fadeTime, self.fadeDelayTime = nil, nil, nil, nil;
		self:SetAlpha(1);
		ClearCooldown(self.Cooldown);
	else
		self.spellID, self.startTime = nil, nil;
	end
	self:UpdateDisplay();
end

LoC:SetScript("OnEvent", function(self, event, unit, index)
	if ( unit ~= "player" ) then
		return;
	end
	if ( event == "LOSS_OF_CONTROL_UPDATE" ) then
		self:UpdateDisplay();
		return;
	end
	-- LOSS_OF_CONTROL_ADDED
	if ( self.isInEditMode ) then
		return;
	end
	local data = LossOfControlData(index);
	if ( not data ) then
		return;
	end
	if ( data.displayType == DISPLAY_ALERT ) then
		-- a short alert shows over nothing, over something less important, or over something as
		-- important that ends sooner
		local shownLeft = self.TimeLeft.timeRemaining;
		if ( not self:IsShown() or data.priority > (self.priority or 0)
			or (data.priority == self.priority and data.timeRemaining and (not shownLeft or data.timeRemaining > shownLeft)) ) then
			self:SetUpDisplay(true, data);
		end
	elseif ( index == ACTIVE_INDEX ) then
		self.fadeDelayTime, self.fadeTime = nil, nil;
		self:SetUpDisplay(true);
	end
end);

LoC:SetScript("OnUpdate", function(self, elapsed)
	if ( self.isInEditMode ) then
		return;
	end
	if ( self.introTime ) then
		self.introTime = self.introTime + elapsed;
		self:ApplyIntro();
	end
	self:ApplyTextScaling(elapsed);

	if ( self.fadeDelayTime ) then
		self.fadeDelayTime = self.fadeDelayTime - elapsed;
		if ( self.fadeDelayTime < 0 ) then
			self.fadeDelayTime = nil;
		end
	end
	if ( self.fadeTime and not self.fadeDelayTime ) then
		self.fadeTime = self.fadeTime - elapsed;
		self:SetAlpha(max(0, min(1, self.fadeTime / ALERT_FADE_TIME)));
		if ( self.fadeTime < 0 ) then
			self:Hide();
		else
			return;
		end
	else
		self:SetAlpha(1);
	end
	self:UpdateDisplay();
end);

LoC:SetScript("OnHide", function(self)
	self.fadeTime, self.fadeDelayTime, self.priority = nil, nil, nil;
	self.spellID, self.startTime = nil, nil;
	self.introTime, self.textTime = nil, nil;
	self.TimeLeft.timeRemaining = nil;
end);

local function SetLossOfControlEnabled(enabled)
	if ( enabled ) then
		LoC:RegisterEvent("LOSS_OF_CONTROL_ADDED");
		LoC:RegisterEvent("LOSS_OF_CONTROL_UPDATE");
		LoC:UpdateDisplay();
	else
		LoC:UnregisterEvent("LOSS_OF_CONTROL_ADDED");
		LoC:UnregisterEvent("LOSS_OF_CONTROL_UPDATE");
		if ( not LoC.isInEditMode ) then
			LoC:Hide();
		end
	end
end

-- ====================================================================
-- 3. loss of control: the red sweep on action buttons
-- ====================================================================

local function LossOfControlCooldown(button)
	local cooldown = button.lossOfControlCooldown;
	if ( not cooldown ) then
		local normal = _G[button:GetName() .. "Cooldown"];
		cooldown = CreateFrame("Cooldown", button:GetName() .. "LossOfControlCooldown", button, "CooldownFrameTemplate");
		cooldown:SetAllPoints(normal or button);
		if ( normal ) then
			cooldown:SetFrameLevel(normal:GetFrameLevel() + 1);
		end
		cooldown:SetHideCountdownNumbers(true);
		cooldown:SetDrawBling(false);
		cooldown:SetDrawEdge(true);
		cooldown:SetSwipeColor(SWIPE_RED, 0, 0, SWIPE_ALPHA);
		cooldown:SetEdgeTexture(MEDIA .. "LoCEdge.tga");
		cooldown:Hide();
		button.lossOfControlCooldown = cooldown;
	end
	return cooldown;
end

-- after the stock ActionButton_UpdateCooldown has set the button's own cooldown
local function UpdateLossOfControlCooldown(button)
	if ( not button.action ) then
		return;
	end
	local info = C_ActionBar.GetActionLossOfControlCooldownInfo(button.action);
	if ( info.isActive ) then
		LossOfControlCooldown(button):SetCooldown(info.startTime, info.duration);
		if ( info.shouldReplaceNormalCooldown ) then
			local normal = _G[button:GetName() .. "Cooldown"];
			if ( normal ) then
				normal:Clear();
			end
		end
	elseif ( button.lossOfControlCooldown ) then
		button.lossOfControlCooldown:Clear();
	end
end

if ( ActionButton_UpdateCooldown ) then
	hooksecurefunc("ActionButton_UpdateCooldown", UpdateLossOfControlCooldown);
end

local sweepEvents = CreateFrame("Frame");
sweepEvents:RegisterEvent("LOSS_OF_CONTROL_ADDED");
sweepEvents:RegisterEvent("LOSS_OF_CONTROL_UPDATE");
sweepEvents:SetScript("OnEvent", function()
	if ( ActionButton_UpdateCooldown ) then
		ForEachActionButton(function(button)
			if ( button.action and button:IsVisible() ) then
				ActionButton_UpdateCooldown(button);
			end
		end);
	end
end);

-- ====================================================================
-- CVars
-- ====================================================================

local seen = {};
local LOC_DISPLAY_CVARS = { "lossOfControlFull", "lossOfControlSilence", "lossOfControlInterrupt", "lossOfControlDisarm", "lossOfControlRoot" };

local function ApplyCVars(force)
	local lossOfControl = GetCVar("lossOfControl") == "1";
	if ( force or lossOfControl ~= seen.lossOfControl ) then
		seen.lossOfControl = lossOfControl;
		SetLossOfControlEnabled(lossOfControl);
		if ( CenturionEditMode_Refresh ) then
			CenturionEditMode_Refresh("LossOfControl");
		end
	end

	local display = "";
	for _, cvar in ipairs(LOC_DISPLAY_CVARS) do
		display = display .. (GetCVar(cvar) or "");
	end
	if ( display ~= seen.display ) then
		local first = seen.display == nil;
		seen.display = display;
		if ( not first ) then
			CenturionLossOfControl_Refresh();
		end
	end

	local alerts = GetCVar("displaySpellActivationOverlays") == "1";
	if ( force or alerts ~= seen.alerts ) then
		seen.alerts = alerts;
		alertsEnabled = alerts;
		if ( not alerts ) then
			SpellAlerts:HideAllOverlays();
		elseif ( not force ) then
			CenturionSpellAlert_Refresh();
		end
	end

	local opacity = tonumber(GetCVar("spellActivationOverlayOpacity")) or 0.65;
	if ( force or opacity ~= seen.opacity ) then
		seen.opacity = opacity;
		SpellAlerts:SetAlpha(max(0, min(1, opacity)));
	end
end

local watcher = CreateFrame("Frame");
watcher.elapsed = 0;
watcher:SetScript("OnUpdate", function(self, elapsed)
	self.elapsed = self.elapsed + elapsed;
	if ( self.elapsed >= 0.25 ) then
		self.elapsed = 0;
		ApplyCVars(false);
	end
end);

-- ====================================================================
-- options, where Forever has them
-- ====================================================================

local function AddCheck(panel, name, cvar, label, tooltip, anchor, x, y)
	local check = CreateFrame("CheckButton", name, panel, "InterfaceOptionsCheckButtonTemplate");
	check:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", x, y);
	_G[name .. "Text"]:SetText(label);
	check.tooltipText = tooltip;
	check:SetScript("OnClick", function(self)
		local on = self:GetChecked() and "1" or "0";
		SetCVar(cvar, on);
		PlaySound(on == "1" and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff");
		ApplyCVars(false);
	end);
	panel:HookScript("OnShow", function()
		check:SetChecked(GetCVar(cvar) == "1");
	end);
	return check;
end

local function AddOpacitySlider(panel, name, anchor, x, y)
	local slider = CreateFrame("Slider", name, panel, "OptionsSliderTemplate");
	slider:SetWidth(180);
	slider:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", x, y);
	slider:SetMinMaxValues(0, 1);
	slider:SetValueStep(0.05);
	slider.tooltipText = OPTION_TOOLTIP_SPELL_ALERT_OPACITY;
	_G[name .. "Text"]:SetText(SPELL_ALERT_OPACITY);
	_G[name .. "Low"]:SetText("0%");
	_G[name .. "High"]:SetText("100%");
	slider.value = slider:CreateFontString(nil, "ARTWORK", "GameFontHighlightSmall");
	slider.value:SetPoint("LEFT", slider, "RIGHT", 8, 0);
	slider:SetScript("OnValueChanged", function(self, value)
		value = floor(value * 20 + 0.5) / 20;
		self.value:SetText(format("%d%%", value * 100 + 0.5));
		if ( self.loading ) then
			return;
		end
		SetCVar("spellActivationOverlayOpacity", format("%.2f", value));
		SetCVar("displaySpellActivationOverlays", value > 0 and "1" or "0");
		ApplyCVars(false);
	end);
	panel:HookScript("OnShow", function()
		slider.loading = true;
		slider:SetValue(tonumber(GetCVar("spellActivationOverlayOpacity")) or 0.65);
		slider.loading = nil;
	end);
	return slider;
end

-- the lowest of a panel's stock controls that exists here
local function LastControl(panel, names)
	for _, name in ipairs(names) do
		local control = _G[panel:GetName() .. name];
		if ( control ) then
			return control;
		end
	end
	return nil;
end

local function AddOptions()
	local bars = InterfaceOptionsActionBarsPanel;
	if ( bars and not CenturionCountdownForCooldownsCheck ) then
		local anchor = LastControl(bars, { "SecureAbilityToggle", "AlwaysShowActionBars", "LockActionBars" });
		if ( anchor ) then
			AddCheck(bars, "CenturionCountdownForCooldownsCheck", "countdownForCooldowns",
				COUNTDOWN_FOR_COOLDOWNS_TEXT, OPTION_TOOLTIP_COUNTDOWN_FOR_COOLDOWNS, anchor, 0, -8);
		end
	end

	-- The stock Combat page is full down to its two key dropdowns: the alert box goes under the
	-- left one (Self Cast Key) and the opacity slider under the right one (Focus Cast Key).
	local combat = InterfaceOptionsCombatPanel;
	if ( combat and not CenturionLossOfControlCheck ) then
		local left = LastControl(combat, { "AutoSelfCast" });
		local right = LastControl(combat, { "FocusCastKeyDropDown" });
		if ( left and right ) then
			AddCheck(combat, "CenturionLossOfControlCheck", "lossOfControl", LOSS_OF_CONTROL,
				OPTION_TOOLTIP_LOSS_OF_CONTROL, left, 0, -62);
			AddOpacitySlider(combat, "CenturionSpellAlertOpacitySlider", right, 20, -26);
		else
			local check = AddCheck(combat, "CenturionLossOfControlCheck", "lossOfControl", LOSS_OF_CONTROL,
				OPTION_TOOLTIP_LOSS_OF_CONTROL, combat, 16, -290);
			check:ClearAllPoints();
			check:SetPoint("TOPLEFT", combat, "TOPLEFT", 16, -290);
			AddOpacitySlider(combat, "CenturionSpellAlertOpacitySlider", check, 220, -8);
		end
	end
end

-- ====================================================================
-- start
-- ====================================================================

local function RegisterEditMode()
	if ( not CenturionEditMode_RegisterSystem ) then
		return;
	end
	-- the box takes in the red lines above and below
	local bounds = CreateFrame("Frame", nil, LoC);
	bounds:SetPoint("TOPLEFT", LoC, "TOPLEFT", 0, 28);
	bounds:SetPoint("BOTTOMRIGHT", LoC, "BOTTOMRIGHT", 0, -28);
	CenturionEditMode_RegisterSystem({
		key = "LossOfControl", name = HUD_EDIT_MODE_LOSS_OF_CONTROL_LABEL, frame = LoC,
		regionTL = bounds, required = true,
		settings = {
			{ type = "slider", key = "scale", label = HUD_EDIT_MODE_SETTING_LOSS_OF_CONTROL_SIZE,
				min = 50, max = 200, step = 10, default = 1, percent = true, format = "%d%%" },
		},
		Available = function() return GetCVar("lossOfControl") == "1"; end,
		OnEditMode = function(sys, editing)
			LoC:SetIsInEditMode(editing and GetCVar("lossOfControl") == "1");
		end,
	});
end

local starter = CreateFrame("Frame");
starter:RegisterEvent("PLAYER_LOGIN");
starter:RegisterEvent("PLAYER_ENTERING_WORLD");
starter:SetScript("OnEvent", function(self, event)
	if ( event == "PLAYER_LOGIN" ) then
		HideStockNumbers();
		AddOptions();
		ApplyCVars(true);
		RegisterEditMode();
		CenturionSpellAlert_SetOverlays(OverlayRows);
	else
		-- whatever is already on the player when the world comes up
		CenturionSpellAlert_Refresh();
		CenturionLossOfControl_Refresh();
		ForEachActionButton(UpdateButtonAlert);
	end
end);

-- Points the module at another art folder. The self-test harness uses it: its
-- client cannot take a patch archive, so the art sits in a loose folder there.
local function SetMedia(folder)
	MEDIA = folder;
	LoC.blackBg:SetTexture(MEDIA .. "LoCShadow.tga");
	LoC.RedLineTop:SetTexture(MEDIA .. "LoCRedLine.tga");
	LoC.RedLineBottom:SetTexture(MEDIA .. "LoCRedLine.tga");
	LoC.Cooldown:SetEdgeTexture(MEDIA .. "LoCEdge.tga");
	ForEachActionButton(function(button)
		local alert = button.SpellActivationAlert;
		if ( alert ) then
			alert.ProcStartFlipbook:SetTexture(MEDIA .. Art.ProcStart[1]);
			alert.ProcLoopFlipbook:SetTexture(MEDIA .. Art.ProcLoop[1]);
		end
		if ( button.lossOfControlCooldown ) then
			button.lossOfControlCooldown:SetEdgeTexture(MEDIA .. "LoCEdge.tga");
		end
	end);
end

-- for the tests and the self-test harness
CenturionButtonVisuals = {
	SetMedia = SetMedia,
	SpellAlerts = SpellAlerts, ButtonAlerts = ButtonAlerts, LossOfControl = LoC,
	ApplyCVars = ApplyCVars, FlipbookCoords = FlipbookCoords, PulseScale = PulseScale,
	IntroShape = IntroShape, TextHeight = TextHeight, TimeText = TimeText, SchoolString = SchoolString,
	LossOfControlCooldownInfo = LossOfControlCooldownInfo, Art = Art,
};
