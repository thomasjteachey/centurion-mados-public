-- CENTURION_TanarisWar: the console of the War for Tanaris, the RTS on the Tanaris
-- battleground (server: Battlegrounds/Zones/BattlegroundTRTWar.h).
--   in  (CHAT_MSG_ADDON, prefix CCGAME):
--     RTS:ON:<side 0 Alliance, 1 Horde>:<workshop spell>:<workshop cost>:<cannon cost>:<melee>:<ranged>:<healer>
--     RTS:OFF
--     RTS:S:<supplies>:<a minute>:<melee>:<ranged>:<healers>:<in training>:<workshops>:<army cap>
--          :<own Core %>:<enemy Core %>:<wells, O own E enemy N nobody>:<wells being taken, likewise>
--          :<1 while you stand in one of your workshops, where soldiers are hired | 0>
--     RTS:D:<bearing>,<yards>;...   own Core, enemy Core, the five wells; hundredths of a radian
--     RTS:B:<W workshop | C cannon>,<x>,<y>;...   what your side has built
--     RTS:P:<why the workshop cannot stand where its preview is; nothing: it can>
--   out (SendAddonMessage CCGAMEREQ):
--     RTS:CHECK:<x>:<y>   where the workshop's preview is, in tenths of a yard
--     RTS:SYNC   RTS:TRAIN:<kind 0-2>   RTS:CANNON   RTS:ORDER:<kind mask>:<H|F|A>:<objective>
-- Objectives: 0 the Alliance Core, 1 the Horde Core, 2-6 the wells.
--
-- It lies along the bottom like a strategy game's: the battlefield on the left of the action
-- bar, the squads and the command buttons on the right, supplies at the top of the screen. It
-- is there only while the server says the match is. The art is Interface\Centurion\TanarisWar
-- (patch-R), made by tc-lplus tools/tanaris/build_war_console_art.py; the sizes here are its.

local ART = "Interface\\Centurion\\TanarisWar\\";
local ICON = "Interface\\Icons\\";
local BLOCK_W, BLOCK_H = 236, 264;       -- a block with the ornament on top
local HOLE_X, HOLE_Y, HOLE = 20, 48, 196; -- its opening, from the top left
local LEDGE_W, LEDGE_H = 128, 72;
local CELL, GAP = 44, 4;

-- What the pictures cover, in the world's own yards: x grows north, y grows west.
local FIELD = { top = -7040, bottom = -9520, left = -2210, right = -4690 };
local ZONE = { top = -6980, bottom = -9580, left = -1450, right = -5350 };  -- WorldMapArea 9532

local CORES = { [0] = { -9315, -3010 }, [1] = { -7246, -3761 } };
local WELLS = {
	{ "Southern well", -9200, -3560 }, { "Western well", -8580, -2940 }, { "Central well", -8420, -3740 },
	{ "Eastern well", -8100, -4020 }, { "Northern well", -7420, -3240 },
};
local UNITS = {
	{ name = "Melee fighter", plural = "Melee fighters", icon = "INV_Sword_27",
		about = "A playerbot that fights up close: a warrior, a rogue, or a paladin, shaman or druid built for it." },
	{ name = "Ranged fighter", plural = "Ranged fighters", icon = "Ability_Marksmanship",
		about = "A playerbot that fights from range: a hunter, a mage, a warlock, or a priest, shaman or druid built for it." },
	{ name = "Healer", plural = "Healers", icon = "Spell_Holy_FlashHeal",
		about = "A playerbot that keeps the others alive: a priest, paladin, shaman or druid built for it. Send it with company." },
};
local OWN, ENEMY, NOBODY = { 0.25, 1.0, 0.25 }, { 1.0, 0.25, 0.2 }, { 1.0, 0.85, 0.3 };
local PIN = { core = 0, well = 1, shop = 2, gun = 3, dot = 4, ring = 5 };

local side, spell, costs;                -- nil side: no war
local supplies, workshops, armySize = 0, 0, 0;
local inside;                            -- in one of our workshops: soldiers can be hired
local distances = {};                    -- [row] = yards; rows: own Core, enemy Core, the wells
local selected = { true, true, true };   -- the squads that take orders
local counts = { 0, 0, 0 };
local lastOrder, lastRow;                -- the button lit, and the mark it points at
local targeting;                         -- Attack was pressed: the next mark clicked is the target
local Refresh;

local function Send(request)
	local me = UnitName("player");
	if ( me ) then
		SendAddonMessage("CCGAMEREQ", "RTS:"..request, "WHISPER", me);
	end
end

local function Label(parent, font, justify)
	local text = parent:CreateFontString(nil, "OVERLAY", font);
	text:SetJustifyH(justify or "LEFT");
	return text;
