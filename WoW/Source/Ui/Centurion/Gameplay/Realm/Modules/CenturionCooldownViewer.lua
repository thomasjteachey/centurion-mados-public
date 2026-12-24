-- CENTURION: Cooldown Viewer, the four HUD elements.
--
--   EssentialCooldownViewer   50 px icons: the cooldowns of the Essential category
--   UtilityCooldownViewer     30 px icons: the Utility category
--   BuffIconCooldownViewer    40 px icons: tracked buffs, shown while they are up
--   BuffBarCooldownViewer     220 x 30 bars: tracked buffs as draining bars
--
-- A cooldown icon shows, in this order of precedence: the spell's own buff or totem while it is up
-- (gold sweep), else its cooldown (dark sweep, icon greyed while it is a real cooldown and not
-- just the global one), else nothing. It is tinted when the spell cannot be used, blue when only
-- mana is missing, and shaded red while the target is out of range.
--
-- Each viewer is an Edit Mode system (CenturionEditMode.lua) with the settings the modern client
-- gives it. The switch is the CVar cooldownViewerEnabled (Interface > Centurion > Cooldown
-- Manager). Data, layouts and alerts: CenturionCooldownViewerData.lua.
--
-- The cooldown sweep and its numbers are the Cooldown frame's. Countdown numbers, a sweep colour
-- and switching the finish flash off are used when the Cooldown frame offers them
-- (SetHideCountdownNumbers, SetSwipeColor, SetDrawBling) and skipped when it does not.

local M = CenturionCooldownViewer;
local Data, Layouts, Alerts = M.Data, M.Layouts, M.Alerts;
local Category = Enum.CooldownViewerCategory;
local AlertEvent = Enum.CooldownViewerAlertEventType;
local AlertType = Enum.CooldownViewerAlertType;
local SpellFlags = Enum.CooldownSetSpellFlags;

local GCD_MAX = 1.5;            -- a cooldown this short is the global cooldown
local FINISH_FLASH = 0.75;      -- the icon flashes for this long as its cooldown ends
local PANDEMIC = 0.3;           -- a buff is in its "pandemic" window for its last 30%
local TICK = 0.1;
local QUESTION_MARK = "Interface\\Icons\\INV_Misc_QuestionMark";
local EMPTY_TRINKET = "Interface\\PaperDoll\\UI-PaperDoll-Slot-Trinket";

local COLOR_USABLE = { 1, 1, 1 };
local COLOR_NO_MANA = { 0.5, 0.5, 1 };
local COLOR_NOT_USABLE = { 0.4, 0.4, 0.4 };
local COLOR_OUT_OF_RANGE = { 0.64, 0.15, 0.15 };
local SWIPE_AURA = { 1, 0.95, 0.57, 0.7 };
local SWIPE_COOLDOWN = { 0, 0, 0, 0.7 };
local BAR_COLOR = { 1, 0.5, 0.25 };

local function SetShown(region, shown)
	if ( shown ) then
		region:Show();
	else
		region:Hide();
	end
end

-- ====================================================================
-- art
-- ====================================================================

local ART_PATH = "Interface\\Centurion\\CooldownViewer\\";

local function SetArt(texture, key)
	local art = CenturionCooldownViewerArt and CenturionCooldownViewerArt[key];
	if ( not art ) then
		texture:SetTexture(nil);
		return false;
	end
	texture:SetTexture((CenturionCooldownViewerArt.path or ART_PATH)..art[1]);
	texture:SetTexCoord(art[2] / art[6], art[3] / art[6], art[4] / art[7], art[5] / art[7]);
	return true;
end
M.SetArt = SetArt;

-- ====================================================================
-- the player's own auras on the player and on the target
-- ====================================================================

local UNITS = { "player", "target" };
local FILTERS = { "HELPFUL|PLAYER", "HARMFUL|PLAYER" };
local auras = { player = { byID = {}, byName = {} }, target = { byID = {}, byName = {} } };

local function ScanUnit(unit)
	local snapshot = { byID = {}, byName = {} };
	if ( UnitExists(unit) ) then
		for _, filter in ipairs(FILTERS) do
			for index = 1, 40 do
				local name, _, icon, count, _, duration, expires, _, _, _, spellID = UnitAura(unit, index, filter);
				if ( not name ) then
					break;
				end
				local aura = { name = name, icon = icon, count = count or 0, duration = duration or 0,
					expires = expires or 0, spellID = spellID, unit = unit };
				if ( spellID and not snapshot.byID[spellID] ) then
					snapshot.byID[spellID] = aura;
				end
				if ( not snapshot.byName[name] ) then
					snapshot.byName[name] = aura;
				end
			end
		end
	end
	auras[unit] = snapshot;
end

-- The spells and names an item's aura can go by: the spell, the rank in use and the linked spells
-- (other ranks, or the buff a talent applies).
local function BuildMatch(item)
	local info = item.info;
	local ids, names, seenID, seenName = {}, {}, {}, {};
	local function Add(spellID)
		if ( spellID and spellID ~= 0 and not seenID[spellID] ) then
			seenID[spellID] = true;
			table.insert(ids, spellID);
			local name = M.SpellName(spellID);
			if ( name and not seenName[name] ) then
				seenName[name] = true;
				table.insert(names, name);
			end
		end
	end
	Add(info.overrideSpellID);
	Add(info.spellID);
	for _, linked in ipairs(info.linkedSpellIDs or {}) do
		Add(linked);
	end
	item.auraIDs, item.auraNames = ids, names;
end

local function FindAura(item, playerOnly)
	if ( not item.auraIDs ) then
		BuildMatch(item);
	end
	for _, unit in ipairs(UNITS) do
		if ( unit == "player" or not playerOnly ) then
			local snapshot = auras[unit];
			for _, spellID in ipairs(item.auraIDs) do
				if ( snapshot.byID[spellID] ) then
					return snapshot.byID[spellID];
				end
			end
			for _, name in ipairs(item.auraNames) do
				if ( snapshot.byName[name] ) then
					return snapshot.byName[name];
				end
			end
		end
	end
	return nil;
end

-- A totem of the player's that carries one of the item's names ("Searing Totem VI").
local function FindTotem(item)
	if ( not GetTotemInfo ) then
		return nil;
	end
	if ( not item.auraIDs ) then
		BuildMatch(item);
	end
	for slot = 1, 4 do
		local have, name, start, duration, icon = GetTotemInfo(slot);
		if ( have and name and name ~= "" and duration and duration > 0 ) then
			for _, spellName in ipairs(item.auraNames) do
				if ( string.sub(name, 1, strlen(spellName)) == spellName ) then
					return { name = name, icon = icon, count = 0, duration = duration, expires = start + duration,
						unit = "player" };
				end
			end
		end
	end
	return nil;
