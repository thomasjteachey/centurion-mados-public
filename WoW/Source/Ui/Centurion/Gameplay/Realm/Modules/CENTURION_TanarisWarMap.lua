-- CENTURION_TanarisWarMap: the battlefield map in the console of the War for Tanaris, where soldiers are
-- picked and sent. Left: drag a box round soldiers, or click one, a building or (with Attack, Move or
-- Patrol pressed) the place; right: go there, or attack what is under the cursor. The wheel zooms, the
-- middle button drags the map. Peons are picked likewise, or all of a mine by a click on it, and a
-- right-click on another mine sends them there. Selection and orders: CENTURION_TanarisWarOrders.lua,
-- before this.

local War = CenturionTanarisWar;
local ART, HOLE, OWN, ENEMY, NOBODY = War.ART, War.HOLE, War.OWN, War.ENEMY, War.NOBODY;
local ALLY, PICKED = { 0.35, 0.7, 1.0 }, { 1.0, 1.0, 1.0 };
local PIN = { core = 0, well = 1, shop = 2, gun = 3, dot = 4, ring = 5, mine = 6 };
local SHAPES = { W = { "shop", 15 }, C = { "gun", 11 } };   -- a building's letter: its pin and size

-- What the picture covers, in the world's own yards: x grows north, y grows west.
local FIELD = { top = -7040, bottom = -9520, left = -2210, right = -4690 };
local ZONE = { top = -6980, bottom = -9580, left = -1450, right = -5350 };  -- WorldMapArea 9532
local SPAN = FIELD.top - FIELD.bottom;
local ZOOM_MAX, CLICK_SLOP = 8, 4;
local BESIDE_MINE = 60;                  -- yards from a mine to its Core or camp
local PIN_WIDTH, PIN_GAP = 27, 20;       -- pixels between two pins, side by side and one above the other

local CORES = { [0] = { -9315, -3010 }, [1] = { -7246, -3761 } };
local WELLS = {
	{ "Southern well", -9200, -3560 }, { "Western well", -8580, -2940 }, { "Central well", -8420, -3740 },
	{ "Eastern well", -8100, -4020 }, { "Northern well", -7420, -3240 },
};
local MINES = { "The Alliance's home mine", "The Horde's home mine", "Southern mine", "Western mine", "Central mine", "Eastern mine", "Northern mine" };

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

local marks = {};                        -- the frames of the Cores, mines and wells, each with its .place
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

-- ------------------------------------------------------------- Cores, mines and wells

-- With the first rules each side has one Core and there are five wells. With the tech tree the Cores are
-- among the buildings, as many as there are, and the server names the gold mines.
local mines = {};                        -- { x, y, gold, owner, peons } by the mine's number + 1; none with the first rules
local cores = {};                        -- [id] = { health %, 1 under attack | 2 going up }
local lastSeen = {};                     -- [mine] = where the enemy's Core beside it was last seen
local places;                            -- what the marks stand for; nil: to be put together anew
local me = {};                           -- where the player is

local classic = {
	{ kind = "core", owner = "O", percent = 100 }, { kind = "core", owner = "E", percent = 100, target = "k" },
};
for _, well in ipairs(WELLS) do
	table.insert(classic, { kind = "well", name = well[1], x = well[2], y = well[3], owner = "N" });
end