end

local function PinTexture(parent, layer, kind, size)
	local texture = parent:CreateTexture(nil, layer);
	texture:SetTexture(ART.."Pins");
	texture:SetTexCoord(PIN[kind] / 8, (PIN[kind] + 1) / 8, 0, 1);
	texture:SetWidth(size);
	texture:SetHeight(size);
	return texture;
end

-- ---------------------------------------------------------------- the console

local console = CreateFrame("Frame", "CenturionTanarisWarFrame", UIParent);
console:SetAllPoints(UIParent);
console:SetFrameStrata("LOW");
console:Hide();

local function Block()
	local block = CreateFrame("Frame", nil, console);
	block:SetWidth(BLOCK_W);
	block:SetHeight(BLOCK_H);
	block:SetHitRectInsets(0, 0, 30, 0);
	block:EnableMouse(true);             -- a click beside a button is not a click on the ground
	block.art = block:CreateTexture(nil, "BACKGROUND");
	block.art:SetAllPoints();
	block.hole = CreateFrame("Frame", nil, block);
	block.hole:SetPoint("TOPLEFT", HOLE_X, -HOLE_Y);
	block.hole:SetWidth(HOLE);
	block.hole:SetHeight(HOLE);
	return block;
end
local mapBlock, card = Block(), Block();
console.map, console.card = mapBlock, card;

local ledge = CreateFrame("Frame", nil, console);
ledge:SetFrameStrata("BACKGROUND");
ledge:SetHeight(LEDGE_H);
ledge.pieces = {};

local topBar = CreateFrame("Frame", nil, console);
topBar:SetWidth(500);
topBar:SetHeight(40);
topBar:SetPoint("TOP", UIParent, "TOP", 0, 0);
topBar.art = topBar:CreateTexture(nil, "BACKGROUND");
topBar.art:SetAllPoints();

-- The tooltip stands over the buttons, where it covers nothing.
local function Tooltip(title, body, cost, beside)
	if ( beside ) then
		GameTooltip:SetOwner(beside, "ANCHOR_RIGHT");
	else
		GameTooltip:SetOwner(card, "ANCHOR_NONE");
		GameTooltip:ClearAllPoints();
		GameTooltip:SetPoint("BOTTOMRIGHT", card, "TOPRIGHT", 0, 4);
	end
	GameTooltip:SetText(title, 1, 0.82, 0);
	if ( cost ) then
		local short = supplies < cost;
		GameTooltip:AddLine(cost.." supplies", 1, short and 0.2 or 1, short and 0.2 or 1);
	end
	GameTooltip:AddLine(body, 1, 1, 1, true);
	GameTooltip:Show();
end

-- ----------------------------------------------------------- the top of the screen

local function Field(left, width, icon)
	local field = CreateFrame("Frame", nil, topBar);
	field:SetPoint("TOPLEFT", left, -6);
	field:SetWidth(width);
	field:SetHeight(21);
	field:EnableMouse(true);
	field:SetScript("OnLeave", GameTooltip_Hide);
	if ( icon ) then
		field.icon = field:CreateTexture(nil, "ARTWORK");
		field.icon:SetTexture(ICON..icon);
		field.icon:SetTexCoord(0.08, 0.92, 0.08, 0.92);
		field.icon:SetWidth(17);
		field.icon:SetHeight(17);
		field.icon:SetPoint("LEFT", 3, 0);
		field.text = Label(field, "GameFontHighlight");
		field.text:SetPoint("LEFT", 25, 0);
	end
	return field;
end

local function TopTip(field, title, body)
	field:SetScript("OnEnter", function(self)
		GameTooltip:SetOwner(self, "ANCHOR_BOTTOM", 0, -8);
		GameTooltip:SetText(title, 1, 0.82, 0);
		GameTooltip:AddLine(body, 1, 1, 1, true);
		GameTooltip:Show();
	end);
end

local function CoreField(left, text, color)
	local field = Field(left, 120);
	local bar = CreateFrame("StatusBar", nil, field);
	bar:SetStatusBarTexture("Interface\\TargetingFrame\\UI-StatusBar");
	bar:SetStatusBarColor(color[1] * 0.75, color[2] * 0.75, color[3] * 0.75);
	bar:SetMinMaxValues(0, 100);
	bar:SetPoint("TOPLEFT", 3, -3);
	bar:SetPoint("BOTTOMRIGHT", -3, 3);
	field.name = Label(bar, "GameFontHighlightSmall");
	field.name:SetPoint("LEFT", 5, 0);
	field.name:SetText(text);
	field.value = Label(bar, "GameFontHighlightSmall", "RIGHT");
	field.value:SetPoint("RIGHT", -5, 0);
	field.bar = bar;
	return field;