end

-- ====================================================================
-- alerts
-- ====================================================================

local function MakeEffect(frame)
	local effect = CreateFrame("Frame", nil, frame);
	effect:SetAllPoints(frame);
	effect:SetFrameLevel(frame:GetFrameLevel() + 6);
	effect.glow = effect:CreateTexture(nil, "OVERLAY");
	effect.glow:SetAllPoints(effect);
	effect.glow:SetBlendMode("ADD");
	effect.dashes = {};
	for index = 1, 12 do
		local dash = effect:CreateTexture(nil, "OVERLAY");
		dash:SetTexture(1, 1, 1, 1);
		effect.dashes[index] = dash;
	end
	effect:Hide();
	effect:SetScript("OnUpdate", function(self, elapsed)
		self.time = self.time + elapsed;
		if ( self.time >= self.length ) then
			self:Hide();
			return;
		end
		local fade = math.min(1, (self.length - self.time) / 0.4);
		if ( self.kind == "flash" ) then
			-- three pulses
			local phase = (self.time / self.length) * 3;
			self.glow:SetAlpha(0.75 * math.abs(math.sin(phase * math.pi)) * fade);
		else
			-- twelve dashes walking clockwise round the edge
			local width, height = self:GetWidth(), self:GetHeight();
			local perimeter = 2 * (width + height);
			local thick = math.max(2, math.floor(math.min(width, height) / 14));
			local long = perimeter / 24;
			for index, dash in ipairs(self.dashes) do
				local at = ((index - 1) / 12 * perimeter + self.time * perimeter / 3) % perimeter;
				dash:ClearAllPoints();
				if ( at < width ) then
					dash:SetSize(long, thick);
					dash:SetPoint("CENTER", self, "TOPLEFT", at, 0);
				elseif ( at < width + height ) then
					dash:SetSize(thick, long);
					dash:SetPoint("CENTER", self, "TOPRIGHT", 0, -(at - width));
				elseif ( at < 2 * width + height ) then
					dash:SetSize(long, thick);
					dash:SetPoint("CENTER", self, "BOTTOMRIGHT", -(at - width - height), 0);
				else
					dash:SetSize(thick, long);
					dash:SetPoint("CENTER", self, "BOTTOMLEFT", 0, at - 2 * width - height);
				end
				dash:SetAlpha(fade);
			end
		end
	end);
	return effect;
end

-- Play a visual alert on any frame (an icon, a bar, a row of the settings window).
function M.PlayVisual(frame, key)
	local visual = M.VISUAL_BY_KEY[key];
	if ( not visual or not frame ) then
		return;
	end
	if ( not frame.alertEffect ) then
		frame.alertEffect = MakeEffect(frame);
	end
	local effect = frame.alertEffect;
	local r, g, b = visual.color[1], visual.color[2], visual.color[3];
	effect.kind = visual.kind;
	effect.time = 0;
	if ( visual.kind == "flash" ) then
		effect.length = 1.5;
		effect.glow:SetTexture(r, g, b, 1);
		effect.glow:SetAlpha(0);
		effect.glow:Show();
		for _, dash in ipairs(effect.dashes) do
			dash:Hide();
		end
	else
		effect.length = 3;
		effect.glow:Hide();
		for _, dash in ipairs(effect.dashes) do
			dash:SetVertexColor(r, g, b);
			dash:Show();
		end
	end
	effect:Show();
end

local function TriggerAlerts(frame, event)
	if ( not frame.item or not frame.primed ) then
		return;
	end
	for _, alert in ipairs(Alerts:Get(frame.item.id)) do
		if ( alert.event == event ) then
			if ( alert.type == AlertType.Sound ) then
				Alerts:PlaySound(alert.payload);
			elseif ( alert.type == AlertType.Visual ) then
				M.PlayVisual(frame, alert.payload);
			end
		end
	end
end

-- ====================================================================
-- items
-- ====================================================================

local function ItemTooltip(self)
	local viewer = self.viewer;
	if ( not self.item or not viewer.settings.showTooltips or viewer.editing ) then
		return;
	end
	local info = self.item.info;
	GameTooltip:SetOwner(self, "ANCHOR_RIGHT");
	if ( info.equipSlot ) then
		local slot = M.InventorySlot(info);
		if ( not GameTooltip:SetInventoryItem("player", slot) ) then
			GameTooltip:SetText(slot == 13 and "Trinket 1" or slot == 14 and "Trinket 2" or "Empty Slot");
		end
	else
		local spellID = info.overrideTooltipSpellID or self.auraSpellID or info.overrideSpellID or info.spellID;
		GameTooltip:SetHyperlink("spell:"..spellID);
	end
	GameTooltip:Show();
end

local function ItemLeave()
	GameTooltip:Hide();
end

local function SetIconColor(icon, color)
	icon:SetVertexColor(color[1], color[2], color[3]);
end

-- Show a sweep that started at `start` and lasts `duration`, or none.
local function SetSweep(frame, start, duration, color, frozen)
	local cooldown = frame.cooldown;
	if ( not duration or duration <= 0 ) then
		if ( frame.sweepDuration ) then
			frame.sweepStart, frame.sweepDuration = nil, nil;
			cooldown:Hide();
		end
		return;
	end
	if ( cooldown.SetSwipeColor ) then
		cooldown:SetSwipeColor(color[1], color[2], color[3], color[4]);
	end
	if ( frozen or frame.sweepStart ~= start or frame.sweepDuration ~= duration ) then
		frame.sweepStart, frame.sweepDuration = start, duration;
		cooldown:SetCooldown(start, duration);
	end
end

local function ApplyTimerSetting(frame)
	local cooldown = frame.cooldown;
	if ( cooldown and cooldown.SetHideCountdownNumbers ) then
		cooldown:SetHideCountdownNumbers(not frame.viewer.settings.showTimer);
	end
	if ( frame.durationText ) then
		SetShown(frame.durationText, frame.viewer.settings.showTimer);
	end
end

-- The category table counts equipment slots from 0 (12 and 13 are the trinkets); the inventory
-- functions count from 1.
function M.InventorySlot(info)
	return info.equipSlot + 1;
