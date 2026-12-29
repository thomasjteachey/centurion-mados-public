-- CENTURION_TanarisWarOrders: whom you command in the War for Tanaris and what you tell them: your
-- soldiers as the server names them, the selection, the control groups, the order buttons, their keys
-- and the portraits over the command card. The map (CENTURION_TanarisWarMap.lua, after this) is where
-- soldiers are picked and sent. What is said to the server: CENTURION_TanarisWar.lua, before this.
--
-- Nobody selected means everybody: the first right-click on the map already moves the army. Peons are
-- selected apart from the soldiers and only go from one mine to another.

local War = CenturionTanarisWar;
local Send, Tooltip = War.Send, War.Tooltip;

War.soldiers = {};                       -- [id] = { id, x, y, kind, class, health, order, fights }
War.allies, War.enemies = {}, {};        -- likewise, without order and fights
War.selection = {};                      -- [id] = true; empty: the whole army
War.peons, War.enemyPeons = {}, {};      -- [id], and a list: { id, x, y, class = the mine it digs at, 11 for none, kind = 2 when it carries gold, health }
War.workers = {};                        -- [id] = true: the peons selected; then no soldier is
War.fallen = nil;                        -- all who were selected have died: nobody takes orders until you choose again
War.building = nil;                      -- the id of your building picked on the map: right-click sets its rally point
War.mode = nil;                          -- "A", "M" or "P": the next click says where

local roster = {};                       -- the soldiers' ids, in the order they came
local groups = {};                       -- [1-9] = { [id] = true }
local CLASSES = { "WARRIOR", "PALADIN", "HUNTER", "ROGUE", "PRIEST", "DEATHKNIGHT", "SHAMAN", "MAGE", "WARLOCK", nil, "DRUID" };
local KINDS = {
	{ "Melee fighters", "INV_Sword_27" }, { "Ranged fighters", "Ability_Marksmanship" }, { "Healers", "Spell_Holy_FlashHeal" },
};
local PORTRAIT, PORTRAITS_A_ROW, TAB = 27, 8, 23;
local CLASS_ICONS = "Interface\\Glues\\CharacterCreate\\UI-CharacterCreate-Classes";
local PEON_ICON, NO_MINE = "Interface\\Icons\\INV_Pick_02", 11;

local function Say(text)
	UIErrorsFrame:AddMessage(text, 1.0, 0.82, 0.0, 1.0);
end
War.Say = Say;

-- ------------------------------------------------------------- who is selected

-- Nobody in particular: whatever is ordered is for all.
local function Everybody()
	return not next(War.selection) and not next(War.workers) and not War.fallen;
end

-- The ids that take the orders, oldest soldier first.
function War.Selected()
	local ids, all = {}, Everybody();
	for _, id in ipairs(roster) do
		if ( all or War.selection[id] ) then
			table.insert(ids, id);
		end
	end
	return ids;
end

function War.Select(ids, add)
	if ( not add ) then
		wipe(War.selection);
	end
	wipe(War.workers);
	for _, id in ipairs(ids) do
		War.selection[id] = true;
	end
	War.building, War.fallen = nil, nil;
	War.Refresh();
	War.RedrawMap();
end

