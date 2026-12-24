-- CENTURION: Cooldown Viewer, the data side.
--
-- The Cooldown Manager shows a class's important cooldowns and buffs as four HUD elements:
-- Essential Cooldowns, Utility Cooldowns, Tracked Buffs and Tracked Bars. This file holds what
-- the viewers (CenturionCooldownViewer.lua) and the settings window
-- (CenturionCooldownViewerSettings.lua) share:
--   * the enums and the C_CooldownViewer functions, under the names the modern client uses, so
--     add-ons written against them line up. The category table itself lives in the client
--     (Ui/CooldownViewer.cpp);
--   * layouts: the player's own order, category choices, alerts and group-buff choices, saved
--     per character in CENTURION_COOLDOWN_VIEWER.layoutData;
--   * the ordered list of cooldowns each category shows.
--
-- Not in this client, and so not here: spell charges, spell activation glows and text to speech.

local M = {};
CenturionCooldownViewer = M;

-- ====================================================================
-- enums
-- ====================================================================

Enum = Enum or {};
local function AddEnum(name, values)
	Enum[name] = Enum[name] or values;
	return Enum[name];
end

local Category = AddEnum("CooldownViewerCategory", { Essential = 0, Utility = 1, TrackedBuff = 2, TrackedBar = 3,
	GroupBuff = 4, SpecAgnosticEssential = 5, SpecAgnosticTracked = 6, EquipSlotEssential = 7, EquipSlotTracked = 8,
	HiddenActive = -1, HiddenPassive = -2 });
local SpellFlags = AddEnum("CooldownSetSpellFlags", { HideAura = 1, HideByDefault = 2, SelectHighestLevelLinkedSpell = 4 });
AddEnum("CooldownSetLinkedSpellFlags", { UseAsTooltip = 1 });
local AlertType = AddEnum("CooldownViewerAlertType", { Sound = 1, Visual = 2 });
local AlertEvent = AddEnum("CooldownViewerAlertEventType", { Available = 1, PandemicTime = 2, OnCooldown = 3,
	ChargeGained = 4, OnAuraApplied = 5, OnAuraRemoved = 6 });
local AlertStatus = AddEnum("CooldownViewerAddAlertStatus", { Success = 0, InvalidAlertType = 1, InvalidEventType = 2,
	DuplicateAlert = 3 });
local Status = AddEnum("CooldownLayoutStatus", { Success = 0, InvalidLayoutName = 1, TooManyLayouts = 2,
	AttemptToModifyDefaultLayoutWouldCreateTooManyLayouts = 3, TooManyAlerts = 4, InvalidOrderChange = 5,
	NoValidAlerts = 6 });
AddEnum("CooldownLayoutAction", { ChangeOrder = 0, ChangeCategory = 1, AddLayout = 2, AddAlert = 3 });
AddEnum("CooldownLayoutType", { Character = 1, Account = 2 });
AddEnum("CooldownViewerOrientation", { Horizontal = 0, Vertical = 1 });
AddEnum("CooldownViewerIconDirection", { Left = 0, Right = 1 });
AddEnum("CooldownViewerVisibleSetting", { Always = 0, InCombat = 1, Hidden = 2 });
AddEnum("CooldownViewerBarContent", { IconAndName = 0, IconOnly = 1, NameOnly = 2 });
AddEnum("EditModeCooldownViewerSetting", { Orientation = 0, IconLimit = 1, IconDirection = 2, IconSize = 3,
	IconPadding = 4, Opacity = 5, VisibleSetting = 6, BarContent = 7, HideWhenInactive = 8, ShowTimer = 9,
	ShowTooltips = 10, BarWidthScale = 11 });
AddEnum("EditModeCooldownViewerSystemIndices", { Essential = 1, Utility = 2, BuffIcon = 3, BuffBar = 4 });

M.MAX_LAYOUTS = 5;
M.MAX_ALERTS = 3;
M.STARTER_LAYOUT_ID = 0;
M.STARTER_LAYOUT_NAME = "Starter Layout";

M.CATEGORY_NAMES = {
	[Category.Essential] = "Essential Cooldowns",
	[Category.Utility] = "Utility Cooldowns",
	[Category.TrackedBuff] = "Tracked Buffs",
	[Category.TrackedBar] = "Tracked Bars",
	[Category.HiddenActive] = "Not Displayed",
	[Category.HiddenPassive] = "Not Displayed",
	[Category.EquipSlotEssential] = "Items",
	[Category.EquipSlotTracked] = "Items",
};

-- ====================================================================
-- callbacks between the three files
-- ====================================================================

local listeners = {};

function M:On(what, callback)
	listeners[what] = listeners[what] or {};
	table.insert(listeners[what], callback);
end

function M:Notify(what, ...)
	local list = listeners[what];
	if ( not list ) then
		return;
	end
	for _, callback in ipairs(list) do
		callback(...);
	end
end

-- ====================================================================
-- C_CooldownViewer
-- ====================================================================