end

-- The name, icon, usable spell name and cooldown of what an item stands for.
local function ItemSource(item)
	local info = item.info;
	if ( info.equipSlot ) then
		local slot = M.InventorySlot(info);
		local texture = GetInventoryItemTexture("player", slot) or EMPTY_TRINKET;
		local start, duration, enable = GetInventoryItemCooldown("player", slot);
		local link = GetInventoryItemLink("player", slot);
		local name = link and GetItemInfo(link) or nil;
		return name, texture, nil, start or 0, duration or 0, enable or 0;
	end
	local spellID = info.overrideSpellID or info.spellID;
	local name, texture = M.SpellName(spellID);
	local start, duration, enable = GetSpellCooldown(spellID);
	return info.label or name, texture, name, start or 0, duration or 0, enable or 0;
end
M.ItemSource = ItemSource;

local function AuraFor(frame)
	local item = frame.item;
	local info = item.info;
	if ( frame.kind == "cooldown" ) then
		if ( info.equipSlot or M.HasFlag(info.flags, SpellFlags.HideAura) or not (info.selfAura or info.hasAura) ) then
			return nil;
		end
		-- a buff the spell puts on its caster is looked for on the player alone
		return FindTotem(item) or FindAura(item, info.selfAura);
	end
	return FindTotem(item) or FindAura(item, false);
end

-- ---------------- cooldown icons (Essential, Utility) ----------------

local function RefreshCooldownItem(frame)
	local item = frame.item;
	local viewer = frame.viewer;
	local name, texture, spellName, start, duration, enable = ItemSource(item);
	local aura = AuraFor(frame);
	local now = GetTime();
	local realCooldown = enable ~= 0 and duration > GCD_MAX and (start + duration) > now;

	frame.auraSpellID = aura and aura.spellID or nil;
	frame.cooldownEnd = realCooldown and (start + duration) or nil;
	frame.icon:SetTexture((aura and item.info.label and aura.icon) or texture or QUESTION_MARK);

	local frozen = false;
	if ( aura and aura.duration > 0 ) then
		SetSweep(frame, aura.expires - aura.duration, aura.duration, SWIPE_AURA);
	elseif ( enable ~= 0 and duration > 0 and (start + duration) > now ) then
		SetSweep(frame, start, duration, SWIPE_COOLDOWN);
	elseif ( viewer.editing ) then
		-- a sample: a cooldown that stands still, longer for each icon along the row
		frozen = true;
		frame.sampleDuration = frame.index * 5;
		SetSweep(frame, now - frame.sampleDuration * 0.4, frame.sampleDuration, SWIPE_COOLDOWN, true);
	else
		SetSweep(frame, 0, 0);
	end
	frame.frozen = frozen;

	local desaturate = realCooldown and not aura;
	frame.icon:SetDesaturated(desaturate and 1 or nil);

	local color = COLOR_USABLE;
	local outOfRange = false;
	if ( spellName and not viewer.editing ) then
		local usable, noMana = IsUsableSpell(spellName);
		if ( noMana ) then
			color = COLOR_NO_MANA;
		elseif ( not usable and item.info.isKnown ) then
			color = COLOR_NOT_USABLE;
		end
		outOfRange = UnitExists("target") and IsSpellInRange(spellName, "target") == 0;
	end
	if ( not item.info.isKnown ) then
		color = COLOR_NOT_USABLE;
	end
	SetIconColor(frame.icon, color);
	SetShown(frame.outOfRange, outOfRange);

	local count = aura and aura.count or 0;
	if ( count > 1 ) then
		frame.count:SetText(count);
		frame.count:Show();
	else
		frame.count:Hide();
	end

	-- alerts on the way in and out of a cooldown
	local wasOnCooldown = frame.onCooldown;
	frame.onCooldown = realCooldown;
	if ( frame.primed and wasOnCooldown ~= realCooldown ) then
		TriggerAlerts(frame, realCooldown and AlertEvent.OnCooldown or AlertEvent.Available);
	end
	if ( not realCooldown ) then
		frame.flashed = nil;
	end
	frame.primed = true;
end

local function TickCooldownItem(frame, now)
	if ( frame.frozen and frame.sampleDuration ) then
		frame.cooldown:SetCooldown(now - frame.sampleDuration * 0.4, frame.sampleDuration);
	end
	-- the flash as a cooldown runs out
	if ( frame.cooldownEnd and not frame.flashed and frame.cooldownEnd - now <= FINISH_FLASH ) then
		frame.flashed = true;
		frame.flashStart = now;
	end
	if ( frame.flashStart ) then
		local t = (now - frame.flashStart) / FINISH_FLASH;
		if ( t >= 1 ) then
			frame.flashStart = nil;
			frame.flash:Hide();
		else
			frame.flash:SetAlpha(math.sin(t * math.pi));
			frame.flash:Show();
		end
	end
end

local function RangeCooldownItem(frame)
	local item = frame.item;
	if ( not item or item.info.equipSlot or frame.viewer.editing ) then
		return;
	end
	local spellName = M.SpellName(item.info.overrideSpellID or item.info.spellID);
	SetShown(frame.outOfRange, spellName ~= nil and UnitExists("target") and IsSpellInRange(spellName, "target") == 0);
end

local function MakeIcon(frame, inset)
	frame.icon = frame:CreateTexture(nil, "BACKGROUND");
	frame.icon:SetPoint("TOPLEFT", frame, "TOPLEFT", inset, -inset);
	frame.icon:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -inset, inset);
	frame.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93);
	frame.cooldown = CreateFrame("Cooldown", nil, frame);
	frame.cooldown:SetAllPoints(frame.icon);
	frame.cooldown:Hide();
	frame.top = CreateFrame("Frame", nil, frame);
	frame.top:SetAllPoints(frame);
	frame.top:SetFrameLevel(frame:GetFrameLevel() + 4);
	frame.border = frame.top:CreateTexture(nil, "ARTWORK");
	frame.count = frame.top:CreateFontString(nil, "OVERLAY", "NumberFontNormal");
	frame.count:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", -2, 2);
	frame.count:Hide();
end