function War.SelectWhere(test, add)
	local ids = {};
	for _, id in ipairs(roster) do
		if ( test(War.soldiers[id]) ) then
			table.insert(ids, id);
		end
	end
	if ( #ids > 0 or not add ) then
		War.Select(ids, add);
	end
	return #ids;
end

-- The peons for whom that is true; none of them: nothing changes.
function War.SelectPeons(test, add)
	local ids = {};
	for id, peon in pairs(War.peons) do
		if ( test(peon) ) then
			table.insert(ids, id);
		end
	end
	if ( #ids > 0 ) then
		wipe(War.selection);
		if ( not add ) then
			wipe(War.workers);
		end
		for _, id in ipairs(ids) do
			War.workers[id] = true;
		end
		War.building, War.fallen = nil, nil;
		War.EndMode();
		War.Refresh();
		War.RedrawMap();
	end
	return #ids;
end

function War.SelectBuilding(id)
	wipe(War.selection);
	wipe(War.workers);
	War.building, War.fallen = id, nil;
	War.Refresh();
	War.RedrawMap();
end

-- ---------------------------------------------------------------- orders

-- Peons do not fight or march: they are sent to a mine, on the map.
local function OnlyPeons()
	if ( next(War.workers) ) then
		Say("Peons only dig for gold. Right-click a gold mine beside one of your Cores on the map to send them there.");
		return true;
	end
end

-- letter: M move, A attack-move, T attack the target, H hold, S stop, P patrol, F follow.
function War.Command(letter, x, y, target, queued)
	local ids = War.Selected();
	War.EndMode();
	if ( OnlyPeons() ) then
		return;
	elseif ( #ids == 0 ) then
		Say(War.fallen and "Those you had selected have fallen. Choose others." or "You have no soldiers yet.");
	else
		Send(string.format("CMD:%s:%d:%d:%d:%s:%s", letter, queued and 1 or 0, math.floor((x or 0) + 0.5), math.floor((y or 0) + 0.5),
			target or "-", table.concat(ids)));
		PlaySound("igMainMenuOptionCheckBoxOn");
		if ( x ) then
			War.Ping(x, y, letter == "M" and War.OWN or letter == "P" and War.NOBODY or War.ENEMY);
		end
	end
	War.Refresh();
end

-- Move, Attack or Patrol was pressed: the next click, on the map or on the ground, says where.
function War.SetMode(letter)
	local on = War.mode ~= letter and not OnlyPeons();
	War.EndMode();
	PlaySound("igMainMenuOptionCheckBoxOn");
	if ( on ) then
		War.mode = letter;
		if ( CenturionGroundOrder ) then
			CenturionGroundOrder(true);
		end
		Say(letter == "A" and "Attack: click the map or the ground where they should fight their way to."
			or letter == "M" and "Move: click the map or the ground where they should go."
			or "Patrol: click the map or the ground where they should walk to and back from.");
	end
	War.Refresh();
end

function War.EndMode()
	War.mode = nil;
	if ( CenturionGroundOrder ) then
		CenturionGroundOrder(false);
	end
end

-- The reticle on the ground was clicked, or dropped (Escape, a spell).
local function WatchGround()
	if ( not War.mode or not CenturionGroundOrder ) then
		return;
	end
	local active, x, y = CenturionGroundOrder();
	if ( x ) then
		War.OrderOnGround(x, y, War.mode);
	elseif ( not active ) then
		War.mode = nil;
		War.Refresh();
	end
end

local buttons = {};
local function OrderButton(column, row, icon, letter, key, title, text, press)
	local button = War.CommandButton(column, row, icon);
	button.letter = letter;
	table.insert(War.orderButtons, button);
	button:SetScript("OnClick", press);
	button:SetScript("OnEnter", function()
		Tooltip(title..(key and " |cff808080("..key..")|r" or ""), text);
	end);
	if ( key ) then
		button.key = button:CreateFontString(nil, "OVERLAY", "NumberFontNormalSmallGray");
		button.key:SetPoint("TOPLEFT", 6, -6);
		button.key:SetText(key);
	end
	table.insert(buttons, button);
	return button;
end

local SHIFT = " With Shift: after what they are doing.";
local move = OrderButton(1, 1, "Ability_Rogue_Sprint", "M", nil, "Move",
	"Click, then click the map or the ground. They go there and do not stop to fight. A right-click on the map does the same."..SHIFT,
	function() War.SetMode("M"); end);
local stop = OrderButton(2, 1, "Spell_ChargeNegative", "S", "S", "Stop",
	"They stop where they are, fight what comes near and return to the spot.", function() War.Command("S"); end);
local hold = OrderButton(3, 1, "INV_Shield_06", "H", "H", "Hold position",
	"They stay exactly where they are and fight only what comes within reach.", function() War.Command("H"); end);
local attack = OrderButton(4, 1, "Ability_DualWield", "A", "A", "Attack",
	"Click, then click the map or the ground. They fight everything they meet on the way there. A right-click on an enemy sends them at that one alone."..SHIFT,
	function() War.SetMode("A"); end);
local patrol = OrderButton(1, 2, "Ability_Hunter_Pathfinding", "P", "P", "Patrol",
	"Click, then click the map or the ground. They walk there and back until told otherwise, and fight what they meet.", function() War.SetMode("P"); end);
local follow = OrderButton(2, 2, "Ability_Hunter_BeastCall", "F", nil, "Follow me",
	"They come to you, stay with you and fight what you fight.", function() War.Command("F"); end);
local defend = OrderButton(3, 2, "Ability_Warrior_DefensiveStance", nil, nil, "Defend your Core",
	"They defend the weakest finished Core under attack. If none are under attack, they defend the one nearest to you.", function()
		local x, y = War.CoreToDefend();
		if ( x ) then
			War.Command("A", x, y);
		end
	end);
local everyone = OrderButton(4, 2, "INV_Misc_GroupLooking", nil, nil, "The whole army",
	"Selects everybody.", function() War.Select({}); end);

-- ------------------------------------------------------------- the portraits

local squad = CreateFrame("Frame", nil, War.card);
War.squad = squad;
squad:SetWidth(PORTRAIT * PORTRAITS_A_ROW + 12);
squad:SetPoint("BOTTOM", War.card, "TOP", 0, -6);
squad:EnableMouse(true);
squad:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background", edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
	tile = true, tileSize = 16, edgeSize = 12, insets = { left = 3, right = 3, top = 3, bottom = 3 } });
squad:SetBackdropColor(0.05, 0.05, 0.05, 0.85);
squad:SetBackdropBorderColor(0.6, 0.5, 0.3, 1);

local function Tab(text, icon)
	local tab = CreateFrame("Button", nil, squad);
	tab:SetWidth(TAB);
	tab:SetHeight(TAB);
	tab.back = tab:CreateTexture(nil, "BACKGROUND");
	tab.back:SetAllPoints();
	tab.back:SetTexture(0.25, 0.2, 0.1, 1);
	if ( icon ) then
		tab.icon = tab:CreateTexture(nil, "ARTWORK");
		tab.icon:SetTexture("Interface\\Icons\\"..icon);
		tab.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92);
		tab.icon:SetPoint("TOPLEFT", 1, -1);
		tab.icon:SetPoint("BOTTOMRIGHT", -1, 1);
	end
	tab.text = tab:CreateFontString(nil, "OVERLAY", "NumberFontNormalSmall");
	tab.text:SetPoint(icon and "BOTTOMRIGHT" or "CENTER", icon and -1 or 0, icon and 1 or 0);
	tab.text:SetText(text or "");
	tab:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD");
	tab:SetScript("OnLeave", GameTooltip_Hide);
	return tab;
