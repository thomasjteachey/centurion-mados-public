-- CENTURION_TanarisWar: the command panel of the War for Tanaris, the RTS on the Tanaris
-- battleground (server: Battlegrounds/Zones/BattlegroundTRTWar.h).
--   in  (CHAT_MSG_ADDON, prefix CCGAME):
--     RTS:ON:<side 0 Alliance, 1 Horde>:<workshop spell>:<workshop cost>:<cannon cost>:<melee>:<ranged>:<healer>
--     RTS:OFF
--     RTS:S:<supplies>:<a minute>:<melee>:<ranged>:<healers>:<in training>:<workshops>:<army cap>
--          :<own Core %>:<enemy Core %>:<wells, O own E enemy N nobody>:<wells being taken, likewise>
--     RTS:D:<bearing>,<yards>;...   own Core, enemy Core, the five wells; hundredths of a radian
--   out (SendAddonMessage CCGAMEREQ):
--     RTS:SYNC   RTS:TRAIN:<kind 0-2>   RTS:CANNON   RTS:ORDER:<kind mask>:<H|F|A>:<objective>
-- Objectives: 0 the Alliance Core, 1 the Horde Core, 2-6 the wells.
--
-- The panel exists only while the server says the match does. The workshop button casts the
-- summoning spell, so its model shows at the cursor and the next click places it.

local WELLS = { "Southern well", "Western well", "Central well", "Eastern well", "Northern well" };
local UNITS = {
	{ name = "Melee fighter", plural = "Melee fighters", icon = "Interface\\Icons\\INV_Sword_27",
		about = "A playerbot that fights up close: a warrior, a rogue, or a paladin, shaman or druid built for it." },
	{ name = "Ranged fighter", plural = "Ranged fighters", icon = "Interface\\Icons\\Ability_Marksmanship",
		about = "A playerbot that fights from range: a hunter, a mage, a warlock, or a priest, shaman or druid built for it." },
	{ name = "Healer", plural = "Healers", icon = "Interface\\Icons\\Spell_Holy_FlashHeal",
		about = "A playerbot that keeps the others alive: a priest, paladin, shaman or druid built for it. Send it with company." },
};
local WIDTH, ROW = 236, 18;
local OWN, ENEMY, NOBODY = { 0.25, 1.0, 0.25 }, { 1.0, 0.25, 0.2 }, { 1.0, 0.82, 0.0 };

local side, spell, costs;          -- nil side: no war
local supplies, workshops = 0, 0;
local distances = {};              -- [row] = { bearing, yards }
local lastOrder;                   -- the button or row last clicked

local function Send(request)
	local me = UnitName("player");
	if ( me ) then
		SendAddonMessage("CCGAMEREQ", "RTS:"..request, "WHISPER", me);
	end
end

local function Tooltip(owner, title, body, cost)
	GameTooltip:SetOwner(owner, "ANCHOR_LEFT");
	GameTooltip:SetText(title, 1, 0.82, 0);
	if ( cost ) then
		local short = supplies < cost;
		GameTooltip:AddLine(cost.." supplies", 1, short and 0.2 or 1, short and 0.2 or 1);
	end
	GameTooltip:AddLine(body, 1, 1, 1, true);
	GameTooltip:Show();
end

local function Label(parent, font, justify)
	local text = parent:CreateFontString(nil, "OVERLAY", font);
	text:SetJustifyH(justify or "LEFT");
	return text;
end

-- ------------------------------------------------------------------ the panel

local panel = CreateFrame("Frame", "CenturionTanarisWarFrame", UIParent);
panel:SetWidth(WIDTH);
panel:SetPoint("RIGHT", UIParent, "RIGHT", -96, -20);
panel:SetBackdrop({ bgFile = "Interface\\Tooltips\\UI-Tooltip-Background",
	edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border", tile = true, tileSize = 16, edgeSize = 16,
	insets = { left = 4, right = 4, top = 4, bottom = 4 } });
panel:SetBackdropColor(0, 0, 0, 0.75);
panel:SetBackdropBorderColor(0.6, 0.5, 0.3);
panel:SetClampedToScreen(true);
panel:SetMovable(true);
panel:EnableMouse(true);
panel:RegisterForDrag("LeftButton");
panel:SetScript("OnDragStart", panel.StartMoving);
panel:SetScript("OnDragStop", panel.StopMovingOrSizing);
panel:Hide();

