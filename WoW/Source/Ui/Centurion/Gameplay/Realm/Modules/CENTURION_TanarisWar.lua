-- CENTURION_TanarisWar: the console of the War for Tanaris, the RTS on the Tanaris
-- battleground (server: Battlegrounds/Zones/BattlegroundTRTWar.h).
--   in  (CHAT_MSG_ADDON, prefix CCGAME):
--     RTS:ON:<side 0 Alliance, 1 Horde>:<workshop spell>:<workshop cost>:<cannon cost>:<melee>:<ranged>:<healer>
--          :<1 with the tech tree>   the tables follow, once:
--     RTS:T:<type>:<letter>:<Core tier>:<cost>:<seconds>:<most a side can have>:<spell that places it, 0 none>
--          :<soldiers it trains, a mask>:<name>:<icon>:<what it is for>   a building
--     RTS:H:<soldier>:<squad 0-2>:<cost>:<seconds>:<elite 0/1>:<name>:<icon>:<what it is good for>
--     RTS:A:<add-on>:<Core tiers above the building's own>:<cost>:<seconds>:<name>:<icon>:<what it does>
--     RTS:R:<tech>:<building type>:<Core tier>:<the tech it follows, or ->:<cost>:<seconds>:<name>:<icon>:<what it does>
--     RTS:OFF
--     RTS:S:<supplies>:<a minute>:<melee>:<ranged>:<healers>:<in training>:<places that train>:<army cap>
--          :<own Core %>:<enemy Core %>:<wells, O own E enemy N nobody>:<wells being taken, likewise>
--          :<own Cores>:<enemy Cores>:<% of its gold a side keeps with an army that size>   the % is of the Core under attack, or else of the weakest
--     RTS:M:<x>,<y>,<gold left>,<whose Core is there: O, E, N, or G: its camp stands>,<your side's peons at work>;...   the gold mines,
--          with the tech tree: each side's home mine, then the five that camps guard; as your side last saw them
--     RTS:D:<bearing>,<yards>;...   own Core, enemy Core, the five wells; hundredths of a radian
--     RTS:B:<letter>,<x>,<y>,<id>[,<rally x>,<rally y>];...   what your side has built;
--          with the tech tree the Cores too, letter K
--     RTS:W:<id>,<built %>,<soldiers waiting there, dots between, or ->,<first one's %>,<tech worked on + 1, or 0>
--          ,<its %>,<add-on, or 0>,<how far that is, %>;...   the buildings with something going on, with the tech tree
--     RTS:K:<the side's tier>:<techs had, a mask>:<id of the Core at work on the next>:<tech worked on + 1, or 0>:<its %>   with the tech tree
--     RTS:G:<likewise>;...   the enemy's buildings your side sees, without rally points
--     RTS:U:<part><parts>:<soldier>...   your soldiers, 9 letters each, all numbers in digits of 36:
--          id (2), x and y (2 each, steps of 2 yards from -9600 -4700), kind 0-2 * 12 + class (1),
--          health in 35ths (1), order (1: H F A M T S P, see CMD; small while it fights)
--     RTS:V:<likewise>  RTS:E:<likewise>   your side's others, and the enemies it sees; 8 letters, no order
--     RTS:Y:<likewise>  RTS:Z:<likewise>   your side's peons, and the enemy's that it sees; 8 letters, and for kind and
--          class the mine it digs at (11 none), 12 more when it carries gold
--     RTS:C:<id>,<health %>,<0 | 1 under attack | 2 going up>;...   your Cores and the enemy's that you see
--     RTS:X:<level>:<experience>:<needed for the next, 0 at the last>:<points to spend>:<a rank digit for each power>
--          :<seconds until you are back, 0 while you live>   you, the hero; the powers are spells 95550-95553
--     RTS:N:<size 1-4>,<x>,<y>,<1 it stands, as far as your side knows | 0>;...   the neutral camps
--     RTS:P:<why the building cannot stand where its preview is; nothing: it can>
--   out (SendAddonMessage CCGAMEREQ):
--     RTS:CHECK:<x>:<y>[:<building type>]   where the preview is, in tenths of a yard; no type: the workshop
--     RTS:SYNC   RTS:CANNON   RTS:TECH:<tech>   RTS:FIT:<id>:<add-on>
--     RTS:LEARN:<0 Battle Cry | 1 War Banner | 2 Bombardment>   a point for it
--     RTS:CMD:<order>:<1 after what they do now | 0>:<x>:<y>:<target>:<soldiers' ids>
--          orders: M move, A attack-move, T attack the target, H hold, S stop, P patrol, F follow
--          targets: e<id of a soldier or player>, p<id of a peon>, b<id of a building>, k the enemy Core
--          where each side has only one, - none
--     RTS:WORK:<mine, 0-6 as in M>:<peons' ids>   they dig there from now on
--     RTS:RALLY:<building's id>[:<x>:<y>]   where its new soldiers go; without a place: to you
--     RTS:ORDER:<kind mask>:<H|F|A>:<objective>   a standing order per kind; the console no longer uses it
--          objectives: 0 the Alliance Core, 1 the Horde Core, 2-6 the wells
--
-- It lies along the bottom like a strategy game's: the battlefield on the left of the action
-- bar, the squads and the command buttons on the right, supplies at the top of the screen. It
-- is there only while the server says the match is. The art is Interface\Centurion\TanarisWar
-- (patch-R), made by tc-lplus tools/tanaris/build_war_console_art.py; the sizes here are its.
-- Loaded after this file: CENTURION_TanarisWarOrders.lua (soldiers, selection, order buttons,
-- portraits), CENTURION_TanarisWarMap.lua (the map block), CENTURION_TanarisWarHero.lua (your level and
-- powers above it, the neutral camps on it) and CENTURION_TanarisWarBase.lua (building).

