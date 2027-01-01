-- What the Wildforged gear you wear adds up to, for the character window, and nothing at all without such gear: a "Wildforged" entry in the stock window's stat
-- dropdowns, the rows of the section with that name in the Forever window (ExpandedCharacterPane.lua), and a line in the
-- tooltips of the stats that count the gear already (attributes, critical strikes, dodge and so on).
-- The numbers come from the client's GetWildforgedBonuses(), which adds the gear up the way the realm does.
BCS = BCS or {};
local W = {};
BCS.Wildforged = W;

local CATEGORY = "PLAYERSTAT_WILDFORGED";
local GEAR = "Wildforged gear: ";
local SLOTS = 6;

local function Number(value)
	return (format("%.1f", value):gsub("%.0$", ""));
end
local function Percent(value)
	return Number(value).."%";
end

-- The stock window's rows are narrow: they have a short label, and whole numbers for a range and from ten percent on.
local function AddRow(list, short, label, value, detail, shortValue)
	shortValue = shortValue or value:gsub("^([+-]?)(%d%d+%.%d)%%$", function(sign, number) return format("%s%d%%", sign, number + 0.5); end);
	table.insert(list, { short = short, label = label, value = value, detail = detail, shortValue = shortValue });
end

-- One row for a bonus that can differ between kinds of attack: "+5%", or "0-5%" with every kind in the tooltip.
local function AddSpread(list, short, label, sign, detail, ...)
	local low, high;
	for i = 1, select("#", ...), 2 do
		local name, value = select(i, ...);
		low, high = math.min(low or value, value), math.max(high or value, value);
		detail = detail.."\n"..name.."  "..(value > 0 and sign or "")..Percent(value);
	end
	if high <= 0 then return; end
	if Percent(low) == Percent(high) then return AddRow(list, short, label, sign..Percent(high), detail); end
	local round = high >= 2 and math.floor(low + 0.5) < math.floor(high + 0.5);
	AddRow(list, short, label, Number(low).."-"..Percent(high), detail,
		round and format("%d-%d%%", math.floor(low + 0.5), math.floor(high + 0.5)) or nil);
end

-- The bonuses the other stats do not show, the ones that matter in a fight first. Run and mounted speed are in the Speed row.
function W.Rows()
	local bonus, list = GetWildforgedBonuses(), {};
	local function get(name) return bonus[name] or 0; end

	local all = get("allDamage");
	AddSpread(list, "Damage", "Damage", "+", "Added to all the damage you deal.",
		"Melee", all + get("meleeDamage"), "Ranged", all + get("rangedDamage"), "Spell", all + get("spellDamage"));
	all = get("allHaste");
	AddSpread(list, "Haste", "Haste", "+", "Faster attacks and casts.",
		"Melee", all + get("meleeHaste"), "Ranged", all + get("rangedHaste"), "Casting", all + get("castHaste"));
	all = get("allTaken");
	AddSpread(list, "Protection", "Protection", "", "Taken off the damage of every hit on you.",
		"Physical", math.min(100, all + get("physicalTaken")), "Spell", math.min(100, all + get("spellTaken")));
	if bonus.resist then
		AddRow(list, "Resist", "Spell Resist", "+"..Percent(bonus.resist), "More chance to resist enemy spells entirely.");
	end
	if bonus.debuffTaken then
		local value = Percent(math.min(100, bonus.debuffTaken));
		AddRow(list, "Debuffs", "Debuffs on You", "-"..value, "Debuffs on you last "..value.." less time.");
	end
	if bonus.debuffDone then
		local value = Percent(bonus.debuffDone);
		AddRow(list, "My Debuffs", "Your Debuffs", "+"..value, "Your debuffs last "..value.." longer.");
	end
	if bonus.disarm then
		-- The realm halves them once, however many pieces say so.
		AddRow(list, "Disarms", "Disarms on You", "-50%", "Disarms on you last 50% less time. More of this bonus does not add up.");
	end
	if bonus.gold then
		AddRow(list, "Gold", "Gold Found", "+"..Percent(bonus.gold), "More gold from loot.");
	end
	if bonus.luck then
		AddRow(list, "Luck", "Loot Luck", "+"..Number(bonus.luck), "Items you loot roll for rarity "..Number(bonus.luck).." more time"
			..(bonus.luck > 1.5 and "s." or "."));
	end
	return list;
end

local function Title(label, value)
	return HIGHLIGHT_FONT_COLOR_CODE..label.." "..value..FONT_COLOR_CODE_CLOSE;
end

-- Fills a stat row of either window; nil empties it.
function W.SetRow(frame, row, short)
	_G[frame:GetName().."Label"]:SetText(row and (short and row.short or row.label)..":" or "");
	_G[frame:GetName().."StatText"]:SetText(row and (short and row.shortValue or row.value) or "");
	frame.tooltip = row and Title(row.label, row.value) or nil;
	frame.tooltip2 = row and row.detail or nil;
end

-- "Wildforged gear: +3%" for the critical strikes, or nil
function W.CritNote()
	local bonus, notes = GetWildforgedBonuses(), {};
	for _, kind in ipairs({ { "meleeCrit", "Melee" }, { "rangedCrit", "Ranged" }, { "spellCrit", "Spell" } }) do
		local value = (bonus[kind[1]] or 0) + (bonus.allCrit or 0);
		if value > 0 then table.insert(notes, kind[2].." +"..Percent(value)); end
	end
	return #notes > 0 and GEAR..table.concat(notes, ", ") or nil;
end