panel.supplies = Label(panel, "GameFontNormalLarge");
panel.supplies:SetPoint("TOPLEFT", 10, -9);
panel.army = Label(panel, "GameFontHighlightSmall", "RIGHT");
panel.army:SetPoint("TOPRIGHT", -10, -12);

local function CoreBar(text, color, y)
	local bar = CreateFrame("StatusBar", nil, panel);
	bar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar");
	bar:SetStatusBarColor(color[1] * 0.8, color[2] * 0.8, color[3] * 0.8);
	bar:SetMinMaxValues(0, 100);
	bar:SetHeight(13);
	bar:SetPoint("TOPLEFT", 10, y);
	bar:SetPoint("TOPRIGHT", -10, y);
	local back = bar:CreateTexture(nil, "BACKGROUND");
	back:SetTexture(0, 0, 0, 0.6);
	back:SetAllPoints();
	bar.name = Label(bar, "GameFontHighlightSmall");
	bar.name:SetPoint("LEFT", 4, 0);
	bar.name:SetText(text);
	bar.value = Label(bar, "GameFontHighlightSmall", "RIGHT");
	bar.value:SetPoint("RIGHT", -4, 0);
	return bar;
end
panel.ownCore = CoreBar("Your Core", OWN, -31);
panel.enemyCore = CoreBar("Enemy Core", ENEMY, -47);

local function IconButton(x, y, icon)
	local button = CreateFrame("Button", nil, panel);
	button:SetWidth(36);
	button:SetHeight(36);
	button:SetPoint("TOPLEFT", x, y);
	button.icon = button:CreateTexture(nil, "ARTWORK");
	button.icon:SetAllPoints();
	button.icon:SetTexture(icon);
	button:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD");
	button:SetPushedTexture("Interface\\Buttons\\UI-Quickslot-Depress");
	button.count = button:CreateFontString(nil, "OVERLAY", "NumberFontNormal");
	button.count:SetPoint("BOTTOMRIGHT", -2, 2);
	button.cost = Label(button, "GameFontHighlightSmall", "CENTER");
	button.cost:SetPoint("TOP", button, "BOTTOM", 0, -2);
	button:SetScript("OnLeave", GameTooltip_Hide);
	return button;
end

-- What supplies buy: two buildings, then three kinds of soldier, each a playerbot.
local BUY_Y = -68;
local workshop = IconButton(10, BUY_Y, "Interface\\Icons\\INV_Misc_Gear_01");
workshop:SetScript("OnClick", function()
	if ( SpellIsTargeting() ) then
		SpellStopTargeting();
	elseif ( spell ) then
		CastSpellByID(spell);
	end
end);
workshop:SetScript("OnEnter", function(self)
	Tooltip(self, "Goblin Workshop", "Your soldiers are hired here. Click, then click the ground where it should stand: its gate opens toward you. A workshop near the front saves your army the walk.", costs and costs.workshop);
end);

local cannon = IconButton(53, BUY_Y, "Interface\\Icons\\Ability_Vehicle_SiegeEngineCannon");
cannon:SetScript("OnClick", function() Send("CANNON"); end);
cannon:SetScript("OnEnter", function(self)
	Tooltip(self, "Guard Cannon", "Built right in front of you. It fires on enemies who come near. It must stand near your Core, a workshop or a well you hold.", costs and costs.cannon);
end);

local units = {};
for kind, info in ipairs(UNITS) do
	local button = IconButton(106 + (kind - 1) * 41, BUY_Y, info.icon);
	button:SetScript("OnClick", function() Send("TRAIN:"..(kind - 1)); end);
	button:SetScript("OnEnter", function(self)
		Tooltip(self, "Hire a "..string.lower(info.name), info.about, costs and costs[kind]);
	end);
	-- Ticked: this kind takes the orders given below.
	local check = CreateFrame("CheckButton", nil, panel, "UICheckButtonTemplate");
	check:SetWidth(22);
	check:SetHeight(22);
	check:SetPoint("TOP", button.cost, "BOTTOM", 0, 1);
	check:SetChecked(true);
	check:SetScript("OnEnter", function(self)
		Tooltip(self, info.plural.." take orders", "The orders below go to every kind of soldier that is ticked. New ones join in by themselves.");
	end);
	check:SetScript("OnLeave", GameTooltip_Hide);
	button.check = check;
	units[kind] = button;
end