end

local ownCore = CoreField(14, "Your Core", OWN);
TopTip(ownCore, "Your Core", "If it falls, your side loses.");
local supplyField = Field(142, 104, "INV_Misc_Coin_02");
TopTip(supplyField, "Supplies", "They pay for soldiers and buildings. Your Core brings some in, and every well your side holds brings more. The green number is what comes in a minute.");
local armyField = Field(254, 104, "INV_Misc_GroupLooking");
TopTip(armyField, "Army", "The soldiers you have, and the most you can have. In brackets: still on their way.");
local enemyCore = CoreField(366, "Enemy Core", ENEMY);
TopTip(enemyCore, "Enemy Core", "Destroy it to win.");

-- ------------------------------------------------------------------- the buttons

local function Cell(column, row)
	local x, y = 4 + (column - 1) * (CELL + GAP), 4 + (row - 1) * (CELL + GAP);
	return x, y;
end

local function CommandButton(column, row, icon)
	local button = CreateFrame("Button", nil, card.hole);
	button:SetWidth(CELL);
	button:SetHeight(CELL);
	local x, y = Cell(column, row);
	button:SetPoint("TOPLEFT", x, -y);
	button.icon = button:CreateTexture(nil, "BORDER");
	button.icon:SetPoint("TOPLEFT", 4, -4);
	button.icon:SetPoint("BOTTOMRIGHT", -4, 4);
	button.icon:SetTexture(ICON..icon);
	button.icon:SetTexCoord(0.07, 0.93, 0.07, 0.93);
	button.rim = button:CreateTexture(nil, "ARTWORK");
	button.rim:SetTexture(ART.."Rim");
	button.rim:SetAllPoints();
	button.lit = button:CreateTexture(nil, "OVERLAY");
	button.lit:SetTexture(ART.."Glow");
	button.lit:SetBlendMode("ADD");
	button.lit:SetVertexColor(0.2, 1.0, 0.2);
	button.lit:SetAllPoints();
	button.lit:Hide();
	button:SetHighlightTexture("Interface\\Buttons\\ButtonHilight-Square", "ADD");
	button.count = button:CreateFontString(nil, "OVERLAY", "NumberFontNormalLarge");
	button.count:SetPoint("BOTTOMRIGHT", -6, 6);
	button.cost = button:CreateFontString(nil, "OVERLAY", "NumberFontNormalSmall");
	button.cost:SetPoint("BOTTOM", 0, 6);
	-- pressed: the icon sinks a little
	button:SetScript("OnMouseDown", function(self)
		self.icon:SetPoint("TOPLEFT", 6, -6);
		self.icon:SetPoint("BOTTOMRIGHT", -6, 6);
	end);
	button:SetScript("OnMouseUp", function(self)
		self.icon:SetPoint("TOPLEFT", 4, -4);
		self.icon:SetPoint("BOTTOMRIGHT", -4, 4);
	end);
	button:SetScript("OnLeave", GameTooltip_Hide);
	return button;
end

for row = 1, 4 do
	for column = 1, 4 do
		local socket = card.hole:CreateTexture(nil, "BACKGROUND");
		local x, y = Cell(column, row);
		socket:SetTexture(ART.."Slot");
		socket:SetPoint("TOPLEFT", x, -y);
		socket:SetWidth(CELL);
		socket:SetHeight(CELL);
	end
end

local function Order(source, letter, row)
	local mask = 0;
	for kind = 1, 3 do
		if ( selected[kind] ) then
			mask = mask + 2 ^ (kind - 1);
		end
	end
	local objective = 0;
	if ( row == 1 ) then
		objective = side;                -- own Core
	elseif ( row == 2 ) then
		objective = 1 - side;            -- enemy Core
	elseif ( row ) then
		objective = row - 1;
	end
	Send(string.format("ORDER:%d:%s:%d", mask, letter, objective));
	PlaySound("igMainMenuOptionCheckBoxOn");
	lastOrder, lastRow, targeting = source, row, nil;
	Refresh();
end

-- First row: the squads. Those lit take the orders.
local squads = {};
for kind, info in ipairs(UNITS) do
	local button = CommandButton(kind, 1, info.icon);
	button:SetScript("OnClick", function()
		if ( IsShiftKeyDown() ) then
			selected[kind] = not selected[kind];
			if ( not (selected[1] or selected[2] or selected[3]) ) then
				selected[kind] = true;
			end
		else
			for other = 1, 3 do
				selected[other] = other == kind;
			end
		end
		PlaySound("igMainMenuOptionCheckBoxOn");
		Refresh();
	end);
	button:SetScript("OnEnter", function()
		Tooltip(info.plural..": "..counts[kind], "Click to give orders to these alone, Shift-click to add them or leave them out. New ones join in by themselves.");
	end);
	squads[kind] = button;