-- What the stock window shows in place of the category while there is nothing to show in it. The player's choice is kept.
local function Instead(prefix)
	if prefix ~= "PlayerStatFrameRight" then return "PLAYERSTAT_BASE_STATS"; end
	local _, class = UnitClass("player");
	if class == "HUNTER" then return "PLAYERSTAT_RANGED_COMBAT"; end
	local caster = class == "MAGE" or class == "PRIEST" or class == "WARLOCK" or class == "DRUID";
	return caster and "PLAYERSTAT_SPELL_COMBAT" or "PLAYERSTAT_MELEE_COMBAT";
end

-- The dropdowns offer the category only while the gear worn has something for it.
local function Offer()
	local options, wanted, at = PLAYERSTAT_DROPDOWN_OPTIONS, #W.Rows() > 0;
	for i, option in ipairs(options) do if option == CATEGORY then at = i; end end
	if wanted and not at then table.insert(options, CATEGORY); elseif at and not wanted then table.remove(options, at); end
	for _, side in ipairs({ "Left", "Right" }) do
		if GetCVar("playerStat"..side.."Dropdown") == CATEGORY then
			local prefix = "PlayerStatFrame"..side;
			UIDropDownMenu_SetText(_G[prefix.."DropDown"], _G[wanted and CATEGORY or Instead(prefix)]);
		end
	end
	return wanted;
end

local function SetCategory(prefix)
	if not Offer() then return UpdatePaperdollStats(prefix, Instead(prefix)); end
	local list = W.Rows();
	-- More than fit: the last row names the others in its tooltip.
	if #list > SLOTS then
		local rest = {};
		for i = SLOTS, #list do table.insert(rest, list[i].label.."  "..list[i].value); end
		list[SLOTS] = { short = "More", label = "More Wildforged bonuses", value = "+"..#rest, shortValue = "+"..#rest, detail = table.concat(rest, "\n") };
	end
	-- The last slot still refreshes itself as the Speed or Spell Penetration row it was before.
	local last = _G[prefix..SLOTS];
	last:UnregisterAllEvents();
	last:SetScript("OnEvent", nil);
	last:SetScript("OnUpdate", nil);
	for i = 1, SLOTS do W.SetRow(_G[prefix..i], list[i], true); end
end

-- What of each stat comes from the gear: { slot, sign and unit, names to add up }
local notes = {
	PLAYERSTAT_BASE_STATS = {
		{ 1, Number, "strength" }, { 2, Number, "agility" }, { 3, Number, "stamina" }, { 4, Number, "intellect" },
		{ 5, Number, "spirit" }, { 6, Percent, "runSpeed" },
	},
	PLAYERSTAT_MELEE_COMBAT = { { 2, Percent, "meleeHaste", "allHaste" }, { 5, Percent, "meleeCrit", "allCrit" } },
	PLAYERSTAT_RANGED_COMBAT = { { 2, Percent, "rangedHaste", "allHaste" }, { 5, Percent, "rangedCrit", "allCrit" } },
	PLAYERSTAT_SPELL_COMBAT = { { 2, Number, "spellPower", "healing" }, { 4, Percent, "spellCrit", "allCrit" } },
	PLAYERSTAT_DEFENSES = { { 3, Percent, "dodge" }, { 4, Percent, "parry" }, { 5, Percent, "block" } },
};

hooksecurefunc("UpdatePaperdollStats", function(prefix, index)
	if index == CATEGORY then return SetCategory(prefix); end
	if index == "PLAYERSTAT_BASE_STATS" then _G[prefix..6].tooltip2 = nil; end		-- Speed never sets one of its own
	local bonus = GetWildforgedBonuses();
	for _, note in ipairs(notes[index] or {}) do
		local frame, value = _G[prefix..note[1]], (bonus[note[3]] or 0) + (bonus[note[4] or ""] or 0);
		-- Without a tooltip the row stands for nothing (no ranged weapon) and was not filled anew.
		if value > 0 and frame.tooltip then
			frame.tooltip2 = (frame.tooltip2 and frame.tooltip2 ~= "" and frame.tooltip2.."\n" or "")..GEAR.."+"..note[2](value);
		end
	end
end);

-- Spell damage has a tooltip of its own, a line for every school.
local schools = { { "spellPower", "all spells" }, { "holy", "Holy" }, { "fire", "Fire" }, { "nature", "Nature" }, { "frost", "Frost" }, { "shadow", "Shadow" } };
hooksecurefunc("CharacterSpellBonusDamage_OnEnter", function()
	local bonus, parts = GetWildforgedBonuses(), {};
	for _, school in ipairs(schools) do
		if bonus[school[1]] then table.insert(parts, "+"..Number(bonus[school[1]]).." "..school[2]); end
	end
	if #parts > 0 then
		GameTooltip:AddLine(GEAR..table.concat(parts, ", "), NORMAL_FONT_COLOR.r, NORMAL_FONT_COLOR.g, NORMAL_FONT_COLOR.b, 1);
		GameTooltip:Show();
	end
end);

-- Eternity has no Wildforged gear.
if not CENTURION_FOREVER_ITEM_STATS then
	PLAYERSTAT_WILDFORGED = "Wildforged";
	hooksecurefunc("PaperDollFrame_UpdateStats", Offer);
	-- These name the player's choice again when they show, before or after the stats are filled.
	PlayerStatFrameLeftDropDown:HookScript("OnShow", Offer);
	PlayerStatFrameRightDropDown:HookScript("OnShow", Offer);
end

-- Most of these bonuses change nothing else the window listens to. An orb changes a piece without taking it off.
local watch = CreateFrame("Frame");
watch:RegisterEvent("PLAYER_EQUIPMENT_CHANGED");
watch:RegisterEvent("UNIT_INVENTORY_CHANGED");
watch:SetScript("OnEvent", function(_, event, unit)
	if event == "UNIT_INVENTORY_CHANGED" and unit ~= "player" then return; end
	if PaperDollFrame:IsVisible() then PaperDollFrame_UpdateStats(); end
end);
