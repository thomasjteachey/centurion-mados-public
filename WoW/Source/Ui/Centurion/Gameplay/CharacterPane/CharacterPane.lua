-- CENTURION_CharacterPane - CharacterPane.lua
-- Custom character pane stat tweaks for your 3.3.5a client.
--
-- Key goals:
--  1) Avoid combat taint by NOT redefining secure FrameXML globals
--     (notably PDFITEMFLYOUT_*).
--  2) Provide custom hit displays that use BCS helper parsing.
--  3) Add a 6th "Speed" stat only on Base Stats.

-- Older clients use the highest CharTitles.dbc row ID as the dropdown's scan limit.
-- The character's title flags only store mask IDs 0 through 191.
local nativeGetNumTitles = GetNumTitles
local maxTitleMask = 191
if nativeGetNumTitles() > maxTitleMask then
    function GetNumTitles()
        return math.min(nativeGetNumTitles(), maxTitleMask)
    end
end

BCS = BCS or {}
BCSConfig = BCSConfig or {}

local L = BCS.L

-- Local mirrors of Blizzard UI strings/constants (no global assignment)
local MELEE_HIT_CHANCE = _G.MELEE_HIT_CHANCE or "Hit Chance"
local SPELL_HIT_CHANCE = _G.SPELL_HIT_CHANCE or "Hit Chance"
local SPELL_CRIT_CHANCE = _G.SPELL_CRIT_CHANCE or "Spell Crit Chance"
local SPELL_PENETRATION = _G.SPELL_PENETRATION or _G.SPELL_PENETRATION_LABEL or "Penetration"
local STAT_FORMAT = _G.STAT_FORMAT or "%s"
local PAPERDOLLFRAME_TOOLTIP_FORMAT = _G.PAPERDOLLFRAME_TOOLTIP_FORMAT or "%s"
local HIGHLIGHT_FONT_COLOR_CODE = _G.HIGHLIGHT_FONT_COLOR_CODE or ""
local FONT_COLOR_CODE_CLOSE = _G.FONT_COLOR_CODE_CLOSE or ""

-- Localize common globals
local format = string.format
local max = math.max

local UnitClass = UnitClass
local GetNumTalentTabs = GetNumTalentTabs
local GetNumTalents = GetNumTalents
local GetTalentInfo = GetTalentInfo
local GetSpellPenetration = GetSpellPenetration
local UnitAura = UnitAura
local CreateFrame = CreateFrame

-- Returns flat % from the Mage talent Runic Precision (2% per rank, 6% at 3/3).
local function BCS_GetRunicPrecisionBonus()
    local _, classToken = UnitClass("player")
    if classToken ~= "MAGE" then return 0 end
    if GetNumTalentTabs and GetTalentInfo then
        local perRank = 1
        for tab = 1, GetNumTalentTabs() do
            for i = 1, GetNumTalents(tab) do
                local name, _, _, _, rank = GetTalentInfo(tab, i)
                if name == "Runic Precision" then
                    return (rank or 0) * perRank
                end
            end
        end
    end
    -- Fallback: passive known as spell id 12840 on this server for rank 3
    if (IsPlayerSpell and IsPlayerSpell(12840)) or (IsSpellKnown and IsSpellKnown(12840)) then
        return 6
    end
    return 0
end


-- === Spell Penetration (Classic ruleset friendly) ===
-- On many Classic-ruleset servers running the 3.3.5 client, spell penetration isn't tracked
-- as a real PaperDoll stat. Instead it comes from passive auras and/or "Equip:" tooltip lines
-- like: "Decreases the magical resistances of your spell targets by X.".
-- We compute it ourselves and only fall back to GetSpellPenetration() if we find nothing.

local function BCS_GetSpellPenScanTooltip()
    if not CreateFrame then return nil end
    if not _G.BCS_SpellPenScanTooltip then
        CreateFrame("GameTooltip", "BCS_SpellPenScanTooltip", UIParent, "GameTooltipTemplate")
        _G.BCS_SpellPenScanTooltip:SetOwner(UIParent, "ANCHOR_NONE")
    end
    return _G.BCS_SpellPenScanTooltip
end