local function MakeCooldownItem(viewer)
	local def = viewer.def;
	local frame = CreateFrame("Frame", nil, viewer);
	frame.viewer, frame.kind = viewer, "cooldown";
	frame:SetSize(def.width, def.height);
	MakeIcon(frame, 2);
	frame.border:SetPoint("TOPLEFT", frame, "TOPLEFT", -def.overhang, def.overhang);
	frame.border:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", def.overhang, -def.overhang);
	SetArt(frame.border, "IconBorder");
	frame.outOfRange = frame:CreateTexture(nil, "ARTWORK");
	frame.outOfRange:SetAllPoints(frame.icon);
	frame.outOfRange:SetTexture(COLOR_OUT_OF_RANGE[1], COLOR_OUT_OF_RANGE[2], COLOR_OUT_OF_RANGE[3], 0.5);
	frame.outOfRange:Hide();
	frame.flash = frame.top:CreateTexture(nil, "OVERLAY");
	frame.flash:SetPoint("TOPLEFT", frame.border, "TOPLEFT");
	frame.flash:SetPoint("BOTTOMRIGHT", frame.border, "BOTTOMRIGHT");
	frame.flash:SetBlendMode("ADD");
	if ( not SetArt(frame.flash, "IconFlash") ) then
		frame.flash:SetTexture(1, 1, 1, 0.5);
	end
	frame.flash:Hide();
	frame:SetScript("OnEnter", ItemTooltip);
	frame:SetScript("OnLeave", ItemLeave);
	frame.Refresh, frame.Tick, frame.Range = RefreshCooldownItem, TickCooldownItem, RangeCooldownItem;
	return frame;
end

-- ---------------- tracked buffs: icons and bars ----------------

-- The aura (or a sample of one in Edit Mode) and whether the item should be on screen.
local function BuffState(frame)
	local item = frame.item;
	local viewer = frame.viewer;
	local aura = AuraFor(frame);
	local sample = false;
	if ( not aura and viewer.editing ) then
		local length = 10 + frame.index * 5;
		aura = { name = nil, icon = nil, count = 0, duration = length, expires = GetTime() + length * 0.6 };
		sample = true;
	end
	local active = aura ~= nil;
	local shown = active or not viewer.settings.hideWhenInactive or M.SettingsShown();
	return aura, active and not sample, shown, sample;
end

local function BuffAlerts(frame, active, aura)
	if ( frame.primed and frame.active ~= active ) then
		TriggerAlerts(frame, active and AlertEvent.OnAuraApplied or AlertEvent.OnAuraRemoved);
	end
	if ( not active or (aura and frame.auraExpires ~= aura.expires) ) then
		frame.pandemicFired = nil;
	end
	frame.active = active;
	frame.auraExpires = active and aura.expires or nil;
	frame.auraDuration = active and aura.duration or nil;
	frame.primed = true;
end

local function TickPandemic(frame, now)
	if ( frame.active and not frame.pandemicFired and frame.auraDuration and frame.auraDuration > 0
		and frame.auraExpires - now <= frame.auraDuration * PANDEMIC ) then
		frame.pandemicFired = true;
		TriggerAlerts(frame, AlertEvent.PandemicTime);
	end
end

local function RefreshBuffIcon(frame)
	local name, texture = ItemSource(frame.item);
	local aura, active, shown, sample = BuffState(frame);
	frame.wanted = shown;
	frame.auraSpellID = aura and aura.spellID or nil;
	frame.icon:SetTexture((aura and aura.icon) or texture or QUESTION_MARK);
	frame.icon:SetDesaturated((not aura) and 1 or nil);
	frame:SetAlpha(aura and 1 or 0.6);
	if ( aura and aura.duration > 0 ) then
		frame.frozen = sample;
		frame.sampleDuration = sample and aura.duration or nil;
		SetSweep(frame, aura.expires - aura.duration, aura.duration, SWIPE_COOLDOWN, sample);
	else
		frame.frozen = false;
		SetSweep(frame, 0, 0);
	end
	if ( aura and aura.count > 1 ) then
		frame.count:SetText(aura.count);
		frame.count:Show();
	else
		frame.count:Hide();
	end
	BuffAlerts(frame, active, aura);
end

local function TickBuffIcon(frame, now)
	if ( frame.frozen and frame.sampleDuration ) then
		frame.cooldown:SetCooldown(now - frame.sampleDuration * 0.4, frame.sampleDuration);
	end
	TickPandemic(frame, now);
end

local function MakeBuffIcon(viewer)
	local def = viewer.def;
	local frame = CreateFrame("Frame", nil, viewer);
	frame.viewer, frame.kind = viewer, "buff";
	frame:SetSize(def.width, def.height);
	MakeIcon(frame, 2);
	frame.cooldown:SetReverse(true);
	frame.border:SetPoint("TOPLEFT", frame, "TOPLEFT", -def.overhang, def.overhang);
	frame.border:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", def.overhang, -def.overhang);
	SetArt(frame.border, "IconBorder");
	frame:SetScript("OnEnter", ItemTooltip);
	frame:SetScript("OnLeave", ItemLeave);
	frame.Refresh, frame.Tick = RefreshBuffIcon, TickBuffIcon;
	return frame;
end

local BAR_HEIGHT = 19;
local BAR_ICON = 30;

local function LayoutBar(frame)
	local content = frame.viewer.settings.barContent;
	local showIcon = content ~= "name";
	SetShown(frame.iconFrame, showIcon);
	frame.bar:ClearAllPoints();
	frame.bar:SetPoint("LEFT", frame, "LEFT", showIcon and (BAR_ICON + 2) or 0, 0);
	frame.bar:SetPoint("RIGHT", frame, "RIGHT", 0, 0);
	frame.bar:SetHeight(BAR_HEIGHT);
	SetShown(frame.name, content ~= "icon");
end

local function FillBar(frame, now)
	local remaining, duration = 0, frame.barDuration or 0;
	if ( frame.barExpires ) then
		remaining = frame.frozenRemaining or math.max(0, frame.barExpires - now);
	end
	local fraction = duration > 0 and math.min(1, remaining / duration) or (frame.barExpires and 1 or 0);
	local width = frame.bar:GetWidth();
	if ( fraction <= 0 or width <= 0 ) then
		frame.fill:Hide();
		frame.pip:Hide();
	else
		frame.fill:SetWidth(math.max(1, width * fraction));
		frame.fill:SetTexCoord(frame.fillLeft, frame.fillLeft + (frame.fillRight - frame.fillLeft) * fraction,
			frame.fillTop, frame.fillBottom);
		frame.fill:Show();
		SetShown(frame.pip, fraction < 1);
	end
	if ( duration > 0 and frame.barExpires ) then
		frame.durationText:SetText(math.floor(remaining + 0.5));
	else
		frame.durationText:SetText("");
	end