end

local kindTabs, groupTabs = {}, {};
for kind, info in ipairs(KINDS) do
	local tab = Tab("", info[2]);
	tab:SetPoint("TOPLEFT", 6 + (kind - 1) * (TAB + 2), -6);
	tab:SetScript("OnClick", function()
		War.SelectWhere(function(soldier) return soldier.kind == kind; end, IsShiftKeyDown());
	end);
	tab:SetScript("OnEnter", function() Tooltip(info[1], "Click to select them all, Shift-click to add them."); end);
	kindTabs[kind] = tab;
end
local peonTab = Tab("", "INV_Pick_02");
peonTab:SetPoint("TOPLEFT", 6 + 3 * (TAB + 2), -6);
peonTab:SetScript("OnClick", function() War.SelectPeons(function() return true; end); end);
peonTab:SetScript("OnEnter", function()
	local idle = 0;
	for _, peon in pairs(War.peons) do
		idle = idle + (peon.class == NO_MINE and 1 or 0);
	end
	Tooltip("Peons", "They carry gold from the mines to your Cores. Click to select them all, or click a mine on the map for those who dig there. Then right-click another mine to send them to it."
		..(idle > 0 and "\n\n|cffff6040"..idle.." of them "..(idle == 1 and "has" or "have").." nothing to do.|r" or ""));
end);
for index = 1, 9 do
	local tab = Tab(index);
	tab:SetWidth(12);
	tab:SetScript("OnClick", function() War.SelectGroup(index, IsShiftKeyDown()); end);
	tab:SetScript("OnEnter", function()
		Tooltip("Group "..index, "Click to select it, Shift-click to add it. Ctrl-"..index.." over the map or this console makes the selected soldiers group "..index..".");
	end);
	groupTabs[index] = tab;