-- Parse "spell penetration" style lines from a tooltip.
-- Must catch both Classic-style "Equip: Decreases the magical resistances... by X"
-- and enchant/stat lines like ".../Spell Penetration +11".
local function BCS_ParseSpellPenFromTooltip(tip)
    if not tip or not tip.NumLines then return 0 end
    local total = 0
    for i = 1, tip:NumLines() do
        local line = _G["BCS_SpellPenScanTooltipTextLeft" .. i]
        local txt = line and line:GetText()
        if txt and txt ~= "" then
            -- 1) Classic aura/equip text variants
            local v =
                txt:match("Decreases the magical resistances of your spell targets by%s+([%-]?%d+)")
                or txt:match("Decreases the magical resistances of your spell target by%s+([%-]?%d+)")
                or txt:match("Decreases the magical resistances of spell targets by%s+([%-]?%d+)")
                or txt:match("Decreases the magical resistance[s]? of your spell targets by%s+([%-]?%d+)")
                or txt:match("Reduces the target's magical resistances? against your spells by%s+([%-]?%d+)")
            if v then
                total = total + (tonumber(v) or 0)
            end

            -- 2) Enchant / stat lines (e.g. "+Healing.../Spell Penetration +11")
            -- Match the number that appears after "Spell Penetration" on the line.
            local v2 =
                txt:match("Spell%s+Penetration:?%s*%+?%s*([%-]?%d+)")
                or txt:match("/Spell%s+Penetration:?%s*%+?%s*([%-]?%d+)")
            if v2 then
                total = total + (tonumber(v2) or 0)
            end

            -- 3) Last-resort: some servers just use "Penetration +X" on enchants
            -- Avoid double-counting if the line already matched "Spell Penetration" above.
            local v3 = (not v2) and txt:match("Penetration:?%s*%+?%s*([%-]?%d+)") or nil
            if v3 then
                total = total + (tonumber(v3) or 0)
            end
        end
    end
    return total
end

local function BCS_GetSpellPenetrationFromItems()
    local tip = BCS_GetSpellPenScanTooltip()
    if not tip then return 0 end

    local total = 0
    for slot = 1, 19 do
        tip:ClearLines()
        local ok = false

        if tip.SetInventoryItem then
            ok = tip:SetInventoryItem("player", slot) and true or false
        end

        if (not ok) and GetInventoryItemLink and tip.SetHyperlink then
            local link = GetInventoryItemLink("player", slot)
            if link and link ~= "" then
                tip:ClearLines()
                tip:SetHyperlink(link)
                ok = true
            end
        end

        if ok then
            total = total + (BCS_ParseSpellPenFromTooltip(tip) or 0)
        end
    end

    return total
end

function PaperDollFrame_SetSpellPenetration(statFrame)
    if not statFrame then return end

    local label = _G[statFrame:GetName().."Label"]
    local text  = _G[statFrame:GetName().."StatText"]

    if label then
        label:SetText(format(STAT_FORMAT, SPELL_PENETRATION))
    end

    -- Eternity sends the combined value from equipment, enchants and all-school auras.
    local pen = CENTURION_FOREVER_ITEM_STATS and GetSpellPenetration() or BCS_GetSpellPenetrationFromItems()

    local display = format("%d", pen)
    if text then text:SetText(display) end

    statFrame.tooltip = HIGHLIGHT_FONT_COLOR_CODE
        .. format(PAPERDOLLFRAME_TOOLTIP_FORMAT, SPELL_PENETRATION) .. " " .. display
        .. FONT_COLOR_CODE_CLOSE
    statFrame.tooltip2 = "Reduces the target's magical resistances against your spells by this amount."
end

-- === Movement Speed (Base Stats only) ===
local BCS_BASE_RUN_SPEED = 7 -- yards/second baseline for 100% run

function PaperDollFrame_SetMovementSpeed(statFrame)
    if not statFrame then return end
    local label = _G[statFrame:GetName().."Label"]
    local text  = _G[statFrame:GetName().."StatText"]

    -- Capture all returns in one call (older clients may return fewer values)
    local a,b,c,d = 0,0,0,0
    if GetUnitSpeed then a,b,c,d = GetUnitSpeed("player") end
    local cur, run, flight, swim = a or 0, b or 0, c or 0, d or 0
    if run == 0 then run = cur end

    local base = (BCS_BASE_RUN_SPEED and BCS_BASE_RUN_SPEED > 0) and BCS_BASE_RUN_SPEED or 7
    local best = max(run or 0, flight or 0, swim or 0, cur or 0)
    local pct  = (best > 0 and (best / base) * 100) or 0

    -- Cache last non-zero so mount idle doesn't show 0%
    if pct == 0 and statFrame.__lastSpeedPct and statFrame:IsShown() then
        pct = statFrame.__lastSpeedPct
    elseif pct > 0 then
        statFrame.__lastSpeedPct = pct
    end

    local display = format("%.0f%%", pct)
    if label then label:SetText(format(STAT_FORMAT, "Speed")) end
    if text then text:SetText(display) end

    local tip = HIGHLIGHT_FONT_COLOR_CODE..format(PAPERDOLLFRAME_TOOLTIP_FORMAT, "Speed").." "..display..FONT_COLOR_CODE_CLOSE
    statFrame.tooltip = tip