end

local function RefreshBuffBar(frame)
	local name, texture = ItemSource(frame.item);
	local aura, active, shown, sample = BuffState(frame);
	frame.wanted = shown;
	frame.auraSpellID = aura and aura.spellID or nil;
	frame.icon:SetTexture((aura and aura.icon) or texture or QUESTION_MARK);
	frame.icon:SetDesaturated((not aura) and 1 or nil);
	frame.name:SetText((aura and aura.name) or name or "");
	frame:SetAlpha(aura and 1 or 0.6);
	frame.barExpires = aura and aura.expires or nil;
	frame.barDuration = aura and aura.duration or 0;
	frame.frozenRemaining = sample and aura.duration * 0.6 or nil;
	if ( aura and aura.count > 1 ) then
		frame.count:SetText(aura.count);
		frame.count:Show();
	else
		frame.count:Hide();
	end
	LayoutBar(frame);
	FillBar(frame, GetTime());
	BuffAlerts(frame, active, aura);
end

local function TickBuffBar(frame, now)
	FillBar(frame, now);
	TickPandemic(frame, now);
end

local function MakeBuffBar(viewer)
	local def = viewer.def;
	local frame = CreateFrame("Frame", nil, viewer);
	frame.viewer, frame.kind = viewer, "bar";
	frame:SetSize(def.width, def.height);

	frame.iconFrame = CreateFrame("Frame", nil, frame);
	frame.iconFrame:SetSize(BAR_ICON, BAR_ICON);
	frame.iconFrame:SetPoint("LEFT", frame, "LEFT", 0, 0);
	frame.icon = frame.iconFrame:CreateTexture(nil, "BACKGROUND");
	frame.icon:SetPoint("TOPLEFT", frame.iconFrame, "TOPLEFT", 1, -1);
	frame.icon:SetPoint("BOTTOMRIGHT", frame.iconFrame, "BOTTOMRIGHT", -1, 1);
	frame.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93);
	frame.border = frame.iconFrame:CreateTexture(nil, "ARTWORK");
	frame.border:SetPoint("TOPLEFT", frame.iconFrame, "TOPLEFT", -def.overhang, def.overhang);
	frame.border:SetPoint("BOTTOMRIGHT", frame.iconFrame, "BOTTOMRIGHT", def.overhang, -def.overhang);
	SetArt(frame.border, "IconBorder");
	frame.count = frame.iconFrame:CreateFontString(nil, "OVERLAY", "NumberFontNormalSmall");
	frame.count:SetPoint("BOTTOMRIGHT", frame.iconFrame, "BOTTOMRIGHT", -2, 2);
	frame.count:Hide();

	frame.bar = CreateFrame("Frame", nil, frame);
	frame.background = frame.bar:CreateTexture(nil, "BACKGROUND");
	frame.background:SetAllPoints(frame.bar);
	if ( not SetArt(frame.background, "BarBackground") ) then
		frame.background:SetTexture(0, 0, 0, 0.6);
	end
	frame.fill = frame.bar:CreateTexture(nil, "BORDER");
	frame.fill:SetPoint("TOPLEFT", frame.bar, "TOPLEFT", 0, 0);
	frame.fill:SetPoint("BOTTOMLEFT", frame.bar, "BOTTOMLEFT", 0, 0);
	local art = CenturionCooldownViewerArt and CenturionCooldownViewerArt.BarFill;
	if ( SetArt(frame.fill, "BarFill") ) then
		frame.fillLeft, frame.fillRight = art[2] / art[6], art[3] / art[6];
		frame.fillTop, frame.fillBottom = art[4] / art[7], art[5] / art[7];
	else
		frame.fill:SetTexture(1, 1, 1, 1);
		frame.fillLeft, frame.fillRight, frame.fillTop, frame.fillBottom = 0, 1, 0, 1;
	end
	frame.fill:SetVertexColor(BAR_COLOR[1], BAR_COLOR[2], BAR_COLOR[3]);
	frame.pip = frame.bar:CreateTexture(nil, "ARTWORK");
	frame.pip:SetSize(6, BAR_HEIGHT + 8);
	frame.pip:SetPoint("CENTER", frame.fill, "RIGHT", 0, 0);
	frame.pip:SetBlendMode("ADD");
	if ( not SetArt(frame.pip, "Pip") ) then
		frame.pip:SetTexture(1, 1, 1, 0.8);
	end
	frame.edge = frame.bar:CreateTexture(nil, "OVERLAY");
	frame.edge:SetPoint("TOPLEFT", frame.bar, "TOPLEFT", -3, 3);
	frame.edge:SetPoint("BOTTOMRIGHT", frame.bar, "BOTTOMRIGHT", 3, -3);
	SetArt(frame.edge, "BarFrame");
	frame.name = frame.bar:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
	frame.name:SetPoint("LEFT", frame.bar, "LEFT", 5, 0);
	frame.name:SetPoint("RIGHT", frame.bar, "RIGHT", -25, 0);
	frame.name:SetJustifyH("LEFT");
	frame.durationText = frame.bar:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
	frame.durationText:SetPoint("RIGHT", frame.bar, "RIGHT", -8, 0);

	frame:SetScript("OnEnter", ItemTooltip);
	frame:SetScript("OnLeave", ItemLeave);
	frame.Refresh, frame.Tick, frame.Fill = RefreshBuffBar, TickBuffBar, FillBar;
	return frame;
end

-- ====================================================================
-- viewers
-- ====================================================================

local DEFS = {
	{ key = "Essential", global = "EssentialCooldownViewer", name = "Essential Cooldowns",
		category = Category.Essential, make = MakeCooldownItem, width = 50, height = 50, overhang = 6,
		paddingOffset = -4, point = { "BOTTOM", 0, 310 },
		defaults = { orientation = "H", iconLimit = 12, iconDirection = "right", padding = 2 } },
	{ key = "Utility", global = "UtilityCooldownViewer", name = "Utility Cooldowns",
		category = Category.Utility, make = MakeCooldownItem, width = 30, height = 30, overhang = 4,
		paddingOffset = -4, point = { "BOTTOM", 0, 240 },
		defaults = { orientation = "H", iconLimit = 7, iconDirection = "right", padding = 2 } },
	{ key = "BuffIcon", global = "BuffIconCooldownViewer", name = "Tracked Buffs",
		category = Category.TrackedBuff, make = MakeBuffIcon, width = 40, height = 40, overhang = 5,
		paddingOffset = -4, single = true, buffs = true, point = { "BOTTOM", 0, 370 },
		defaults = { orientation = "H", iconLimit = 1, iconDirection = "right", padding = 5 } },
	{ key = "BuffBar", global = "BuffBarCooldownViewer", name = "Tracked Bars",
		category = Category.TrackedBar, make = MakeBuffBar, width = 220, height = 30, overhang = 4,
		paddingOffset = -2, single = true, buffs = true, bars = true, point = { "BOTTOM", 420, 430 },
		defaults = { orientation = "V", iconLimit = 1, iconDirection = "left", padding = 5 } },
};