end
local everyone = CommandButton(4, 1, "INV_Misc_GroupLooking");
everyone:SetScript("OnClick", function()
	selected[1], selected[2], selected[3] = true, true, true;
	PlaySound("igMainMenuOptionCheckBoxOn");
	Refresh();
end);
everyone:SetScript("OnEnter", function() Tooltip("The whole army", "Click to give orders to all your soldiers."); end);

-- Second row: orders.
local follow = CommandButton(1, 2, "Ability_Rogue_Sprint");
follow:SetScript("OnClick", function(self) Order(self, "F"); end);
follow:SetScript("OnEnter", function() Tooltip("Follow me", "Your soldiers come to you, stay with you and fight what you fight."); end);
local hold = CommandButton(2, 2, "INV_Shield_06");
hold:SetScript("OnClick", function(self) Order(self, "H"); end);
hold:SetScript("OnEnter", function() Tooltip("Hold here", "Your soldiers stop where they are and guard the spot."); end);
local attack = CommandButton(3, 2, "Ability_DualWield");
attack:SetScript("OnClick", function()
	targeting = not targeting;
	PlaySound("igMainMenuOptionCheckBoxOn");
	if ( targeting ) then
		UIErrorsFrame:AddMessage("Choose a well or a Core on the map.", 1.0, 0.82, 0.0, 1.0);
	end
	Refresh();
end);
attack:SetScript("OnEnter", function()
	Tooltip("Attack", "Click, then click a well or the enemy Core on the map. Your soldiers march there, fight what they meet and hold it. You can also click the map straight away.");
end);
local defend = CommandButton(4, 2, "Ability_Warrior_DefensiveStance");
defend:SetScript("OnClick", function(self) Order(self, "A", 1); end);
defend:SetScript("OnEnter", function() Tooltip("Defend your Core", "Your soldiers go home and fight whatever is there. If the Core falls, you lose."); end);

-- Third row: hire. Each soldier is a playerbot.
local hire = {};
for kind, info in ipairs(UNITS) do
	local button = CommandButton(kind, 3, info.icon);
	button:SetScript("OnClick", function()
		Send("TRAIN:"..(kind - 1));
		PlaySound("igMainMenuOptionCheckBoxOn");
	end);
	button:SetScript("OnEnter", function()
		Tooltip("Hire a "..string.lower(info.name), info.about..(workshops == 0 and "\n\n|cffff4030You need a Goblin Workshop first.|r"
			or not inside and "\n\n|cffff4030Go inside one of your workshops to hire.|r" or ""), costs and costs[kind]);
	end);
	hire[kind] = button;
end

-- Fourth row: build.
local workshop = CommandButton(1, 4, "INV_Misc_Gear_01");
workshop:SetScript("OnClick", function()
	if ( SpellIsTargeting() ) then
		SpellStopTargeting();
	elseif ( spell ) then
		CastSpellByID(spell);
	end
end);
workshop:SetScript("OnEnter", function()
	Tooltip("Goblin Workshop", "Your soldiers are hired inside it. Click, then click the ground where it should stand: its gate opens toward you. A workshop near the front saves your army the walk.", costs and costs.workshop);
end);
local cannon = CommandButton(2, 4, "Ability_Vehicle_SiegeEngineCannon");
cannon:SetScript("OnClick", function()
	Send("CANNON");
	PlaySound("igMainMenuOptionCheckBoxOn");
end);
cannon:SetScript("OnEnter", function()
	Tooltip("Guard Cannon", "Built right in front of you. It fires on enemies who come near. It must stand near your Core, a workshop or a well you hold.", costs and costs.cannon);
end);

-- ----------------------------------------------------------------------- the map

local map = mapBlock.hole;
map.picture = map:CreateTexture(nil, "BACKGROUND");
map.picture:SetTexture(ART.."Field");
map.picture:SetAllPoints();

local function PlaceOnMap(region, x, y)
	region:ClearAllPoints();
	region:SetPoint("CENTER", map, "TOPLEFT", (FIELD.left - y) / (FIELD.left - FIELD.right) * HOLE,
		-(FIELD.top - x) / (FIELD.top - FIELD.bottom) * HOLE);
end