end

-- === Custom Hit Stats ===

function PaperDollFrame_SetSpellHitChance(statFrame)
    _G[statFrame:GetName().."Label"]:SetText(format(STAT_FORMAT, SPELL_HIT_CHANCE));
    local text = _G[statFrame:GetName().."StatText"];

    -- Total spell hit from items + talents (parsed by BCS)
    local total = BCS:GetSpellHitRating() or 0;

    local display = format("%.2f%%", total);
    text:SetText(display);
    statFrame.tooltip = HIGHLIGHT_FONT_COLOR_CODE
        .. format(PAPERDOLLFRAME_TOOLTIP_FORMAT, SPELL_HIT_CHANCE) .. " " .. display
        .. FONT_COLOR_CODE_CLOSE;
end


function PaperDollFrame_SetMeleeHitChance(statFrame)
	_G[statFrame:GetName().."Label"]:SetText(format(STAT_FORMAT, MELEE_HIT_CHANCE));
	local text = _G[statFrame:GetName().."StatText"];
	local hitChance = BCS:GetHitRating() or 0;
	hitChance = format("%.2f%%", hitChance);
	text:SetText(hitChance);
	statFrame.tooltip = HIGHLIGHT_FONT_COLOR_CODE..format(PAPERDOLLFRAME_TOOLTIP_FORMAT, MELEE_HIT_CHANCE).." "..hitChance..FONT_COLOR_CODE_CLOSE;
end

function PaperDollFrame_SetRangedHitChance(statFrame)
	_G[statFrame:GetName().."Label"]:SetText(format(STAT_FORMAT, MELEE_HIT_CHANCE));
	local text = _G[statFrame:GetName().."StatText"];
	local hitChance = BCS:GetRangedHitRating() or 0;
	hitChance = format("%.2f%%", hitChance);
	text:SetText(hitChance);
	statFrame.tooltip = HIGHLIGHT_FONT_COLOR_CODE..format(PAPERDOLLFRAME_TOOLTIP_FORMAT, MELEE_HIT_CHANCE).." "..hitChance..FONT_COLOR_CODE_CLOSE;
end


-- === Server-matched Primary Stat Tooltip Breakdown ===
-- Your server modifies primary stat contributions. The default client tooltip breakdown
-- (PaperDollFrame_SetStat) will be wrong. We override statFrame.tooltip2 for base stats
-- using the formulas in your server source (TrinityCore-style).
--
-- NOTE: This only changes the *tooltip breakdown lines* on hover. The actual displayed AP/Block/etc
-- values still come from server unit fields.
local function CP_GetClassIdAndToken()
    local _, classToken = UnitClass("player")
    classToken = classToken and string.upper(classToken) or ""
    local classIdByToken = {
        WARRIOR = 1,
        PALADIN = 2,
        HUNTER = 3,
        ROGUE = 4,
        PRIEST = 5,
        DEATHKNIGHT = 6,
        SHAMAN = 7,
        MAGE = 8,
        WARLOCK = 9,
        DRUID = 11,
    }
    return classIdByToken[classToken] or 0, classToken
end

local function CP_Server_APFromStr(effectiveStr, classToken)
    -- Mirrors Player::UpdateAttackPowerAndDamage(false) stat contribution terms.
    if classToken == "WARRIOR" or classToken == "PALADIN" or classToken == "DEATHKNIGHT" or classToken == "SHAMAN" or classToken == "DRUID" then
        return max(0, effectiveStr * 2 - 20)
    end
    -- Rogue/Hunter/Mage/Priest/Warlock: STR contributes 1 AP per STR over 10
    return max(0, effectiveStr - 10)
end

