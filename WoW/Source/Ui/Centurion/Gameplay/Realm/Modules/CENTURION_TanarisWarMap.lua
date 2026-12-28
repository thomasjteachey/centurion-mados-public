-- CENTURION_TanarisWarMap: the battlefield map in the console of the War for Tanaris, where soldiers are
-- picked and sent. Left: drag a box round soldiers, or click one, a building or (with Attack, Move or
-- Patrol pressed) the place; right: go there, or attack what is under the cursor. The wheel zooms, the
-- middle button drags the map. Selection and orders: CENTURION_TanarisWarOrders.lua, before this.

local War = CenturionTanarisWar;
local ART, HOLE, OWN, ENEMY, NOBODY = War.ART, War.HOLE, War.OWN, War.ENEMY, War.NOBODY;
local ALLY, PICKED = { 0.35, 0.7, 1.0 }, { 1.0, 1.0, 1.0 };
local PIN = { core = 0, well = 1, shop = 2, gun = 3, dot = 4, ring = 5 };
local SHAPES = { W = { "shop", 15 }, C = { "gun", 11 } };   -- a building's letter: its pin and size

-- What the picture covers, in the world's own yards: x grows north, y grows west.
local FIELD = { top = -7040, bottom = -9520, left = -2210, right = -4690 };
local ZONE = { top = -6980, bottom = -9580, left = -1450, right = -5350 };  -- WorldMapArea 9532
local SPAN = FIELD.top - FIELD.bottom;
local ZOOM_MAX, CLICK_SLOP = 8, 4;

local CORES = { [0] = { -9315, -3010 }, [1] = { -7246, -3761 } };
local WELLS = {
	{ "Southern well", -9200, -3560 }, { "Western well", -8580, -2940 }, { "Central well", -8420, -3740 },
	{ "Eastern well", -8100, -4020 }, { "Northern well", -7420, -3240 },
};

local distances = {};                    -- [row] = yards; rows: own Core, enemy Core, the wells
local view = { left = 0, top = 0, zoom = 1 };   -- the part of the picture shown: its corner in 0-1, and how much larger
local dirty = true;

local function PinTexture(parent, layer, kind, size)
	local texture = parent:CreateTexture(nil, layer);
	texture:SetTexture(ART.."Pins");
	texture:SetTexCoord(PIN[kind] / 8, (PIN[kind] + 1) / 8, 0, 1);
	texture:SetWidth(size);
	texture:SetHeight(size);
	return texture;
end

War.PinTexture = PinTexture;

local function Tint(texture, color)
	texture:SetVertexColor(color[1], color[2], color[3]);
end

local map = War.mapBlock.hole;
map:EnableMouse(true);
map:EnableMouseWheel(true);
map.picture = map:CreateTexture(nil, "BACKGROUND");
map.picture:SetTexture(ART.."Field");
map.picture:SetAllPoints();

-- ------------------------------------------------------- from the world to the map

local function ToMap(x, y)
	return ((FIELD.left - y) / SPAN - view.left) * view.zoom * HOLE, ((FIELD.top - x) / SPAN - view.top) * view.zoom * HOLE;
end

local function ToWorld(right, down)
	return FIELD.top - (down / HOLE / view.zoom + view.top) * SPAN, FIELD.left - (right / HOLE / view.zoom + view.left) * SPAN;
end

-- Shows the region there, or hides it when that is beyond the map's edge.
local function PlaceOnMap(region, x, y)
	local right, down = ToMap(x, y);
	if ( right < 0 or down < 0 or right > HOLE or down > HOLE ) then
		region:Hide();
		return;
	end
	region:ClearAllPoints();
	region:SetPoint("CENTER", map, "TOPLEFT", right, -down);
	region:Show();
	return true;
end
War.PlaceOnMap = PlaceOnMap;

-- Where the cursor is on the map, from its top left corner.
local function CursorOnMap()
	local x, y = GetCursorPosition();
	local scale = map:GetEffectiveScale();
	return x / scale - map:GetLeft(), map:GetTop() - y / scale;
end

function War.RedrawMap()
	dirty = true;
end

local function SetView(left, top, zoom)
	view.zoom = math.max(1, math.min(ZOOM_MAX, zoom));
	local most = 1 - 1 / view.zoom;
	view.left, view.top = math.max(0, math.min(most, left)), math.max(0, math.min(most, top));
	map.picture:SetTexCoord(view.left, view.left + 1 / view.zoom, view.top, view.top + 1 / view.zoom);
	dirty = true;