local function Saved()
	if ( type(CENTURION_COOLDOWN_VIEWER) ~= "table" ) then
		CENTURION_COOLDOWN_VIEWER = {};
	end
	return CENTURION_COOLDOWN_VIEWER;
end

local function SpellName(spellID)
	if ( not spellID or spellID == 0 ) then
		return nil;
	end
	local name, _, icon = GetSpellInfo(spellID);
	return name, icon;
end
M.SpellName = SpellName;

C_CooldownViewer = C_CooldownViewer or {};

function C_CooldownViewer.GetCooldownViewerCategorySet(category, allowUnlearned)
	return CenturionCooldownViewer_GetCategorySet(category, allowUnlearned and true or false);
end

function C_CooldownViewer.GetCooldownViewerCooldownInfo(cooldownID)
	return CenturionCooldownViewer_GetCooldownInfo(cooldownID);
end

function C_CooldownViewer.GetGroupBuffItems()
	local items = CenturionCooldownViewer_GetGroupBuffItems();
	for _, item in ipairs(items) do
		item.name, item.iconID = SpellName(item.displaySpellID);
	end
	return items;
end

function C_CooldownViewer.GetValidAlertTypes(cooldownID)
	return CenturionCooldownViewer_GetValidAlertTypes(cooldownID);
end

function C_CooldownViewer.IsCooldownViewerAvailable()
	return CenturionCooldownViewer_IsAvailable();
end

-- The layouts as one string. It is kept per character with the other saved variables.
function C_CooldownViewer.GetLayoutData()
	return Saved().layoutData or "";
end

function C_CooldownViewer.SetLayoutData(data)
	Saved().layoutData = data;
end

-- ====================================================================
-- sounds and visuals an alert can use
-- ====================================================================
-- All sounds are ones the 3.3.5 client ships. An alert remembers the sound's key.

M.SOUND_CATEGORIES = {
	{ name = "Short", sounds = {
		{ "ding1", "Ding 1", "Sound\\Interface\\MapPing.wav" },
		{ "ding2", "Ding 2", "Sound\\Interface\\iTellMessage.wav" },
		{ "ding3", "Ding 3", "Sound\\Spells\\SimonGame_Visual_GameTick.wav" },
		{ "ding4", "Ding 4", "Sound\\Interface\\levelup2.wav" },
		{ "raidwarning", "Raid Warning", "Sound\\Interface\\RaidWarning.wav" },
		{ "friend", "Knock", "Sound\\Interface\\FriendJoin.wav" },
		{ "toast", "Toast", "Sound\\Interface\\UI_BnetToast.wav" },
		{ "auction", "Auction Bell", "Sound\\Interface\\AuctionWindowOpen.wav" },
		{ "glyph", "Glyph", "Sound\\Interface\\Glyph_MinorCreate.wav" },
		{ "quest", "Quest Complete", "Sound\\Interface\\iQuestComplete.wav" },
	} },
	{ name = "Instruments", sounds = {
		{ "bellalliance", "Alliance Bell", "Sound\\Doodad\\BellTollAlliance.wav" },
		{ "bellhorde", "Horde Bell", "Sound\\Doodad\\BellTollHorde.wav" },
		{ "bellnightelf", "Night Elf Bell", "Sound\\Doodad\\BellTollNightElf.wav" },
		{ "belltribal", "Tribal Bell", "Sound\\Doodad\\BellTollTribal.wav" },
		{ "bellkarazhan", "Karazhan Bell", "Sound\\Doodad\\KharazahnBellToll.wav" },
		{ "shaysbell", "Hand Bell", "Sound\\Spells\\ShaysBell.wav" },
		{ "dwarfhorn", "Dwarf Horn", "Sound\\Doodad\\DwarfHorn.wav" },
		{ "horn", "War Horn", "Sound\\Doodad\\G_HornofEcheyakee.wav" },
		{ "gong", "Troll Gong", "Sound\\Doodad\\G_GongTroll01.wav" },
		{ "flute", "Flute", "Sound\\Spells\\FluteRun.wav" },
		{ "wardrum", "War Drum", "Sound\\Event Sounds\\Event_wardrum_ogre.wav" },
	} },
	{ name = "Devices", sounds = {
		{ "alarm2", "Alarm Clock 1", "Sound\\Interface\\AlarmClockWarning2.wav" },
		{ "alarm3", "Alarm Clock 2", "Sound\\Interface\\AlarmClockWarning3.wav" },
		{ "gnomemachine", "Gnome Machine", "Sound\\Doodad\\GnomeMachine03StandVar1.wav" },
		{ "steamwhistle", "Steam Whistle", "Sound\\Doodad\\DeadmineSteamWhistleOn.wav" },
		{ "clock", "Grandfather Clock", "Sound\\Doodad\\Grandfather_Clock_01.wav" },
		{ "cannon", "Cannon", "Sound\\Doodad\\Cannon01_BlastA.wav" },
	} },
	{ name = "Impacts", sounds = {
		{ "thunderclap", "Thunder Clap", "Sound\\Spells\\ThunderClap.wav" },
		{ "arcane", "Arcane Blast", "Sound\\Spells\\ArcaneExplosion.wav" },
		{ "explosion", "Explosion", "Sound\\Doodad\\Hellfire_Raid_FX_Explosion01.wav" },
		{ "parry", "Steel on Steel", "Sound\\Item\\Weapons\\Parry\\ParryMetalHitMetal.wav" },
		{ "hammer", "Hammer", "Sound\\Spells\\HammerOftheRighteousImpact.wav" },
		{ "flag", "Flag Taken", "Sound\\Spells\\PVPFlagTaken.wav" },
	} },
	{ name = "Animals", sounds = {
		{ "murloc", "Murloc", "Sound\\Creature\\Murloc\\mMurlocAggroOld.wav" },
		{ "wolf", "Wolf", "Sound\\Creature\\Wolf\\WolfStandVar4b.wav" },
		{ "sheep", "Sheep", "Sound\\Creature\\Sheep\\SheepDeath.wav" },
		{ "chicken", "Chicken", "Sound\\Creature\\Chicken\\ChickenDeathA.wav" },
		{ "cow", "Cow", "Sound\\Creature\\Cow\\CowDeath.wav" },
		{ "frog", "Frog", "Sound\\Creature\\Frog\\FrogWoundA.wav" },
		{ "owl", "Owl", "Sound\\Creature\\OWl\\OwlAggro.wav" },
		{ "bear", "Bear", "Sound\\Creature\\Bear\\mBearAggroA.wav" },
		{ "raptor", "Raptor", "Sound\\Creature\\Raptor\\mRaptorAggroA.wav" },
		{ "cat", "Cat", "Sound\\Creature\\Cat\\CatAggro.wav" },
		{ "kodo", "Kodo", "Sound\\Creature\\KodoBeast\\KodoBeastAggroA.wav" },
		{ "parrot", "Parrot", "Sound\\Creature\\Parrot\\PArrotAggro.wav" },
	} },
};