local ART = "Interface\\Centurion\\TanarisWar\\";
local ICON = "Interface\\Icons\\";
local BLOCK_W, BLOCK_H = 236, 264;       -- a block with the ornament on top
local HOLE_X, HOLE_Y, HOLE = 20, 48, 196; -- its opening, from the top left
local LEDGE_W, LEDGE_H = 128, 72;
local CELL, GAP = 44, 4;

local OWN, ENEMY, NOBODY = { 0.25, 1.0, 0.25 }, { 1.0, 0.25, 0.2 }, { 1.0, 0.85, 0.3 };

-- What the console's files share.
local War = {};
CenturionTanarisWar = War;
War.ICON = ICON;
War.ART, War.HOLE, War.OWN, War.ENEMY, War.NOBODY = ART, HOLE, OWN, ENEMY, NOBODY;
War.side = nil;                          -- 0 Alliance, 1 Horde, nil: no war
War.supplies = 0;                        -- to spend
War.keeps = 100;                         -- % of the gold that is left when the army is paid
War.money = "supplies";                  -- what it is called: gold with the tech tree
War.on = {};                             -- [letters] = function(rest): one for each line of the server's a file reads
War.sockets = {};                        -- [row][column] of the card
War.orderButtons = {};                   -- the main page's own, hidden while another page is open

local armySize = 0;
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
		GameTooltip:SetPoint("BOTTOMRIGHT", War.squad:IsShown() and War.squad or card, "TOPRIGHT", 0, 4);
	end
	GameTooltip:SetText(title, 1, 0.82, 0);
	if ( cost ) then
		local short = War.supplies < cost;
		GameTooltip:AddLine(cost.." "..War.money, 1, short and 0.2 or 1, short and 0.2 or 1);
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
		local head, text = title, body;
		if ( type(title) == "function" ) then
			head, text = title();
		end
		GameTooltip:SetText(head, 1, 0.82, 0);
		GameTooltip:AddLine(text, 1, 1, 1, true);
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
	field.one, field.count, field.percent, field.hot = text, 1, 100, 0;
	return field;
end