local marks = {};                        -- [row]: own Core, enemy Core, the wells
for row = 1, 2 + #WELLS do
	local mark = CreateFrame("Button", nil, map);
	mark:SetFrameLevel(map:GetFrameLevel() + 3);
	mark:SetWidth(row <= 2 and 26 or 22);
	mark:SetHeight(row <= 2 and 26 or 22);
	mark.pin = PinTexture(mark, "ARTWORK", row <= 2 and "core" or "well", row <= 2 and 22 or 18);
	mark.pin:SetPoint("CENTER");
	mark.ring = PinTexture(mark, "OVERLAY", "ring", 30);
	mark.ring:SetPoint("CENTER");
	mark.ring:Hide();
	if ( row <= 2 ) then
		mark.back = mark:CreateTexture(nil, "ARTWORK");
		mark.back:SetTexture(0, 0, 0, 0.9);
		mark.back:SetWidth(26);
		mark.back:SetHeight(5);
		mark.back:SetPoint("TOP", mark.pin, "BOTTOM", 0, 0);
		mark.health = mark:CreateTexture(nil, "OVERLAY");
		mark.health:SetHeight(3);
		mark.health:SetPoint("LEFT", mark.back, "LEFT", 1, 0);
	end
	mark:SetScript("OnClick", function() Order(row == 1 and defend or attack, "A", row); end);
	mark:SetScript("OnEnter", function(self)
		local away = distances[row] and "\n|cffa0a0a0"..distances[row].." yards from you|r" or "";
		if ( row == 1 ) then
			Tooltip("Your Core", "Click: your soldiers go home and defend it."..away, nil, self);
		elseif ( row == 2 ) then
			Tooltip("Enemy Core", "Click: your soldiers march on it. Destroy it to win."..away, nil, self);
		else
			Tooltip(WELLS[row - 2][1], (self.owner == "O" and "Your side holds it." or self.owner == "E" and "The enemy holds it." or "Nobody holds it.")
				.." Click: your soldiers march there, take it and hold it. A well is taken in ten seconds when only your side is at it, and pays supplies for as long as you hold it."..away, nil, self);
		end
	end);
	mark:SetScript("OnLeave", GameTooltip_Hide);
	marks[row] = mark;
end
for well, info in ipairs(WELLS) do
	PlaceOnMap(marks[2 + well], info[2], info[3]);
end
console.marks = marks;

local buildings, dots = {}, {};
local arrow = CreateFrame("Frame", nil, map);
arrow:SetFrameLevel(map:GetFrameLevel() + 5);
arrow:SetWidth(1);
arrow:SetHeight(1);
arrow.icon = arrow:CreateTexture(nil, "OVERLAY");
arrow.icon:SetTexture("Interface\\Minimap\\MinimapArrow");
arrow.icon:SetWidth(32);
arrow.icon:SetHeight(32);
arrow.icon:SetPoint("CENTER");

-- Where a unit is, from the zone's own map, which must be the one selected.
local function UnitOnField(unit)
	local x, y = GetPlayerMapPosition(unit);
	if ( x and (x ~= 0 or y ~= 0) ) then
		return ZONE.top - y * (ZONE.top - ZONE.bottom), ZONE.left - x * (ZONE.left - ZONE.right);
	end
end

local function DrawUnits()
	if ( GetMapInfo() ~= "TanarisBG" and not WorldMapFrame:IsShown() ) then
		SetMapToCurrentZone();
	end
	local known = GetMapInfo() == "TanarisBG";
	local x, y;
	if ( known ) then
		x, y = UnitOnField("player");
	end
	if ( x ) then
		PlaceOnMap(arrow, x, y);
		arrow:Show();
	else
		arrow:Hide();
	end
	local used = 0;
	for index = 1, known and GetNumRaidMembers() or 0 do
		local unit = "raid"..index;
		if ( not UnitIsUnit(unit, "player") and not UnitIsDeadOrGhost(unit) ) then
			x, y = UnitOnField(unit);
			if ( x ) then
				used = used + 1;
				local dot = dots[used];
				if ( not dot ) then
					dot = PinTexture(map, "OVERLAY", "dot", 10);
					dot:SetVertexColor(OWN[1], OWN[2], OWN[3]);
					dots[used] = dot;
				end
				PlaceOnMap(dot, x, y);
				dot:Show();
			end
		end
	end
	for index = used + 1, #dots do
		dots[index]:Hide();
	end
end

local function DrawBuildings(line)
	local used = 0;
	for kind, x, y in string.gmatch(line, "(%u),(%-?%d+),(%-?%d+)") do
		used = used + 1;
		local pin = buildings[used];
		if ( not pin ) then
			pin = PinTexture(map, "ARTWORK", "shop", 14);
			buildings[used] = pin;
		end
		local art = PIN[kind == "W" and "shop" or "gun"];
		pin:SetTexCoord(art / 8, (art + 1) / 8, 0, 1);
		pin:SetWidth(kind == "W" and 15 or 11);
		pin:SetHeight(kind == "W" and 15 or 11);
		pin:SetVertexColor(OWN[1], OWN[2], OWN[3]);
		PlaceOnMap(pin, tonumber(x), tonumber(y));
		pin:Show();
	end
	for index = used + 1, #buildings do
		buildings[index]:Hide();
	end