M.SOUNDS = {};
for _, category in ipairs(M.SOUND_CATEGORIES) do
	for _, sound in ipairs(category.sounds) do
		M.SOUNDS[sound[1]] = { key = sound[1], name = sound[2], file = sound[3], category = category.name };
	end
end
M.DEFAULT_SOUND = "ding1";

-- kind "ants": dashes walking round the icon. kind "flash": the icon pulses.
M.VISUALS = {
	{ key = "MarchingAnts", name = "Marching Ants", kind = "ants", color = { 1.0, 0.82, 0.1 } },
	{ key = "MarchingAntsRed", name = "Marching Ants (Red)", kind = "ants", color = { 1.0, 0.2, 0.15 } },
	{ key = "MarchingAntsGreen", name = "Marching Ants (Green)", kind = "ants", color = { 0.25, 1.0, 0.3 } },
	{ key = "MarchingAntsCyan", name = "Marching Ants (Cyan)", kind = "ants", color = { 0.2, 0.95, 1.0 } },
	{ key = "MarchingAntsBlue", name = "Marching Ants (Blue)", kind = "ants", color = { 0.3, 0.5, 1.0 } },
	{ key = "Flash", name = "Flash", kind = "flash", color = { 1.0, 0.9, 0.5 } },
	{ key = "FlashRed", name = "Flash (Red)", kind = "flash", color = { 1.0, 0.2, 0.15 } },
	{ key = "FlashGreen", name = "Flash (Green)", kind = "flash", color = { 0.25, 1.0, 0.3 } },
	{ key = "FlashCyan", name = "Flash (Cyan)", kind = "flash", color = { 0.2, 0.95, 1.0 } },
	{ key = "FlashBlue", name = "Flash (Blue)", kind = "flash", color = { 0.3, 0.5, 1.0 } },
};
M.VISUAL_BY_KEY = {};
for _, visual in ipairs(M.VISUALS) do
	M.VISUAL_BY_KEY[visual.key] = visual;
end
M.DEFAULT_VISUAL = "MarchingAnts";

M.ALERT_TYPE_NAMES = { [AlertType.Sound] = "Sound", [AlertType.Visual] = "Visual" };
M.ALERT_EVENT_NAMES = {
	[AlertEvent.Available] = "Available",
	[AlertEvent.PandemicTime] = "Pandemic",
	[AlertEvent.OnCooldown] = "On Cooldown",
	[AlertEvent.ChargeGained] = "Charge Gained",
	[AlertEvent.OnAuraApplied] = "On Aura Applied",
	[AlertEvent.OnAuraRemoved] = "On Aura Removed",
};

-- ====================================================================
-- layouts
-- ====================================================================
-- A layout: { id, name, tag, order = { cooldownID, ... }, category = { [cooldownID] = category },
--   alerts = { [cooldownID] = { { type, event, payload }, ... } },
--   hiddenGroupBuffs = { [spellID] = true }, groupAlerts = { [spellID] = visual key } }
-- The starter layout (id 0) is nobody's to change: the first change made on it becomes a new
-- layout. A layout belongs to one class (its tag).

local Layouts = { list = {}, active = {}, restore = "", dirty = false };
M.Layouts = Layouts;

