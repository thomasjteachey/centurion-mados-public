-- CENTURION_TanarisWarMap: the battlefield map in the console of the War for Tanaris. The console
-- itself, and what the server and the client say to each other: CENTURION_TanarisWar.lua, before this.

local War = CenturionTanarisWar;
local ART, HOLE, OWN, ENEMY, NOBODY = War.ART, War.HOLE, War.OWN, War.ENEMY, War.NOBODY;
local PIN = { core = 0, well = 1, shop = 2, gun = 3, dot = 4, ring = 5 };

-- What the pictures cover, in the world's own yards: x grows north, y grows west.
local FIELD = { top = -7040, bottom = -9520, left = -2210, right = -4690 };
local ZONE = { top = -6980, bottom = -9580, left = -1450, right = -5350 };  -- WorldMapArea 9532

local CORES = { [0] = { -9315, -3010 }, [1] = { -7246, -3761 } };
local WELLS = {
	{ "Southern well", -9200, -3560 }, { "Western well", -8580, -2940 }, { "Central well", -8420, -3740 },
	{ "Eastern well", -8100, -4020 }, { "Northern well", -7420, -3240 },
};

local distances = {};                    -- [row] = yards; rows: own Core, enemy Core, the wells

local function PinTexture(parent, layer, kind, size)
	local texture = parent:CreateTexture(nil, layer);
	texture:SetTexture(ART.."Pins");
	texture:SetTexCoord(PIN[kind] / 8, (PIN[kind] + 1) / 8, 0, 1);
	texture:SetWidth(size);
	texture:SetHeight(size);
	return texture;
end

local map = War.mapBlock.hole;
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
	mark:SetScript("OnClick", function() War.AttackRow(row); end);
	mark:SetScript("OnEnter", function(self)
		local away = distances[row] and "\n|cffa0a0a0"..distances[row].." yards from you|r" or "";
		if ( row == 1 ) then
			War.Tooltip("Your Core", "Click: your soldiers go home and defend it."..away, nil, self);
		elseif ( row == 2 ) then
			War.Tooltip("Enemy Core", "Click: your soldiers march on it. Destroy it to win."..away, nil, self);
		else
			War.Tooltip(WELLS[row - 2][1], (self.owner == "O" and "Your side holds it." or self.owner == "E" and "The enemy holds it." or "Nobody holds it.")
				.." Click: your soldiers march there, take it and hold it. A well is taken in ten seconds when only your side is at it, and pays supplies for as long as you hold it."..away, nil, self);
		end
	end);
	mark:SetScript("OnLeave", GameTooltip_Hide);
	marks[row] = mark;
end
for well, info in ipairs(WELLS) do
	PlaceOnMap(marks[2 + well], info[2], info[3]);
end
War.console.marks = marks;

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

function War.DrawBuildings(line)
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

function War.SetDistances(line)
	local row = 0;
	for yards in string.gmatch(line, "%-?%d+,(%d+)") do
		row = row + 1;
		distances[row] = yards;
	end
end

-- The Cores stand where their sides do; the first mark is always your own.
function War.DressMap()
	for row = 1, 2 do
		local core = CORES[row == 1 and War.side or 1 - War.side];
		PlaceOnMap(marks[row], core[1], core[2]);
	end
end

local function Tint(texture, color)
	texture:SetVertexColor(color[1], color[2], color[3]);
end

local sinceUnits = 0;
function War.UpdateMap(elapsed)
	sinceUnits = sinceUnits + elapsed;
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
		if ( War.targeting and row > 1 ) then
			mark.ring:SetVertexColor(1, 0.82, 0, 0.4 + 0.6 * math.abs(beat * 2 - 1));
			mark.ring:Show();
		elseif ( row == War.lastRow ) then
			mark.ring:SetVertexColor(0.3, 1, 0.3, 0.9);
			mark.ring:Show();
		else
			mark.ring:Hide();
		end
	end
end