local function Order(source, letter, objective)
	local mask = 0;
	for kind, button in ipairs(units) do
		if ( button.check:GetChecked() ) then
			mask = mask + 2 ^ (kind - 1);
		end
	end
	if ( mask == 0 ) then
		UIErrorsFrame:AddMessage("Tick the soldiers the order is for.", 1.0, 0.1, 0.1, 1.0);
		return;
	end
	Send(string.format("ORDER:%d:%s:%d", mask, letter, objective or 0));
	if ( lastOrder ) then
		lastOrder:UnlockHighlight();
	end
	lastOrder = source;
	source:LockHighlight();
end

local ORDER_Y = BUY_Y - 74;
local function OrderButton(x, text, letter, tip)
	local button = CreateFrame("Button", nil, panel, "UIPanelButtonTemplate");
	button:SetWidth((WIDTH - 24) / 2);
	button:SetHeight(21);
	button:SetPoint("TOPLEFT", x, ORDER_Y);
	button:SetText(text);
	button:SetScript("OnClick", function(self) Order(self, letter); end);
	button:SetScript("OnEnter", function(self) Tooltip(self, text, tip); end);
	button:SetScript("OnLeave", GameTooltip_Hide);
	return button;
end
local follow = OrderButton(10, "Follow me", "F", "Your soldiers come to you, stay with you and fight what you fight.");
OrderButton(10 + (WIDTH - 24) / 2 + 4, "Hold here", "H", "Your soldiers stop where they are and guard the spot.");

-- Where to send them: a row each, with the way there and who holds it.
local ROWS_Y = ORDER_Y - 26;
local rows = {};
local function ObjectiveOf(row)
	if ( row == 1 ) then
		return side;           -- own Core
	elseif ( row == 2 ) then
		return 1 - side;       -- enemy Core
	end
	return row - 1;
end
local SHOWN = { 2, 5, 3, 4, 6, 7, 1 };   -- the enemy Core first, home last
for place, row in ipairs(SHOWN) do
	local button = CreateFrame("Button", nil, panel);
	button:SetHeight(ROW);
	button:SetPoint("TOPLEFT", 8, ROWS_Y - (place - 1) * ROW);
	button:SetPoint("TOPRIGHT", -8, ROWS_Y - (place - 1) * ROW);
	button:SetHighlightTexture("Interface\\QuestFrame\\UI-QuestTitleHighlight", "ADD");
	button.arrow = button:CreateTexture(nil, "ARTWORK");
	button.arrow:SetTexture("Interface\\Minimap\\MinimapArrow");
	button.arrow:SetWidth(24);
	button.arrow:SetHeight(24);
	button.arrow:SetPoint("LEFT", -3, 0);
	button.name = Label(button, "GameFontHighlightSmall");
	button.name:SetPoint("LEFT", 20, 0);
	button.yards = Label(button, "GameFontHighlightSmall", "RIGHT");
	button.yards:SetPoint("RIGHT", -4, 0);
	button:SetScript("OnClick", function(self) Order(self, "A", ObjectiveOf(row)); end);
	button:SetScript("OnEnter", function(self)
		if ( row == 1 ) then
			Tooltip(self, "Defend your Core", "Your soldiers go home and fight whatever is there. If the Core falls, you lose.");
		elseif ( row == 2 ) then
			Tooltip(self, "Attack the enemy Core", "Your soldiers march on the enemy Core, fighting what they meet. Destroy it to win.");
		else
			Tooltip(self, "Take the "..string.lower(WELLS[row - 2]), "Your soldiers march there and hold it. A well is taken in ten seconds when only your side is at it, and pays supplies for as long as you hold it.");
		end
	end);
	button:SetScript("OnLeave", GameTooltip_Hide);
	button.name:SetText(row == 1 and "Defend your Core" or row == 2 and "Enemy Core" or WELLS[row - 2]);
	if ( row <= 2 ) then
		local color = row == 1 and OWN or ENEMY;
		button.name:SetTextColor(color[1], color[2], color[3]);
	end
	rows[row] = button;