end

-- What is under the cursor stays under it.
local function Zoom(steps)
	local right, down = CursorOnMap();
	local across, along = right / HOLE / view.zoom + view.left, down / HOLE / view.zoom + view.top;
	local zoom = math.max(1, math.min(ZOOM_MAX, view.zoom * 1.35 ^ steps));
	SetView(across - right / HOLE / zoom, along - down / HOLE / zoom, zoom);
end

-- ------------------------------------------------------------------ what is on it

local marks = {};                        -- [row]: own Core, enemy Core, the wells
local buildings, enemyBuildings = {}, {};  -- { id, letter, x, y, rallyX, rallyY }
local pins, dots, rallies = {}, {}, {};
local usedPins, usedDots, usedRallies;
War.camps = {};                          -- { size, x, y }: the neutral camps still standing (CENTURION_TanarisWarHero.lua)

local arrow = CreateFrame("Frame", nil, map);
arrow:SetFrameLevel(map:GetFrameLevel() + 5);
arrow:SetWidth(1);
arrow:SetHeight(1);
arrow.icon = arrow:CreateTexture(nil, "OVERLAY");
arrow.icon:SetTexture("Interface\\Minimap\\MinimapArrow");
arrow.icon:SetWidth(32);
arrow.icon:SetHeight(32);
arrow.icon:SetPoint("CENTER");

-- The dots lie over the wells and Cores, which are frames.
local top = CreateFrame("Frame", nil, map);
top:SetAllPoints();
top:SetFrameLevel(map:GetFrameLevel() + 4);

function War.CorePlace(row)
	local core = CORES[row == 1 and War.side or 1 - War.side];
	return core[1], core[2];
end

-- Where the player is, from the zone's own map, which must be the one selected.
local function DrawPlayer()
	if ( GetMapInfo() ~= "TanarisBG" and not WorldMapFrame:IsShown() ) then
		SetMapToCurrentZone();
	end
	if ( GetMapInfo() == "TanarisBG" ) then
		local x, y = GetPlayerMapPosition("player");
		if ( x and (x ~= 0 or y ~= 0) ) then
			PlaceOnMap(arrow, ZONE.top - y * (ZONE.top - ZONE.bottom), ZONE.left - x * (ZONE.left - ZONE.right));
			return;
		end
	end
	arrow:Hide();
end

local function DrawBuildings(list, color)
	for _, building in ipairs(list) do
		usedPins = usedPins + 1;
		local pin = pins[usedPins];
		if ( not pin ) then
			pin = PinTexture(map, "ARTWORK", "shop", 14);
			pins[usedPins] = pin;
		end
		local shape = SHAPES[building.letter] or SHAPES.W;
		local art, size = PIN[shape[1]], shape[2] * (0.85 + 0.15 * view.zoom);
		pin:SetTexCoord(art / 8, (art + 1) / 8, 0, 1);
		pin:SetWidth(size);
		pin:SetHeight(size);
		Tint(pin, building.id == War.building and list == buildings and PICKED or color);
		PlaceOnMap(pin, building.x, building.y);
		if ( building.rallyX ) then
			usedRallies = usedRallies + 1;
			local flag = rallies[usedRallies];
			if ( not flag ) then
				flag = map:CreateTexture(nil, "OVERLAY");
				flag:SetTexture("Interface\\MINIMAP\\TRACKING\\BattleMaster");
				flag:SetWidth(14);
				flag:SetHeight(14);
				rallies[usedRallies] = flag;
			end
			PlaceOnMap(flag, building.rallyX, building.rallyY);
		end
	end
end

local function DrawFigure(figure, color, size)
	usedDots = usedDots + 1;
	local dot = dots[usedDots];
	if ( not dot ) then
		dot = PinTexture(top, "OVERLAY", "dot", 10);
		dots[usedDots] = dot;
	end
	dot:SetWidth(size);
	dot:SetHeight(size);
	Tint(dot, color);
	PlaceOnMap(dot, figure.x, figure.y);
end

local function HideFrom(list, used)
	for index = used + 1, #list do
		list[index]:Hide();
	end
end