end

function War.SelectGroup(index, add)
	local group = groups[index];
	if ( group ) then
		War.SelectWhere(function(soldier) return group[soldier.id]; end, add);
	end
end

function War.SetGroup(index)
	if ( OnlyPeons() ) then
		return;
	end
	local group = {};
	for _, id in ipairs(War.Selected()) do
		group[id] = true;
	end
	groups[index] = next(group) and group or nil;
	War.Refresh();
end

local portraits = {};
local function Portrait(index)
	local button = CreateFrame("Button", nil, squad);
	button:SetWidth(PORTRAIT - 2);
	button:SetHeight(PORTRAIT - 2);
	button:RegisterForClicks("LeftButtonUp", "RightButtonUp");
	button.edge = button:CreateTexture(nil, "BACKGROUND");
	button.edge:SetAllPoints();
	button.icon = button:CreateTexture(nil, "ARTWORK");
	button.icon:SetTexture(CLASS_ICONS);
	button.icon:SetPoint("TOPLEFT", 1, -1);
	button.icon:SetPoint("BOTTOMRIGHT", -1, 5);
	button.health = button:CreateTexture(nil, "OVERLAY");
	button.health:SetPoint("BOTTOMLEFT", 1, 1);
	button.health:SetHeight(3);
	button:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD");
	button:SetScript("OnLeave", GameTooltip_Hide);
	button:SetScript("OnEnter", function(self)
		local figure = self.figure;
		local health = math.floor(figure.health * 100 + 0.5).."% health";
		if ( self.peon ) then
			Tooltip("Peon, "..health, (figure.class == NO_MINE and "It has nothing to do. " or "").."Click to select this one alone, Ctrl-click everyone at its mine, Shift-click to leave it out.");
		else
			local token = CLASSES[figure.class];
			Tooltip((LOCALIZED_CLASS_NAMES_MALE and LOCALIZED_CLASS_NAMES_MALE[token] or token or "Soldier")..", "..health,
				"Click to select this one alone, Ctrl-click everyone of its class, Shift-click to leave it out.");
		end
	end);
	button:SetScript("OnClick", function(self)
		local figure, picked = self.figure, self.peon and War.workers or War.selection;
		if ( IsShiftKeyDown() ) then
			if ( Everybody() ) then
				War.Select(War.Selected());
			end
			picked[figure.id] = nil;
			War.Refresh();
			War.RedrawMap();
			return;
		end
		local alike = IsControlKeyDown();
		(self.peon and War.SelectPeons or War.SelectWhere)(function(other)
			return other.id == figure.id or (alike and other.class == figure.class);
		end);
	end);
	button:SetPoint("TOPLEFT", 6 + (index - 1) % PORTRAITS_A_ROW * PORTRAIT, -10 - TAB - math.floor((index - 1) / PORTRAITS_A_ROW) * PORTRAIT);
	portraits[index] = button;
	return button;
end