local function Yards(a, b)
	return math.sqrt((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2);
end

-- The number of the mine a Core stands beside.
local function MineBeside(core)
	for index, mine in ipairs(mines) do
		if ( Yards(mine, core) <= BESIDE_MINE ) then
			return index;
		end
	end
end

local function AddCores(list, owner)
	for _, building in ipairs(list) do
		if ( building.letter == "K" ) then
			local how = cores[building.id] or {};
			table.insert(places, { kind = "core", owner = owner, id = building.id, x = building.x, y = building.y, mine = MineBeside(building),
				percent = how[1], rising = how[2] == 2, taking = owner == "O" and how[2] == 1 and "E" or nil, target = owner == "E" and "b"..building.id or nil });
		end
	end
end

local function Arrange()
	if ( #mines == 0 ) then
		places = classic;
		for row = 1, 2 do
			local core = CORES[row == 1 and War.side or 1 - War.side];
			classic[row].x, classic[row].y = core[1], core[2];
		end
		return;
	end
	places = {};
	AddCores(buildings, "O");
	AddCores(enemyBuildings, "E");
	local atMine = {};
	for _, place in ipairs(places) do
		if ( place.mine ) then
			atMine[place.mine] = place;
			if ( place.owner == "E" ) then
				lastSeen[place.mine] = { x = place.x, y = place.y };
			end
		end
	end
	-- An enemy's Core out of sight stays where it was last seen; the one they begin with everybody knows.
	for index, mine in ipairs(mines) do
		local place = lastSeen[index];
		if ( mine.owner == "E" and place and not atMine[index] ) then
			table.insert(places, { kind = "core", owner = "E", x = place.x, y = place.y, mine = index, unseen = true });
		end
	end
	for index, mine in ipairs(mines) do
		table.insert(places, { kind = "mine", mine = index, core = atMine[index], name = MINES[index], x = mine.x, y = mine.y, owner = mine.owner, gold = mine.gold, peons = mine.peons });
	end
end

local function Rearranged()
	places, dirty = nil, true;
end

-- Too near to each other for two pins with a number or a bar under them.
local function Clash(right, down, x, y)
	return math.abs(right - x) < PIN_WIDTH and math.abs(down - y) < PIN_GAP;
end

-- Where the mark goes. A mine lies a stone's throw from its Core or camp: on the whole field's map its pin is
-- moved away from theirs, to a side where there is room and no other mark.
local function Settle(place)
	place.right, place.down = ToMap(place.x, place.y);
	if ( place.kind ~= "mine" ) then
		return;
	end
	local others, beside, reach = {}, nil, nil;
	for _, list in ipairs({ places, War.camps }) do
		for _, other in ipairs(list) do
			if ( other == place ) then
				break;      -- the mines after this one find their own place
			end
			local x, y = ToMap(other.x, other.y);
			if ( other.kind == "mine" ) then
				x, y = other.right, other.down;
			elseif ( Yards(place, other) < (reach or BESIDE_MINE) ) then
				beside, reach = { x, y }, Yards(place, other);
			end
			table.insert(others, { x, y });
		end
	end
	if ( not beside ) then
		return;
	end
	local x, y = beside[1], beside[2];
	if ( not Clash(place.right, place.down, x, y) or x < 0 or y < 0 or x > HOLE or y > HOLE ) then
		return;
	end
	local away = math.atan2(place.down - y, place.right - x);
	local best, fewest;      -- the first side with the fewest others too near
	for _, turn in ipairs({ 0, 0.8, -0.8, 1.57, -1.57, 2.4, -2.4, 3.14 }) do
		local across, along = math.cos(away + turn), math.sin(away + turn);
		local far = 1.01 / math.max(math.abs(across), math.abs(along));
		local right, down = x + PIN_WIDTH * across * far, y + PIN_GAP * along * far;
		if ( right > 11 and down > 9 and right < HOLE - 11 and down < HOLE - 17 ) then
			local clashes = 0;
			for _, other in ipairs(others) do
				clashes = clashes + (Clash(right, down, other[1], other[2]) and 1 or 0);
			end
			if ( not best or clashes < fewest ) then
				best, fewest = { right, down }, clashes;
			end
		end
	end
	if ( best ) then
		place.right, place.down = best[1], best[2];
	end
end

-- Match the health bar when several Cores are under attack. Otherwise defend the nearest one.
function War.CoreToDefend()
	if ( not places ) then
		Arrange();
	end
	local best, priority, far;
	for _, place in ipairs(places) do
		if ( place.kind == "core" and place.owner == "O" and not place.rising ) then
			local health = place.taking and place.percent or 101;
			local away = me.x and Yards(place, me) or 0;
			if ( not best or health < priority or (health == priority and away < far) ) then
				best, priority, far = place, health, away;
			end
		end
	end
	if ( best ) then
		return best.x, best.y;
	end
end

-- Where the player is, from the zone's own map, which must be the one selected.
local function DrawPlayer()
	if ( GetMapInfo() ~= "TanarisBG" and not WorldMapFrame:IsShown() ) then
		SetMapToCurrentZone();
	end
	if ( GetMapInfo() == "TanarisBG" ) then
		local x, y = GetPlayerMapPosition("player");
		if ( x and (x ~= 0 or y ~= 0) ) then
			me.x, me.y = ZONE.top - y * (ZONE.top - ZONE.bottom), ZONE.left - x * (ZONE.left - ZONE.right);
			PlaceOnMap(arrow, me.x, me.y);
			return;
		end
	end
	arrow:Hide();
end

local function DrawBuildings(list, color)
	for _, building in ipairs(list) do
		if ( building.letter ~= "K" ) then   -- a Core has a mark of its own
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
		end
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

-- A pin with what belongs under it: a Core's health, or the gold left in a mine.
local function DrawMark(index, place)
	local mark = marks[index] or War.NewMark(index);
	mark.place = place;
	if ( place.right < 0 or place.down < 0 or place.right > HOLE or place.down > HOLE ) then
		mark:Hide();
		return;
	end
	local art, size = PIN[place.kind], place.kind == "core" and 22 or 18;
	mark.pin:SetTexCoord(art / 8, (art + 1) / 8, 0, 1);
	mark.pin:SetWidth(size);
	mark.pin:SetHeight(size);
	mark.pin:SetAlpha((place.rising or place.unseen or place.gold == 0) and 0.55 or 1);
	if ( place.percent ) then
		local color = place.owner == "O" and OWN or ENEMY;
		mark.health:SetWidth(math.max(0.1, 24 * place.percent / 100));
		mark.health:SetTexture(color[1], color[2], color[3], 1);
		mark.back:Show();
		mark.health:Show();
	else
		mark.back:Hide();
		mark.health:Hide();
	end
	mark.gold:SetText(place.gold and (place.gold == 0 and "empty" or place.gold > 999 and string.format("%.1fk", place.gold / 1000) or place.gold) or "");
	mark:ClearAllPoints();
	mark:SetPoint("CENTER", map, "TOPLEFT", place.right, -place.down);
	mark:Show();
end

local function Draw()
	dirty = false;
	if ( not places ) then
		Arrange();
	end
	for index = 1, math.max(#places, #marks) do
		if ( places[index] ) then
			Settle(places[index]);
			DrawMark(index, places[index]);
		else
			marks[index].place = nil;
			marks[index]:Hide();
		end
	end
	War.DrawCamps();
	usedPins, usedDots, usedRallies = 0, 0, 0;
	DrawBuildings(buildings, OWN);
	DrawBuildings(enemyBuildings, ENEMY);
	local size = 9 + view.zoom;
	for id, peon in pairs(War.peons) do
		DrawFigure(peon, War.workers[id] and PICKED or OWN, size - 3);
	end
	for _, peon in ipairs(War.enemyPeons) do
		DrawFigure(peon, ENEMY, size - 3);
	end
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

local function PlaceUnder(right, down)
	local best, reach = nil, 9;
	for _, place in ipairs(places or {}) do
		local away = math.sqrt(((place.right or -99) - right) ^ 2 + ((place.down or -99) - down) ^ 2);
		if ( away <= reach ) then
			best, reach = place, away;
		end
	end
	return best, reach;
end

-- The peons who are picked go to the mine there, or the one beside the Core there.
local function SendPeons(right, down)
	local place = PlaceUnder(right, down);
	if ( not place or not place.mine or (place.kind == "core" and place.owner ~= "O") ) then
		War.Say("Right-click a gold mine beside one of your Cores: your peons dig there from then on.");
		return;
	end
	local ids = {};
	for id in pairs(War.workers) do
		table.insert(ids, id);
	end
	table.sort(ids);
	War.Send("WORK:"..(place.mine - 1)..":"..table.concat(ids));
	local x, y = ToWorld(place.right, place.down);
	War.Ping(x, y, OWN);
	PlaySound("igMainMenuOptionCheckBoxOn");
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
-- Peons only go from mine to mine.
function War.OrderAt(right, down, letter)
	local queued = IsShiftKeyDown();
	local x, y = ToWorld(right, down);
	if ( next(War.workers) ) then
		return SendPeons(right, down);
	end
	if ( War.building and not letter ) then
		for _, building in ipairs(buildings) do
			if ( building.id == War.building and building.letter == "K" ) then
				War.Say("New peons dig at the mine beside their Core. Select peons, then right-click another mine to send them there.");
				return;
			end
		end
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
	local place, away = PlaceUnder(right, down);
	if ( letter ~= "M" and letter ~= "P" ) then
		-- After A the click must be on the enemy's own dot: beside it means the ground there, and on the
		-- whole field's map a few pixels are a hundred yards. A Core or a well counts before whoever
		-- stands further from the cursor than it does.
		local enemy = Nearest(War.enemies, right, down, math.min(letter and 4 or 7, away));
		if ( enemy ) then
			War.Command("T", enemy.x, enemy.y, "e"..enemy.id, queued);
			return;
		end
		local camp, campAway = Nearest(War.camps, right, down, away);
		local target = Nearest(enemyBuildings, right, down, campAway);
		local peon = Nearest(War.enemyPeons, right, down, target and 2 or 4);
		if ( peon ) then
			War.Command("T", peon.x, peon.y, "p"..peon.id, queued);
			return;
		end
		if ( target ) then
			War.Command("T", target.x, target.y, "b"..target.id, queued);
			return;
		end
		if ( camp ) then
			War.Command("A", camp.x, camp.y, nil, queued);
			return;
		end
	end
	if ( place ) then
		x, y = place.x, place.y;
		if ( place.target and letter ~= "M" and letter ~= "P" ) then
			War.Command("T", x, y, place.target, queued);
			return;
		end
		-- a well that is not yours is there to be taken, and an enemy's mine to be raided
		if ( place.owner ~= "O" ) then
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
	local building, away = Nearest(buildings, right, down, 8);
	local peon, peonAway = Nearest(War.peons, right, down, 5);
	local place, placeAway = PlaceUnder(right, down);
	if ( soldier and IsControlKeyDown() ) then
		War.SelectWhere(function(other) return other.class == soldier.class; end, IsShiftKeyDown());
	elseif ( soldier ) then
		War.Select({ soldier.id }, IsShiftKeyDown());
	elseif ( peon and not (building and away <= peonAway) and not (place and place.kind == "mine" and placeAway <= peonAway) ) then
		War.SelectPeons(function(other) return other.id == peon.id or (IsControlKeyDown() and other.class == peon.class); end, IsShiftKeyDown());
	elseif ( place and place.kind == "mine" and place.peons > 0 and not (building and away <= placeAway) ) then
		War.SelectPeons(function(other) return other.class == place.mine - 1; end, IsShiftKeyDown());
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
	-- peons only where there is no soldier: nobody wants them in the army
	return War.SelectPeons(InBox, add);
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

local function CoreTip(place)
	local count = 0;
	for _, other in ipairs(places) do
		count = count + (other.kind == "core" and other.owner == place.owner and not other.rising and 1 or 0);
	end
	if ( place.owner == "O" ) then
		return "Your Core", place.rising and "It is still being built. When it stands, peons can bring it gold."
			or count > 1 and "Your side loses with the last of its "..count.." Cores." or "If it falls, your side loses.";
	end
	return "Enemy Core", (place.unseen and "It stood here when you last saw it. " or place.rising and "It is still being built. " or "")
		.."Right-click: your soldiers attack it. "..(#mines > 0 and "Destroy every enemy Core to win." or "Destroy it to win.");
end

-- The gold field and pins share the same view of the field, including fog of war.
local function Guards(place)
	if ( place.owner == "G" ) then
		for _, camp in ipairs(War.camps) do
			if ( Yards(camp, place) <= BESIDE_MINE ) then
				return camp;
			end
		end
	end
end

local function MineStatus(place)
	local guards = Guards(place);
	if ( guards ) then
		return "Guarded  ~"..guards.soldiers.." soldiers + hero";
	end
	local core = place.core;
	if ( place.owner == "O" and core and core.owner == "O" ) then
		if ( core.rising ) then
			return "Building Core";
		end
		local health = core.percent and core.percent.."%" or "";
		local status = core.taking and "|cffff6040Under attack "..health.."|r" or "Core "..health;
		if ( place.gold > 0 ) then
			status = status.."   "..(place.peons == 0 and "|cffffb040No peons|r" or place.peons.."/8 peons");
		end
		return status;
	end
	if ( place.owner == "E" ) then
		return core and core.owner == "E" and "Enemy Core" or "Enemy last seen";
	end
	if ( place.gold == 0 ) then
		return "Depleted";
	end
	return place.owner == "G" and "Guarded" or place.owner == "N" and "Open" or "Your Core";
end

function War.AddMineRows(tip)
	if ( #mines == 0 ) then
		return;
	end
	if ( not places ) then
		Arrange();
	end
	tip:AddLine(" ");
	tip:AddLine("Gold mines as last seen", 1, 0.82, 0);
	for _, place in ipairs(places) do
		if ( place.kind == "mine" ) then
			local color = place.owner == "O" and OWN or place.owner == "E" and ENEMY or NOBODY;
			local gold = place.gold > 0 and place.gold.." gold" or "Empty";
			tip:AddDoubleLine(place.name, gold.."   "..MineStatus(place), color[1], color[2], color[3], 1, 1, 1);
		end
	end
end

War.corePlacement = "Choose level ground 26 to 40 yards from an open gold mine.";
local MINE_OWNERS = {
	E = "Your scouts saw an enemy Core here. Right-click to attack the site.",
	G = "A camp guards it. When the camp has fallen, a Core can stand here.",
	N = War.corePlacement.." When your Core is finished, send peons here or climb in to train them.",
};
local function MineTip(place)
	if ( place.gold == 0 ) then
		return place.name, "There is no gold left in it.";
	end
	local text = MINE_OWNERS[place.owner];
	local guards = Guards(place);
	if ( guards ) then
		text = "A camp guards this mine. Defeat "..guards.name.." with your hero and about "..guards.soldiers.." soldiers, then build a Core.";
	elseif ( place.owner == "O" ) then
		if ( place.core and place.core.rising ) then
			text = "Wait for your Core to finish before sending peons.";
		elseif ( place.peons == 0 ) then
			text = "No peons assigned. Climb into this Core to train them or select peons and right-click here.";
		else
			text = place.peons.." of 8 peons assigned. Click to select them.";
			if ( place.peons < 8 ) then
				text = text.." Right-click with other peons selected to send them here.";
			end
		end
	end
	return place.name, "|cffffd100"..place.gold.." gold left.|r\n"..(text or "");
end

local function WellTip(place)
	return place.name, (place.owner == "O" and "Your side holds it." or place.owner == "E" and "The enemy holds it." or "Nobody holds it.")
		.." Right-click: your soldiers go there and take it. A well is taken in ten seconds when only your side is at it, and pays supplies for as long as you hold it.";
end

local function MarkTip(self)
	local place = self.place;
	local title, text = (place.kind == "core" and CoreTip or place.kind == "mine" and MineTip or WellTip)(place);
	War.Tooltip(title, text..(me.x and "\n|cffa0a0a0"..math.floor(Yards(place, me) + 0.5).." yards from you|r" or ""), nil, self);
end

function War.NewMark(index)
	local mark = War.MapMark(24, MarkTip);
	mark.pin = PinTexture(mark, "ARTWORK", "core", 22);
	mark.pin:SetPoint("CENTER");
	mark.ring = PinTexture(mark, "OVERLAY", "ring", 30);
	mark.ring:SetPoint("CENTER");
	mark.ring:Hide();
	mark.back = mark:CreateTexture(nil, "ARTWORK");
	mark.back:SetTexture(0, 0, 0, 0.9);
	mark.back:SetWidth(26);
	mark.back:SetHeight(5);
	mark.back:SetPoint("TOP", mark.pin, "BOTTOM", 0, 0);
	mark.health = mark:CreateTexture(nil, "OVERLAY");
	mark.health:SetHeight(3);
	mark.health:SetPoint("LEFT", mark.back, "LEFT", 1, 0);
	mark.gold = mark:CreateFontString(nil, "OVERLAY", "NumberFontNormalSmall");
	mark.gold:SetPoint("TOP", mark.pin, "BOTTOM", 0, 3);
	mark.gold:SetTextColor(1, 0.85, 0.3);
	marks[index] = mark;
	return mark;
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
	Rearranged();
end

function War.on.G(rest)
	enemyBuildings = ReadBuildings(rest);
	Rearranged();
end

function War.on.C(rest)
	cores = {};
	for id, percent, how in string.gmatch(rest, "(%d+),(%d+),(%d)") do
		cores[id] = { tonumber(percent), tonumber(how) };
	end
	Rearranged();
end

function War.on.M(rest)
	mines = {};
	for x, y, gold, owner, peons in string.gmatch(rest, "(%-?%d+),(%-?%d+),(%d+),(%u),(%d+)") do
		table.insert(mines, { x = tonumber(x), y = tonumber(y), gold = tonumber(gold), owner = owner, peons = tonumber(peons) });
	end
	local theirs = 2 - War.side;
	if ( not lastSeen[theirs] ) then
		lastSeen[theirs] = { x = CORES[1 - War.side][1], y = CORES[1 - War.side][2] };
	end
	Rearranged();
end

function War.on.D()
	-- how far the player is from things: the map knows where the player is
end

-- With the first rules: each side's Core, and who holds the wells.
function War.DrawCoreMark(row, percent)
	classic[row].percent, dirty = percent, true;
end

function War.DrawWells(owners, taking)
	for well = 1, #WELLS do
		local place = classic[2 + well];
		place.owner, place.taking = string.sub(owners, well, well), string.sub(taking, well, well);
	end
end

function War.DressMap()
	Rearranged();
end

function War.ResetMap()
	buildings, enemyBuildings, press = {}, {}, nil;
	mines, cores, lastSeen, places = {}, {}, {}, nil;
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
	-- a well being taken blinks between its holder's colour and the taker's, and so does a Core of yours under attack
	local beat = GetTime() * 2 % 1;
	for _, mark in ipairs(marks) do
		local place = mark.place or {};
		local who = place.owner;
		if ( beat > 0.5 and (place.taking == "O" or place.taking == "E") ) then
			who = place.taking;
		end
		Tint(mark.pin, place.id and place.id == War.building and PICKED or who == "O" and OWN or who == "E" and ENEMY or NOBODY);
		-- gold rings while a place is being chosen
		if ( War.mode == "A" and not (place.kind == "core" and place.owner == "O") ) then
			mark.ring:SetVertexColor(1, 0.82, 0, 0.4 + 0.6 * math.abs(beat * 2 - 1));
			mark.ring:Show();
		else
			mark.ring:Hide();
		end
	end
end