local function CP_Server_APFromAgi(effectiveAgi, classToken)
    -- Mirrors Player::UpdateAttackPowerAndDamage(false) agi terms (melee AP).
    if classToken == "ROGUE" or classToken == "HUNTER" then
        return max(0, effectiveAgi - 10)
    end
    -- Cat Form uses Energy and adds all Agility to melee AP.
    if CENTURION_FOREVER_ITEM_STATS and classToken == "DRUID" and UnitPowerType("player") == 3 then
        return effectiveAgi
    end
    return 0
end

local function CP_Server_BlockValueFromStr(effectiveStr)
    -- Mirrors Player::GetShieldBlockValue(): + STR/20.0f
    return math.floor((effectiveStr / 20.0) + 1e-6)
end

local function CP_Server_MeleeCritFromAgiPct(effectiveAgi, classToken)
    -- Mirrors Player::GetMeleeCritFromAgility()
    if CENTURION_FOREVER_ITEM_STATS then
        return GetCritChanceFromAgility("player")
    end
    if classToken == "ROGUE" then
        return effectiveAgi / 29.0
    elseif classToken == "HUNTER" then
        return effectiveAgi / 53.0
    else
        return effectiveAgi / 20.0
    end
end

local function CP_Server_HealthFromStam(effectiveStam, healthPerStam)
    -- Mirrors Player::GetHealthBonusFromStamina()
    local baseStam = math.min(20, effectiveStam)
    local moreStam = effectiveStam - baseStam
    return baseStam + (moreStam * healthPerStam)
end

local function CP_Server_ManaFromInt(effectiveInt)
    -- Mirrors Player::GetManaBonusFromIntellect()
    local baseInt = math.min(20, effectiveInt)
    local moreInt = effectiveInt - baseInt
    return baseInt + (moreInt * 15.0)
end

local function CP_Server_SpellCritFromIntPct(effectiveInt, classId, level)
    -- The Eternity API reports the stat contribution without the class base.
    if CENTURION_FOREVER_ITEM_STATS then
        return GetSpellCritChanceFromIntellect("player")
    end
    -- Mirrors Player::GetSpellCritFromIntellect()
    local critData = {
        -- [classId] = { base, rate0, rate1 }
        [2]  = { 3.70, 14.77, 0.65 }, -- paladin
        [5]  = { 2.97, 10.03, 0.82 }, -- priest
        [7]  = { 3.54, 11.51, 0.80 }, -- shaman
        [8]  = { 3.70, 14.77, 0.65 }, -- mage
        [9]  = { 3.18, 11.30, 0.82 }, -- warlock
        [11] = { 3.33, 12.41, 0.79 }, -- druid
        -- others are 0/0/10 in your server file; treat as 0 contribution here
    }
    local row = critData[classId]
    if not row then return 0 end
    local base, rate0, rate1 = row[1], row[2], row[3]
    local denom = (rate0 or 0) + (rate1 or 0) * (level or 1)
    if denom <= 0 then return 0 end
    return base + (effectiveInt / denom)
end

-- Player::GetDodgeFromAgility interpolates Agility per 1% dodge between levels 1 and 60.
local dodgeRates = {
    WARRIOR = {3.9, 20}, PALADIN = {4.6, 1 / 0.0506}, HUNTER = {1.8, 0.5 / 0.0189},
    ROGUE = {1.1, 0.5 / 0.0345}, PRIEST = {11, 20}, SHAMAN = {4.6, 1 / 0.0508},
    MAGE = {12.9, 1 / 0.0514}, WARLOCK = {8.4, 20}, DRUID = {4.6, 20},
}

local function CP_EternityAgility(lines, agility, classToken, level)
    if classToken == "HUNTER" or classToken == "ROGUE" or classToken == "WARRIOR" then
        local rangedAP = (agility - 10) * (classToken == "HUNTER" and 2 or 1)
        table.insert(lines, format("Increases Ranged Attack Power by %d.", max(0, rangedAP)))
    end
    local rates = dodgeRates[classToken]
    if rates then
        local perPercent = (rates[1] * (60 - level) + rates[2] * (level - 1)) / 59
        table.insert(lines, format("Increases Dodge by %.2f%%.", agility / perPercent))
    end
end

-- Health per two seconds, before rest and auras. The client receives Spirit
-- but no player health regeneration field. Mirror EternityClassStats.h.
local healthRates = {
    WARRIOR = {1.26, -22.6}, PALADIN = {0.25, 0}, HUNTER = {0.43, -5.5},
    ROGUE = {0.84, -13}, PRIEST = {0.15, 1.4}, SHAMAN = {0.28, -3.6},
    MAGE = {0.11, 1}, WARLOCK = {0.12, 1.5}, DRUID = {0.11, 1},
}