local function Draw()
	dirty = false;
	for row, mark in ipairs(marks) do
		if ( row <= 2 ) then
			PlaceOnMap(mark, War.CorePlace(row));
		else
			PlaceOnMap(mark, WELLS[row - 2][2], WELLS[row - 2][3]);
		end
	end
	War.DrawCamps();
	usedPins, usedDots, usedRallies = 0, 0, 0;
	DrawBuildings(buildings, OWN);
	DrawBuildings(enemyBuildings, ENEMY);
	local size = 9 + view.zoom;
	for _, figure in ipairs(War.allies) do
		if ( figure.health > 0 ) then
			DrawFigure(figure, ALLY, size);
		end
	end
	for _, figure in ipairs(War.enemies) do
		DrawFigure(figure, ENEMY, size);
	end
	-- your own on top, those selected white
	for id, soldier in pairs(War.soldiers) do
		if ( soldier.health > 0 ) then
			DrawFigure(soldier, War.selection[id] and PICKED or OWN, size);
		end
	end
	HideFrom(pins, usedPins);
	HideFrom(dots, usedDots);
	HideFrom(rallies, usedRallies);
end

-- ---------------------------------------------------------- what the cursor is on

local function Nearest(list, right, down, reach)
	local best;
	for _, figure in pairs(list) do
		if ( (figure.health or 1) > 0 ) then
			local x, y = ToMap(figure.x, figure.y);
			local away = math.sqrt((x - right) ^ 2 + (y - down) ^ 2);
			if ( away <= reach ) then
				best, reach = figure, away;
			end
		end
	end
	return best, reach;
end

local function MarkUnder(right, down)
	for row, mark in ipairs(marks) do
		local x, y;
		if ( row <= 2 ) then
			x, y = War.CorePlace(row);
		else
			x, y = WELLS[row - 2][2], WELLS[row - 2][3];
		end
		local markX, markY = ToMap(x, y);
		local away = math.sqrt((markX - right) ^ 2 + (markY - down) ^ 2);
		if ( away <= 9 ) then
			return row, x, y, away;
		end
	end
end

-- The same by a click on the ground: Attack on or beside an enemy goes for that one.
function War.OrderOnGround(x, y, letter)
	local best, reach = nil, 6;
	for _, figure in ipairs(letter == "A" and War.enemies or {}) do
		local away = math.sqrt((figure.x - x) ^ 2 + (figure.y - y) ^ 2);
		if ( away <= reach ) then
			best, reach = figure, away;
		end
	end
	War.Command(best and "T" or letter, x, y, best and "e"..best.id, IsShiftKeyDown());
end

-- An order to the place at that point of the map. letter: A, M or P when one of those was pressed
-- first; nil for a right-click, which picks what fits: attack an enemy or a camp, take a well, else walk.
function War.OrderAt(right, down, letter)
	local queued = IsShiftKeyDown();
	local x, y = ToWorld(right, down);
	if ( War.building and not letter ) then
		local own = Nearest(buildings, right, down, 8);
		if ( own and own.id == War.building ) then
			War.Send("RALLY:"..War.building);
		else
			War.Send(string.format("RALLY:%s:%d:%d", War.building, math.floor(x + 0.5), math.floor(y + 0.5)));
			War.Ping(x, y, NOBODY);
		end
		PlaySound("igMainMenuOptionCheckBoxOn");
		return;
	end
	local row, markX, markY, away = MarkUnder(right, down);
	if ( letter ~= "M" and letter ~= "P" ) then
		-- After A the click must be on the enemy's own dot: beside it means the ground there, and on the
		-- whole field's map a few pixels are a hundred yards. A Core or a well counts before whoever
		-- stands further from the cursor than it does.
		local enemy = Nearest(War.enemies, right, down, math.min(letter and 4 or 7, away or 7));
		if ( enemy ) then
			War.Command("T", enemy.x, enemy.y, "e"..enemy.id, queued);
			return;
		end
		local camp, campAway = Nearest(War.camps, right, down, math.min(9, away or 9));
		local target = Nearest(enemyBuildings, right, down, campAway);
		if ( target ) then
			War.Command("T", target.x, target.y, "b"..target.id, queued);
			return;
		end
		if ( camp ) then
			War.Command("A", camp.x, camp.y, nil, queued);
			return;
		end
	end
	if ( row ) then
		x, y = markX, markY;
		if ( row == 2 and letter ~= "M" and letter ~= "P" ) then
			War.Command("T", x, y, "k", queued);
			return;
		end
		-- a well that is not yours is there to be taken
		if ( row > 2 and marks[row].owner ~= "O" ) then
			letter = letter or "A";
		end
	end
	War.Command(letter or "M", x, y, nil, queued);
end

-- ----------------------------------------------------------------------- the mouse

