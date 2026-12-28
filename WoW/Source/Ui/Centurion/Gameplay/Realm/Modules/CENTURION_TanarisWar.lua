-- CENTURION_TanarisWar: the console of the War for Tanaris, the RTS on the Tanaris
-- battleground (server: Battlegrounds/Zones/BattlegroundTRTWar.h).
--   in  (CHAT_MSG_ADDON, prefix CCGAME):
--     RTS:ON:<side 0 Alliance, 1 Horde>:<workshop spell>:<workshop cost>:<cannon cost>:<melee>:<ranged>:<healer>
--          :<1 with the tech tree>   the tables follow, once:
--     RTS:T:<type>:<letter>:<Core tier>:<cost>:<seconds>:<most a side can have>:<spell that places it, 0 none>
--          :<soldiers it trains, a mask>:<name>:<icon>:<what it is for>   a building
--     RTS:H:<soldier>:<squad 0-2>:<cost>:<seconds>:<name>:<icon>:<what it is good for>
--     RTS:R:<tech>:<building type>:<Core tier>:<cost>:<seconds>:<name>:<icon>:<what it does>
--     RTS:OFF
--     RTS:S:<supplies>:<a minute>:<melee>:<ranged>:<healers>:<in training>:<places that train>:<army cap>
--          :<own Core %>:<enemy Core %>:<wells, O own E enemy N nobody>:<wells being taken, likewise>
--     RTS:D:<bearing>,<yards>;...   own Core, enemy Core, the five wells; hundredths of a radian
--     RTS:B:<letter>,<x>,<y>,<id>;...   what your side has built
--     RTS:W:<id>,<built %>,<soldiers waiting there, dots between, or ->,<first one's %>,<tech worked on + 1, or 0>
--          ,<its %>;...   the buildings with something going on, with the tech tree
--     RTS:K:<the Core's tier>:<techs had, a mask>:<its id>:<tech worked on + 1, or 0>:<its %>   with the tech tree
--     RTS:P:<why the building cannot stand where its preview is; nothing: it can>
--   out (SendAddonMessage CCGAMEREQ):
--     RTS:CHECK:<x>:<y>[:<building type>]   where the preview is, in tenths of a yard; no type: the workshop
--     RTS:SYNC   RTS:TRAIN:<soldier>[:<building id>]   RTS:TECH:<tech>   RTS:CANNON   RTS:ORDER:<kind mask>:<H|F|A>:<objective>
-- Objectives: 0 the Alliance Core, 1 the Horde Core, 2-6 the wells.
--
-- It lies along the bottom like a strategy game's: the battlefield on the left of the action
-- bar, the squads and the command buttons on the right, supplies at the top of the screen. It
-- is there only while the server says the match is. The art is Interface\Centurion\TanarisWar
-- (patch-R), made by tc-lplus tools/tanaris/build_war_console_art.py; the sizes here are its.
-- The map block is CENTURION_TanarisWarMap.lua, building and training CENTURION_TanarisWarBase.lua,
-- both loaded after this file.

local ART = "Interface\\Centurion\\TanarisWar\\";
local ICON = "Interface\\Icons\\";
local BLOCK_W, BLOCK_H = 236, 264;       -- a block with the ornament on top
local HOLE_X, HOLE_Y, HOLE = 20, 48, 196; -- its opening, from the top left
local LEDGE_W, LEDGE_H = 128, 72;
local CELL, GAP = 44, 4;

local UNITS = {
	{ name = "Melee fighter", plural = "Melee fighters", icon = "INV_Sword_27",
		about = "A playerbot that fights up close: a warrior, a rogue, or a paladin, shaman or druid built for it." },
	{ name = "Ranged fighter", plural = "Ranged fighters", icon = "Ability_Marksmanship",
		about = "A playerbot that fights from range: a hunter, a mage, a warlock, or a priest, shaman or druid built for it." },
	{ name = "Healer", plural = "Healers", icon = "Spell_Holy_FlashHeal",
		about = "A playerbot that keeps the others alive: a priest, paladin, shaman or druid built for it. Send it with company." },
};
local OWN, ENEMY, NOBODY = { 0.25, 1.0, 0.25 }, { 1.0, 0.25, 0.2 }, { 1.0, 0.85, 0.3 };