-- Minimum Spirit for this calculation from eternityworld.player_levelstats
-- (race 3, levels 1-60 in order). Classes without Dwarf rows have no floor.
local dwarfSpirit = {
    WARRIOR = {
        19, 19, 20, 20, 20, 20, 21, 21, 21, 22, 22, 22, 23, 23, 23, 24, 24, 24, 25, 25,
        26, 26, 26, 27, 27, 27, 28, 28, 29, 29, 30, 30, 30, 31, 31, 32, 32, 33, 33, 34,
        34, 35, 35, 36, 36, 37, 37, 38, 38, 39, 39, 40, 40, 41, 41, 42, 42, 43, 43, 44,
    },
    PALADIN = {
        20, 21, 21, 22, 23, 24, 24, 25, 26, 26, 27, 28, 29, 30, 30, 31, 32, 33, 34, 35,
        35, 36, 37, 38, 39, 40, 41, 42, 43, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53,
        54, 55, 56, 57, 59, 60, 61, 62, 63, 64, 65, 66, 67, 69, 70, 71, 72, 73, 74, 76,
    },
    HUNTER = {
        20, 21, 21, 22, 23, 23, 24, 25, 25, 26, 27, 27, 28, 29, 29, 30, 31, 32, 32, 33,
        34, 35, 36, 36, 37, 38, 39, 40, 40, 41, 42, 43, 44, 45, 46, 47, 47, 48, 49, 50,
        51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 70, 71,
    },
    ROGUE = {
        19, 19, 20, 20, 20, 21, 21, 22, 22, 22, 23, 23, 24, 24, 25, 25, 25, 26, 26, 27,
        27, 28, 28, 29, 29, 30, 30, 31, 31, 32, 32, 33, 33, 34, 34, 35, 35, 36, 37, 37,
        38, 38, 39, 39, 40, 41, 41, 42, 43, 43, 44, 44, 45, 46, 46, 47, 48, 48, 49, 50,
    },
    PRIEST = {
        22, 23, 25, 26, 27, 29, 30, 32, 33, 35, 36, 38, 39, 41, 42, 44, 45, 47, 49, 50,
        52, 53, 55, 57, 58, 60, 62, 64, 65, 67, 69, 71, 72, 74, 76, 78, 80, 82, 84, 86,
        88, 89, 91, 93, 95, 97, 99, 101, 103, 106, 108, 110, 112, 114, 116, 118, 120, 123, 125, 127,
    },
    SHAMAN = {
        21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 32, 33, 34, 35, 36, 37, 39, 40, 41, 42,
        44, 45, 46, 48, 48, 50, 51, 52, 55, 55, 57, 58, 59, 61, 62, 63, 65, 67, 68, 70,
        71, 73, 74, 76, 77, 79, 80, 82, 83, 86, 86, 89, 89, 91, 93, 94, 96, 98, 99, 101,
    },
}

local function CP_EternitySpirit(lines, spirit, classToken, level)
    local rates = healthRates[classToken]
    if not rates then return end
    local floors = dwarfSpirit[classToken]
    local health = max(0, max(spirit, floors and floors[level] or 0) * rates[1] + rates[2])
    table.insert(lines, format("Regenerates %.2f Health every 2 sec out of combat.", health))
    if UnitHasMana("player") then
        -- Only the Spirit contribution. GetManaRegen includes the class base, gear and auras.
        local perTick = (classToken == "PRIEST" or classToken == "MAGE") and 0.25 or 0.20
        table.insert(lines, format("Spirit adds %.2f Mana every 5 sec outside the five-second rule.", spirit * perTick * 2.5))
    end
end