end
panel:SetHeight(-(ROWS_Y - #SHOWN * ROW) + 8);

-- --------------------------------------------------------------- what it shows

local function Dim(button, cost)
	local can = cost and supplies >= cost;
	button.icon:SetDesaturated(not can);
	if ( can ) then
		button.cost:SetTextColor(1, 1, 1);
	else
		button.cost:SetTextColor(1, 0.3, 0.3);
	end
	button.cost:SetText(cost or "");
end

local function DrawCosts()
	Dim(workshop, costs.workshop);
	Dim(cannon, costs.cannon);
	for kind, button in ipairs(units) do
		Dim(button, costs[kind]);
		if ( workshops == 0 ) then
			button.icon:SetDesaturated(true);
		end
	end
end

local function DrawBar(bar, percent)
	bar:SetValue(percent);
	bar.value:SetText(percent.."%");
end

local function DrawState(line)
	local field = { strsplit(":", line) };
	if ( #field < 12 ) then
		return;
	end
	supplies = tonumber(field[1]) or 0;
	workshops = tonumber(field[7]) or 0;
	panel.supplies:SetText(string.format("%d |cff40ff40+%s|r", supplies, field[2]));
	local army, training = 0, tonumber(field[6]) or 0;
	for kind, button in ipairs(units) do
		local count = tonumber(field[2 + kind]) or 0;
		army = army + count;
		button.count:SetText(count > 0 and count or "");
	end
	panel.army:SetText(string.format("Army %d/%s%s", army, field[8], training > 0 and string.format(" |cffffd100(+%d)|r", training) or ""));
	workshop.count:SetText(workshops > 0 and workshops or "");
	DrawBar(panel.ownCore, tonumber(field[9]) or 0);
	DrawBar(panel.enemyCore, tonumber(field[10]) or 0);
	for well = 1, #WELLS do
		local owner, taking = string.sub(field[11], well, well), string.sub(field[12], well, well);
		local color = owner == "O" and OWN or owner == "E" and ENEMY or NOBODY;
		local name = rows[2 + well].name;
		name:SetTextColor(color[1], color[2], color[3]);
		name:SetText(WELLS[well]..(taking == "O" and " |cff40ff40(taking)|r" or taking == "E" and " |cffff4030(under attack)|r" or ""));
	end
	DrawCosts();
end

local function DrawDistances(line)
	local row = 0;
	for bearing, yards in string.gmatch(line, "(%-?%d+),(%d+)") do
		row = row + 1;
		distances[row] = distances[row] or {};
		distances[row].bearing = tonumber(bearing) / 100;
		if ( rows[row] ) then
			rows[row].yards:SetText(yards);
		end
	end
end

-- The bearings come once a second; the arrows turn with the player every frame.
panel:SetScript("OnUpdate", function()
	local facing = GetPlayerFacing and GetPlayerFacing();
	if ( not facing ) then
		return;
	end
	for row, button in pairs(rows) do
		if ( distances[row] ) then
			button.arrow:SetRotation(distances[row].bearing - facing);
		end
	end
end);

-- ----------------------------------------------------------------- the server

local events = CreateFrame("Frame");
events:RegisterEvent("CHAT_MSG_ADDON");
events:RegisterEvent("PLAYER_ENTERING_WORLD");
events:SetScript("OnEvent", function(self, event, prefix, message)
	if ( event == "PLAYER_ENTERING_WORLD" ) then
		-- Left the battleground, or the UI was reloaded in the middle of it.
		panel:Hide();
		side = nil;
		local inside, kind = IsInInstance();
		if ( inside and kind == "pvp" ) then
			Send("SYNC");
		end
		return;
	end
	if ( prefix ~= "CCGAME" or type(message) ~= "string" ) then
		return;
	end
	local what, rest = string.match(message, "^RTS:(%u+):?(.*)$");
	if ( what == "ON" ) then
		local team, id, workshopCost, cannonCost, melee, ranged, healer = strsplit(":", rest);
		if ( not side and lastOrder ) then
			lastOrder:UnlockHighlight();
			lastOrder = nil;
		end
		side = tonumber(team);
		spell = tonumber(id);
		costs = { workshop = tonumber(workshopCost), cannon = tonumber(cannonCost),
			tonumber(melee), tonumber(ranged), tonumber(healer) };
		-- what the server has every commander's soldiers do to begin with
		if ( not lastOrder ) then
			lastOrder = follow;
			follow:LockHighlight();
		end
		DrawCosts();
		panel:Show();
	elseif ( what == "OFF" ) then
		side = nil;
		panel:Hide();
	elseif ( what == "S" and side ) then
		DrawState(rest);
	elseif ( what == "D" and side ) then
		DrawDistances(rest);
	end
end);