end

-- ---------------------------------------------------------------- where it lies

-- What else is at the bottom of the screen: { left, right, top } of every button there now.
local NEIGHBOURS = {};
for _, bar in ipairs({ { "ActionButton", 12 }, { "BonusActionButton", 12 }, { "MultiBarBottomLeftButton", 12 }, { "MultiBarBottomRightButton", 12 },
	{ "MultiBarRightButton", 12 }, { "MultiBarLeftButton", 12 }, { "PetActionButton", 10 }, { "ShapeshiftButton", 10 }, { "VehicleMenuBarActionButton", 6 } }) do
	for index = 1, bar[2] do
		table.insert(NEIGHBOURS, bar[1]..index);
	end
end
for _, name in ipairs({ "MainMenuBarLeftEndCap", "MainMenuBarRightEndCap", "MainMenuBarBackpackButton", "CharacterBag0Slot", "CharacterBag1Slot",
	"CharacterBag2Slot", "CharacterBag3Slot", "CharacterMicroButton", "SpellbookMicroButton", "TalentMicroButton", "HelpMicroButton", "ChatFrame1" }) do
	table.insert(NEIGHBOURS, name);
end

local BESIDE = BLOCK_H - 30;             -- as high as a block's body reaches
local function Boxes()
	local boxes, scale = {}, UIParent:GetEffectiveScale();
	for _, name in ipairs(NEIGHBOURS) do
		local frame = _G[name];
		if ( frame and frame:IsVisible() and frame:GetLeft() ) then
			local own = (frame.GetEffectiveScale and frame or frame:GetParent()):GetEffectiveScale() / scale;
			local low, high = frame:GetBottom() * own, frame:GetTop() * own;
			if ( low < BESIDE and high > 0 ) then
				table.insert(boxes, { frame:GetLeft() * own, frame:GetRight() * own, high });
			end
		end
	end
	return boxes;
end

-- The bar in the middle is everything that touches, starting from the screen's centre.
local function MiddleBar(boxes, centre)
	local left, right, grown = centre - 60, centre + 60, true;
	while ( grown ) do
		grown = false;
		for _, box in ipairs(boxes) do
			if ( box[1] < right + 24 and box[2] > left - 24 and (box[1] < left or box[2] > right) ) then
				left, right, grown = math.min(left, box[1]), math.max(right, box[2]), true;
			end
		end
	end
	return left, right;
end

local function Above(boxes, left)
	local bottom = 0;
	for _, box in ipairs(boxes) do
		if ( box[1] < left + BLOCK_W - 2 and box[2] > left + 2 ) then
			bottom = math.max(bottom, box[3] + 4);
		end
	end
	return bottom;
end