local SHARED_DEFAULTS = { opacity = 100, visibility = "always", barContent = "both", hideWhenInactive = true,
	showTimer = true, showTooltips = true, barWidth = 100 };

local viewers = {};
M.viewers = viewers;
local inCombat = false;
local available = true;

function M.SettingsShown()
	return CooldownViewerSettings ~= nil and CooldownViewerSettings:IsShown() and true or false;
end

local Viewer = {};

function Viewer:Setting(key)
	return self.settings[key];
end

-- data: this viewer's saved Edit Mode settings, or nil for the defaults
function Viewer:ApplySettings(data)
	local settings = {};
	for key, value in pairs(SHARED_DEFAULTS) do
		settings[key] = value;
	end
	for key, value in pairs(self.def.defaults) do
		settings[key] = value;
	end
	if ( data ) then
		for key in pairs(settings) do
			if ( data[key] ~= nil ) then
				settings[key] = data[key];
			end
		end
	end
	self.settings = settings;
	self:SetAlpha(settings.opacity / 100);
	for _, frame in ipairs(self.frames) do
		frame:EnableMouse(settings.showTooltips);
		ApplyTimerSetting(frame);
	end
	self:RefreshItems();
	self:UpdateShown();
end

function Viewer:ShouldShow()
	if ( not M.IsEnabled() or not available ) then
		return false;
	end
	if ( self.editing or M.SettingsShown() ) then
		return true;
	end
	local visibility = self.settings.visibility;
	if ( visibility == "always" ) then
		return true;
	elseif ( visibility == "combat" ) then
		return inCombat;
	end
	return false;
end

function Viewer:UpdateShown()
	SetShown(self, self:ShouldShow());
end

-- The spot an unmoved viewer sits at. Offsets count in the viewer's own scale, so a larger Icon
-- Size must not push it away from there.
function Viewer:Home()
	local point, scale = self.def.point, self:GetScale();
	self:ClearAllPoints();
	self:SetPoint(point[1], UIParent, point[1], point[2] / scale, point[3] / scale);
end

function Viewer:SetEditing(editing)
	editing = editing and M.IsEnabled() and true or false;
	if ( self.editing == editing ) then
		return;
	end
	self.editing = editing;
	self:RefreshItems();
	self:UpdateShown();
end