local function CP_OverridePrimaryStatTooltip(statFrame, statIndex)
    if not statFrame or not statIndex then return end

    local _, effective = UnitStat("player", statIndex)
    effective = effective or 0
    local classId, classToken = CP_GetClassIdAndToken()
    local level = UnitLevel and UnitLevel("player") or 1

    local lines = {}

    if statIndex == 1 then
        local ap = CP_Server_APFromStr(effective, classToken)
        table.insert(lines, format("Increases Attack Power by %d.", ap))

        if classToken == "WARRIOR" or classToken == "SHAMAN" or classToken == "PALADIN" then
            local bv = CP_Server_BlockValueFromStr(effective)
            table.insert(lines, format("Increases Block Value by %d.", bv))
        end

    elseif statIndex == 2 then
        local ap = CP_Server_APFromAgi(effective, classToken)
        local crit = CP_Server_MeleeCritFromAgiPct(effective, classToken)
        local armor = effective * 2

        if ap > 0 then
            table.insert(lines, format("Increases Attack Power by %d.", ap))
        end
        if CENTURION_FOREVER_ITEM_STATS then
            CP_EternityAgility(lines, effective, classToken, level)
        end
        table.insert(lines, format("Increases Crit Chance by %.2f%%.", crit))
        table.insert(lines, format("Increases Armor by %d.", armor))

    elseif statIndex == 3 then
        local healthPerStam = CENTURION_FOREVER_ITEM_STATS and 15 or 10
        local hp = CP_Server_HealthFromStam(effective, healthPerStam)
        if GetUnitMaxHealthModifier then
            hp = hp * (GetUnitMaxHealthModifier("player") or 1)
        end
        table.insert(lines, format("Increases Health by %d.", math.floor(hp + 0.5)))
        if CENTURION_FOREVER_ITEM_STATS then
            table.insert(lines, format("Each point of Stamina above 20 grants %d Health before modifiers.", healthPerStam))
        end

    elseif statIndex == 4 then
        if UnitHasMana and UnitHasMana("player") then
            local mana = CP_Server_ManaFromInt(effective)
            table.insert(lines, format("Increases Mana by %d.", math.floor(mana + 0.5)))

            local spellCrit = CP_Server_SpellCritFromIntPct(effective, classId, level)
            if spellCrit and spellCrit > 0 then
                table.insert(lines, format("Increases Spell Crit Chance by %.2f%%.", spellCrit))
            end
        else
            -- no mana -> keep whatever client set (usually nil)
            return
        end
    elseif statIndex == 5 and CENTURION_FOREVER_ITEM_STATS then
        CP_EternitySpirit(lines, effective, classToken, level)
    end

    if #lines > 0 then
        statFrame.tooltip2 = table.concat(lines, "\n")
    end
end

local function CP_EternityDefense(armorFrame, defenseFrame)
    local level = UnitLevel("player")
    local _, armor = UnitArmor("player")
    local reduction = math.min(75, 100 * armor / (armor + 400 + 85 * level))
    armorFrame.tooltip2 = format("Reduces physical damage from a level %d attacker by %.2f%%.", level, reduction)

    local skill, bonus = UnitDefense("player")
    local difference = skill + bonus - level * 5
    defenseFrame.tooltip2 = format("Defense skill %d / %d.\n%+.2f%% to Dodge, Parry and Block before diminishing returns.",
        skill + bonus, level * 5, difference * 0.04)
end

if CENTURION_FOREVER_ITEM_STATS then
    -- The stock resistance tooltip assumes a minimum attacker level of 20.
    function BCS:ResistanceDetail(resistance)
        local level = UnitLevel("player")
        local cap = 5 * level
        return format("%.2f%% average resistance against a level %d caster before penetration. The 75%% cap requires %d resistance.",
            math.min(75, 75 * resistance / cap), level, cap)
    end

    hooksecurefunc("PaperDollFrame_SetResistances", function()
        for i = 1, NUM_RESISTANCE_TYPES do
            local frame = _G["MagicResFrame"..i]
            local _, resistance = UnitResistance("player", frame:GetID())
            frame.tooltipSubtext = BCS:ResistanceDetail(resistance)
        end
    end)
end

