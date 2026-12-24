-- CenturionDamageMeter.lua - a damage meter that works the way WoW Forever's built-in one does.
--
-- Written for this client; Forever's meter was the reference for what it does, how it is laid
-- out and what its options are. The numbers come from C_DamageMeter (Ui/DamageMeter.cpp), which
-- counts the client's own combat log under Forever's API names.
--
-- What is here:
--   * up to three windows. The first belongs to Edit Mode (place, size, look); the others are
--     dragged and resized by hand and remember where they were put, per character
--     (DamageMeterPerCharacterSettings).
--   * each window lists one kind of number (damage done, DPS, damage taken, enemy damage taken,
--     healing, HPS, interrupts, dispels, deaths; avoidable damage is listed but the 3.3.5 server
--     reports none) for one session: Overall, the current fight, or an earlier fight.
--   * clicking a row opens that unit's breakdown by spell beside the window; shift-click keeps it
--     open. Clicking a death opens the last hits before it.
--   * the header's cog has the settings menu: options, Edit Mode, lock, click-through, reset,
--     delete window, new window.
--
-- Differences from Forever that 3.3.5 forces: class icons stand in for specialization icons,
-- the menus are stock drop-down menus, and Edit Mode is Centurion's (CenturionEditMode.lua).
--
-- Options > Interface > Centurion > Damage Meter: "Enable Damage Meter" (CVar damageMeterEnabled,
-- off by default) and "Auto Reset Damage Meter" (CVar damageMeterResetOnNewInstance).

local Art = CenturionDamageMeterArt or {};
CenturionDamageMeterArt = nil;
if ( not C_DamageMeter ) then
	return;
end

RegisterForSavePerCharacter("DamageMeterPerCharacterSettings");

local MEDIA = "Interface\\Centurion\\DamageMeter\\";
local SYSTEM_KEY = "DamageMeter";
local MAX_WINDOWS = 3;
local PRIMARY = 1;
local HEADER_HEIGHT = 32;
local SECONDARY_MIN_WIDTH, SECONDARY_MIN_HEIGHT = 200, 120;
local SECONDARY_MAX_WIDTH, SECONDARY_MAX_HEIGHT = 600, 400;
local BREAKDOWN_MAX_HEIGHT = 600;
local FADE_TIME = 0.25;
local AUTO_ATTACK_ICON = "Interface\\Icons\\INV_Sword_04";
local UNKNOWN_ICON = "Interface\\Icons\\INV_Misc_QuestionMark";

local Enum = {
	DamageMeterType = {
		DamageDone = 0, Dps = 1, HealingDone = 2, Hps = 3, Absorbs = 4, Interrupts = 5, Dispels = 6,
		DamageTaken = 7, AvoidableDamageTaken = 8, Deaths = 9, EnemyDamageTaken = 10,
	},
	DamageMeterSessionType = { Overall = 0, Current = 1, Expired = 2 },
	DamageMeterSourceDisplayType = { None = 0, Ally = 1, Enemy = 2 },
	DamageMeterStyle = { Default = 0, Thin = 1, Bordered = 2, FullBackground = 3 },
	DamageMeterNumbers = { Minimal = 0, Compact = 1, Complete = 2 },
	DamageMeterVisibility = { Always = 0, InCombat = 1, Hidden = 2, InGroup = 3 },
};
local Type, Session = Enum.DamageMeterType, Enum.DamageMeterSessionType;

local TYPE_NAMES = {
	[Type.DamageDone] = "Damage Done",
	[Type.Dps] = "DPS",
	[Type.HealingDone] = "Healing Done",
	[Type.Hps] = "HPS",
	[Type.Absorbs] = "Absorbs",
	[Type.Interrupts] = "Interrupts",
	[Type.Dispels] = "Dispels",
	[Type.DamageTaken] = "Damage Taken",
	[Type.AvoidableDamageTaken] = "Avoidable Damage Taken",
	[Type.Deaths] = "Deaths",
	[Type.EnemyDamageTaken] = "Enemy Damage Taken",
};

-- the type menu, as Forever groups it (Absorbs is counted but not offered there either)
local CATEGORIES = {
	{ name = "Damage", types = { Type.DamageDone, Type.Dps, Type.DamageTaken, Type.AvoidableDamageTaken, Type.EnemyDamageTaken } },
	{ name = "Healing", types = { Type.HealingDone, Type.Hps } },
	{ name = "Actions", types = { Type.Interrupts, Type.Dispels, Type.Deaths } },
};

local PER_SECOND_FIRST = { [Type.Dps] = true, [Type.Hps] = true };
local NO_PER_SECOND = { [Type.Interrupts] = true, [Type.Dispels] = true };
local NO_ICONS = { [Type.EnemyDamageTaken] = true };
-- lists that keep the player's own row in sight when it has scrolled away
local PINS_PLAYER = {
	[Type.DamageDone] = true, [Type.Dps] = true, [Type.HealingDone] = true, [Type.Hps] = true,
	[Type.Absorbs] = true, [Type.Interrupts] = true, [Type.Dispels] = true, [Type.DamageTaken] = true,
	[Type.AvoidableDamageTaken] = true,
};

local SESSION_SHORT = { [Session.Overall] = "O", [Session.Current] = "C" };

local TEXT = {
	CURRENT = "Current Segment",
	OVERALL = "Overall",
	COMBAT = "Combat %d",
	SETTINGS = "Settings",
	EDIT_MODE = "Edit Mode",
	LOCK = "Lock Window",
	UNLOCK = "Unlock Window",
	CLICK_THROUGH = "Make Noninteractive",
	CLICKABLE = "Make Interactive",
	RESET = "Reset Data",
	DELETE = "Delete Window",
	NEW = "Create New Window",
	NO_AVOIDABLE = "Nothing avoidable has been recorded. This server does not say which damage could have been avoided.",
	ENABLE = "Enable Damage Meter",
	ENABLE_TIP = "Show windows that list damage, healing and other combat numbers for you and your group. Place and size them in Edit Mode.",
	AUTO_RESET = "Auto Reset Damage Meter",
	AUTO_RESET_TIP = "Clear the damage meter each time you enter a new dungeon, raid, battleground or arena.",
	DEATH_RECAP = "Death Recap",
};