local lasso = CreateFrame("Frame", nil, map);
lasso:SetFrameLevel(map:GetFrameLevel() + 6);
lasso:SetBackdrop({ bgFile = "Interface\\Buttons\\WHITE8X8", edgeFile = "Interface\\Buttons\\WHITE8X8", edgeSize = 1 });
lasso:SetBackdropColor(0.2, 1.0, 0.2, 0.15);
lasso:SetBackdropBorderColor(0.3, 1.0, 0.3, 0.9);
lasso:Hide();
local press;                             -- { button, x, y, and for the middle button the view it began with }

local function Inside(value)
	return math.max(0, math.min(HOLE, value));
end

local function PickAt(right, down)
	local soldier = Nearest(War.soldiers, right, down, 7);
	local building = not soldier and Nearest(buildings, right, down, 8);
	if ( soldier and IsControlKeyDown() ) then
		War.SelectWhere(function(other) return other.class == soldier.class; end, IsShiftKeyDown());
	elseif ( soldier ) then
		War.Select({ soldier.id }, IsShiftKeyDown());
	elseif ( building ) then
		War.SelectBuilding(building.id);
	elseif ( not IsShiftKeyDown() ) then
		War.Select({});
	end
end

function War.Lasso(left, up, right, down, add)
	local function InBox(soldier)
		local x, y = ToMap(soldier.x, soldier.y);
		return soldier.health > 0 and x >= left and x <= right and y >= up and y <= down;
	end
	-- an empty box changes nothing
	for _, soldier in pairs(War.soldiers) do
		if ( InBox(soldier) ) then
			return War.SelectWhere(InBox, add);
		end
	end
	return 0;
end

local function MouseDown(_, button)
	local x, y = CursorOnMap();
	press = { button = button, x = x, y = y, left = view.left, top = view.top };
end

local function MouseUp(_, button)
	local from = press;
	if ( not from or from.button ~= button ) then
		return;
	end
	press = nil;
	lasso:Hide();
	local x, y = CursorOnMap();
	if ( button == "LeftButton" and War.mode ) then
		War.OrderAt(Inside(from.x), Inside(from.y), War.mode);
	elseif ( button == "LeftButton" and math.max(math.abs(x - from.x), math.abs(y - from.y)) >= CLICK_SLOP ) then
		x, y = Inside(x), Inside(y);
		War.Lasso(math.min(x, from.x), math.min(y, from.y), math.max(x, from.x), math.max(y, from.y), IsShiftKeyDown());
	elseif ( button == "LeftButton" ) then
		PickAt(from.x, from.y);
	elseif ( button == "RightButton" ) then
		if ( War.mode ) then
			War.SetMode(War.mode);       -- thinks better of it
		else
			War.OrderAt(Inside(from.x), Inside(from.y));
		end
	end
end

local function FollowMouse()
	if ( not press ) then
		return;
	end
	local x, y = CursorOnMap();
	if ( press.button == "MiddleButton" ) then
		SetView(press.left - (x - press.x) / HOLE / view.zoom, press.top - (y - press.y) / HOLE / view.zoom, view.zoom);
	elseif ( press.button == "LeftButton" and not War.mode and math.max(math.abs(x - press.x), math.abs(y - press.y)) >= CLICK_SLOP ) then
		x, y = Inside(x), Inside(y);
		lasso:ClearAllPoints();
		lasso:SetPoint("TOPLEFT", map, "TOPLEFT", math.min(x, press.x), -math.min(y, press.y));
		lasso:SetWidth(math.max(1, math.abs(x - press.x)));
		lasso:SetHeight(math.max(1, math.abs(y - press.y)));
		lasso:Show();
	end
end

map:SetScript("OnMouseDown", MouseDown);
map:SetScript("OnMouseUp", MouseUp);
map:SetScript("OnMouseWheel", function(_, steps) Zoom(steps); end);
map:SetScript("OnHide", function() press = nil; lasso:Hide(); end);

-- A mark with a tooltip of its own; the mouse works the map through it.
function War.MapMark(size, tip)
	local mark = CreateFrame("Frame", nil, map);
	mark:SetFrameLevel(map:GetFrameLevel() + 3);
	mark:SetWidth(size);
	mark:SetHeight(size);
	mark:EnableMouse(true);
	mark:EnableMouseWheel(true);
	mark:SetScript("OnMouseDown", MouseDown);
	mark:SetScript("OnMouseUp", MouseUp);
	mark:SetScript("OnMouseWheel", function(_, steps) Zoom(steps); end);
	mark:SetScript("OnEnter", function(self)
		if ( not press ) then
			tip(self);
		end
	end);
	mark:SetScript("OnLeave", GameTooltip_Hide);
	return mark;