-- What the console's files share.
local War = {};
CenturionTanarisWar = War;
War.ICON, War.UNITS = ICON, UNITS;
War.ART, War.HOLE, War.OWN, War.ENEMY, War.NOBODY = ART, HOLE, OWN, ENEMY, NOBODY;
War.side = nil;                          -- 0 Alliance, 1 Horde, nil: no war
War.lastRow = nil;                       -- the mark the last order points at
War.targeting = nil;                     -- Attack was pressed: the next mark clicked is the target
War.supplies, War.workshops = 0, 0;      -- to spend; places where soldiers are trained
War.on = {};                             -- [letters] = function(rest): one for each line of the server's a file reads
War.sockets = {};                        -- [row][column] of the card
War.orderButtons = {};                   -- the main page's own, hidden while another page is open

local armySize = 0;
local selected = { true, true, true };   -- the squads that take orders
local counts = { 0, 0, 0 };
local lastOrder;                         -- the button lit
local Refresh;

local function Send(request)
	local me = UnitName("player");
	if ( me ) then
		SendAddonMessage("CCGAMEREQ", "RTS:"..request, "WHISPER", me);
	end
end
War.Send = Send;

local function Label(parent, font, justify)
	local text = parent:CreateFontString(nil, "OVERLAY", font);
	text:SetJustifyH(justify or "LEFT");
	return text;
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
War.console, War.mapBlock, War.card = console, mapBlock, card;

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
		local short = War.supplies < cost;
		GameTooltip:AddLine(cost.." supplies", 1, short and 0.2 or 1, short and 0.2 or 1);
	end
	GameTooltip:AddLine(body, 1, 1, 1, true);
	GameTooltip:Show();
end
War.Tooltip = Tooltip;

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
War.CommandButton = CommandButton;

for row = 1, 4 do
	War.sockets[row] = {};
	for column = 1, 4 do
		local socket = card.hole:CreateTexture(nil, "BACKGROUND");
		local x, y = Cell(column, row);
		socket:SetTexture(ART.."Slot");
		socket:SetPoint("TOPLEFT", x, -y);
		socket:SetWidth(CELL);
		socket:SetHeight(CELL);
		War.sockets[row][column] = socket;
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
		objective = War.side;            -- own Core
	elseif ( row == 2 ) then
		objective = 1 - War.side;        -- enemy Core
	elseif ( row ) then
		objective = row - 1;
	end
	Send(string.format("ORDER:%d:%s:%d", mask, letter, objective));
	PlaySound("igMainMenuOptionCheckBoxOn");
	lastOrder, War.lastRow, War.targeting = source, row, nil;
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
	War.targeting = not War.targeting;
	PlaySound("igMainMenuOptionCheckBoxOn");
	if ( War.targeting ) then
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

-- A mark on the map was clicked: the squads march there.
function War.AttackRow(row)
	Order(row == 1 and defend or attack, "A", row);
end

for _, button in ipairs({ squads[1], squads[2], squads[3], everyone, follow, hold, attack, defend }) do
	table.insert(War.orderButtons, button);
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
			piece:SetTexture(ART.."Strip"..(War.side == 1 and "H" or "A"));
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
	local can = not cost or War.supplies >= cost;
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
War.Price, War.Light = Price, Light;

function Refresh()
	for kind, button in ipairs(squads) do
		button.count:SetText(counts[kind]);
		button.icon:SetDesaturated(counts[kind] == 0);
		Light(button, selected[kind]);
	end
	Light(everyone, selected[1] and selected[2] and selected[3]);
	for _, button in ipairs({ follow, hold, attack, defend }) do
		Light(button, button == lastOrder and not War.targeting);
	end
	attack.lit:SetVertexColor(War.targeting and 1.0 or 0.2, War.targeting and 0.8 or 1.0, 0.2);
	if ( War.targeting ) then
		attack.lit:Show();
	end
	War.DrawBase();