local CLASS_IDS = { WARRIOR = 1, PALADIN = 2, HUNTER = 3, ROGUE = 4, PRIEST = 5, DEATHKNIGHT = 6, SHAMAN = 7,
	MAGE = 8, WARLOCK = 9, DRUID = 11 };

function Layouts:Tag()
	local _, class = UnitClass("player");
	return (CLASS_IDS[class] or 0) * 10;
end

local function Escape(text)
	return (string.gsub(tostring(text), "[^%w _%-%.]", function(char)
		return string.format("%%%02X", string.byte(char));
	end));
end

local function Unescape(text)
	return (string.gsub(text, "%%(%x%x)", function(hex)
		return string.char(tonumber(hex, 16));
	end));
end

local function SortedKeys(map)
	local keys = {};
	for key in pairs(map) do
		table.insert(keys, key);
	end
	table.sort(keys);
	return keys;
end

local function NewLayout(id, name, tag)
	return { id = id, name = name, tag = tag, order = {}, category = {}, alerts = {}, hiddenGroupBuffs = {},
		groupAlerts = {} };
end

local function WriteLayout(lines, layout)
	table.insert(lines, string.format("L|%d|%d|%s", layout.id, layout.tag, Escape(layout.name)));
	if ( #layout.order > 0 ) then
		table.insert(lines, "O|"..table.concat(layout.order, ","));
	end
	local parts = {};
	for _, id in ipairs(SortedKeys(layout.category)) do
		table.insert(parts, id..":"..layout.category[id]);
	end
	if ( #parts > 0 ) then
		table.insert(lines, "C|"..table.concat(parts, ","));
	end
	parts = {};
	for _, id in ipairs(SortedKeys(layout.alerts)) do
		for _, alert in ipairs(layout.alerts[id]) do
			table.insert(parts, string.format("%d:%d:%d:%s", id, alert.type, alert.event, Escape(alert.payload or "")));
		end
	end
	if ( #parts > 0 ) then
		table.insert(lines, "N|"..table.concat(parts, ";"));
	end
	parts = SortedKeys(layout.hiddenGroupBuffs);
	if ( #parts > 0 ) then
		table.insert(lines, "H|"..table.concat(parts, ","));
	end
	parts = {};
	for _, id in ipairs(SortedKeys(layout.groupAlerts)) do
		table.insert(parts, id..":"..Escape(layout.groupAlerts[id]));
	end
	if ( #parts > 0 ) then
		table.insert(lines, "G|"..table.concat(parts, ","));
	end
end

local HEADER = "CCV1";

-- Every layout, or just one (for Copy To Clipboard).
function Layouts:Serialize(only)
	local lines = { HEADER };
	if ( only ) then
		WriteLayout(lines, only);
	else
		for _, tag in ipairs(SortedKeys(self.active)) do
			table.insert(lines, string.format("A|%d|%d", tag, self.active[tag]));
		end
		for _, layout in ipairs(self.list) do
			WriteLayout(lines, layout);
		end
	end
	return table.concat(lines, "\n");
end

-- Returns the layouts in a string and the active layout per tag, or nil when it is not ours.
local function Parse(data)
	if ( type(data) ~= "string" ) then
		return nil;
	end
	local list, active, layout = {}, {}, nil;
	local first = true;
	for line in string.gmatch(data, "[^\r\n]+") do
		if ( first ) then
			if ( line ~= HEADER ) then
				return nil;
			end
			first = false;
		else
			local kind, rest = string.match(line, "^(%a)|(.*)$");
			if ( kind == "A" ) then
				local tag, id = string.match(rest, "^(%-?%d+)|(%-?%d+)$");
				if ( tag ) then
					active[tonumber(tag)] = tonumber(id);
				end
			elseif ( kind == "L" ) then
				local id, tag, name = string.match(rest, "^(%-?%d+)|(%-?%d+)|(.*)$");
				if ( not id ) then
					return nil;
				end
				layout = NewLayout(tonumber(id), Unescape(name), tonumber(tag));
				table.insert(list, layout);
			elseif ( layout and kind == "O" ) then
				for id in string.gmatch(rest, "%-?%d+") do
					table.insert(layout.order, tonumber(id));
				end
			elseif ( layout and kind == "C" ) then
				for id, category in string.gmatch(rest, "(%-?%d+):(%-?%d+)") do
					layout.category[tonumber(id)] = tonumber(category);
				end
			elseif ( layout and kind == "N" ) then
				for id, alertType, event, payload in string.gmatch(rest, "(%-?%d+):(%d+):(%d+):([^;]*)") do
					id = tonumber(id);
					layout.alerts[id] = layout.alerts[id] or {};
					if ( #layout.alerts[id] < M.MAX_ALERTS ) then
						table.insert(layout.alerts[id], { type = tonumber(alertType), event = tonumber(event),
							payload = Unescape(payload) });
					end
				end
			elseif ( layout and kind == "H" ) then
				for id in string.gmatch(rest, "%-?%d+") do
					layout.hiddenGroupBuffs[tonumber(id)] = true;
				end
			elseif ( layout and kind == "G" ) then
				for id, visual in string.gmatch(rest, "(%-?%d+):([^,]*)") do
					layout.groupAlerts[tonumber(id)] = Unescape(visual);
				end
			end
		end
	end
	if ( first ) then
		return nil;
	end
	return list, active;
end

function Layouts:Load(data)
	local list, active = Parse(data);
	self.list = list or {};
	self.active = active or {};
	self.restore = self:Serialize();
	self.dirty = false;
end

function Layouts:IsDirty()
	return self.dirty;
end

function Layouts:MarkDirty()
	self.dirty = true;
	M:Notify("layout");
end

-- Write the layouts out. Returns true when something was saved.
function Layouts:Save()
	if ( not self.dirty ) then
		return false;
	end
	self.restore = self:Serialize();
	C_CooldownViewer.SetLayoutData(self.restore);
	self.dirty = false;
	M:Notify("layout");
	return true;
end

-- Back to what was last saved.
function Layouts:Revert()
	local list, active = Parse(self.restore);
	self.list = list or {};
	self.active = active or {};
	self.dirty = false;
	M:Notify("layout");
end

function Layouts:Find(id)
	for index, layout in ipairs(self.list) do
		if ( layout.id == id ) then
			return layout, index;
		end
	end
	return nil;
end

-- This class's layouts, in the order they were made.
function Layouts:ForTag(tag)
	tag = tag or self:Tag();
	local found = {};
	for _, layout in ipairs(self.list) do
		if ( layout.tag == tag ) then
			table.insert(found, layout);
		end
	end
	return found;
end

function Layouts:GetActiveID()
	local id = self.active[self:Tag()] or M.STARTER_LAYOUT_ID;
	if ( id ~= M.STARTER_LAYOUT_ID and not self:Find(id) ) then
		return M.STARTER_LAYOUT_ID;
	end
	return id;
end

-- nil for the starter layout
function Layouts:GetActive()
	local id = self:GetActiveID();
	if ( id == M.STARTER_LAYOUT_ID ) then
		return nil;
	end
	return (self:Find(id));
end

function Layouts:GetActiveName()
	local layout = self:GetActive();
	return layout and layout.name or M.STARTER_LAYOUT_NAME;
end

function Layouts:SetActive(id)
	local layout = id ~= M.STARTER_LAYOUT_ID and self:Find(id) or nil;
	if ( id ~= M.STARTER_LAYOUT_ID and (not layout or layout.tag ~= self:Tag()) ) then
		return false;
	end
	if ( self:GetActiveID() == id ) then
		return true;
	end
	self.active[self:Tag()] = id;
	self:MarkDirty();
	return true;
end

function Layouts:IsValidName(name, except)
	if ( type(name) ~= "string" ) then
		return false;
	end
	name = strtrim(name);
	if ( name == "" or strlen(name) > 32 or strlower(name) == strlower(M.STARTER_LAYOUT_NAME) ) then
		return false;
	end
	for _, layout in ipairs(self:ForTag()) do
		if ( layout ~= except and strlower(layout.name) == strlower(name) ) then
			return false;
		end
	end
	return true;
end

local function CopyInto(target, source)
	for _, id in ipairs(source.order) do
		table.insert(target.order, id);
	end
	for id, category in pairs(source.category) do
		target.category[id] = category;
	end
	for id, alerts in pairs(source.alerts) do
		target.alerts[id] = {};
		for index, alert in ipairs(alerts) do
			target.alerts[id][index] = { type = alert.type, event = alert.event, payload = alert.payload };
		end
	end
	for id in pairs(source.hiddenGroupBuffs) do
		target.hiddenGroupBuffs[id] = true;
	end
	for id, visual in pairs(source.groupAlerts) do
		target.groupAlerts[id] = visual;
	end
end

-- A new layout for this class, empty or a copy of `source` (a layout table). It becomes active.
function Layouts:Create(name, source)
	if ( #self:ForTag() >= M.MAX_LAYOUTS ) then
		return Status.TooManyLayouts;
	end
	if ( not self:IsValidName(name) ) then
		return Status.InvalidLayoutName;
	end
	local id = 1;
	for _, layout in ipairs(self.list) do
		if ( layout.id >= id ) then
			id = layout.id + 1;
		end
	end
	local layout = NewLayout(id, strtrim(name), self:Tag());
	if ( source ) then
		CopyInto(layout, source);
	end
	table.insert(self.list, layout);
	self.active[self:Tag()] = id;
	self:MarkDirty();
	return Status.Success, layout;
end

function Layouts:Rename(id, name)
	local layout = self:Find(id);
	if ( not layout or not self:IsValidName(name, layout) ) then
		return Status.InvalidLayoutName;
	end
	layout.name = strtrim(name);
	self:MarkDirty();
	return Status.Success;
end

function Layouts:Delete(id)
	local layout, index = self:Find(id);
	if ( not layout ) then
		return false;
	end
	table.remove(self.list, index);
	for tag, active in pairs(self.active) do
		if ( active == id ) then
			self.active[tag] = M.STARTER_LAYOUT_ID;
		end
	end
	self:MarkDirty();
	return true;
end

-- The player's own choices of the active layout go; the layout stays.
function Layouts:ResetActive()
	local layout = self:GetActive();
	if ( not layout ) then
		return;
	end
	layout.order, layout.category, layout.alerts = {}, {}, {};
	layout.hiddenGroupBuffs, layout.groupAlerts = {}, {};
	self:MarkDirty();
end

-- A layout from Copy To Clipboard text, under a new name.
function Layouts:Import(text, name)
	local list = Parse(strtrim(text or ""));
	if ( not list or not list[1] ) then
		return Status.InvalidLayoutName;
	end
	return self:Create(name, list[1]);
end

local function UniqueName(self, base)
	local name, count = base, 1;
	while ( not self:IsValidName(name) ) do
		count = count + 1;
		name = base.." "..count;
		if ( count > 50 ) then
			break;
		end
	end
	return name;
end

-- The layout a change is written to. A change made on the starter layout starts a new layout,
-- named after the class. Returns the layout, or nil and why not.
function Layouts:Writable()
	local layout = self:GetActive();
	if ( layout ) then
		return layout;
	end
	if ( #self:ForTag() >= M.MAX_LAYOUTS ) then
		return nil, Status.AttemptToModifyDefaultLayoutWouldCreateTooManyLayouts;
	end
	local status, created = self:Create(UniqueName(self, (UnitClass("player")) or "Layout"));
	if ( status ~= Status.Success ) then
		return nil, status;
	end
	return created;
end

M.STATUS_TEXT = {
	[Status.InvalidLayoutName] = "That name cannot be used.",
	[Status.TooManyLayouts] = "You have too many layouts. Delete one first.",
	[Status.AttemptToModifyDefaultLayoutWouldCreateTooManyLayouts] =
		"Changing the starter layout makes a new layout, and you have too many. Delete one first.",
	[Status.TooManyAlerts] = "You have too many alerts. Remove one first.",
	[Status.InvalidOrderChange] = "That cooldown cannot go there.",
	[Status.NoValidAlerts] = "This item does not support any alert.",
};

-- ====================================================================
-- the cooldowns of each category, in order
-- ====================================================================

local Data = { items = {}, order = {} };
M.Data = Data;

local ACTIVE = "active";    -- a cooldown: Essential, Utility or not displayed
local PASSIVE = "passive";  -- a buff: Tracked Buffs, Tracked Bars or not displayed

local KIND_OF_BASE = {
	[Category.Essential] = ACTIVE, [Category.Utility] = ACTIVE, [Category.SpecAgnosticEssential] = ACTIVE,
	[Category.EquipSlotEssential] = ACTIVE,
	[Category.TrackedBuff] = PASSIVE, [Category.TrackedBar] = PASSIVE, [Category.SpecAgnosticTracked] = PASSIVE,
	[Category.EquipSlotTracked] = PASSIVE,
};
local STATIC_ORDER = { Category.Essential, Category.Utility, Category.SpecAgnosticEssential,
	Category.EquipSlotEssential, Category.TrackedBuff, Category.TrackedBar, Category.SpecAgnosticTracked,
	Category.EquipSlotTracked };
local VALID_TARGETS = {
	[ACTIVE] = { [Category.Essential] = true, [Category.Utility] = true, [Category.HiddenActive] = true },
	[PASSIVE] = { [Category.TrackedBuff] = true, [Category.TrackedBar] = true, [Category.HiddenPassive] = true },
};

function Data:IsValidCategory(item, category)
	return item ~= nil and (VALID_TARGETS[item.kind][category] or category == item.default) and true or false;
end

local function HasFlag(flags, flag)
	return math.floor((flags or 0) / flag) % 2 == 1;
end
M.HasFlag = HasFlag;

-- where a cooldown sits before the player moves it
local function DefaultCategory(info, kind)
	if ( HasFlag(info.flags, SpellFlags.HideByDefault) ) then
		return kind == ACTIVE and Category.HiddenActive or Category.HiddenPassive;
	end
	if ( info.category == Category.SpecAgnosticEssential ) then
		return Category.Essential;
	elseif ( info.category == Category.SpecAgnosticTracked ) then
		return Category.TrackedBuff;
	end
	return info.category;
end

function Data:Refresh()
	local layout = Layouts:GetActive();
	local items, static = {}, {};
	for _, base in ipairs(STATIC_ORDER) do
		for _, id in ipairs(C_CooldownViewer.GetCooldownViewerCategorySet(base, true)) do
			local info = not items[id] and C_CooldownViewer.GetCooldownViewerCooldownInfo(id);
			if ( info ) then
				local kind = KIND_OF_BASE[base];
				local item = { id = id, info = info, kind = kind, default = DefaultCategory(info, kind) };
				item.category = item.default;
				local chosen = layout and layout.category[id];
				if ( chosen ~= nil and VALID_TARGETS[kind][chosen] ) then
					item.category = chosen;
				end
				items[id] = item;
				table.insert(static, id);
			end
		end
	end
	-- the layout's order first, then whatever it does not mention, in the listed order
	local order, placed = {}, {};
	if ( layout ) then
		for _, id in ipairs(layout.order) do
			if ( items[id] and not placed[id] ) then
				placed[id] = true;
				table.insert(order, id);
			end
		end
	end
	for _, id in ipairs(static) do
		if ( not placed[id] ) then
			table.insert(order, id);
		end
	end
	self.items, self.order = items, order;
	M:Notify("data");
end

function Data:GetItem(id)
	return self.items[id];
end

-- The cooldown ids a category shows, in order. Unlearned ones only when asked for.
function Data:GetOrderedIDs(category, allowUnlearned)
	local ids = {};
	for _, id in ipairs(self.order) do
		local item = self.items[id];
		if ( item.category == category and (allowUnlearned or item.info.isKnown) ) then
			table.insert(ids, id);
		end
	end
	return ids;
end

-- Put a cooldown into `category`, in front of `beforeID` (nil = at the end of that category).
function Data:Move(id, category, beforeID)
	local item = self.items[id];
	if ( not item or not self:IsValidCategory(item, category) ) then
		return Status.InvalidOrderChange;
	end
	local before = beforeID and self.items[beforeID];
	if ( beforeID and (not before or before.category ~= category or beforeID == id) ) then
		return Status.InvalidOrderChange;
	end
	local layout, why = Layouts:Writable();
	if ( not layout ) then
		return why;
	end
	local order = {};
	for _, other in ipairs(self.order) do
		if ( other ~= id ) then
			table.insert(order, other);
		end
	end
	local position;
	if ( beforeID ) then
		for index, other in ipairs(order) do
			if ( other == beforeID ) then
				position = index;
				break;
			end
		end
	else
		-- after the last cooldown that is already in the category
		for index, other in ipairs(order) do
			if ( self.items[other].category == category ) then
				position = index + 1;
			end
		end
	end
	table.insert(order, position or (#order + 1), id);
	layout.order = order;
	if ( category == item.default ) then
		layout.category[id] = nil;
	else
		layout.category[id] = category;
	end
	Layouts:MarkDirty();   -- the layout listener below rebuilds the lists
	return Status.Success;
end

function Data:SetCategory(id, category)
	return self:Move(id, category, nil);
end

-- ====================================================================
-- alerts
-- ====================================================================

local Alerts = {};
M.Alerts = Alerts;

-- what can set an alert off, by the kind of item
local VALID_EVENTS = {
	[ACTIVE] = { AlertEvent.Available, AlertEvent.OnCooldown },
	[PASSIVE] = { AlertEvent.OnAuraApplied, AlertEvent.OnAuraRemoved, AlertEvent.PandemicTime },
};

function Alerts:ValidEvents(id)
	local item = Data.items[id];
	return item and VALID_EVENTS[item.kind] or {};
end

function Alerts:Get(id)
	local layout = Layouts:GetActive();
	return layout and layout.alerts[id] or {};
end

local function ValidPayload(alertType, payload)
	if ( alertType == AlertType.Sound ) then
		return M.SOUNDS[payload] ~= nil;
	end
	return M.VISUAL_BY_KEY[payload] ~= nil;
end

local function CheckAlert(id, alertType, event, payload, skipIndex)
	local validType = false;
	for _, valid in ipairs(C_CooldownViewer.GetValidAlertTypes(id)) do
		validType = validType or valid == alertType;
	end
	if ( not validType or not ValidPayload(alertType, payload) ) then
		return AlertStatus.InvalidAlertType;
	end
	local validEvent = false;
	for _, valid in ipairs(Alerts:ValidEvents(id)) do
		validEvent = validEvent or valid == event;
	end
	if ( not validEvent ) then
		return AlertStatus.InvalidEventType;
	end
	for index, alert in ipairs(Alerts:Get(id)) do
		if ( index ~= skipIndex and alert.type == alertType and alert.event == event and alert.payload == payload ) then
			return AlertStatus.DuplicateAlert;
		end
	end
	return AlertStatus.Success;
end

-- Returns an alert status and, when the layout refused, a layout status.
function Alerts:Add(id, alertType, event, payload)
	local status = CheckAlert(id, alertType, event, payload);
	if ( status ~= AlertStatus.Success ) then
		return status;
	end
	if ( #self:Get(id) >= M.MAX_ALERTS ) then
		return AlertStatus.Success, Status.TooManyAlerts;
	end
	local layout, why = Layouts:Writable();
	if ( not layout ) then
		return AlertStatus.Success, why;
	end
	layout.alerts[id] = layout.alerts[id] or {};
	table.insert(layout.alerts[id], { type = alertType, event = event, payload = payload });
	Layouts:MarkDirty();
	M:Notify("alerts", id);
	return AlertStatus.Success, Status.Success;
end

function Alerts:Update(id, index, alertType, event, payload)
	local layout = Layouts:GetActive();
	local alert = layout and layout.alerts[id] and layout.alerts[id][index];
	if ( not alert ) then
		return AlertStatus.InvalidAlertType;
	end
	local status = CheckAlert(id, alertType, event, payload, index);
	if ( status ~= AlertStatus.Success ) then
		return status;
	end
	alert.type, alert.event, alert.payload = alertType, event, payload;
	Layouts:MarkDirty();
	M:Notify("alerts", id);
	return AlertStatus.Success, Status.Success;
end

function Alerts:Remove(id, index)
	local layout = Layouts:GetActive();
	if ( not layout or not layout.alerts[id] or not layout.alerts[id][index] ) then
		return false;
	end
	table.remove(layout.alerts[id], index);
	if ( #layout.alerts[id] == 0 ) then
		layout.alerts[id] = nil;
	end
	Layouts:MarkDirty();
	M:Notify("alerts", id);
	return true;
end

function Alerts:ClearAll(id)
	local layout = Layouts:GetActive();
	if ( not layout or not layout.alerts[id] ) then
		return false;
	end
	layout.alerts[id] = nil;
	Layouts:MarkDirty();
	M:Notify("alerts", id);
	return true;
end

-- "Sound: Ding 1 when Available"
function Alerts:Describe(alert)
	local what;
	if ( alert.type == AlertType.Sound ) then
		what = M.SOUNDS[alert.payload] and M.SOUNDS[alert.payload].name or "?";
	else
		what = M.VISUAL_BY_KEY[alert.payload] and M.VISUAL_BY_KEY[alert.payload].name or "?";
	end
	return string.format("%s: %s (%s)", M.ALERT_TYPE_NAMES[alert.type] or "?", what,
		M.ALERT_EVENT_NAMES[alert.event] or "?");
end

function Alerts:PlaySound(key)
	local sound = M.SOUNDS[key];
	if ( sound ) then
		PlaySoundFile(sound.file);
	end
end

-- ====================================================================
-- group buffs
-- ====================================================================
-- The buffs this class puts on its group. A hidden one is left off group frames that ask
-- CooldownViewer_IsGroupBuffShown; a visual alert can be chosen for each.

local GroupBuffs = {};
M.GroupBuffs = GroupBuffs;

function GroupBuffs:GetItems()
	return C_CooldownViewer.GetGroupBuffItems();
end

function GroupBuffs:IsHidden(spellID)
	local layout = Layouts:GetActive();
	return layout ~= nil and layout.hiddenGroupBuffs[spellID] == true;
end

function GroupBuffs:SetHidden(spellID, hidden)
	if ( self:IsHidden(spellID) == (hidden and true or false) ) then
		return Status.Success;
	end
	local layout, why = Layouts:Writable();
	if ( not layout ) then
		return why;
	end
	layout.hiddenGroupBuffs[spellID] = hidden and true or nil;
	Layouts:MarkDirty();
	M:Notify("groupbuffs");
	return Status.Success;
end

function GroupBuffs:GetAlert(spellID)
	local layout = Layouts:GetActive();
	return layout and layout.groupAlerts[spellID] or nil;
end

function GroupBuffs:SetAlert(spellID, visual)
	if ( visual ~= nil and not M.VISUAL_BY_KEY[visual] ) then
		return Status.NoValidAlerts;
	end
	if ( self:GetAlert(spellID) == visual ) then
		return Status.Success;
	end
	local layout, why = Layouts:Writable();
	if ( not layout ) then
		return why;
	end
	layout.groupAlerts[spellID] = visual;
	Layouts:MarkDirty();
	M:Notify("groupbuffs");
	return Status.Success;
end

-- For group frames: is this buff wanted on them, and which visual marks it?
function CooldownViewer_IsGroupBuffShown(spellID)
	return not GroupBuffs:IsHidden(spellID), GroupBuffs:GetAlert(spellID);
end

-- ====================================================================
-- start up
-- ====================================================================

function M.IsEnabled()
	return GetCVar("cooldownViewerEnabled") == "1";
end

function M.ShowUnlearned()
	return GetCVar("cooldownViewerShowUnlearned") == "1";
end

local loader = CreateFrame("Frame");
loader:RegisterEvent("VARIABLES_LOADED");
loader:RegisterEvent("PLAYER_LOGIN");
loader:RegisterEvent("COOLDOWN_VIEWER_DATA_LOADED");
loader:RegisterEvent("COOLDOWN_VIEWER_SPELL_OVERRIDE_UPDATED");
loader:RegisterEvent("COOLDOWN_VIEWER_TABLE_HOTFIXED");
loader:RegisterEvent("SPELLS_CHANGED");
loader:RegisterEvent("PLAYER_TALENT_UPDATE");
loader:RegisterEvent("PLAYER_LOGOUT");
loader:SetScript("OnEvent", function(self, event)
	if ( event == "VARIABLES_LOADED" ) then
		Layouts:Load(C_CooldownViewer.GetLayoutData());
	elseif ( event == "PLAYER_LOGOUT" ) then
		Layouts:Save();
		return;
	end
	Data:Refresh();
end);
M:On("layout", function()
	Data:Refresh();
end);

if ( RegisterForSavePerCharacter ) then
	RegisterForSavePerCharacter("CENTURION_COOLDOWN_VIEWER");
end