end

local function MarkTip(self)
	local row = self.row;
	local away = distances[row] and "\n|cffa0a0a0"..distances[row].." yards from you|r" or "";
	if ( row == 1 ) then
		War.Tooltip("Your Core", "If it falls, your side loses."..away, nil, self);
	elseif ( row == 2 ) then
		War.Tooltip("Enemy Core", "Right-click: your soldiers attack it. Destroy it to win."..away, nil, self);
	else
		War.Tooltip(WELLS[row - 2][1], (self.owner == "O" and "Your side holds it." or self.owner == "E" and "The enemy holds it." or "Nobody holds it.")
			.." Right-click: your soldiers go there and take it. A well is taken in ten seconds when only your side is at it, and pays supplies for as long as you hold it."..away, nil, self);
	end
end

for row = 1, 2 + #WELLS do
	local mark = War.MapMark(row <= 2 and 26 or 22, MarkTip);
	mark.row = row;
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
	marks[row] = mark;
end
War.console.marks = marks;

-- ------------------------------------------------------- where the last order went

local pings = {};
function War.Ping(x, y, color)
	local ping;
	for _, old in ipairs(pings) do
		ping = ping or (not old.x and old);
	end
	if ( not ping ) then
		ping = { ring = PinTexture(top, "OVERLAY", "ring", 30) };
		table.insert(pings, ping);
	end
	ping.x, ping.y, ping.color, ping.since = x, y, color, GetTime();
end

-- A ring that closes in on the spot, twice.
local function DrawPings()
	local now = GetTime();
	for _, ping in ipairs(pings) do
		if ( ping.x ) then
			local age = now - ping.since;
			if ( age > 1.2 ) then
				ping.x = nil;
				ping.ring:Hide();
			else
				local size = 34 - 24 * (age / 0.6 % 1);
				ping.ring:SetWidth(size);
				ping.ring:SetHeight(size);
				Tint(ping.ring, ping.color);
				PlaceOnMap(ping.ring, ping.x, ping.y);
			end
		end
	end
end

-- ------------------------------------------------------------- the server's lines

local function ReadBuildings(line)
	local list = {};
	for entry in string.gmatch(line, "[^;]+") do
		local letter, x, y, id, rallyX, rallyY = strsplit(",", entry);
		if ( tonumber(x) and tonumber(y) ) then
			table.insert(list, { letter = letter, x = tonumber(x), y = tonumber(y), id = id, rallyX = tonumber(rallyX), rallyY = tonumber(rallyY) });
		end
	end
	return list;
end

function War.on.B(rest)
	buildings = ReadBuildings(rest);
	local still;
	for _, building in ipairs(buildings) do
		still = still or building.id == War.building;
	end
	if ( War.building and not still ) then
		War.SelectBuilding(nil);
	end
	dirty = true;
end

function War.on.G(rest)
	enemyBuildings = ReadBuildings(rest);
	dirty = true;
end

function War.on.D(rest)
	local row = 0;
	for yards in string.gmatch(rest, "%-?%d+,(%d+)") do
		row = row + 1;
		distances[row] = yards;
	end
end

function War.DrawCoreMark(row, percent, color)
	local mark = marks[row];
	mark.health:SetWidth(math.max(0.1, 24 * percent / 100));
	mark.health:SetTexture(color[1], color[2], color[3], 1);
end

function War.DrawWells(owners, taking)
	for well = 1, #WELLS do
		local mark = marks[2 + well];
		mark.owner, mark.taking = string.sub(owners, well, well), string.sub(taking, well, well);
	end
end

function War.DressMap()
	dirty = true;
end

function War.ResetMap()
	buildings, enemyBuildings, press = {}, {}, nil;
	SetView(0, 0, 1);
end

local sinceUnits = 0;
function War.UpdateMap(elapsed)
	FollowMouse();
	sinceUnits = sinceUnits + elapsed;
	if ( sinceUnits > 0.2 or dirty ) then
		sinceUnits = 0;
		DrawPlayer();
	end
	if ( dirty ) then
		Draw();
	end
	DrawPings();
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
		-- gold rings while a place is being chosen
		if ( War.mode == "A" and row > 1 ) then
			mark.ring:SetVertexColor(1, 0.82, 0, 0.4 + 0.6 * math.abs(beat * 2 - 1));
			mark.ring:Show();
		else
			mark.ring:Hide();
		end
	end
end