end
War.Refresh = function() Refresh(); end;

local function DrawCore(field, row, percent, color)
	field.bar:SetValue(percent);
	field.value:SetText(percent.."%");
	War.DrawCoreMark(row, percent, color);
end

local function DrawState(line)
	local field = { strsplit(":", line) };
	if ( #field < 12 ) then
		return;
	end
	War.supplies = tonumber(field[1]) or 0;
	War.workshops = tonumber(field[7]) or 0;
	supplyField.text:SetText(string.format("%d |cff40ff40+%s|r", War.supplies, field[2]));
	local training = tonumber(field[6]) or 0;
	armySize = 0;
	for kind = 1, 3 do
		counts[kind] = tonumber(field[2 + kind]) or 0;
		armySize = armySize + counts[kind];
	end
	armyField.text:SetText(string.format("%d/%s%s", armySize, field[8], training > 0 and string.format(" |cffffd100(+%d)|r", training) or ""));
	DrawCore(ownCore, 1, tonumber(field[9]) or 0, OWN);
	DrawCore(enemyCore, 2, tonumber(field[10]) or 0, ENEMY);
	War.DrawWells(field[11], field[12]);
	Refresh();
end

local sinceLayout = 0;
console:SetScript("OnUpdate", function(self, elapsed)
	sinceLayout = sinceLayout + elapsed;
	War.WatchPlacement();
	if ( sinceLayout > 1 ) then
		sinceLayout = 0;
		Layout();
	end
	War.UpdateMap(elapsed);
end);

-- The Cores' health is in the top bar: the battleground's own score lines would show it again beneath.
console:SetScript("OnShow", function() if ( WorldStateAlwaysUpFrame ) then WorldStateAlwaysUpFrame:SetAlpha(0); end end);
console:SetScript("OnHide", function() if ( WorldStateAlwaysUpFrame ) then WorldStateAlwaysUpFrame:SetAlpha(1); end end);

local function Dress()
	local letter = War.side == 1 and "H" or "A";
	mapBlock.art:SetTexture(ART.."Block"..letter);
	card.art:SetTexture(ART.."Block"..letter);
	topBar.art:SetTexture(ART.."Top"..letter);
	for _, piece in ipairs(ledge.pieces) do
		piece:SetTexture(ART.."Strip"..letter);
	end
	War.DressMap();
end

-- ----------------------------------------------------------------- the server

local events = CreateFrame("Frame");
events:RegisterEvent("CHAT_MSG_ADDON");
events:RegisterEvent("PLAYER_ENTERING_WORLD");
events:SetScript("OnEvent", function(self, event, prefix, message)
	if ( event == "PLAYER_ENTERING_WORLD" ) then
		-- Left the battleground, or the UI was reloaded in the middle of it.
		console:Hide();
		War.side = nil;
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
		War.StartBase(rest, War.side ~= nil);
		if ( not War.side ) then
			-- a new war: everybody follows, which is what the server has them do to begin with
			lastOrder, War.lastRow, War.targeting = follow, nil, nil;
			selected[1], selected[2], selected[3] = true, true, true;
			War.DrawBuildings("");
		end
		War.side = tonumber(string.sub(rest, 1, 1));
		Dress();
		Refresh();
		laid = nil;
		Layout();
		console:Show();
	elseif ( what == "OFF" ) then
		War.side = nil;
		console:Hide();
	elseif ( what == "S" and War.side ) then
		DrawState(rest);
	elseif ( what == "B" and War.side ) then
		War.SetBuildings(rest);
		War.DrawBuildings((string.gsub(rest, "[ABD-Z],", "W,")));
	elseif ( what == "D" and War.side ) then
		War.SetDistances(rest);
	elseif ( War.side and War.on[what] ) then
		War.on[what](rest);
	end
end);