-- bar colours (Forever's values)
local COLOR_DEFAULT = { 1, 0.839, 0.522 };
local COLOR_CREATURE = { 1, 0.125, 0.125 };
local COLOR_ALLY = { 0.792, 0.373, 0.957 };
local COLOR_ENEMY = { 1, 0.965, 0.545 };

local CLASS_ICONS = "Interface\\WorldStateFrame\\Icons-Classes";
local CLASS_COORDS = CLASS_ICON_TCOORDS or CLASS_BUTTONS or {
	WARRIOR = { 0, 0.25, 0, 0.25 },
	MAGE = { 0.25, 0.49609375, 0, 0.25 },
	ROGUE = { 0.49609375, 0.7421875, 0, 0.25 },
	DRUID = { 0.7421875, 0.98828125, 0, 0.25 },
	HUNTER = { 0, 0.25, 0.25, 0.5 },
	SHAMAN = { 0.25, 0.49609375, 0.25, 0.5 },
	PRIEST = { 0.49609375, 0.7421875, 0.25, 0.5 },
	WARLOCK = { 0.7421875, 0.98828125, 0.25, 0.5 },
	PALADIN = { 0, 0.25, 0.5, 0.75 },
	DEATHKNIGHT = { 0.25, 0.49609375, 0.5, 0.75 },
};

local FACTION_MARK = {
	Horde = "|TInterface\\TargetingFrame\\UI-PVP-Horde:0:0:0:0:64:64:0:40:0:40|t",
	Alliance = "|TInterface\\TargetingFrame\\UI-PVP-Alliance:0:0:0:0:64:64:0:40:0:40|t",
};

-- what the rows of a window look like; Edit Mode fills it in
local DEFAULT_LOOK = {
	style = Enum.DamageMeterStyle.Default,
	numbers = Enum.DamageMeterNumbers.Compact,
	barHeight = 16,
	spacing = 4,
	textScale = 1,
	showIcons = true,
	classColor = true,
	backgroundAlpha = 0.5,
};
local DEFAULT_WIDTH, DEFAULT_HEIGHT = 400, 140;

local FONT_FILE = GameFontHighlightSmall:GetFont();
local FONT_SIZE = 11;

local Meter;             -- the DamageMeter frame
local windows = {};      -- index -> session window
local windowData = {};   -- index -> { damageMeterType, sessionType, sessionID, locked, nonInteractive, minimized }
local look = {};
for key, value in pairs(DEFAULT_LOOK) do
	look[key] = value;
end
local enabled = false;   -- CVar damageMeterEnabled, as last read
local editing = false;
local visibility = Enum.DamageMeterVisibility.Always;

-- ====================================================================
-- helpers
-- ====================================================================

local function SetShown(region, shown)
	if ( shown ) then
		region:Show();
	else
		region:Hide();
	end
end

local function Clamp(value, low, high)
	if ( value < low ) then
		return low;
	elseif ( value > high ) then
		return high;
	end
	return value;
end

local function Round(value)
	return floor(value + 0.5);
end

local function ReadCVar(name)
	local ok, value = pcall(GetCVar, name);
	return ok and value == "1";
end

-- 950, 12.3K, 4.56M
local function ShortNumber(value)
	value = value or 0;
	if ( value >= 1e9 ) then
		return format("%.2fB", value / 1e9);
	elseif ( value >= 1e6 ) then
		return format("%.2fM", value / 1e6);
	elseif ( value >= 1000 ) then
		return format("%.1fK", value / 1000);
	end
	return tostring(Round(value));
end

-- 1:05, 1:02:03
local function Clock(seconds)
	seconds = floor(seconds or 0);
	local hours = floor(seconds / 3600);
	local minutes = floor(seconds / 60) % 60;
	if ( hours > 0 ) then
		return format("%d:%02d:%02d", hours, minutes, seconds % 60);
	end
	return format("%d:%02d", minutes, seconds % 60);
end

-- how far into the fight someone died: 45s, 2m 5s
local function DeathTime(seconds)
	seconds = floor(seconds or 0);
	if ( seconds >= 60 ) then
		return format("%dm %ds", floor(seconds / 60), seconds % 60);
	end
	return format("%ds", seconds);
end

-- A piece of the generated art sheet, or the stock texture until the sheet is in the patch.
local function SetArt(texture, name, stock, left, right, top, bottom)
	local piece = Art[name];
	if ( piece and texture:SetTexture(MEDIA..piece[1]) ) then
		texture:SetTexCoord(piece[2], piece[3], piece[4], piece[5]);
		return true;
	end
	texture:SetTexture(stock);
	texture:SetTexCoord(left or 0, right or 1, top or 0, bottom or 1);
	return false;
end

local function Fade(region, show)
	local target = show and (region.fadeAlpha or 1) or (region.restAlpha or 0);
	if ( region.fadeTarget == target ) then
		return;
	end
	region.fadeTarget = target;
	region.fadeFrom = region:GetAlpha();
	region.fadeTime = 0;
end

local function StepFade(region, elapsed)
	if ( not region.fadeTime ) then
		return;
	end
	region.fadeTime = region.fadeTime + elapsed;
	local progress = region.fadeTime / FADE_TIME;
	if ( progress >= 1 ) then
		region:SetAlpha(region.fadeTarget);
		region.fadeTime = nil;
	else
		region:SetAlpha(region.fadeFrom + (region.fadeTarget - region.fadeFrom) * progress);
	end
end

local function Solid(parent, layer, r, g, b, a)
	local texture = parent:CreateTexture(nil, layer);
	texture:SetTexture(r, g, b, a or 1);
	return texture;
end

local function Text(parent, size, justify)
	local text = parent:CreateFontString(nil, "OVERLAY");
	text:SetFont(FONT_FILE, size, "");
	text:SetShadowOffset(1, -1);
	text:SetShadowColor(0, 0, 0, 1);
	text:SetJustifyH(justify or "LEFT");
	if ( text.SetWordWrap ) then
		text:SetWordWrap(false);
	end
	return text;
end

-- ====================================================================
-- rows: one bar with an icon, a name and a value
-- ====================================================================

local function IsDeath(data)
	return data.deathRecapID and data.deathRecapID ~= 0;
end

local function ValueText(data, numbers)
	if ( IsDeath(data) ) then
		if ( data.deathTimeSeconds == -1 ) then
			return "";
		end
		return DeathTime(data.deathTimeSeconds);
	end

	local total = data.totalAmount or 0;
	local perSecond = data.amountPerSecond or 0;
	local main = data.perSecondFirst and perSecond or total;
	if ( numbers == Enum.DamageMeterNumbers.Minimal ) then
		return ShortNumber(main);
	end

	local second;
	if ( data.perSecondFirst ) then
		second = total;
	elseif ( not data.noPerSecond ) then
		second = perSecond;
	end
	if ( numbers == Enum.DamageMeterNumbers.Compact ) then
		if ( second ) then
			return format("%s (%s)", ShortNumber(main), ShortNumber(second));
		end
		return ShortNumber(main);
	end

	local share = 0;
	if ( data.listTotal and data.listTotal > 0 ) then
		share = Round(total / data.listTotal * 100);
	end
	if ( second ) then
		return format("%s (%s) %d%%", ShortNumber(main), ShortNumber(second), share);
	end
	return format("%s %d%%", ShortNumber(main), share);
end

local function SourceName(data, classColor)
	if ( IsDeath(data) ) then
		return data.name or "";
	end
	local name = data.name or "";
	if ( classColor and data.sourceDisplayType == Enum.DamageMeterSourceDisplayType.Enemy
			and FACTION_MARK[data.factionGroup or ""] ) then
		name = FACTION_MARK[data.factionGroup].." "..name;
	end
	return format("%d. %s", data.index or 0, name);
end

local function SpellName(data)
	local spell = data.spellID and data.spellID ~= 0 and GetSpellInfo(data.spellID) or nil;
	if ( data.creatureName and data.creatureName ~= "" ) then
		return format("%s (%s)", spell or "", data.creatureName);
	end
	local details = data.combatSpellDetails;
	local unit = details and details.unitName or "";
	if ( unit ~= "" ) then
		-- what the environment did is logged by its kind
		unit = _G["ACTION_ENVIRONMENTAL_DAMAGE_"..unit] or unit;
		local color = RAID_CLASS_COLORS[details.unitClassFilename or ""];
		if ( color ) then
			unit = format("|cff%02x%02x%02x%s|r", color.r * 255, color.g * 255, color.b * 255, unit);
		end
		if ( spell and spell ~= "" ) then
			return format("%s - %s", spell, unit);
		end
		return unit;
	end
	return spell or "";
end

-- file, left, right, top, bottom of a row's icon, or nil for none
local function RowIcon(data)
	if ( data.isSpell ) then
		local details = data.combatSpellDetails;
		local coords = details and CLASS_COORDS[details.unitClassFilename or ""];
		if ( coords ) then
			return CLASS_ICONS, coords[1], coords[2], coords[3], coords[4];
		end
		if ( not data.spellID or data.spellID == 0 ) then
			return nil;
		end
		local _, _, icon = GetSpellInfo(data.spellID);
		return icon or (data.spellID == 6603 and AUTO_ATTACK_ICON) or UNKNOWN_ICON, 0.0625, 0.9, 0.0625, 0.9;
	end
	local coords = CLASS_COORDS[data.classFilename or ""];
	if ( coords ) then
		return CLASS_ICONS, coords[1], coords[2], coords[3], coords[4];
	end
	return nil;
end

local function IsCreatureRow(data)
	if ( data.isSpell ) then
		local details = data.combatSpellDetails;
		return details and details.isMob and not details.isPet;
	end
	return data.sourceCreatureID ~= nil and (data.classFilename or "") == "";
end

local function BarColor(data, classColor)
	if ( classColor ) then
		if ( IsCreatureRow(data) ) then
			return COLOR_CREATURE;
		end
		local class = data.classFilename;
		if ( not class or class == "" ) then
			class = data.combatSpellDetails and data.combatSpellDetails.unitClassFilename;
		end
		local color = RAID_CLASS_COLORS[class or ""];
		if ( color ) then
			return color;
		end
	elseif ( data.sourceDisplayType == Enum.DamageMeterSourceDisplayType.Ally ) then
		return COLOR_ALLY;
	elseif ( data.sourceDisplayType == Enum.DamageMeterSourceDisplayType.Enemy ) then
		return COLOR_ENEMY;
	end
	return COLOR_DEFAULT;
end

local function Outline(parent, layer)
	local lines = {};
	for index = 1, 4 do
		lines[index] = Solid(parent, layer, 0, 0, 0, 1);
	end
	return lines;
end

local function PlaceOutline(lines, frame, left, top, right, bottom)
	local top1, bottom1, left1, right1 = lines[1], lines[2], lines[3], lines[4];
	for _, line in ipairs(lines) do
		line:ClearAllPoints();
	end
	top1:SetPoint("TOPLEFT", frame, "TOPLEFT", left, top);
	top1:SetPoint("TOPRIGHT", frame, "TOPRIGHT", right, top);
	top1:SetHeight(1);
	bottom1:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", left, bottom);
	bottom1:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", right, bottom);
	bottom1:SetHeight(1);
	left1:SetPoint("TOPLEFT", frame, "TOPLEFT", left, top);
	left1:SetPoint("BOTTOMLEFT", frame, "BOTTOMLEFT", left, bottom);
	left1:SetWidth(1);
	right1:SetPoint("TOPRIGHT", frame, "TOPRIGHT", right, top);
	right1:SetPoint("BOTTOMRIGHT", frame, "BOTTOMRIGHT", right, bottom);
	right1:SetWidth(1);
end

-- A Thin row is a line of text over a slim bar: it cannot be lower than that takes.
local function RowHeight(rowLook)
	if ( rowLook.style == Enum.DamageMeterStyle.Thin ) then
		return max(rowLook.barHeight, FONT_SIZE * rowLook.textScale + 6);
	end
	return rowLook.barHeight;
end

-- style, icons and sizes: everything about a row that is not its data
local function StyleRow(row, rowLook, hideIcons)
	local style = rowLook.style;
	local showIcon = rowLook.showIcons and not hideIcons;
	local bordered = style == Enum.DamageMeterStyle.Bordered;
	local thin = style == Enum.DamageMeterStyle.Thin;
	local height = RowHeight(rowLook);
	local size = FONT_SIZE * rowLook.textScale;

	row.styled = style;
	row:SetHeight(height);
	row.name:SetFont(FONT_FILE, size, "");
	row.value:SetFont(FONT_FILE, size, "");
	row.name:SetHeight(size + 2);
	row.value:SetHeight(size + 2);

	row.icon:SetWidth(height);
	row.icon:SetHeight(height);
	SetShown(row.icon, showIcon);
	SetShown(row.iconHit, showIcon);

	local bar = row.bar;
	bar:ClearAllPoints();
	row.name:ClearAllPoints();
	row.value:ClearAllPoints();

	local gap = showIcon and ((bordered or thin) and 5 or 0) or 0;
	local barLeft = (showIcon and height or 0) + gap;
	if ( thin ) then
		-- the text on its own line, a slim bar under it
		local textHeight = size + 2;
		row.name:SetPoint("TOPLEFT", row, "TOPLEFT", barLeft, 0);
		row.value:SetPoint("TOPRIGHT", row, "TOPRIGHT", -3, 0);
		row.name:SetPoint("RIGHT", row.value, "LEFT", -25, 0);
		bar:SetPoint("TOPLEFT", row, "TOPLEFT", barLeft, -textHeight);
		bar:SetPoint("BOTTOMRIGHT", row, "BOTTOMRIGHT", 0, 1);
	else
		bar:SetPoint("TOPLEFT", row, "TOPLEFT", barLeft, -1);
		bar:SetPoint("BOTTOMRIGHT", row, "BOTTOMRIGHT", -4, 1);
		row.value:SetPoint("RIGHT", bar, "RIGHT", -3, 0);
		row.name:SetPoint("LEFT", bar, "LEFT", 2, 0);
		row.name:SetPoint("RIGHT", row.value, "LEFT", -25, 0);
	end

	-- behind the bar: a soft dark plate, or for Bordered a solid one with a light rim
	row.plate:ClearAllPoints();
	if ( bordered ) then
		row.plate:SetPoint("TOPLEFT", bar, "TOPLEFT", -2, 2);
		row.plate:SetPoint("BOTTOMRIGHT", bar, "BOTTOMRIGHT", 2, -2);
		row.plate:SetVertexColor(0.04, 0.04, 0.05, 0.95);
		PlaceOutline(row.rim, bar, -2, 2, 2, -2);
		for _, line in ipairs(row.rim) do
			line:SetVertexColor(0.62, 0.56, 0.42, 1);
			line:SetAlpha(1);
		end
		row.plate:SetAlpha(1);
	else
		row.plate:SetPoint("TOPLEFT", bar, "TOPLEFT", -2, 2);
		row.plate:SetPoint("BOTTOMRIGHT", bar, "BOTTOMRIGHT", 2, -2);
		row.plate:SetVertexColor(0, 0, 0, 0.55);
		PlaceOutline(row.rim, bar, -2, 2, 2, -2);
		for _, line in ipairs(row.rim) do
			line:SetVertexColor(0, 0, 0, 0.85);
			line:SetAlpha(rowLook.backgroundAlpha);
		end
		row.plate:SetAlpha(rowLook.backgroundAlpha);
	end
end

local function FillRow(row, data, rowLook)
	row.data = data;

	local file, left, right, top, bottom = RowIcon(data);
	if ( file ) then
		row.icon:SetTexture(file);
		row.icon:SetTexCoord(left, right, top, bottom);
	else
		row.icon:SetTexture(nil);
	end

	if ( data.isSpell ) then
		row.name:SetText(SpellName(data));
		-- a breakdown always shows everything
		row.value:SetText(ValueText(data, Enum.DamageMeterNumbers.Complete));
	else
		row.name:SetText(SourceName(data, rowLook.classColor));
		row.value:SetText(ValueText(data, rowLook.numbers));
	end

	local bar = row.bar;
	if ( IsDeath(data) ) then
		bar:SetMinMaxValues(0, 1);
		bar:SetValue(1);
	else
		local most = data.listMax or 0;
		bar:SetMinMaxValues(0, most > 0 and most or 1);
		bar:SetValue(data.totalAmount or 0);
	end
	local color = BarColor(data, rowLook.classColor);
	bar:SetStatusBarColor(color.r or color[1], color.g or color[2], color.b or color[3]);
end

local function CreateRow(parent)
	local row = CreateFrame("Button", nil, parent);
	row:SetHeight(DEFAULT_LOOK.barHeight);
	row:RegisterForClicks("LeftButtonDown", "RightButtonDown");

	row.icon = row:CreateTexture(nil, "ARTWORK");
	row.icon:SetPoint("LEFT", row, "LEFT", 0, 0);

	-- the icon of a spell shows the spell
	row.iconHit = CreateFrame("Frame", nil, row);
	row.iconHit:SetAllPoints(row.icon);
	row.iconHit:SetScript("OnEnter", function(self)
		local data = row.data;
		if ( data and data.isSpell and data.spellID and data.spellID ~= 0 and GetSpellInfo(data.spellID) ) then
			GameTooltip_SetDefaultAnchor(GameTooltip, self);
			GameTooltip:SetHyperlink("spell:"..data.spellID);
			GameTooltip:Show();
		end
	end);
	row.iconHit:SetScript("OnLeave", function()
		GameTooltip:Hide();
	end);

	local bar = CreateFrame("StatusBar", nil, row);
	local fill = bar:CreateTexture(nil, "ARTWORK");
	if ( not (Art.Bar and fill:SetTexture(MEDIA..Art.Bar[1])) ) then
		fill:SetTexture("Interface\\TargetingFrame\\UI-StatusBar");
	end
	bar:SetStatusBarTexture(fill);
	bar:SetMinMaxValues(0, 1);
	bar:SetValue(0);
	row.bar = bar;

	row.plate = Solid(bar, "BACKGROUND", 1, 1, 1, 1);
	row.rim = Outline(bar, "BORDER");
	row.name = Text(bar, FONT_SIZE, "LEFT");
	row.value = Text(bar, FONT_SIZE, "RIGHT");
	return row;
end

-- ====================================================================
-- a scrolling list of rows
-- ====================================================================

local List = {};
List.__index = List;

local function CreateList(parent, barInset)
	local list = setmetatable({}, List);
	list.rows = {};
	list.data = {};
	list.offset = 0;
	list.look = look;
	list.barInset = barInset;

	local scroll = CreateFrame("ScrollFrame", nil, parent);
	local content = CreateFrame("Frame", nil, scroll);
	content:SetWidth(10);
	content:SetHeight(10);
	scroll:SetScrollChild(content);
	scroll:EnableMouseWheel(true);
	scroll:SetScript("OnMouseWheel", function(_, delta)
		list:SetOffset(list.offset - delta * list:RowExtent() * 2);
	end);
	scroll:SetScript("OnSizeChanged", function()
		list:Layout();
	end);
	list.scroll, list.content = scroll, content;

	-- a slim scroll bar that only shows when there is something to scroll
	local slider = CreateFrame("Slider", nil, parent);
	slider:SetOrientation("VERTICAL");
	slider:EnableMouse(true);
	slider:SetWidth(8);
	slider:SetPoint("TOPRIGHT", scroll, "TOPRIGHT", barInset - 3, 0);
	slider:SetPoint("BOTTOMRIGHT", scroll, "BOTTOMRIGHT", barInset - 3, 0);
	local track = Solid(slider, "BACKGROUND", 0, 0, 0, 0.5);
	track:SetAllPoints(slider);
	local thumb = Solid(slider, "ARTWORK", 0.75, 0.75, 0.75, 1);
	thumb:SetWidth(8);
	thumb:SetHeight(24);
	slider:SetThumbTexture(thumb);
	slider:SetMinMaxValues(0, 1);
	slider:SetValue(0);
	slider:SetScript("OnValueChanged", function(_, value)
		if ( not list.settingBar ) then
			list:SetOffset(value);
		end
	end);
	slider.restAlpha, slider.fadeAlpha = 0.3, 1;
	slider:SetAlpha(0.3);
	slider:Hide();
	list.slider = slider;
	return list;
end

function List:RowExtent()
	return RowHeight(self.look) + self.look.spacing;
end

function List:ContentHeight()
	local count = #self.data;
	if ( count == 0 ) then
		return 0;
	end
	return count * self:RowExtent() - self.look.spacing;
end

function List:MaxOffset()
	return max(0, self:ContentHeight() - (self.scroll:GetHeight() or 0));
end

function List:SetOffset(offset)
	offset = Clamp(offset, 0, self:MaxOffset());
	self.offset = offset;
	self.scroll:SetVerticalScroll(offset);
	self.settingBar = true;
	self.slider:SetValue(offset);
	self.settingBar = nil;
	if ( self.OnScroll ) then
		self.OnScroll();
	end
end

-- the rows are re-anchored and re-filled; the scroll position is kept unless reset
function List:Layout()
	local width = self.scroll:GetWidth() or 0;
	if ( width <= 0 ) then
		return;
	end
	local extent = self:RowExtent();
	self.content:SetWidth(width);
	self.content:SetHeight(max(1, self:ContentHeight()));

	for index, data in ipairs(self.data) do
		local row = self.rows[index];
		if ( not row ) then
			row = CreateRow(self.content);
			self.rows[index] = row;
			if ( self.OnRowCreated ) then
				self.OnRowCreated(row);
			end
		end
		row:ClearAllPoints();
		row:SetPoint("TOPLEFT", self.content, "TOPLEFT", 0, -(index - 1) * extent);
		row:SetPoint("RIGHT", self.content, "RIGHT", 0, 0);
		StyleRow(row, self.look, self.hideIcons);
		FillRow(row, data, self.look);
		row:EnableMouse(not self.clickThrough);
		row.iconHit:EnableMouse(not self.clickThrough and data.isSpell == true);
		row:Show();
	end
	for index = #self.data + 1, #self.rows do
		self.rows[index]:Hide();
		self.rows[index].data = nil;
	end

	local most = self:MaxOffset();
	local needsBar = most > 0;
	if ( needsBar ~= self.barShown ) then
		self.barShown = needsBar;
		SetShown(self.slider, needsBar);
		if ( self.OnBarShown ) then
			-- the list gives up room for the bar: its width changes and this runs again
			self.OnBarShown(needsBar);
		end
	end
	self.settingBar = true;
	self.slider:SetMinMaxValues(0, most);
	self.settingBar = nil;
	self:SetOffset(self.offset);
end

function List:SetData(data, keepScroll)
	self.data = data;
	if ( not keepScroll ) then
		self.offset = 0;
	end
	self:Layout();
end

-- ====================================================================
-- menus (one stock drop-down frame serves them all)
-- ====================================================================

local menu = CreateFrame("Frame", "DamageMeterMenu", UIParent, "UIDropDownMenuTemplate");
local menuAnchor;

-- build(level, value) adds the buttons of one level
local function ToggleMenu(anchor, build)
	local wasOpen = DropDownList1:IsShown() and UIDROPDOWNMENU_OPEN_MENU == menu and menuAnchor == anchor;
	CloseDropDownMenus();
	if ( wasOpen ) then
		return;
	end
	menuAnchor = anchor;
	UIDropDownMenu_Initialize(menu, function(_, level)
		build(level or 1, UIDROPDOWNMENU_MENU_VALUE);
	end, "MENU");
	ToggleDropDownMenu(1, nil, menu, anchor, 0, 0);
end

local function MenuButton(level, text, func, options)
	local info = UIDropDownMenu_CreateInfo();
	info.text = text;
	info.func = func;
	info.notCheckable = true;
	if ( options ) then
		for key, value in pairs(options) do
			info[key] = value;
		end
	end
	UIDropDownMenu_AddButton(info, level);
end

local function MenuGap(level)
	MenuButton(level, "", nil, { disabled = true, notClickable = true });
end

-- ====================================================================
-- the breakdown window: one unit's numbers by spell
-- ====================================================================

local function BreakdownData(window)
	local owner = window.owner;
	local source;
	if ( owner.sessionType ) then
		source = C_DamageMeter.GetCombatSessionSourceFromType(owner.sessionType, owner.damageMeterType, window.sourceGUID, window.sourceCreatureID);
	elseif ( owner.sessionID ) then
		source = C_DamageMeter.GetCombatSessionSourceFromID(owner.sessionID, owner.damageMeterType, window.sourceGUID, window.sourceCreatureID);
	end
	local spells = source and source.combatSpells or {};
	for index, spell in ipairs(spells) do
		spell.isSpell = true;
		spell.index = index;
		spell.classFilename = window.classFilename;
		spell.listMax = source.maxAmount;
		spell.listTotal = source.totalAmount;
		spell.perSecondFirst = window.perSecondFirst;
	end
	return spells;
end

local function RefreshBreakdown(window, keepScroll)
	window.list.look = look;
	window.list:SetData(BreakdownData(window), keepScroll);
end

local function CreateBreakdown(owner)
	local window = CreateFrame("Frame", nil, owner);
	window.owner = owner;
	window:SetWidth(400);
	window:SetHeight(200);
	window:SetFrameStrata("HIGH");
	window:SetToplevel(true);
	window:EnableMouse(true);
	window:SetMovable(true);
	window:SetResizable(true);
	window:SetMinResize(SECONDARY_MIN_WIDTH, SECONDARY_MIN_HEIGHT);
	window:SetMaxResize(SECONDARY_MAX_WIDTH, BREAKDOWN_MAX_HEIGHT);
	window:SetClampedToScreen(true);
	window:SetBackdrop({
		bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
		edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
		tile = true, tileSize = 16, edgeSize = 16,
		insets = { left = 4, right = 4, top = 4, bottom = 4 },
	});
	window:SetBackdropColor(0.03, 0.03, 0.04, 0.92);
	window:SetBackdropBorderColor(0.6, 0.6, 0.6, 1);
	window:Hide();

	local list = CreateList(window, 20);
	list.scroll:SetPoint("TOPLEFT", window, "TOPLEFT", 20, -15);
	list.scroll:SetPoint("BOTTOMRIGHT", window, "BOTTOMRIGHT", -22, 17);
	list.OnBarShown = function(shown)
		list.scroll:SetPoint("BOTTOMRIGHT", window, "BOTTOMRIGHT", shown and -42 or -22, 17);
	end;
	window.list = list;

	local close = CreateFrame("Button", nil, window, "UIPanelCloseButton");
	close:SetPoint("TOPRIGHT", window, "TOPRIGHT", 2, 2);
	close:SetScript("OnClick", function()
		window:Hide();
	end);
	close:Hide();
	window.close = close;

	local grip = CreateFrame("Button", nil, window);
	grip:SetWidth(18);
	grip:SetHeight(18);
	grip:SetNormalTexture("Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Up");
	grip:SetHighlightTexture("Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Highlight");
	grip:SetPushedTexture("Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Down");
	SetArt(grip:GetNormalTexture(), "Grip", "Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Up");
	SetArt(grip:GetHighlightTexture(), "GripHover", "Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Highlight");
	SetArt(grip:GetPushedTexture(), "GripDown", "Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Down");
	grip:SetAlpha(0);
	grip:SetScript("OnMouseDown", function(_, button)
		if ( button == "LeftButton" ) then
			window.sizing = true;
			window:StartSizing(window.onRight and "BOTTOMRIGHT" or "BOTTOMLEFT");
		end
	end);
	grip:SetScript("OnMouseUp", function()
		if ( window.sizing ) then
			window.sizing = nil;
			window:StopMovingOrSizing();
		end
	end);
	window.grip = grip;

	local wasDown = false;
	window:SetScript("OnUpdate", function(self, elapsed)
		local over = MouseIsOver(self) or self.sizing;
		Fade(grip, over);
		Fade(list.slider, over);
		StepFade(grip, elapsed);
		StepFade(list.slider, elapsed);

		-- a click anywhere else puts the breakdown away, unless it was pinned open
		local down = IsMouseButtonDown("LeftButton") or IsMouseButtonDown("RightButton");
		if ( down and not wasDown ) then
			if ( self.fresh ) then
				self.fresh = nil;
			elseif ( not self.sticky and not MouseIsOver(self) ) then
				self:Hide();
			end
		elseif ( not down ) then
			self.fresh = nil;
		end
		wasDown = down;
	end);
	window:SetScript("OnShow", function()
		wasDown = IsMouseButtonDown("LeftButton") or IsMouseButtonDown("RightButton");
	end);
	window:SetScript("OnHide", function(self)
		self.sourceGUID, self.sourceCreatureID, self.totalAmount = nil, nil, nil;
		if ( self.sizing ) then
			self.sizing = nil;
			self:StopMovingOrSizing();
		end
	end);
	return window;
end

-- beside the window, on the side with more of the screen
local function AnchorBreakdown(window)
	local owner = window.owner;
	local centerX, centerY = owner:GetCenter();
	local screenX = UIParent:GetCenter();
	local scale = owner:GetEffectiveScale() / UIParent:GetEffectiveScale();
	local moved = centerX ~= window.ownerX or centerY ~= window.ownerY;
	window.ownerX, window.ownerY = centerX, centerY;

	window:ClearAllPoints();
	window.grip:ClearAllPoints();
	window.onRight = (centerX or 0) * scale < (screenX or 0);
	local normal, highlight, pushed = window.grip:GetNormalTexture(), window.grip:GetHighlightTexture(), window.grip:GetPushedTexture();
	if ( window.onRight ) then
		window:SetPoint("TOPLEFT", owner, "TOPRIGHT", 0, 0);
		window.grip:SetPoint("BOTTOMRIGHT", window, "BOTTOMRIGHT", -2, 2);
	else
		window:SetPoint("TOPRIGHT", owner, "TOPLEFT", 0, 0);
		window.grip:SetPoint("BOTTOMLEFT", window, "BOTTOMLEFT", 2, 2);
	end
	-- the grip's art points down and right: mirror it on the left side
	for _, texture in ipairs({ normal, highlight, pushed }) do
		local left, top, _, bottom, right = texture:GetTexCoord();
		local low, high = min(left, right), max(left, right);
		if ( window.onRight ) then
			texture:SetTexCoord(low, high, top, bottom);
		else
			texture:SetTexCoord(high, low, top, bottom);
		end
	end
	if ( moved ) then
		-- the window moved since last time: start again at its height
		window:SetHeight(max(SECONDARY_MIN_HEIGHT, owner:GetHeight()));
	end
end

-- ====================================================================
-- the death recap: the last hits before a death
-- ====================================================================

local recap;

local function CreateRecap()
	recap = CreateFrame("Frame", "DamageMeterDeathRecap", UIParent);
	recap:SetWidth(340);
	recap:SetHeight(236);
	recap:SetPoint("CENTER", UIParent, "CENTER", 0, 80);
	recap:SetFrameStrata("DIALOG");
	recap:SetToplevel(true);
	recap:EnableMouse(true);
	recap:SetMovable(true);
	recap:SetClampedToScreen(true);
	recap:RegisterForDrag("LeftButton");
	recap:SetScript("OnDragStart", recap.StartMoving);
	recap:SetScript("OnDragStop", recap.StopMovingOrSizing);
	recap:SetBackdrop({
		bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
		edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
		tile = true, tileSize = 16, edgeSize = 16,
		insets = { left = 4, right = 4, top = 4, bottom = 4 },
	});
	recap:SetBackdropColor(0.03, 0.03, 0.04, 0.95);
	recap:SetBackdropBorderColor(0.6, 0.6, 0.6, 1);
	recap:Hide();
	tinsert(UISpecialFrames, "DamageMeterDeathRecap");

	recap.title = recap:CreateFontString(nil, "OVERLAY", "GameFontNormal");
	recap.title:SetPoint("TOP", recap, "TOP", 0, -12);
	recap.title:SetText(TEXT.DEATH_RECAP);
	local close = CreateFrame("Button", nil, recap, "UIPanelCloseButton");
	close:SetPoint("TOPRIGHT", recap, "TOPRIGHT", 2, 2);

	recap.empty = recap:CreateFontString(nil, "OVERLAY", "GameFontDisable");
	recap.empty:SetPoint("CENTER", recap, "CENTER", 0, 0);
	recap.empty:SetText("Nothing was seen hitting before this death.");

	recap.lines = {};
	for index = 1, 5 do
		local line = CreateFrame("Frame", nil, recap);
		line:SetHeight(34);
		line:SetPoint("TOPLEFT", recap, "TOPLEFT", 14, -36 - (index - 1) * 38);
		line:SetPoint("RIGHT", recap, "RIGHT", -14, 0);
		line.icon = line:CreateTexture(nil, "ARTWORK");
		line.icon:SetWidth(30);
		line.icon:SetHeight(30);
		line.icon:SetPoint("LEFT", line, "LEFT", 0, 0);
		line.icon:SetTexCoord(0.0625, 0.9, 0.0625, 0.9);
		line.amount = line:CreateFontString(nil, "OVERLAY", "GameFontHighlight");
		line.amount:SetPoint("TOPLEFT", line.icon, "TOPRIGHT", 8, -1);
		line.amount:SetTextColor(1, 0.25, 0.25);
		line.what = line:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall");
		line.what:SetPoint("BOTTOMLEFT", line.icon, "BOTTOMRIGHT", 8, 1);
		line.what:SetPoint("RIGHT", line, "RIGHT", -60, 0);
		line.what:SetJustifyH("LEFT");
		line.health = line:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
		line.health:SetPoint("RIGHT", line, "RIGHT", 0, 0);
		recap.lines[index] = line;
	end
end

-- The death's last hits, the killing blow at the bottom.
function OpenDeathRecapUI(recapID)
	if ( not recap ) then
		CreateRecap();
	end
	local events = C_DeathRecap.GetRecapEvents(recapID);
	local maxHealth = C_DeathRecap.GetRecapMaxHealth(recapID);
	local count = min(#events, #recap.lines);
	for index, line in ipairs(recap.lines) do
		-- events come killing blow first
		local hit = events[count - index + 1];
		if ( index <= count and hit ) then
			local name, icon;
			if ( hit.event == "SWING_DAMAGE" ) then
				name, icon = ACTION_SWING or "Melee", AUTO_ATTACK_ICON;
			elseif ( hit.event == "ENVIRONMENTAL_DAMAGE" ) then
				name = _G["ACTION_ENVIRONMENTAL_DAMAGE_"..(hit.environmentalType or "")] or "Environment";
				icon = "Interface\\Icons\\Ability_Rogue_FeignDeath";
			else
				local spellName, _, spellIcon = GetSpellInfo(hit.spellId or 0);
				name, icon = spellName or hit.spellName or UNKNOWN, spellIcon or UNKNOWN_ICON;
			end
			line.icon:SetTexture(icon);
			local amount = "-"..ShortNumber(hit.amount);
			if ( (hit.overkill or 0) > 0 ) then
				amount = amount..format(" (%s overkill)", ShortNumber(hit.overkill));
			end
			line.amount:SetText(amount);
			if ( hit.sourceName and hit.event ~= "ENVIRONMENTAL_DAMAGE" ) then
				line.what:SetText(format("%s - %s", name, hit.sourceName));
			else
				line.what:SetText(name);
			end
			if ( maxHealth and maxHealth > 0 ) then
				line.health:SetText(format("%d%%", Round(Clamp((hit.currentHP or 0) / maxHealth, 0, 1) * 100)));
			else
				line.health:SetText("");
			end
			line:Show();
		else
			line:Hide();
		end
	end
	SetShown(recap.empty, count == 0);
	recap:Show();
end

-- ====================================================================
-- session windows
-- ====================================================================

local SaveWindow;        -- defined with the saved variable, below

-- a made-up fight to look at while the meter is being placed
local function EditModeSession()
	local sample = {
		{ "DEATHKNIGHT", 100 }, { "MAGE", 100 }, { "WARLOCK", 80 }, { "HUNTER", 80 },
		{ "ROGUE", 70 }, { "SHAMAN", 70 }, { "PALADIN", 50 },
	};
	local sources = {};
	for index, entry in ipairs(sample) do
		sources[index] = {
			name = LOCALIZED_CLASS_NAMES_MALE and LOCALIZED_CLASS_NAMES_MALE[entry[1]] or entry[1],
			classFilename = entry[1], totalAmount = entry[2],
			sourceDisplayType = Enum.DamageMeterSourceDisplayType.Ally,
		};
	end
	return { combatSources = sources, maxAmount = 100 };
end

local function WindowSession(window)
	if ( window.editing ) then
		return EditModeSession();
	end
	if ( window.sessionType ) then
		return C_DamageMeter.GetCombatSessionFromType(window.sessionType, window.damageMeterType);
	elseif ( window.sessionID ) then
		return C_DamageMeter.GetCombatSessionFromID(window.sessionID, window.damageMeterType);
	end
	return nil;
end

local function SetTimer(window, seconds)
	if ( seconds and seconds ~= 0 ) then
		window.timer:SetText(format("[%s] ", Clock(seconds)));
	else
		window.timer:SetText("");
	end
end

-- An earlier fight shows how long it was. Overall and the current fight only count while the
-- player is fighting.
local function UpdateTimer(window, session)
	window.ticking = false;
	if ( not window.sessionType and window.sessionID ) then
		session = session or WindowSession(window);
		SetTimer(window, session and session.durationSeconds);
	elseif ( UnitAffectingCombat("player") and not window.editing ) then
		session = session or WindowSession(window);
		SetTimer(window, session and session.durationSeconds);
		window.ticking = true;
	else
		SetTimer(window, nil);
	end
end

-- The player's own row, held at the top or bottom edge while the real one is out of sight.
local function UpdatePinnedRow(window)
	local list = window.list;
	local pinned = window.pinned;
	local index = window.playerIndex;
	if ( not index or not list.data[index] ) then
		pinned:Hide();
		return;
	end
	local extent = list:RowExtent();
	local top = (index - 1) * extent;
	local view = list.scroll:GetHeight() or 0;
	local above = top + RowHeight(list.look) <= list.offset;
	local below = top >= list.offset + view;
	if ( not above and not below ) then
		pinned:Hide();
		return;
	end
	StyleRow(pinned, list.look, list.hideIcons);
	FillRow(pinned, list.data[index], list.look);
	pinned:EnableMouse(not window.nonInteractive);
	pinned:ClearAllPoints();
	if ( above ) then
		pinned:SetPoint("TOPLEFT", list.scroll, "TOPLEFT", 0, 4);
		pinned:SetPoint("TOPRIGHT", list.scroll, "TOPRIGHT", 0, 4);
	else
		pinned:SetPoint("BOTTOMLEFT", list.scroll, "BOTTOMLEFT", 0, -4);
		pinned:SetPoint("BOTTOMRIGHT", list.scroll, "BOTTOMRIGHT", 0, -4);
	end
	pinned:Show();
end

local function RefreshWindow(window, keepScroll)
	if ( not window:IsShown() ) then
		return;
	end
	local session = WindowSession(window);
	local sources = session and session.combatSources or {};
	local damageMeterType = window.damageMeterType;
	local breakdown = window.breakdown;
	local refreshBreakdown = false;

	window.playerIndex = nil;
	for index, source in ipairs(sources) do
		source.index = index;
		source.listMax = session.maxAmount;
		source.listTotal = session.totalAmount;
		source.perSecondFirst = PER_SECOND_FIRST[damageMeterType];
		source.noPerSecond = NO_PER_SECOND[damageMeterType];
		if ( source.isLocalPlayer and PINS_PLAYER[damageMeterType] ) then
			window.playerIndex = index;
		end
		if ( breakdown:IsShown() and ((breakdown.sourceGUID and breakdown.sourceGUID == source.sourceGUID)
				or (breakdown.sourceCreatureID and breakdown.sourceCreatureID == source.sourceCreatureID)) ) then
			-- per-second numbers move with the clock even when the total stands still
			refreshBreakdown = source.totalAmount ~= breakdown.totalAmount or PER_SECOND_FIRST[damageMeterType];
			breakdown.totalAmount = source.totalAmount;
		end
	end

	local list = window.list;
	list.look = look;
	list.hideIcons = NO_ICONS[damageMeterType];
	list.clickThrough = window.nonInteractive;
	list:SetData(sources, keepScroll);
	UpdatePinnedRow(window);
	if ( refreshBreakdown ) then
		RefreshBreakdown(breakdown, true);
	end

	if ( damageMeterType == Type.AvoidableDamageTaken and #sources == 0 and not window.editing ) then
		window.notice:SetText(TEXT.NO_AVOIDABLE);
	else
		window.notice:SetText("");
	end
	UpdateTimer(window, session);
end

local function ShowBreakdown(window, source, sticky)
	if ( IsDeath(source) ) then
		OpenDeathRecapUI(source.deathRecapID);
		return;
	end
	local breakdown = window.breakdown;
	breakdown.sourceGUID = source.sourceGUID;
	breakdown.sourceCreatureID = source.sourceCreatureID;
	breakdown.totalAmount = source.totalAmount;
	breakdown.classFilename = source.classFilename;
	breakdown.perSecondFirst = source.perSecondFirst;
	breakdown.sticky = sticky;
	breakdown.fresh = true;
	SetShown(breakdown.close, sticky);
	AnchorBreakdown(breakdown);
	breakdown:Show();
	RefreshBreakdown(breakdown, false);
end

local function IsPrimary(window)
	return window.index == PRIMARY;
end

local function CanMove(window)
	return not IsPrimary(window) and not window.locked;
end

local function SetWindowType(window, damageMeterType)
	window.damageMeterType = damageMeterType;
	window.typeName:SetText(TYPE_NAMES[damageMeterType] or "?");
	window.typeButton:SetWidth(window.typeName:GetStringWidth() + 18);
	window.breakdown:Hide();
	RefreshWindow(window, false);
end

local function SetWindowSession(window, sessionType, sessionID)
	window.sessionType = sessionType;
	window.sessionID = sessionID;
	local short = sessionType and (SESSION_SHORT[sessionType] or "?") or tostring(sessionID or "?");
	window.sessionName:SetText(short);
	window.sessionButton:SetWidth(#short > 1 and 32 or 18);
	if ( window.breakdown:IsShown() ) then
		RefreshBreakdown(window.breakdown, true);
	end
	RefreshWindow(window, false);
end

local function SetWindowMinimized(window, minimized)
	window.minimized = minimized and true or false;
	if ( window.minimized ) then
		SetArt(window.minimize:GetNormalTexture(), "Expand", "Interface\\Buttons\\UI-PlusButton-Up");
		SetArt(window.minimize:GetPushedTexture(), "ExpandDown", "Interface\\Buttons\\UI-PlusButton-Down");
	else
		SetArt(window.minimize:GetNormalTexture(), "Collapse", "Interface\\Buttons\\UI-MinusButton-Up");
		SetArt(window.minimize:GetPushedTexture(), "CollapseDown", "Interface\\Buttons\\UI-MinusButton-Down");
	end
	SetShown(window.body, not window.minimized);
	if ( window.minimized ) then
		window.breakdown:Hide();
	end
end

local function SetWindowNonInteractive(window, nonInteractive)
	window.nonInteractive = nonInteractive and true or false;
	local on = not window.nonInteractive;
	window:EnableMouse(on);
	window.sessionButton:EnableMouse(on);
	window.typeButton:EnableMouse(on);
	window.grip:EnableMouse(on);
	window.list.clickThrough = window.nonInteractive;
	for _, row in ipairs(window.list.rows) do
		row:EnableMouse(on);
	end
	window.pinned:EnableMouse(on);
end

-- ---- the three header menus ----------------------------------------

local function TypeMenu(window, level, value)
	if ( level == 1 ) then
		for index, category in ipairs(CATEGORIES) do
			MenuButton(1, category.name, nil, { hasArrow = true, value = index, keepShownOnClick = true });
		end
		return;
	end
	local category = CATEGORIES[value];
	for _, damageMeterType in ipairs(category and category.types or {}) do
		MenuButton(2, TYPE_NAMES[damageMeterType], function()
			windowData[window.index].damageMeterType = damageMeterType;
			SetWindowType(window, damageMeterType);
			SaveWindow(window.index);
			CloseDropDownMenus();
		end, { notCheckable = false, checked = window.damageMeterType == damageMeterType });
	end
end

local function PickSession(window, sessionType, sessionID)
	local data = windowData[window.index];
	data.sessionType, data.sessionID = sessionType, sessionID;
	SetWindowSession(window, sessionType, sessionID);
	SaveWindow(window.index);
end

local function SessionMenu(window, level)
	if ( level ~= 1 ) then
		return;
	end
	for _, session in ipairs(C_DamageMeter.GetAvailableCombatSessions()) do
		local name = session.name;
		if ( not name or name == "" ) then
			name = format(TEXT.COMBAT, session.sessionID);
		end
		if ( session.durationSeconds ) then
			name = format("%s [%s]", name, Clock(session.durationSeconds));
		end
		local sessionID = session.sessionID;
		MenuButton(1, name, function()
			PickSession(window, nil, sessionID);
		end, { notCheckable = false, checked = not window.sessionType and window.sessionID == sessionID });
	end
	MenuGap(1);
	MenuButton(1, TEXT.CURRENT, function()
		PickSession(window, Session.Current, nil);
	end, { notCheckable = false, checked = window.sessionType == Session.Current });
	MenuButton(1, TEXT.OVERALL, function()
		PickSession(window, Session.Overall, nil);
	end, { notCheckable = false, checked = window.sessionType == Session.Overall });
end

local SettingsMenu;      -- needs the manager's functions, below

-- ---- building a window ----------------------------------------------

local function HeaderButton(window, width, height)
	local button = CreateFrame("Button", nil, window.header);
	button:SetWidth(width);
	button:SetHeight(height);
	return button;
end

local function CreateWindow(index)
	local window = CreateFrame("Frame", "DamageMeterSessionWindow"..index, Meter);
	-- no size here: SetupWindow gives one, and the first window must have none of its own or
	-- GetWidth and GetHeight answer with it instead of the meter's
	window.index = index;
	window:SetFrameLevel(Meter:GetFrameLevel() + index * 10);
	window:EnableMouse(true);
	window:SetClampedToScreen(true);
	window:RegisterForDrag("LeftButton");

	-- everything but the header: put away when the window is minimized
	local body = CreateFrame("Frame", nil, window);
	body:SetAllPoints(window);
	window.body = body;
	window.background = Solid(body, "BACKGROUND", 0, 0, 0, 1);
	window.background:SetAllPoints(body);

	local header = CreateFrame("Frame", nil, window);
	header:SetPoint("TOPLEFT", window, "TOPLEFT", 0, 0);
	header:SetPoint("TOPRIGHT", window, "TOPRIGHT", 0, 0);
	header:SetHeight(HEADER_HEIGHT);
	header:SetFrameLevel(window:GetFrameLevel() + 2);
	window.header = header;
	local strip = Solid(header, "BACKGROUND", 1, 1, 1, 1);
	strip:SetPoint("TOPLEFT", header, "TOPLEFT", 0, -3);
	strip:SetPoint("BOTTOMRIGHT", header, "BOTTOMRIGHT", 0, 4);
	strip:SetGradientAlpha("VERTICAL", 0.05, 0.05, 0.06, 0.85, 0.2, 0.2, 0.23, 0.85);
	local underline = Solid(header, "BORDER", 0.62, 0.56, 0.42, 0.6);
	underline:SetPoint("TOPLEFT", strip, "BOTTOMLEFT", 0, 0);
	underline:SetPoint("TOPRIGHT", strip, "BOTTOMRIGHT", 0, 0);
	underline:SetHeight(1);

	window.timer = header:CreateFontString(nil, "OVERLAY", "GameFontNormal");
	window.timer:SetPoint("TOPLEFT", header, "TOPLEFT", 5, -9);
	window.timer:SetHeight(14);   -- the type name hangs on it: no jump when the text comes and goes
	window.timer:SetText("");

	-- the kind of number listed: click for the menu
	local typeButton = HeaderButton(window, 100, 20);
	typeButton:SetPoint("LEFT", window.timer, "RIGHT", 0, 0);
	window.typeName = typeButton:CreateFontString(nil, "OVERLAY", "GameFontNormal");
	window.typeName:SetPoint("LEFT", typeButton, "LEFT", 0, 0);
	local typeArrow = typeButton:CreateTexture(nil, "ARTWORK");
	typeArrow:SetWidth(12);
	typeArrow:SetHeight(12);
	typeArrow:SetPoint("LEFT", window.typeName, "RIGHT", 3, -1);
	SetArt(typeArrow, "Arrow", "Interface\\ChatFrame\\UI-ChatIcon-ScrollDown-Up", 0.2, 0.8, 0.2, 0.8);
	typeButton:SetScript("OnClick", function(self)
		ToggleMenu(self, function(level, value) TypeMenu(window, level, value); end);
	end);
	typeButton:SetScript("OnEnter", function() window.typeName:SetTextColor(1, 1, 1); end);
	typeButton:SetScript("OnLeave", function() window.typeName:SetTextColor(1, 0.82, 0); end);
	window.typeButton = typeButton;

	local minimize = HeaderButton(window, 18, 19);
	minimize:SetPoint("TOPRIGHT", header, "TOPRIGHT", -3, -6);
	minimize:SetNormalTexture("Interface\\Buttons\\UI-MinusButton-Up");
	minimize:SetPushedTexture("Interface\\Buttons\\UI-MinusButton-Down");
	minimize:SetHighlightTexture("Interface\\Buttons\\UI-PlusButton-Hilight", "ADD");
	window.minimize = minimize;

	local cog = HeaderButton(window, 20, 20);
	cog:SetPoint("RIGHT", minimize, "LEFT", -4, 0);
	cog:SetNormalTexture("Interface\\Icons\\INV_Misc_Gear_01");
	cog:SetPushedTexture("Interface\\Icons\\INV_Misc_Gear_01");
	cog:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD");
	SetArt(cog:GetNormalTexture(), "Gear", "Interface\\Icons\\INV_Misc_Gear_01", 0.08, 0.92, 0.08, 0.92);
	SetArt(cog:GetPushedTexture(), "GearDown", "Interface\\Icons\\INV_Misc_Gear_01", 0.04, 0.88, 0.12, 0.96);
	if ( SetArt(cog:GetHighlightTexture(), "GearHover", "Interface\\Buttons\\ButtonHilight-Square") ) then
		cog:GetHighlightTexture():SetBlendMode("ADD");
	end
	cog:SetScript("OnClick", function(self)
		ToggleMenu(self, function(level) SettingsMenu(window, level); end);
	end);
	window.cog = cog;

	-- which fight: C, O or a fight's number
	local sessionButton = HeaderButton(window, 18, 18);
	sessionButton:SetPoint("RIGHT", cog, "LEFT", -4, 0);
	local box = Solid(sessionButton, "BACKGROUND", 0, 0, 0, 0.6);
	box:SetAllPoints(sessionButton);
	local boxRim = Outline(sessionButton, "BORDER");
	PlaceOutline(boxRim, sessionButton, 0, 0, 0, 0);
	for _, line in ipairs(boxRim) do
		line:SetVertexColor(0.62, 0.56, 0.42, 0.9);
	end
	window.sessionName = sessionButton:CreateFontString(nil, "OVERLAY", "GameFontHighlightSmall");
	window.sessionName:SetPoint("CENTER", sessionButton, "CENTER", 0, 0);
	sessionButton:SetScript("OnClick", function(self)
		ToggleMenu(self, function(level) SessionMenu(window, level); end);
	end);
	sessionButton:SetScript("OnEnter", function() box:SetVertexColor(0.25, 0.25, 0.25, 0.8); end);
	sessionButton:SetScript("OnLeave", function() box:SetVertexColor(0, 0, 0, 0.6); end);
	window.sessionButton = sessionButton;

	-- the list
	window.notice = body:CreateFontString(nil, "OVERLAY", "GameFontDisableSmall");
	window.notice:SetPoint("TOPLEFT", header, "BOTTOMLEFT", 12, -8);
	window.notice:SetPoint("RIGHT", window, "RIGHT", -12, 0);
	window.notice:SetJustifyH("CENTER");

	local list = CreateList(body, 15);
	list.scroll:SetPoint("TOPLEFT", header, "BOTTOMLEFT", 5, -2);
	list.scroll:SetPoint("BOTTOMRIGHT", window, "BOTTOMRIGHT", -1, 6);
	list.OnBarShown = function(shown)
		list.scroll:SetPoint("BOTTOMRIGHT", window, "BOTTOMRIGHT", shown and -16 or -1, 6);
	end;
	list.OnScroll = function()
		UpdatePinnedRow(window);
	end;
	local function RowClicked(row)
		if ( row.data and not window.editing ) then
			ShowBreakdown(window, row.data, IsShiftKeyDown());
		end
	end
	list.OnRowCreated = function(row)
		row:SetScript("OnClick", RowClicked);
	end;
	window.list = list;

	local pinnedHolder = CreateFrame("Frame", nil, body);
	pinnedHolder:SetAllPoints(list.scroll);
	pinnedHolder:SetFrameLevel(list.scroll:GetFrameLevel() + 5);
	window.pinned = CreateRow(pinnedHolder);
	window.pinned:SetScript("OnClick", RowClicked);
	window.pinned:Hide();

	local grip = CreateFrame("Button", nil, body);
	grip:SetWidth(18);
	grip:SetHeight(18);
	grip:SetPoint("BOTTOMRIGHT", window, "BOTTOMRIGHT", 2, -2);
	grip:SetFrameLevel(list.scroll:GetFrameLevel() + 8);
	grip:SetNormalTexture("Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Up");
	grip:SetHighlightTexture("Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Highlight");
	grip:SetPushedTexture("Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Down");
	SetArt(grip:GetNormalTexture(), "Grip", "Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Up");
	SetArt(grip:GetHighlightTexture(), "GripHover", "Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Highlight");
	SetArt(grip:GetPushedTexture(), "GripDown", "Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Down");
	grip:SetAlpha(0);
	grip:SetScript("OnMouseDown", function(_, button)
		if ( button == "LeftButton" and CanMove(window) ) then
			window.sizing = true;
			window:StartSizing("BOTTOMRIGHT");
		end
	end);
	grip:SetScript("OnMouseUp", function()
		if ( window.sizing ) then
			window.sizing = nil;
			window:StopMovingOrSizing();
			SaveWindow(window.index);
		end
	end);
	window.grip = grip;

	window.breakdown = CreateBreakdown(window);

	minimize:SetScript("OnClick", function()
		windowData[index].minimized = not window.minimized;
		SetWindowMinimized(window, not window.minimized);
		SaveWindow(index);
	end);

	window:SetScript("OnDragStart", function(self)
		if ( CanMove(self) ) then
			self:StartMoving();
			self.moving = true;
		end
	end);
	window:SetScript("OnDragStop", function(self)
		if ( self.moving ) then
			self.moving = nil;
			self:StopMovingOrSizing();
			SaveWindow(index);
		end
	end);
	window:SetScript("OnShow", function(self)
		self:RegisterEvent("DAMAGE_METER_COMBAT_SESSION_UPDATED");
		self:RegisterEvent("DAMAGE_METER_CURRENT_SESSION_UPDATED");
		self:RegisterEvent("DAMAGE_METER_RESET");
		RefreshWindow(self, false);
	end);
	window:SetScript("OnHide", function(self)
		self:UnregisterAllEvents();
		self.breakdown:Hide();
		if ( self.moving or self.sizing ) then
			self.moving, self.sizing = nil, nil;
			self:StopMovingOrSizing();
		end
	end);
	window:SetScript("OnEvent", function(self, event, damageMeterType, sessionID)
		if ( event == "DAMAGE_METER_COMBAT_SESSION_UPDATED" ) then
			-- session 0 speaks to the windows on Overall and on the current fight
			if ( self.damageMeterType == damageMeterType
					and (self.sessionID == sessionID or (sessionID == 0 and self.sessionType ~= nil)) ) then
				RefreshWindow(self, true);
			end
		elseif ( event == "DAMAGE_METER_RESET" ) then
			RefreshWindow(self, false);
		elseif ( self.sessionType == Session.Current ) then
			RefreshWindow(self, false);
		end
	end);

	local tick = 0;
	window:SetScript("OnUpdate", function(self, elapsed)
		local over = MouseIsOver(self) or self.sizing;
		Fade(self.list.slider, over);
		Fade(self.grip, over and CanMove(self) and not self.nonInteractive);
		StepFade(self.list.slider, elapsed);
		StepFade(self.grip, elapsed);
		if ( self.ticking ) then
			tick = tick + elapsed;
			if ( tick >= 0.1 ) then
				tick = 0;
				SetTimer(self, C_DamageMeter.GetSessionDurationSeconds(self.sessionType));
			end
		end
	end);
	-- hidden until it is set up, so that showing it runs OnShow
	window:Hide();
	return window;
end

-- ====================================================================
-- the meter: owns the windows and the saved state
-- ====================================================================

local function SavedList()
	if ( type(DamageMeterPerCharacterSettings) ~= "table" ) then
		DamageMeterPerCharacterSettings = {};
	end
	if ( type(DamageMeterPerCharacterSettings.windowDataList) ~= "table" ) then
		DamageMeterPerCharacterSettings.windowDataList = {};
	end
	return DamageMeterPerCharacterSettings.windowDataList;
end

-- Which fight a window was on is not saved: fight numbers mean nothing next time.
SaveWindow = function(index)
	local data = windowData[index];
	if ( not data ) then
		return;
	end
	local list = SavedList();
	local saved = list[index] or {};
	list[index] = saved;
	local window = windows[index];
	saved.damageMeterType = data.damageMeterType;
	saved.sessionType = data.sessionType;
	saved.shown = window ~= nil and window.wanted == true;
	saved.locked = data.locked;
	saved.nonInteractive = data.nonInteractive;
	saved.minimized = data.minimized;
	if ( window and index ~= PRIMARY and window:GetLeft() ) then
		-- where the hand-placed windows are, in UIParent's units
		local scale = window:GetEffectiveScale() / UIParent:GetEffectiveScale();
		saved.left = window:GetLeft() * scale;
		saved.top = window:GetTop() * scale - UIParent:GetTop();
		saved.width = window:GetWidth();
		saved.height = window:GetHeight();
	end
end

local function ApplyLookTo(window)
	window:SetAlpha(look.windowAlpha or 1);
	window.background:SetAlpha(look.backgroundAlpha);
	window.list.look = look;
	if ( window:IsShown() ) then
		RefreshWindow(window, true);
		if ( window.breakdown:IsShown() ) then
			RefreshBreakdown(window.breakdown, true);
		end
	end
end

local function SetupWindow(index)
	local data = windowData[index];
	local window = windows[index];
	if ( not window ) then
		window = CreateWindow(index);
		windows[index] = window;
	end
	window.wanted = true;

	window:ClearAllPoints();
	if ( index == PRIMARY ) then
		-- the first window is the meter itself: Edit Mode places and sizes it
		window:SetAllPoints(Meter);
	else
		window:SetMovable(true);
		window:SetResizable(true);
		window:SetMinResize(SECONDARY_MIN_WIDTH, SECONDARY_MIN_HEIGHT);
		window:SetMaxResize(SECONDARY_MAX_WIDTH, SECONDARY_MAX_HEIGHT);
		local saved = SavedList()[index];
		local scale = window:GetEffectiveScale() / UIParent:GetEffectiveScale();
		if ( saved and saved.left and saved.top ) then
			window:SetWidth(Clamp(saved.width or DEFAULT_WIDTH, SECONDARY_MIN_WIDTH, SECONDARY_MAX_WIDTH));
			window:SetHeight(Clamp(saved.height or 200, SECONDARY_MIN_HEIGHT, SECONDARY_MAX_HEIGHT));
			window:SetPoint("TOPLEFT", UIParent, "TOPLEFT", saved.left / scale, saved.top / scale);
		else
			-- new windows step down and right so they do not hide each other
			window:SetWidth(DEFAULT_WIDTH);
			window:SetHeight(200);
			window:SetPoint("TOPLEFT", Meter, "TOPLEFT", (index - PRIMARY) * 40, (index - PRIMARY) * -40);
		end
	end

	window.locked = data.locked and true or false;
	SetWindowNonInteractive(window, data.nonInteractive);
	SetWindowMinimized(window, data.minimized);
	window.damageMeterType = data.damageMeterType;
	window.sessionType, window.sessionID = data.sessionType, data.sessionID;
	ApplyLookTo(window);
	window:Show();
	SetWindowType(window, data.damageMeterType);
	SetWindowSession(window, data.sessionType, data.sessionID);
end

local function ShownWindowCount()
	local count = 0;
	for index = 1, MAX_WINDOWS do
		if ( windows[index] and windows[index].wanted ) then
			count = count + 1;
		end
	end
	return count;
end

local function NewWindow()
	if ( ShownWindowCount() >= MAX_WINDOWS ) then
		return;
	end
	for index = 1, MAX_WINDOWS do
		if ( index ~= PRIMARY and not (windows[index] and windows[index].wanted) ) then
			if ( not windowData[index] ) then
				windowData[index] = { damageMeterType = Type.DamageDone, sessionType = Session.Overall };
			end
			SetupWindow(index);
			SaveWindow(index);
			return windows[index];
		end
	end
end

local function DeleteWindow(window)
	if ( IsPrimary(window) ) then
		return;
	end
	window.wanted = false;
	window:Hide();
	SaveWindow(window.index);
end

local function LoadWindows()
	local saved = SavedList();
	for index = 1, MAX_WINDOWS do
		local entry = saved[index];
		if ( type(entry) == "table" and type(entry.damageMeterType) == "number" and TYPE_NAMES[entry.damageMeterType]
				and (entry.sessionType == nil or entry.sessionType == Session.Overall or entry.sessionType == Session.Current) ) then
			windowData[index] = {
				damageMeterType = entry.damageMeterType,
				sessionType = entry.sessionType or Session.Overall,
				locked = entry.locked, nonInteractive = entry.nonInteractive, minimized = entry.minimized,
			};
			if ( entry.shown or index == PRIMARY ) then
				SetupWindow(index);
			end
		end
	end
	if ( not windows[PRIMARY] ) then
		-- the first window always exists
		windowData[PRIMARY] = { damageMeterType = Type.DamageDone, sessionType = Session.Overall };
		SetupWindow(PRIMARY);
		SaveWindow(PRIMARY);
	end
end

local function ShouldShow()
	if ( editing ) then
		return enabled;
	end
	if ( not enabled or not C_DamageMeter.IsDamageMeterAvailable() ) then
		return false;
	end
	if ( visibility == Enum.DamageMeterVisibility.InCombat ) then
		return UnitAffectingCombat("player") and true or false;
	elseif ( visibility == Enum.DamageMeterVisibility.Hidden ) then
		return false;
	elseif ( visibility == Enum.DamageMeterVisibility.InGroup ) then
		return GetNumRaidMembers() > 0 or GetNumPartyMembers() > 0;
	end
	return true;
end

local function UpdateShown()
	if ( not Meter.loaded ) then
		return;
	end
	SetShown(Meter, ShouldShow());
	for index = 1, MAX_WINDOWS do
		local window = windows[index];
		if ( window and window:IsShown() ) then
			UpdateTimer(window);
		end
	end
end

local function OpenOptions()
	local page = DamageMeterOptionsPanel;
	if ( not page ) then
		return;
	end
	InterfaceOptionsFrame_OpenToCategory(page);
	if ( InterfaceOptionsFramePanelContainer.displayedPanel ~= page ) then
		-- the first call only opened the Centurion group the page is folded into
		InterfaceOptionsFrame_OpenToCategory(page);
	end
end

SettingsMenu = function(window, level)
	if ( level ~= 1 ) then
		return;
	end
	local index = window.index;
	local data = windowData[index];
	MenuButton(1, TEXT.SETTINGS, OpenOptions);
	MenuButton(1, TEXT.EDIT_MODE, function()
		if ( InterfaceOptionsFrame:IsShown() ) then
			HideUIPanel(InterfaceOptionsFrame);
		end
		if ( CenturionEditMode_Open ) then
			CenturionEditMode_Open();
		end
	end);
	MenuGap(1);
	if ( not IsPrimary(window) ) then
		MenuButton(1, window.locked and TEXT.UNLOCK or TEXT.LOCK, function()
			data.locked = not window.locked;
			window.locked = data.locked;
			SaveWindow(index);
		end);
	end
	MenuButton(1, window.nonInteractive and TEXT.CLICKABLE or TEXT.CLICK_THROUGH, function()
		data.nonInteractive = not window.nonInteractive;
		SetWindowNonInteractive(window, data.nonInteractive);
		SaveWindow(index);
	end);
	MenuButton(1, TEXT.RESET, function()
		C_DamageMeter.ResetAllCombatSessions();
	end);
	MenuButton(1, TEXT.DELETE, function()
		DeleteWindow(window);
	end, { disabled = IsPrimary(window) });
	MenuGap(1);
	MenuButton(1, TEXT.NEW, NewWindow, { disabled = ShownWindowCount() >= MAX_WINDOWS });
end

Meter = CreateFrame("Frame", "DamageMeter", UIParent);
Meter:SetWidth(DEFAULT_WIDTH);
Meter:SetHeight(DEFAULT_HEIGHT);
Meter:SetFrameStrata("MEDIUM");
Meter:SetClampedToScreen(true);
Meter:Hide();

-- Forever's unmoved meter sits in the top left corner of the screen, where this HUD has its
-- player frame: ours starts above the right end of the action bars.
local function PlaceHome()
	Meter:ClearAllPoints();
	Meter:SetPoint("BOTTOMRIGHT", UIParent, "BOTTOMRIGHT", -100, 110);
end
PlaceHome();

local VISIBILITY = {
	always = Enum.DamageMeterVisibility.Always,
	combat = Enum.DamageMeterVisibility.InCombat,
	hidden = Enum.DamageMeterVisibility.Hidden,
	group = Enum.DamageMeterVisibility.InGroup,
};
local STYLES = {
	default = Enum.DamageMeterStyle.Default,
	bordered = Enum.DamageMeterStyle.Bordered,
	thin = Enum.DamageMeterStyle.Thin,
};
local NUMBERS = {
	minimal = Enum.DamageMeterNumbers.Minimal,
	compact = Enum.DamageMeterNumbers.Compact,
	complete = Enum.DamageMeterNumbers.Complete,
};

-- data is the meter's saved Edit Mode settings, or nil for the defaults
local function ApplySettings(data)
	data = data or {};
	look.style = STYLES[data.meterStyle or "default"] or DEFAULT_LOOK.style;
	look.numbers = NUMBERS[data.numbers or "compact"] or DEFAULT_LOOK.numbers;
	look.barHeight = Clamp(data.barHeight or DEFAULT_LOOK.barHeight, 15, 40);
	look.spacing = Clamp(data.padding or DEFAULT_LOOK.spacing, 2, 10);
	look.textScale = Clamp(data.textSize or 100, 50, 150) / 100;
	look.showIcons = data.showIcon ~= false;
	look.classColor = data.classColor ~= false;
	look.backgroundAlpha = Clamp(data.background or 50, 0, 100) / 100;
	look.windowAlpha = Clamp(data.opacity or 100, 50, 100) / 100;
	visibility = VISIBILITY[data.visibility or "always"] or Enum.DamageMeterVisibility.Always;

	Meter:SetWidth(Clamp(data.width or DEFAULT_WIDTH, 200, 600));
	Meter:SetHeight(Clamp(data.height or DEFAULT_HEIGHT, 120, 400));
	for index = 1, MAX_WINDOWS do
		if ( windows[index] ) then
			ApplyLookTo(windows[index]);
		end
	end
	UpdateShown();
end

local function SetEditing(on)
	editing = on and true or false;
	for index = 1, MAX_WINDOWS do
		local window = windows[index];
		if ( window ) then
			window.editing = editing and enabled;
			if ( window.editing ) then
				-- a minimized window has nothing to place: open it for the visit
				window.reminimize = window.minimized;
				SetWindowMinimized(window, false);
				window.breakdown:Hide();
			elseif ( window.reminimize ) then
				window.reminimize = nil;
				SetWindowMinimized(window, true);
			end
		end
	end
	UpdateShown();
	for index = 1, MAX_WINDOWS do
		if ( windows[index] ) then
			RefreshWindow(windows[index], true);
		end
	end
	if ( Meter.editGrip ) then
		SetShown(Meter.editGrip, editing and enabled);
	end
end

local function OnEnabledChanged()
	UpdateShown();
	if ( CenturionEditMode_Refresh ) then
		CenturionEditMode_Refresh(SYSTEM_KEY);
	end
end

-- the box in Options is clicked: answer at once
function CenturionDamageMeter_Refresh()
	local on = ReadCVar("damageMeterEnabled");
	if ( on ~= enabled ) then
		enabled = on;
		OnEnabledChanged();
	end
end

-- damageMeterEnabled has no change event here
local cvarElapsed = 0;
local watcher = CreateFrame("Frame");
watcher:SetScript("OnUpdate", function(_, elapsed)
	cvarElapsed = cvarElapsed + elapsed;
	if ( cvarElapsed >= 0.25 ) then
		cvarElapsed = 0;
		CenturionDamageMeter_Refresh();
	end
end);

-- ---- options page ---------------------------------------------------

local function OptionCheck(page, name, cvar, label, tip, anchor, y, onChange)
	local check = CreateFrame("CheckButton", name, page, "InterfaceOptionsCheckButtonTemplate");
	check:SetPoint("TOPLEFT", anchor, "BOTTOMLEFT", 0, y);
	_G[name.."Text"]:SetText(label);
	check.tooltipText = tip;
	check:SetScript("OnClick", function(self)
		local on = self:GetChecked() and "1" or "0";
		SetCVar(cvar, on);
		PlaySound(on == "1" and "igMainMenuOptionCheckBoxOn" or "igMainMenuOptionCheckBoxOff");
		if ( onChange ) then
			onChange();
		end
	end);
	page:HookScript("OnShow", function()
		check:SetChecked(ReadCVar(cvar));
	end);
	return check;
end

local function CreateOptions()
	local page = CreateFrame("Frame", "DamageMeterOptionsPanel", UIParent);
	page.name = "Damage Meter";
	if ( CenturionOptionsPanel ) then
		page.parent = CenturionOptionsPanel.name;
	end
	page:Hide();
	local title = page:CreateFontString(nil, "ARTWORK", "GameFontNormalLarge");
	title:SetPoint("TOPLEFT", 16, -16);
	title:SetText(page.name);
	local enable = OptionCheck(page, "DamageMeterEnableCheck", "damageMeterEnabled", TEXT.ENABLE, TEXT.ENABLE_TIP,
		title, -9, CenturionDamageMeter_Refresh);
	OptionCheck(page, "DamageMeterAutoResetCheck", "damageMeterResetOnNewInstance", TEXT.AUTO_RESET,
		TEXT.AUTO_RESET_TIP, enable, -2);
	InterfaceOptions_AddCategory(page);
end

-- ---- Edit Mode (CenturionEditMode.lua loads after this file) -------

-- Forever's settings, ranges and defaults for the meter
local SETTINGS = {
	{ type = "choice", key = "meterStyle", label = "Style", default = "default",
		choices = { { "default", "Default" }, { "bordered", "Bordered" }, { "thin", "Thin" } } },
	{ type = "choice", key = "numbers", label = "Numbers", default = "compact",
		choices = { { "minimal", "Minimal" }, { "compact", "Compact" }, { "complete", "Complete" } } },
	{ type = "slider", key = "width", label = "Frame Width", min = 200, max = 600, step = 1,
		default = DEFAULT_WIDTH, format = "%d" },
	{ type = "slider", key = "height", label = "Frame Height", min = 120, max = 400, step = 1,
		default = DEFAULT_HEIGHT, format = "%d" },
	{ type = "slider", key = "barHeight", label = "Bar Height", min = 15, max = 40, step = 1,
		default = DEFAULT_LOOK.barHeight, format = "%d" },
	{ type = "slider", key = "padding", label = "Padding", min = 2, max = 10, step = 1,
		default = DEFAULT_LOOK.spacing, format = "%d" },
	{ type = "slider", key = "opacity", label = "Transparency", min = 50, max = 100, step = 1, default = 100,
		format = "%d%%" },
	{ type = "slider", key = "background", label = "Background", min = 0, max = 100, step = 1, default = 50,
		format = "%d%%" },
	{ type = "slider", key = "textSize", label = "Text Size", min = 50, max = 150, step = 10, default = 100,
		format = "%d%%" },
	{ type = "choice", key = "visibility", label = "Visibility", default = "always",
		choices = { { "always", "Always Visible" }, { "combat", "In Combat" }, { "hidden", "Hidden" },
			{ "group", "In Group" } } },
	-- there are no specializations here: the icon is the class's
	{ type = "check", key = "showIcon", label = "Show Class Icon", default = true },
	{ type = "check", key = "classColor", label = "Show Class Color", default = true },
};

-- The corner handle that sizes the meter while Edit Mode is open.
local function CreateEditGrip()
	local grip = CreateFrame("Button", nil, UIParent);
	grip:SetWidth(24);
	grip:SetHeight(24);
	grip:SetPoint("BOTTOMRIGHT", Meter, "BOTTOMRIGHT", 6, -6);
	grip:SetFrameStrata("HIGH");
	grip:SetFrameLevel(100);
	grip:SetNormalTexture("Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Up");
	grip:SetHighlightTexture("Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Highlight");
	grip:SetPushedTexture("Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Down");
	SetArt(grip:GetNormalTexture(), "Grip", "Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Up");
	SetArt(grip:GetHighlightTexture(), "GripHover", "Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Highlight");
	SetArt(grip:GetPushedTexture(), "GripDown", "Interface\\ChatFrame\\UI-ChatIM-SizeGrabber-Down");
	grip:Hide();

	local startX, startY, startWidth, startHeight;
	local function Drag()
		local x, y = GetCursorPosition();
		local scale = Meter:GetEffectiveScale();
		local width = Clamp(Round(startWidth + (x - startX) / scale), 200, 600);
		local height = Clamp(Round(startHeight - (y - startY) / scale), 120, 400);
		if ( width ~= Round(Meter:GetWidth()) ) then
			CenturionEditMode_SetSetting(SYSTEM_KEY, "width", width);
		end
		if ( height ~= Round(Meter:GetHeight()) ) then
			CenturionEditMode_SetSetting(SYSTEM_KEY, "height", height);
		end
	end
	grip:SetScript("OnMouseDown", function(self, button)
		if ( button == "LeftButton" and CenturionEditMode_SetSetting and not InCombatLockdown() ) then
			startX, startY = GetCursorPosition();
			startWidth, startHeight = Meter:GetWidth(), Meter:GetHeight();
			self:SetScript("OnUpdate", Drag);
		end
	end);
	grip:SetScript("OnMouseUp", function(self)
		self:SetScript("OnUpdate", nil);
	end);
	grip:SetScript("OnHide", function(self)
		self:SetScript("OnUpdate", nil);
	end);
	Meter.editGrip = grip;
end

Meter:RegisterEvent("PLAYER_LOGIN");
Meter:RegisterEvent("PLAYER_REGEN_DISABLED");
Meter:RegisterEvent("PLAYER_REGEN_ENABLED");
Meter:RegisterEvent("PARTY_MEMBERS_CHANGED");
Meter:RegisterEvent("RAID_ROSTER_UPDATE");
Meter:SetScript("OnEvent", function(self, event)
	if ( event ~= "PLAYER_LOGIN" ) then
		UpdateShown();
		return;
	end
	self:UnregisterEvent("PLAYER_LOGIN");
	enabled = ReadCVar("damageMeterEnabled");
	LoadWindows();
	self.loaded = true;
	ApplySettings(nil);
	CreateOptions();
	CreateEditGrip();

	if ( CenturionEditMode_RegisterSystem ) then
		CenturionEditMode_RegisterSystem({
			key = SYSTEM_KEY, name = "Damage Meter", frame = Meter,
			required = true,   -- Visibility has its own "Hidden"
			settings = SETTINGS,
			Available = function() return enabled; end,
			Home = PlaceHome,
			Restore = function() ApplySettings(nil); end,
			OnApply = function(_, data) ApplySettings(data); end,
			OnEditMode = function(_, on) SetEditing(on); end,
		});
	end
	UpdateShown();
end);

-- for the tests and for other modules
CenturionDamageMeter = {
	Enum = Enum,
	ShortNumber = ShortNumber,
	Clock = Clock,
	DeathTime = DeathTime,
	ValueText = ValueText,
	SourceName = SourceName,
	SpellName = SpellName,
	GetWindow = function(index) return windows[index]; end,
	NewWindow = NewWindow,
	DeleteWindow = DeleteWindow,
	ShowBreakdown = ShowBreakdown,
	SetWindowType = function(window, damageMeterType)
		windowData[window.index].damageMeterType = damageMeterType;
		SetWindowType(window, damageMeterType);
		SaveWindow(window.index);
	end,
	SetWindowSession = PickSession,
	SetWindowMinimized = function(window, minimized)
		windowData[window.index].minimized = minimized;
		SetWindowMinimized(window, minimized);
		SaveWindow(window.index);
	end,
	GetLook = function() return look; end,
	Menus = { Type = TypeMenu, Session = SessionMenu, Settings = function(window, level) SettingsMenu(window, level); end },
};