local laid;
local function Layout()
	local width = UIParent:GetWidth();
	local boxes = Boxes();
	local left, right = MiddleBar(boxes, width / 2);
	local mapLeft = math.floor(math.max(0, left - 6 - BLOCK_W));
	local cardLeft = math.floor(math.min(width - BLOCK_W, right + 6));
	local mapBottom = math.max(Above(boxes, mapLeft), Above(boxes, cardLeft));    -- level with each other
	local cardBottom = mapBottom;
	local now = table.concat({ mapLeft, math.floor(mapBottom), cardLeft, math.floor(cardBottom) }, " ");
	if ( now == laid ) then
		return;
	end
	laid = now;
	mapBlock:ClearAllPoints();
	mapBlock:SetPoint("BOTTOMLEFT", UIParent, "BOTTOMLEFT", mapLeft, mapBottom);
	card:ClearAllPoints();
	card:SetPoint("BOTTOMLEFT", UIParent, "BOTTOMLEFT", cardLeft, cardBottom);
	-- the ledge joins the two, when both stand on the ground
	local gap = cardLeft - mapLeft - BLOCK_W;
	if ( mapBottom > 0 or cardBottom > 0 or gap <= 0 ) then
		ledge:Hide();
		return;
	end
	ledge:ClearAllPoints();
	ledge:SetPoint("BOTTOMLEFT", UIParent, "BOTTOMLEFT", mapLeft + BLOCK_W, 0);
	ledge:SetWidth(gap);
	local count = math.ceil(gap / LEDGE_W);
	for index = 1, math.max(count, #ledge.pieces) do
		local piece = ledge.pieces[index];
		if ( not piece ) then
			piece = ledge:CreateTexture(nil, "BACKGROUND");
			piece:SetPoint("BOTTOMLEFT", (index - 1) * LEDGE_W, 0);
			piece:SetHeight(LEDGE_H);
			piece:SetTexture(ART.."Strip"..(side == 1 and "H" or "A"));
			ledge.pieces[index] = piece;
		end
		if ( index <= count ) then
			local wide = math.min(LEDGE_W, gap - (index - 1) * LEDGE_W);
			piece:SetWidth(wide);
			piece:SetTexCoord(0, wide / LEDGE_W, 0, 1);
			piece:Show();
		else
			piece:Hide();
		end
	end
	ledge:Show();
end

-- --------------------------------------------------------------- what it shows

local function Price(button, cost, ready)
	local can = cost and supplies >= cost;
	button.cost:SetText(cost or "");
	button.cost:SetTextColor(1, can and 0.85 or 0.3, can and 0.3 or 0.3);
	button.icon:SetDesaturated(not (can and ready));
end

local function Light(button, on)
	if ( on ) then
		button.lit:Show();
	else
		button.lit:Hide();
	end
end

function Refresh()
	for kind, button in ipairs(squads) do
		button.count:SetText(counts[kind]);
		button.icon:SetDesaturated(counts[kind] == 0);
		Light(button, selected[kind]);
	end
	Light(everyone, selected[1] and selected[2] and selected[3]);
	for _, button in ipairs({ follow, hold, attack, defend }) do
		Light(button, button == lastOrder and not targeting);
	end
	attack.lit:SetVertexColor(targeting and 1.0 or 0.2, targeting and 0.8 or 1.0, 0.2);
	if ( targeting ) then
		attack.lit:Show();
	end
	if ( costs ) then
		Price(workshop, costs.workshop, true);
		Price(cannon, costs.cannon, true);
		for kind, button in ipairs(hire) do
			Price(button, costs[kind], inside);
		end
	end
end

local function DrawCore(field, mark, percent, color)
	field.bar:SetValue(percent);
	field.value:SetText(percent.."%");
	mark.health:SetWidth(math.max(0.1, 24 * percent / 100));
	mark.health:SetTexture(color[1], color[2], color[3], 1);
end

local function DrawState(line)
	local field = { strsplit(":", line) };
	if ( #field < 12 ) then
		return;
	end
	supplies = tonumber(field[1]) or 0;
	workshops = tonumber(field[7]) or 0;
	-- a server from before the rule does not say
	inside = workshops > 0 and field[13] ~= "0";
	supplyField.text:SetText(string.format("%d |cff40ff40+%s|r", supplies, field[2]));
	local training = tonumber(field[6]) or 0;
	armySize = 0;
	for kind = 1, 3 do
		counts[kind] = tonumber(field[2 + kind]) or 0;
		armySize = armySize + counts[kind];
	end
	armyField.text:SetText(string.format("%d/%s%s", armySize, field[8], training > 0 and string.format(" |cffffd100(+%d)|r", training) or ""));
	DrawCore(ownCore, marks[1], tonumber(field[9]) or 0, OWN);
	DrawCore(enemyCore, marks[2], tonumber(field[10]) or 0, ENEMY);
	for well = 1, #WELLS do
		local mark = marks[2 + well];
		mark.owner, mark.taking = string.sub(field[11], well, well), string.sub(field[12], well, well);
	end
	Refresh();
end

local function Tint(texture, color)
	texture:SetVertexColor(color[1], color[2], color[3]);
end

-- While the workshop is being placed the server is asked about the spot under the cursor. Where
-- it would refuse, the preview is red and the reason stands beside the cursor.
local why = CreateFrame("Frame", nil, console);
why:SetFrameStrata("TOOLTIP");
why:SetWidth(1);
why:SetHeight(1);
why.text = why:CreateFontString(nil, "OVERLAY", "GameFontNormal");
why.text:SetPoint("BOTTOMLEFT", 24, 8);
why.text:SetTextColor(1.0, 0.25, 0.2);
local refusal, askedAt, askedX, askedY, waiting = nil, 0, nil, nil, nil;
console.why = why.text;

local function WatchPlacement()
	local placing, x, y, inRange;
	if ( CenturionPlacement ) then
		placing, x, y, inRange = CenturionPlacement();
	end
	if ( not placing or placing ~= spell ) then
		why:Hide();
		if ( not SpellIsTargeting() ) then
			refusal, askedX, waiting = nil, nil, nil;
		end
		return;
	end
	local now = GetTime();
	local moved = not askedX or math.abs(x - askedX) + math.abs(y - askedY) > 0.5;
	-- one question at a time, ten a second at most; a still preview is asked about again, for things change
	if ( (not waiting or now - askedAt > 1) and now - askedAt > (moved and 0.1 or 0.5) ) then
		askedAt, askedX, askedY, waiting = now, x, y, true;
		Send(string.format("CHECK:%d:%d", math.floor(x * 10 + 0.5), math.floor(y * 10 + 0.5)));
	end
	CenturionPlacement(refusal ~= nil);
	local text = not inRange and "Out of range." or refusal;
	if ( text ) then
		local cursorX, cursorY = GetCursorPosition();
		local scale = why:GetEffectiveScale();
		why:SetPoint("BOTTOMLEFT", UIParent, "BOTTOMLEFT", cursorX / scale, cursorY / scale);
		why.text:SetText(text);
		why:Show();
	else
		why:Hide();
	end
end

local sinceUnits, sinceLayout = 0, 0;
console:SetScript("OnUpdate", function(self, elapsed)
	sinceUnits, sinceLayout = sinceUnits + elapsed, sinceLayout + elapsed;
	WatchPlacement();
	if ( sinceLayout > 1 ) then
		sinceLayout = 0;
		Layout();
	end
	if ( sinceUnits > 0.2 ) then
		sinceUnits = 0;
		DrawUnits();
	end
	local facing = GetPlayerFacing and GetPlayerFacing();
	if ( facing ) then
		arrow.icon:SetRotation(facing);
	end
	-- a well being taken blinks between its holder's colour and the taker's
	local beat = GetTime() * 2 % 1;
	for row, mark in ipairs(marks) do
		if ( row <= 2 ) then
			Tint(mark.pin, row == 1 and OWN or ENEMY);
		else
			local who = mark.owner;
			if ( beat > 0.5 and (mark.taking == "O" or mark.taking == "E") ) then
				who = mark.taking;
			end
			Tint(mark.pin, who == "O" and OWN or who == "E" and ENEMY or NOBODY);
		end
		-- gold rings: choose one; a green ring: the army is sent here
		if ( targeting and row > 1 ) then
			mark.ring:SetVertexColor(1, 0.82, 0, 0.4 + 0.6 * math.abs(beat * 2 - 1));
			mark.ring:Show();
		elseif ( row == lastRow ) then
			mark.ring:SetVertexColor(0.3, 1, 0.3, 0.9);
			mark.ring:Show();
		else
			mark.ring:Hide();
		end
	end
end);

-- The Cores' health is in the top bar: the battleground's own score lines would show it again beneath.
console:SetScript("OnShow", function() if ( WorldStateAlwaysUpFrame ) then WorldStateAlwaysUpFrame:SetAlpha(0); end end);
console:SetScript("OnHide", function() if ( WorldStateAlwaysUpFrame ) then WorldStateAlwaysUpFrame:SetAlpha(1); end end);

local function Dress()
	local letter = side == 1 and "H" or "A";
	mapBlock.art:SetTexture(ART.."Block"..letter);
	card.art:SetTexture(ART.."Block"..letter);
	topBar.art:SetTexture(ART.."Top"..letter);
	for _, piece in ipairs(ledge.pieces) do
		piece:SetTexture(ART.."Strip"..letter);
	end
	for row = 1, 2 do
		local core = CORES[row == 1 and side or 1 - side];
		PlaceOnMap(marks[row], core[1], core[2]);
	end
end

-- ----------------------------------------------------------------- the server

local events = CreateFrame("Frame");
events:RegisterEvent("CHAT_MSG_ADDON");
events:RegisterEvent("PLAYER_ENTERING_WORLD");
events:SetScript("OnEvent", function(self, event, prefix, message)
	if ( event == "PLAYER_ENTERING_WORLD" ) then
		-- Left the battleground, or the UI was reloaded in the middle of it.
		console:Hide();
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
		if ( not side ) then
			-- a new war: everybody follows, which is what the server has them do to begin with
			lastOrder, lastRow, targeting = follow, nil, nil;
			selected[1], selected[2], selected[3] = true, true, true;
			DrawBuildings("");
		end
		side = tonumber(team);
		spell = tonumber(id);
		costs = { workshop = tonumber(workshopCost), cannon = tonumber(cannonCost),
			tonumber(melee), tonumber(ranged), tonumber(healer) };
		Dress();
		Refresh();
		laid = nil;
		Layout();
		console:Show();
	elseif ( what == "OFF" ) then
		side = nil;
		console:Hide();
	elseif ( what == "S" and side ) then
		DrawState(rest);
	elseif ( what == "P" ) then
		waiting = nil;
		refusal = rest ~= "" and rest or nil;
	elseif ( what == "B" and side ) then
		DrawBuildings(rest);
	elseif ( what == "D" and side ) then
		local row = 0;
		for yards in string.gmatch(rest, "%-?%d+,(%d+)") do
			row = row + 1;
			distances[row] = yards;
		end
	end
end);