-- Size the viewer to its items and put them in rows or columns.
function Viewer:Layout()
	local def, settings = self.def, self.settings;
	local width, height = def.width, def.height;
	if ( def.bars ) then
		width = def.width * settings.barWidth / 100;
	end
	local spacing = settings.padding + def.paddingOffset;
	local shown = {};
	for _, frame in ipairs(self.frames) do
		if ( frame.item and frame.wanted ) then
			table.insert(shown, frame);
			frame:Show();
		else
			frame:Hide();
		end
	end
	-- an empty viewer keeps the room of two items, so there is something to grab in Edit Mode
	local slots = math.max(#shown, 2);
	local perLine = def.single and slots or math.max(1, settings.iconLimit);
	local lines = math.ceil(slots / perLine);
	local across = math.min(slots, perLine);
	local horizontal = settings.orientation == "H";
	local totalWidth, totalHeight;
	if ( horizontal ) then
		totalWidth = across * width + (across - 1) * spacing;
		totalHeight = lines * height + (lines - 1) * spacing;
	else
		totalWidth = lines * width + (lines - 1) * spacing;
		totalHeight = across * height + (across - 1) * spacing;
	end
	self:SetSize(totalWidth, totalHeight);
	for index, frame in ipairs(shown) do
		local line = math.floor((index - 1) / perLine);
		local along = (index - 1) % perLine;
		local x, y;
		if ( horizontal ) then
			x, y = along * (width + spacing), line * (height + spacing);
			if ( settings.iconDirection == "left" ) then
				x = totalWidth - width - x;
			end
		else
			-- upright, "Left" reads as Down and "Right" as Up
			x, y = line * (width + spacing), along * (height + spacing);
			if ( settings.iconDirection == "right" ) then
				y = totalHeight - height - y;
			end
		end
		frame:SetSize(width, height);
		frame:ClearAllPoints();
		frame:SetPoint("TOPLEFT", self, "TOPLEFT", x, -y);
		if ( frame.Fill ) then
			-- a bar's filling follows its width, which is only known once it is placed
			frame:Fill(GetTime());
		end
	end
	self.shownCount = #shown;
end

-- Give every cooldown of the category a frame, in order.
function Viewer:RefreshItems()
	local ids = Data:GetOrderedIDs(self.def.category, false);
	for index, id in ipairs(ids) do
		local frame = self.frames[index];
		if ( not frame ) then
			frame = self.def.make(self);
			frame:EnableMouse(self.settings.showTooltips);
			self.frames[index] = frame;
		end
		local item = Data:GetItem(id);
		if ( not frame.item or frame.item.id ~= id ) then
			-- another cooldown: forget what the last one was doing
			frame.primed, frame.onCooldown, frame.active, frame.flashed, frame.flashStart = nil, nil, nil, nil, nil;
			frame.sweepStart, frame.sweepDuration, frame.pandemicFired = nil, nil, nil;
			if ( frame.flash ) then
				frame.flash:Hide();
			end
		end
		frame.item, frame.index = item, index;
		frame.wanted = true;
		ApplyTimerSetting(frame);
	end
	for index = #ids + 1, #self.frames do
		self.frames[index].item = nil;
		self.frames[index]:Hide();
	end
	self:UpdateItems();
end

-- Bring every item up to date; lay out again when buffs came or went.
function Viewer:UpdateItems()
	for _, frame in ipairs(self.frames) do
		if ( frame.item ) then
			frame:Refresh();
		end
	end
	self:Layout();
end

local function MakeViewer(def)
	local viewer = CreateFrame("Frame", def.global, UIParent);
	for name, method in pairs(Viewer) do
		viewer[name] = method;
	end
	viewer.def, viewer.frames, viewer.editing = def, {}, false;
	viewer.systemKey = "CooldownViewer"..def.key;
	viewer:SetSize(def.width * 2, def.height);
	viewer:Home();
	viewer:SetFrameStrata("LOW");
	viewer:Hide();
	viewer.settings = {};
	for key, value in pairs(SHARED_DEFAULTS) do
		viewer.settings[key] = value;
	end
	for key, value in pairs(def.defaults) do
		viewer.settings[key] = value;
	end
	return viewer;
end

for _, def in ipairs(DEFS) do
	table.insert(viewers, MakeViewer(def));
end

-- ====================================================================
-- keeping them up to date
-- ====================================================================

local function ForEachViewer(method, ...)
	for _, viewer in ipairs(viewers) do
		viewer[method](viewer, ...);
	end
end

local function AnyShown()
	for _, viewer in ipairs(viewers) do
		if ( viewer:IsShown() ) then
			return true;
		end
	end
	return false;
end

local manager = CreateFrame("Frame");
M.manager = manager;
local enabled = false;      -- CVar cooldownViewerEnabled, as last read
local sinceTick, sinceCVar = 0, 0;

local EVENTS = { "SPELL_UPDATE_COOLDOWN", "SPELL_UPDATE_USABLE", "ACTIONBAR_UPDATE_COOLDOWN", "UNIT_AURA",
	"PLAYER_TARGET_CHANGED", "PLAYER_TOTEM_UPDATE", "UNIT_INVENTORY_CHANGED", "BAG_UPDATE_COOLDOWN",
	"PLAYER_ENTERING_WORLD", "UNIT_MANA", "UNIT_RAGE", "UNIT_ENERGY", "UPDATE_SHAPESHIFT_FORM" };

local function UpdateAll()
	ScanUnit("player");
	ScanUnit("target");
	ForEachViewer("UpdateItems");
end

local function SetEnabled(on)
	if ( enabled == on ) then
		return;
	end
	enabled = on;
	for _, event in ipairs(EVENTS) do
		if ( on ) then
			manager:RegisterEvent(event);
		else
			manager:UnregisterEvent(event);
		end
	end
	if ( on ) then
		available = C_CooldownViewer.IsCooldownViewerAvailable() and true or false;
		ScanUnit("player");
		ScanUnit("target");
		ForEachViewer("RefreshItems");
	end
	ForEachViewer("UpdateShown");
	if ( CenturionEditMode_Refresh ) then
		for _, viewer in ipairs(viewers) do
			CenturionEditMode_Refresh(viewer.systemKey);
		end
	end
end

manager:RegisterEvent("PLAYER_LOGIN");
manager:RegisterEvent("PLAYER_REGEN_DISABLED");
manager:RegisterEvent("PLAYER_REGEN_ENABLED");
manager:SetScript("OnEvent", function(self, event, unit)
	if ( event == "PLAYER_LOGIN" ) then
		inCombat = UnitAffectingCombat("player") and true or false;
		SetEnabled(M.IsEnabled());
	elseif ( event == "PLAYER_REGEN_DISABLED" or event == "PLAYER_REGEN_ENABLED" ) then
		inCombat = event == "PLAYER_REGEN_DISABLED";
		ForEachViewer("UpdateShown");
	elseif ( event == "UNIT_AURA" ) then
		if ( unit == "player" or unit == "target" ) then
			ScanUnit(unit);
			ForEachViewer("UpdateItems");
		end
	elseif ( event == "UNIT_INVENTORY_CHANGED" or event == "UNIT_MANA" or event == "UNIT_RAGE" or event == "UNIT_ENERGY" ) then
		if ( unit == "player" ) then
			ForEachViewer("UpdateItems");
		end
	else
		UpdateAll();
	end
end);

manager:SetScript("OnUpdate", function(self, elapsed)
	-- there is no CVar callback here: look at the switch four times a second
	sinceCVar = sinceCVar + elapsed;
	if ( sinceCVar >= 0.25 ) then
		sinceCVar = 0;
		if ( M.IsEnabled() ~= enabled ) then
			SetEnabled(M.IsEnabled());
		end
	end
	if ( not enabled or not AnyShown() ) then
		return;
	end
	local now = GetTime();
	sinceTick = sinceTick + elapsed;
	local slow = sinceTick >= TICK;
	if ( slow ) then
		sinceTick = 0;
	end
	for _, viewer in ipairs(viewers) do
		if ( viewer:IsShown() ) then
			for _, frame in ipairs(viewer.frames) do
				if ( frame.item and frame:IsShown() ) then
					if ( frame.Tick ) then
						frame:Tick(now);
					end
					if ( slow and frame.Range ) then
						frame:Range();
					end
				end
			end
		end
	end
end);

-- the lists changed (a spell was learned, a cooldown was moved, the layout was switched)
M:On("data", function()
	if ( enabled ) then
		ForEachViewer("RefreshItems");
	end
end);

-- Options and the settings window call this after they change something the viewers show.
function CenturionCooldownViewer_Refresh()
	SetEnabled(M.IsEnabled());
	if ( enabled ) then
		ForEachViewer("RefreshItems");
		ForEachViewer("UpdateShown");
	end
end

-- ====================================================================
-- Edit Mode
-- ====================================================================

local function Slider(key, label, min, max, step, default, format, percent)
	return { type = "slider", key = key, label = label, min = min, max = max, step = step, default = default,
		format = format or "%d", percent = percent };
end

local function SettingsFor(def)
	local defaults = def.defaults;
	local list = {};
	if ( not def.bars ) then
		table.insert(list, { type = "choice", key = "orientation", label = "Orientation", default = defaults.orientation,
			choices = { { "H", "Horizontal" }, { "V", "Vertical" } } });
	end
	if ( not def.single ) then
		table.insert(list, { type = "slider", key = "iconLimit", label = "# Columns", min = 1, max = 20, step = 1,
			default = defaults.iconLimit, format = "%d" });
	end
	if ( not def.bars ) then
		table.insert(list, { type = "choice", key = "iconDirection", label = "Icon Direction",
			default = defaults.iconDirection, choices = { { "left", "Left" }, { "right", "Right" } } });
	end
	table.insert(list, Slider("scale", "Icon Size", 50, 200, 10, 1, "%d%%", true));
	table.insert(list, Slider("padding", "Icon Padding", 0, 14, 1, defaults.padding));
	if ( def.bars ) then
		table.insert(list, Slider("barWidth", "Bar Width", 50, 200, 1, 100, "%d%%"));
	end
	table.insert(list, Slider("opacity", "Opacity", 50, 100, 1, 100, "%d%%"));
	table.insert(list, { type = "choice", key = "visibility", label = "Visibility", default = "always",
		choices = { { "always", "Always Visible" }, { "combat", "In Combat" }, { "hidden", "Hidden" } } });
	if ( def.bars ) then
		table.insert(list, { type = "choice", key = "barContent", label = "Display Mode", default = "both",
			choices = { { "both", "Icon And Name" }, { "icon", "Icon Only" }, { "name", "Name Only" } } });
	end
	if ( def.buffs ) then
		table.insert(list, { type = "check", key = "hideWhenInactive", label = "Hide When Inactive", default = true });
	end
	table.insert(list, { type = "check", key = "showTimer", label = "Show Timer", default = true });
	table.insert(list, { type = "check", key = "showTooltips", label = "Show Tooltips", default = true });
	table.insert(list, { type = "button", label = "Advanced Cooldown Settings", OnClick = function()
		if ( CooldownViewerSettings_Show ) then
			CooldownViewerSettings_Show();
		end
	end });
	table.insert(list, { type = "button", label = "Cooldown Manager Options", OnClick = function()
		if ( CenturionCooldownViewer_OpenOptions ) then
			CenturionCooldownViewer_OpenOptions();
		end
	end });
	return list;
end

-- the labels that read differently on an upright viewer
local function RelabelFor(settings, orientation)
	for _, setting in ipairs(settings) do
		if ( setting.key == "iconLimit" ) then
			setting.label = orientation == "H" and "# Columns" or "# Rows";
		elseif ( setting.key == "iconDirection" ) then
			setting.choices[1][2] = orientation == "H" and "Left" or "Down";
			setting.choices[2][2] = orientation == "H" and "Right" or "Up";
		end
	end
end

local editMode = CreateFrame("Frame");
editMode:RegisterEvent("PLAYER_LOGIN");
editMode:SetScript("OnEvent", function(self)
	self:UnregisterAllEvents();
	if ( not CenturionEditMode_RegisterSystem ) then
		return;
	end
	for _, viewer in ipairs(viewers) do
		local settings = SettingsFor(viewer.def);
		RelabelFor(settings, viewer.def.defaults.orientation);
		CenturionEditMode_RegisterSystem({
			key = viewer.systemKey, name = viewer.def.name, frame = viewer,
			required = true,   -- Visibility has its own "Hidden"
			settings = settings,
			Available = function() return M.IsEnabled(); end,
			Home = function(sys) sys.frame:Home(); end,
			Restore = function(sys)
				RelabelFor(settings, viewer.def.defaults.orientation);
				sys.frame:ApplySettings(nil);
			end,
			OnApply = function(sys, data)
				RelabelFor(settings, data.orientation or viewer.def.defaults.orientation);
				sys.frame:ApplySettings(data);
			end,
			OnEditMode = function(sys, editing)
				sys.frame:SetEditing(editing);
			end,
		});
	end
end);

-- ====================================================================
-- Interface > Centurion > Cooldown Manager
-- ====================================================================

local options = CreateFrame("Frame", "CenturionCooldownViewerOptionsPanel", UIParent);
options.name = "Cooldown Manager";
options.parent = "Centurion";
options:Hide();

local optionsTitle = options:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge");
optionsTitle:SetPoint("TOPLEFT", 16, -16);
optionsTitle:SetText("Cooldown Manager");

local enableCheck = CreateFrame("CheckButton", "CenturionCooldownViewerEnableCheck", options, "InterfaceOptionsCheckButtonTemplate");
enableCheck:SetPoint("TOPLEFT", optionsTitle, "BOTTOMLEFT", 0, -9);
if ( CenturionCooldownViewerEnableCheckText ) then
	CenturionCooldownViewerEnableCheckText:SetText("Enable Cooldown Manager");
end
enableCheck.tooltipText = "Show your important cooldowns and buffs as separate HUD elements that you can arrange for your class. Place them in Edit Mode; choose what they show in Advanced Cooldown Settings.";
enableCheck:SetScript("OnClick", function(self)
	local on = self:GetChecked() and "1" or "0";
	SetCVar("cooldownViewerEnabled", on);
	PlaySound(on == "1" and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff");
	CenturionCooldownViewer_Refresh();
end);

local function OptionsButton(text, anchor, onClick)
	local button = CreateFrame("Button", nil, options, "UIPanelButtonTemplate");
	button:SetSize(200, 22);
	button:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", anchor == enableCheck and 4 or 0, -8);
	button:SetText(text);
	button:SetScript("OnClick", onClick);
	return button;
end

local editModeButton = OptionsButton("Edit Mode", enableCheck, function()
	if ( InterfaceOptionsFrame ) then
		InterfaceOptionsFrame:Hide();
	end
	if ( GameMenuFrame ) then
		GameMenuFrame:Hide();
	end
	if ( CenturionEditMode_Open ) then
		CenturionEditMode_Open();
	end
end);
OptionsButton("Advanced Cooldown Settings", editModeButton, function()
	if ( InterfaceOptionsFrame ) then
		InterfaceOptionsFrame:Hide();
	end
	if ( GameMenuFrame ) then
		GameMenuFrame:Hide();
	end
	if ( CooldownViewerSettings_Show ) then
		CooldownViewerSettings_Show();
	end
end);

options:SetScript("OnShow", function()
	enableCheck:SetChecked(M.IsEnabled());
end);

if ( InterfaceOptions_AddCategory ) then
	InterfaceOptions_AddCategory(options);
end

function CenturionCooldownViewer_OpenOptions()
	if ( not InterfaceOptionsFrame_OpenToCategory ) then
		return;
	end
	InterfaceOptionsFrame_OpenToCategory(options);
	-- the stock opener only looks at the rows the category list shows
	if ( InterfaceOptionsFramePanelContainer and InterfaceOptionsFramePanelContainer.displayedPanel ~= options ) then
		InterfaceOptionsList_DisplayPanel(options);
		InterfaceOptionsFrameCategories.selection = options;
		InterfaceCategoryList_Update();
	end
end
