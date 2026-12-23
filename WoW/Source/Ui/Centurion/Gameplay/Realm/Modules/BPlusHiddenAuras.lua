-- BPlusHiddenAuras.lua
-- Auras that must be VISIBLE TO THE CLIENT but absent from the buff bar.
--
-- WHY NOT SPELL_ATTR0_HIDDEN_CLIENTSIDE (0x80)
-- That flag is the obvious way to keep a carrier out of the buff bar, and it
-- cannot be used: the 3.3.5 client discards auras carrying it outright, so
-- UnitAura never returns them and no Lua can react to one. Verified in game -
-- with the flag set and the aura confirmed applied server-side, a full 40-slot
-- scan of both filters returned only unrelated buffs. So these spells are plain
-- visible auras server-side and the hiding happens here, which keeps the buff
-- bar clean AND leaves them readable by script.
--
-- HIDDEN carries the whole family. CVAR_AURA is the one that additionally
-- forces predictedPower off, because Blood for Power stops mana regeneration
-- and the predicted bar would otherwise animate toward mana that never arrives.

local HIDDEN = {
    [90210] = true,   -- Obstruction
    [90211] = true,   -- Immovable
    [90212] = true,   -- Bodycheck
    [90213] = true,   -- Solid Form
    [90218] = true,   -- Ghostwalk
    [90322] = true,   -- Blood for Power
};

local CVAR_AURA = 90322;
local CVAR = "predictedPower";

local BPlusHidden_Saved = nil;
local BPlusHidden_Active = false;
local BPlusHidden_EventFrame = CreateFrame("Frame");

-- Scanned by spell id, not by name: names are localized and another source
-- could share one.
local function BPlusHidden_HasAura(id)
    local i, name, spellId;
    for i = 1, 40 do
        name, _, _, _, _, _, _, _, _, _, spellId = UnitAura("player", i, "HELPFUL");
        if ( not name ) then
            break;
        end
        if ( spellId == id ) then
            return true;
        end
    end
    for i = 1, 40 do
        name, _, _, _, _, _, _, _, _, _, spellId = UnitAura("player", i, "HARMFUL");
        if ( not name ) then
            break;
        end
        if ( spellId == id ) then
            return true;
        end
    end
    return false;
end

-- Hide any button in HIDDEN, then close the holes that leaves.
--
-- Blizzard chains the buttons by INDEX: BuffButton<n> is anchored to
-- BuffButton<n-1>, and the index is the UnitAura index. Hiding one therefore
-- leaves a visible gap, because the next button is still anchored to where the
-- hidden one sits. So the buttons still shown are re-chained using Blizzard's
-- own rules from BuffButton_UpdateAnchors, applied to COMPACTED positions.
--
-- Only re-anchors when something was actually hidden; otherwise Blizzard's
-- layout is left completely alone.
local function BPlusHidden_HideIcons()
    local i, button, spellId;
    local hid = false;
    local shown = {};

    for i = 1, BUFF_MAX_DISPLAY do
        button = _G["BuffButton"..i];
        if ( button and button:IsShown() ) then
            _, _, _, _, _, _, _, _, _, _, spellId = UnitAura("player", button:GetID(), "HELPFUL");
            if ( spellId and HIDDEN[spellId] ) then
                button:Hide();
                hid = true;
            else
                tinsert(shown, button);
            end
        end
    end

    if ( not hid ) then
        return;
    end

    local pos, b;
    for pos = 1, #shown do
        b = shown[pos];
        b:ClearAllPoints();
        if ( pos == 1 ) then
            b:SetPoint("TOPRIGHT", BuffFrame, "TOPRIGHT", 0, 0);
        elseif ( mod(pos, BUFFS_PER_ROW) == 1 ) then
            if ( pos == BUFFS_PER_ROW + 1 ) then
                b:SetPoint("TOP", TempEnchant1, "BOTTOM", 0, -BUFF_ROW_SPACING);
            else
                b:SetPoint("TOP", shown[pos - BUFFS_PER_ROW], "BOTTOM", 0, -BUFF_ROW_SPACING);
            end
        else
            b:SetPoint("RIGHT", shown[pos - 1], "LEFT", -5, 0);
        end
    end
end

local function BPlusHidden_Refresh()
    if ( not UnitAura or not GetCVar or not SetCVar ) then
        return;
    end

    local has = BPlusHidden_HasAura(CVAR_AURA);

    if ( has and not BPlusHidden_Active ) then
        BPlusHidden_Active = true;
        -- captured, never assumed to be "1": someone who deliberately plays
        -- with prediction off must not have it switched on for them
        BPlusHidden_Saved = GetCVar(CVAR);
        SetCVar(CVAR, "0");
    elseif ( not has and BPlusHidden_Active ) then
        BPlusHidden_Active = false;
        if ( BPlusHidden_Saved ) then
            SetCVar(CVAR, BPlusHidden_Saved);
        end
        BPlusHidden_Saved = nil;
    end

    BPlusHidden_HideIcons();
end

local function BPlusHidden_OnEvent(self, event, unit)
    if ( event == "UNIT_AURA" and unit ~= "player" ) then
        return;
    end

    -- Logging out with the aura up would otherwise strand prediction off for
    -- good: the CVar persists in the config file and the restore never ran.
    if ( event == "PLAYER_LOGOUT" ) then
        if ( BPlusHidden_Active and BPlusHidden_Saved ) then
            SetCVar(CVAR, BPlusHidden_Saved);
        end
        return;
    end

    BPlusHidden_Refresh();
end

BPlusHidden_EventFrame:RegisterEvent("UNIT_AURA");
BPlusHidden_EventFrame:RegisterEvent("PLAYER_ENTERING_WORLD");
BPlusHidden_EventFrame:RegisterEvent("PLAYER_LOGOUT");
BPlusHidden_EventFrame:SetScript("OnEvent", BPlusHidden_OnEvent);

-- Blizzard rebuilds the buff row on every aura change. This client has no
-- BuffFrame_UpdateAllBuffAnchors (that is a later-expansion name); the real
-- entry point is BuffFrame_Update, which loops AuraButton_Update over every
-- slot. Post-hooking it re-hides and re-packs after each rebuild.
if ( BuffFrame_Update ) then
    hooksecurefunc("BuffFrame_Update", BPlusHidden_HideIcons);
end