-- Losing health in the last ten seconds, its name is red and the bar beats.
local HOT = 10;
local function Beat(self, elapsed)
	self.hot = self.hot - elapsed;
	if ( self.hot <= 0 ) then
		self:SetScript("OnUpdate", nil);
		self.name:SetTextColor(1, 1, 1);
		self.bar:SetAlpha(1);
		return;
	end
	self.bar:SetAlpha(0.7 + 0.3 * math.cos(self.hot * 6));
end

local function CoreTip(field, last)
	return function()
		if ( field.count == 1 ) then
			return field.one, last;
		end
		return field.one.."s", last:gsub("^If it falls", "If the last of the "..field.count.." falls"):gsub("^Destroy it", "Destroy all "..field.count)
			.." The bar is the health of the one under attack, or else of the weakest.";
	end
end

local ownCore = CoreField(14, "Your Core", OWN);
TopTip(ownCore, CoreTip(ownCore, "If it falls, your side loses."));
local supplyField = Field(142, 104, "INV_Misc_Coin_02");
TopTip(supplyField, function()
	if ( War.money == "gold" ) then
		return "Gold", "It pays for everything. Peons carry it from a gold mine to the Core beside it, and a mine runs dry in the end: build a Core at the next one in time. The number after it is what comes in a minute."
			..(War.keeps < 100 and "\n\n|cffffd100Your army is big, and is paid out of this: only "..War.keeps.."% of the gold is left to you.|r"
			or "\n\nA big army is paid out of this: with more than half of the soldiers you can have, less of the gold is left to you.");
	end
	return "Supplies", "They pay for soldiers and buildings. Your Core brings some in, and every well your side holds brings more. The green number is what comes in a minute.";
end);
local armyField = Field(254, 104, "INV_Misc_GroupLooking");
TopTip(armyField, "Army", "The soldiers you have, and the most you can have. In brackets: still on their way.");
local enemyCore = CoreField(366, "Enemy Core", ENEMY);
TopTip(enemyCore, CoreTip(enemyCore, "Destroy it to win."));
War.ownCore, War.enemyCore = ownCore, enemyCore;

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

-- The first two rows are the orders: CENTURION_TanarisWarOrders.lua.

-- The lower two are the base: CENTURION_TanarisWarBase.lua.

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

function War.Light(button, on)
	if ( on ) then
		button.lit:Show();
	else
		button.lit:Hide();
	end
end
War.Price = Price;

function Refresh()
	War.RefreshOrders();
	War.DrawBase();
end
War.Refresh = Refresh;

local function DrawCore(field, row, percent, color, count)
	-- With another Core under attack the number is that one's: only a drop with as many as before is a blow.
	if ( percent < field.percent and count == field.count ) then
		field.hot = HOT;
		field.name:SetTextColor(1, 0.35, 0.25);
		field:SetScript("OnUpdate", Beat);
	end
	field.percent, field.count = percent, count;
	field.name:SetText(count == 1 and field.one or field.one.."s "..count);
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
	War.keeps = tonumber(field[15]) or 100;
	supplyField.text:SetText(string.format("%d |cff%s+%s|r", War.supplies, War.keeps < 80 and "ff9020" or War.keeps < 100 and "ffff40" or "40ff40", field[2]));
	local training = tonumber(field[6]) or 0;
	armySize = 0;
	for kind = 1, 3 do
		armySize = armySize + (tonumber(field[2 + kind]) or 0);
	end
	armyField.text:SetText(string.format("%d/%s%s", armySize, field[8], training > 0 and string.format(" |cffffd100(+%d)|r", training) or ""));
	DrawCore(ownCore, 1, tonumber(field[9]) or 0, OWN, tonumber(field[13]) or 1);
	DrawCore(enemyCore, 2, tonumber(field[10]) or 0, ENEMY, tonumber(field[14]) or 1);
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
	War.UpdateOrders(elapsed);
	War.UpdateMap(elapsed);
	War.UpdateHero(elapsed);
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
			War.ResetOrders();
			War.ResetMap();
			War.ResetHero();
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
	elseif ( what and War.on[what] and War.side ) then
		War.on[what](rest);
	end
end);