local function DrawSquad()
	local counts, peons, idle = { 0, 0, 0 }, 0, nil;
	for _, soldier in pairs(War.soldiers) do
		counts[soldier.kind] = (counts[soldier.kind] or 0) + 1;
	end
	for kind, tab in ipairs(kindTabs) do
		tab.text:SetText(counts[kind]);
		tab.icon:SetDesaturated(counts[kind] == 0);
	end
	for _, peon in pairs(War.peons) do
		peons, idle = peons + 1, idle or peon.class == NO_MINE;
	end
	peonTab.text:SetText(peons);
	peonTab.text:SetTextColor(1, idle and 0.4 or 1, idle and 0.25 or 1);
	if ( peons > 0 ) then
		peonTab:Show();
	else
		peonTab:Hide();
	end
	local left = 6 + (peons > 0 and 4 or 3) * (TAB + 2) + 3;
	for index, tab in ipairs(groupTabs) do
		local group = groups[index];
		local some;
		for id in pairs(group or {}) do
			some = some or War.soldiers[id];
		end
		if ( some ) then
			tab:ClearAllPoints();
			tab:SetPoint("TOPLEFT", squad, "TOPLEFT", left, -6);
			left = left + 13;
			tab:Show();
		else
			tab:Hide();
		end
	end
	local figures = {};
	if ( next(War.workers) ) then
		for id in pairs(War.workers) do
			table.insert(figures, War.peons[id]);
		end
		table.sort(figures, function(a, b) return a.id < b.id; end);
	elseif ( not War.building ) then
		for _, id in ipairs(War.Selected()) do
			table.insert(figures, War.soldiers[id]);
		end
	end
	local all, peon = Everybody(), next(War.workers) ~= nil;
	for index = 1, math.max(#figures, #portraits) do
		local figure = figures[index];
		local button = portraits[index] or Portrait(index);
		if ( figure ) then
			button.figure, button.peon = figure, peon;
			local coords = CLASS_ICON_TCOORDS and CLASS_ICON_TCOORDS[CLASSES[figure.class]];
			if ( peon ) then
				button.icon:SetTexture(PEON_ICON);
				button.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92);
			elseif ( coords ) then
				button.icon:SetTexture(CLASS_ICONS);
				button.icon:SetTexCoord(unpack(coords));
			end
			button.icon:SetAlpha(all and 0.6 or 1);
			button.health:SetWidth(math.max(0.1, (PORTRAIT - 4) * figure.health));
			button.health:SetTexture(math.min(1, 2 - 2 * figure.health), math.min(1, 2 * figure.health), 0.1, 1);
			button.edge:SetTexture(figure.fights and 0.8 or 0, 0, 0, 1);
			button:Show();
		else
			button:Hide();
		end
	end
	local rows = math.ceil(#figures / PORTRAITS_A_ROW);
	squad:SetHeight(TAB + 14 + rows * PORTRAIT + (rows > 0 and 2 or 0));
	if ( #roster > 0 or peons > 0 ) then
		squad:Show();
	else
		squad:Hide();
	end
end

-- The button of the order the selected all have is lit green, the one waiting for a click gold.
function War.RefreshOrders()
	local shared;
	for index, id in ipairs(War.building and {} or War.Selected()) do
		local order = War.soldiers[id].order;
		shared = index == 1 and order or shared == order and order or nil;
	end
	for _, button in ipairs(buttons) do
		local waiting = War.mode and button.letter == War.mode;
		button.lit:SetVertexColor(waiting and 1.0 or 0.2, waiting and 0.8 or 1.0, 0.2);
		War.Light(button, waiting or (not War.mode and shared and button.letter == shared));
	end
	War.Light(everyone, Everybody() and not War.building);
	DrawSquad();
end

-- ------------------------------------------------------------------- the keys

-- A, S, H, P and Ctrl-1 to 9 are the console's only while the cursor is on it. A key held down when
-- the cursor arrives was pressed for its own binding (S to walk backwards): its release goes there.
local keys, bound = {}, nil;
local function KeyButton(key, press)
	local button = CreateFrame("Button", "CenturionTanarisWarKey"..string.gsub(key, "%W", ""), War.console);
	button:RegisterForClicks("AnyDown", "AnyUp");
	button:SetScript("OnClick", function(self, _, down)
		if ( down ) then
			self.held = true;
			press();
		elseif ( self.held ) then
			self.held = nil;
		else
			local command = GetBindingAction(key);
			if ( command and command ~= "" ) then
				RunBinding(command, "up");
			end
		end
	end);
	keys[key] = button;
end
KeyButton("A", function() War.SetMode("A"); end);
KeyButton("S", function() War.Command("S"); end);
KeyButton("H", function() War.Command("H"); end);
KeyButton("P", function() War.SetMode("P"); end);
for index = 1, 9 do
	KeyButton("CTRL-"..index, function() War.SetGroup(index); end);
end

function War.BindKeys(on)
	on = on and true or nil;
	if ( on == bound ) then
		return;
	end
	if ( on ) then
		for key, button in pairs(keys) do
			button.held = nil;
			SetOverrideBindingClick(War.console, true, key, button:GetName());
		end
	else
		ClearOverrideBindings(War.console);
	end
	-- What it is now, not what was asked: in a fight the game refuses both once an addon has touched
	-- the console. Then it is tried again until it is so.
	bound = string.find(GetBindingAction("S", true), "^CLICK CenturionTanarisWarKey") and true or nil;
end
War.console:HookScript("OnHide", function() War.BindKeys(false); War.EndMode(); end);

local since = 0;
function War.UpdateOrders(elapsed)
	WatchGround();
	since = since + elapsed;
	if ( since > 0.1 ) then
		since = 0;
		War.BindKeys(War.mapBlock:IsMouseOver() or War.card:IsMouseOver() or (squad:IsShown() and squad:IsMouseOver()));
	end
end

-- ----------------------------------------------------------------- the server

-- U, V, E, Y and Z: "<part><parts>:<figure>...", all figures of one kind in one or more lines.
local coming = {};
local function Digits(text, from, to)
	return tonumber(string.sub(text, from, to), 36) or 0;
end
local function Figures(which, rest, length)
	local part, parts, text = string.match(rest, "^(%d)(%d):(.*)$");
	if ( not part ) then
		return;
	end
	if ( part == "1" ) then
		coming[which] = {};
	end
	local list = coming[which];
	if ( not list ) then
		return;
	end
	for at = 1, #text - length + 1, length do
		local figure = string.sub(text, at, at + length - 1);
		local what, order = Digits(figure, 7, 7), string.sub(figure, 9, 9);
		table.insert(list, { id = string.sub(figure, 1, 2), x = Digits(figure, 3, 4) * 2 - 9600, y = Digits(figure, 5, 6) * 2 - 4700,
			kind = math.floor(what / 12) + 1, class = what % 12, health = Digits(figure, 8, 8) / 35,
			order = string.upper(order), fights = order ~= string.upper(order) });
	end
	if ( part == parts ) then
		coming[which] = nil;
		return list;
	end
end

function War.on.U(rest)
	local list = Figures("U", rest, 9);
	if ( not list ) then
		return;
	end
	wipe(War.soldiers);
	wipe(roster);
	for _, soldier in ipairs(list) do
		War.soldiers[soldier.id] = soldier;
		table.insert(roster, soldier.id);
	end
	-- The fallen leave the selection. When all of it has fallen, the next order is not the whole army's.
	local some = next(War.selection);
	for id in pairs(War.selection) do
		if ( not War.soldiers[id] ) then
			War.selection[id] = nil;
		end
	end
	War.fallen = War.fallen or (some and not next(War.selection)) or nil;
	War.RefreshOrders();
	War.RedrawMap();
end

function War.on.Y(rest)
	local list = Figures("Y", rest, 8);
	if ( not list ) then
		return;
	end
	wipe(War.peons);
	for _, peon in ipairs(list) do
		War.peons[peon.id] = peon;
	end
	local some = next(War.workers);
	for id in pairs(War.workers) do
		if ( not War.peons[id] ) then
			War.workers[id] = nil;
		end
	end
	War.fallen = War.fallen or (some and not next(War.workers)) or nil;
	War.RefreshOrders();
	War.RedrawMap();
end

function War.on.Z(rest)
	War.enemyPeons = Figures("Z", rest, 8) or War.enemyPeons;
	War.RedrawMap();
end

function War.on.V(rest)
	War.allies = Figures("V", rest, 8) or War.allies;
	War.RedrawMap();
end

function War.on.E(rest)
	War.enemies = Figures("E", rest, 8) or War.enemies;
	War.RedrawMap();
end

-- A new war, or this one again after a reload.
function War.ResetOrders()
	wipe(War.soldiers);
	wipe(War.selection);
	wipe(War.peons);
	wipe(War.workers);
	wipe(roster);
	wipe(groups);
	War.allies, War.enemies, War.enemyPeons = {}, {}, {};
	War.EndMode();
	War.building, War.fallen = nil, nil;
	War.RefreshOrders();
end