-- === PaperDoll stats layout override ===
-- Adds a 6th stat slot only for Base Stats to display Speed.
function UpdatePaperdollStats(prefix, index, refreshFromPanel)
	local stat1 = _G[prefix..1];
	local stat2 = _G[prefix..2];
	local stat3 = _G[prefix..3];
	local stat4 = _G[prefix..4];
	local stat5 = _G[prefix..5];
	local stat6 = _G[prefix..6];

	-- reset any OnEnter scripts that may have been changed
	stat1:SetScript("OnEnter", PaperDollStatTooltip);
	stat2:SetScript("OnEnter", PaperDollStatTooltip);
	stat4:SetScript("OnEnter", PaperDollStatTooltip);

	stat6:Show();

	if ( index == "PLAYERSTAT_BASE_STATS" ) then
		PaperDollFrame_SetStat(stat1, 1);
		PaperDollFrame_SetStat(stat2, 2);
		PaperDollFrame_SetStat(stat3, 3);
		PaperDollFrame_SetStat(stat4, 4);
		PaperDollFrame_SetStat(stat5, 5);

        -- Override base stat tooltip breakdowns to match server formulas
        CP_OverridePrimaryStatTooltip(stat1, 1);
        CP_OverridePrimaryStatTooltip(stat2, 2);
        CP_OverridePrimaryStatTooltip(stat3, 3);
        CP_OverridePrimaryStatTooltip(stat4, 4);
        CP_OverridePrimaryStatTooltip(stat5, 5);

        -- Movement Speed shown only on Base Stats (stat6)
        stat6:Show();
        PaperDollFrame_SetMovementSpeed(stat6);
        if refreshFromPanel then return end;

        -- Refresh when speed-affecting changes happen
        if stat6.UnregisterAllEvents then stat6:UnregisterAllEvents() end
        if stat6.RegisterEvent then
            stat6:RegisterEvent("PLAYER_ENTERING_WORLD");
            stat6:RegisterEvent("UNIT_AURA");
            stat6:RegisterEvent("PLAYER_AURAS_CHANGED");
            stat6:RegisterEvent("UNIT_SPEED");
        end
        stat6:SetScript("OnEvent", function(self, event, unit)
            if (event == "UNIT_AURA" or event == "UNIT_SPEED") and unit and unit ~= "player" then return end
            PaperDollFrame_SetMovementSpeed(self);
        end);
        stat6:SetScript("OnUpdate", function(self, elapsed)
            self.__acc = (self.__acc or 0) + elapsed;
            if self.__acc > 0.25 then self.__acc = 0; PaperDollFrame_SetMovementSpeed(self); end
        end);

	elseif ( index == "PLAYERSTAT_MELEE_COMBAT" ) then
		PaperDollFrame_SetDamage(stat1);
		stat1:SetScript("OnEnter", CharacterDamageFrame_OnEnter);
		PaperDollFrame_SetAttackSpeed(stat2);
		PaperDollFrame_SetAttackPower(stat3);
		PaperDollFrame_SetMeleeHitChance(stat4);
		stat4.tooltip2 = CENTURION_FOREVER_ITEM_STATS and "Base miss chance against an equal-skill player is 5% for special attacks and 24% for dual-wield auto attacks." or "You need 5.0% hit to be hit capped for PvP.";
		PaperDollFrame_SetMeleeCritChance(stat5);

        -- Clear/hide Base Stats extra slot
        if stat6.UnregisterAllEvents then stat6:UnregisterAllEvents() end
        stat6:SetScript("OnEvent", nil);
        stat6:SetScript("OnUpdate", nil);
        _G[stat6:GetName().."Label"]:SetText("");
        _G[stat6:GetName().."StatText"]:SetText("");
        stat6:Hide();

	elseif ( index == "PLAYERSTAT_RANGED_COMBAT" ) then
		PaperDollFrame_SetRangedDamage(stat1);
		stat1:SetScript("OnEnter", CharacterRangedDamageFrame_OnEnter);
		PaperDollFrame_SetRangedAttackSpeed(stat2);
		PaperDollFrame_SetRangedAttackPower(stat3);
		PaperDollFrame_SetRangedHitChance(stat4);
		stat4.tooltip2 = CENTURION_FOREVER_ITEM_STATS and "Base ranged miss chance against an equal-skill player is 5%. Target bonuses can require more hit." or "You need 5.0% hit to be hit capped for PvP. 9.0% for rogues with Heightened Senses.";
		PaperDollFrame_SetRangedCritChance(stat5);

        if stat6.UnregisterAllEvents then stat6:UnregisterAllEvents() end
        stat6:SetScript("OnEvent", nil);
        stat6:SetScript("OnUpdate", nil);
        _G[stat6:GetName().."Label"]:SetText("");
        _G[stat6:GetName().."StatText"]:SetText("");
        stat6:Hide();

	elseif ( index == "PLAYERSTAT_SPELL_COMBAT" ) then
		PaperDollFrame_SetSpellBonusDamage(stat1);
        if CENTURION_FOREVER_ITEM_STATS then
            -- A school-specific item can leave the minimum at zero.
            stat1.maxModifier = math.max(unpack(stat1.bonusDamage, 2, MAX_SPELL_SCHOOLS))
            if stat1.maxModifier > stat1.minModifier then
                _G[stat1:GetName().."StatText"]:SetText(format("%d - %d", stat1.minModifier, stat1.maxModifier))
            end
        end
		stat1:SetScript("OnEnter", CharacterSpellBonusDamage_OnEnter);
		PaperDollFrame_SetSpellBonusHealing(stat2);
		PaperDollFrame_SetSpellHitChance(stat3);
        if CENTURION_FOREVER_ITEM_STATS then
            local hit = UnitLevel("player") == 60 and 3 or 2
            stat3.tooltip2 = format("Against an equal-level player, %d%% spell hit reduces the base miss chance to 1%%. Target bonuses can require more hit.", hit)
        else
            stat3.tooltip2 = "You need 3.0% hit to be hit capped for PvP. 7.0% for rogues with Heightened Senses. For spells, there is always an unavoidable 1% chance to miss."
        end
		PaperDollFrame_SetSpellCritChance(stat4);

		-- The displayed value is the lowest school. Show higher school bonuses on hover.
		stat4:SetScript("OnEnter", PaperDollStatTooltip);
		stat4:SetScript("OnLeave", GameTooltip_Hide);
		do
			local critText = "";
			local st = _G[stat4:GetName().."StatText"];
			if st and st.GetText then critText = st:GetText() or "" end
			stat4.tooltip = HIGHLIGHT_FONT_COLOR_CODE
				.. format(PAPERDOLLFRAME_TOOLTIP_FORMAT, SPELL_CRIT_CHANCE) .. " " .. critText
				.. FONT_COLOR_CODE_CLOSE;
            stat4.tooltip2 = nil
            if CENTURION_FOREVER_ITEM_STATS then
                local schools = {}
                for i = 2, MAX_SPELL_SCHOOLS do
                    local value = format("%.2f%%", stat4.spellCrit[i])
                    if value ~= stat4.minCrit then
                        table.insert(schools, _G["DAMAGE_SCHOOL"..i].."  "..value)
                    end
                end
                if #schools > 0 then stat4.tooltip2 = table.concat(schools, "\n") end
            end
		end
		PaperDollFrame_SetManaRegen(stat5);


		-- Spell Penetration at the bottom (Classic ruleset: computed from items/auras)
		stat6:Show();
		PaperDollFrame_SetSpellPenetration(stat6);
		if refreshFromPanel then return end;

		-- Refresh when gear/buffs change
		if stat6.UnregisterAllEvents then stat6:UnregisterAllEvents() end
		if stat6.RegisterEvent then
			stat6:RegisterEvent("PLAYER_ENTERING_WORLD");
			stat6:RegisterEvent("PLAYER_EQUIPMENT_CHANGED");
			stat6:RegisterEvent("UNIT_AURA");
			stat6:RegisterEvent("PLAYER_AURAS_CHANGED");
			stat6:RegisterEvent("UNIT_STATS");
		end
		stat6:SetScript("OnEvent", function(self, event, unit)
			if (event == "UNIT_AURA" or event == "UNIT_STATS") and unit and unit ~= "player" then return end
			PaperDollFrame_SetSpellPenetration(self);
		end);
		stat6:SetScript("OnUpdate", function(self, elapsed)
			self.__acc = (self.__acc or 0) + elapsed;
			if self.__acc > 0.50 then self.__acc = 0; PaperDollFrame_SetSpellPenetration(self); end
		end);

	elseif ( index == "PLAYERSTAT_DEFENSES" ) then
		PaperDollFrame_SetArmor(stat1);
		PaperDollFrame_SetDefense(stat2);
        if CENTURION_FOREVER_ITEM_STATS then
            CP_EternityDefense(stat1, stat2)
        end
		PaperDollFrame_SetDodge(stat3);
		PaperDollFrame_SetParry(stat4);
		PaperDollFrame_SetBlock(stat5);

        -- Clear/hide Base Stats extra slot
        if stat6.UnregisterAllEvents then stat6:UnregisterAllEvents() end
        stat6:SetScript("OnEvent", nil);
        stat6:SetScript("OnUpdate", nil);
        _G[stat6:GetName().."Label"]:SetText("");
        _G[stat6:GetName().."StatText"]:SetText("");
        stat6:Hide();
	end
end

-- Stub kept for compatibility with older BCS-derived code paths.
function ComputePetBonus(stat, value)
	return 0;
end
