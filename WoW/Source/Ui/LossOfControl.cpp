#include "WoW/Source/Ui/LossOfControl.h"
#include <cstring>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/SpellDurationRec.h"
#include "WoW/Source/DB/Rec/SpellIconRec.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/Magic/MagicClient/Spell_C.h"
#include "WoW/Source/Object/ObjectClient/AuraData.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/WGUID.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ActionBarFrame.h"
#include "WoW/Source/Ui/Types.h"

namespace LossOfControl {
namespace {
// Forever's locType strings, most important first: the list is sorted by this order, then by the
// time left.
enum Type : int32_t {
    Possess,
    Charm,
    Confuse,
    Fear,
    Stun,
    PacifySilence,
    Silence,
    SchoolInterrupt,
    Pacify,
    Disarm,
    Root,
    NumTypes,
};

// Which of Forever's CVars says how a type is shown (0 not at all, 1 a short alert, 2 in full).
enum Group : int32_t {
    GroupFull,
    GroupSilence,
    GroupInterrupt,
    GroupDisarm,
    GroupRoot,
    NumGroups,
};

struct TypeInfo {
    const char* name;      // locType
    const char* text;      // the LOSS_OF_CONTROL_DISPLAY_ string when the spell's mechanic has none
    int32_t priority;
    Group group;
};

const TypeInfo s_types[NumTypes] = {
    { "POSSESS", "POSSESS", 9, GroupFull },
    { "CHARM", "CHARM", 8, GroupFull },
    { "CONFUSE", "CONFUSE", 7, GroupFull },
    { "FEAR", "FEAR", 6, GroupFull },
    { "STUN", "STUN", 5, GroupFull },
    { "PACIFYSILENCE", "PACIFYSILENCE", 4, GroupSilence },
    { "SILENCE", "SILENCE", 3, GroupSilence },
    { "SCHOOL_INTERRUPT", "SCHOOL_INTERRUPT", 3, GroupInterrupt },
    { "PACIFY", "PACIFY", 2, GroupFull },
    { "DISARM", "DISARM", 1, GroupDisarm },
    { "ROOT", "ROOT", 1, GroupRoot },
};

const char* const s_groupCVars[NumGroups] = {
    "lossOfControlFull",
    "lossOfControlSilence",
    "lossOfControlInterrupt",
    "lossOfControlDisarm",
    "lossOfControlRoot",
};

// The LOSS_OF_CONTROL_DISPLAY_ string of a SpellMechanic.dbc row, where Forever has one.
const char* MechanicText(int32_t mechanic) {
    switch (mechanic) {
        case 1: return "CHARM";
        case 2: return "DISORIENT";
        case 3: return "DISARM";
        case 4: return "DISTRACT";
        case 5: return "FEAR_MECHANIC";
        case 7: return "ROOT";
        case 8: return "PACIFY";
        case 9: return "SILENCE";
        case 10: return "SLEEP";
        case 11: return "SNARE";
        case 12: return "STUN_MECHANIC";
        case 13: return "FREEZE";
        case 14: return "INCAPACITATE";
        case 17: return "POLYMORPH";
        case 18: return "BANISH";
        case 20: return "SHACKLE_UNDEAD";
        case 23: return "TURN_UNDEAD";
        case 24: return "HORROR";
        case 26: return "INTERRUPT";
        case 27: return "DAZE";
        case 30: return "SAP";
        default: return nullptr;
    }
}

// The control an aura effect takes, or NumTypes.
Type AuraType(int32_t aura) {
    switch (aura) {
        case 2: return Possess;         // SPELL_AURA_MOD_POSSESS
        case 5: return Confuse;         // SPELL_AURA_MOD_CONFUSE
        case 6: return Charm;           // SPELL_AURA_MOD_CHARM
        case 177: return Charm;         // SPELL_AURA_AOE_CHARM
        case 7: return Fear;            // SPELL_AURA_MOD_FEAR
        case 12: return Stun;           // SPELL_AURA_MOD_STUN
        case 25: return Pacify;         // SPELL_AURA_MOD_PACIFY
        case 26: return Root;           // SPELL_AURA_MOD_ROOT
        case 27: return Silence;        // SPELL_AURA_MOD_SILENCE
        case 60: return PacifySilence;  // SPELL_AURA_MOD_PACIFY_SILENCE
        case 67: return Disarm;         // SPELL_AURA_MOD_DISARM
        case 254: return Disarm;        // SPELL_AURA_MOD_DISARM_OFFHAND
        case 278: return Disarm;        // SPELL_AURA_MOD_DISARM_RANGED
        default: return NumTypes;
    }
}

struct Entry {
    Type type;
    int32_t spellId;
    const char* text;
    bool timed;
    uint32_t startMs;
    uint32_t durationMs;
    uint32_t lockoutSchool;
    int32_t displayType;
    int32_t auraSlot;       // -1: a school lockout
};

constexpr uint32_t kMaxEntries = 32;
constexpr uint32_t kMaxLockouts = 4;

Entry s_entries[kMaxEntries];
uint32_t s_numEntries;

// School lockouts are not auras: they are remembered from the interrupt until they run out.
Entry s_lockouts[kMaxLockouts];
uint32_t s_numLockouts;

int32_t RemainingMs(const Entry& entry, uint32_t now) {
    return static_cast<int32_t>(entry.startMs + entry.durationMs - now);
}

int32_t DisplayType(Type type) {
    CVar* cvar = CVar::Lookup(s_groupCVars[s_types[type].group]);
    int32_t value = cvar ? cvar->m_intValue : 2;
    return value < 0 ? 0 : (value > 2 ? 2 : value);
}

// Whether a goes before b in the list.
bool Before(const Entry& a, const Entry& b, uint32_t now) {
    if (s_types[a.type].priority != s_types[b.type].priority) {
        return s_types[a.type].priority > s_types[b.type].priority;
    }

    if (a.timed != b.timed) {
        return !a.timed;
    }

    return a.timed && RemainingMs(a, now) > RemainingMs(b, now);
}

void Insert(Entry* entries, uint32_t& count, const Entry& entry, uint32_t now) {
    if (count >= kMaxEntries) {
        return;
    }

    uint32_t at = count;

    while (at > 0 && Before(entry, entries[at - 1], now)) {
        entries[at] = entries[at - 1];
        at--;
    }

    entries[at] = entry;
    count++;
}

void DropExpiredLockouts(uint32_t now) {
    uint32_t kept = 0;

    for (uint32_t i = 0; i < s_numLockouts; i++) {
        if (RemainingMs(s_lockouts[i], now) > 0) {
            s_lockouts[kept++] = s_lockouts[i];
        }
    }

    s_numLockouts = kept;
}

bool SameEntry(const Entry& a, const Entry& b) {
    return a.type == b.type && a.spellId == b.spellId && a.auraSlot == b.auraSlot;
}

bool SameTimes(const Entry& a, const Entry& b) {
    return a.timed == b.timed && a.startMs == b.startMs && a.durationMs == b.durationMs && a.displayType == b.displayType;
}

// Builds the list again and tells Lua what changed.
void Rebuild(CGUnit_C* player) {
    uint32_t now = OsGetAsyncTimeMs();
    Entry entries[kMaxEntries];
    uint32_t count = 0;

    DropExpiredLockouts(now);

    for (uint32_t slot = 0; player && slot < player->GetAuraCount(); slot++) {
        AuraData* aura = player->GetAura(slot);
        SpellRec spell;

        if (!aura || !aura->m_spellId || !(aura->m_flags & 0x7) || !g_spellDB.GetRecord(aura->m_spellId, &spell)) {
            continue;
        }

        // One entry for an aura: the most important control among the effects that took hold.
        Type type = NumTypes;
        int32_t mechanic = 0;

        for (uint32_t i = 0; i < 3; i++) {
            Type effectType = (aura->m_flags & (1 << i)) ? AuraType(spell.m_effectAura[i]) : NumTypes;

            if (effectType < type) {
                type = effectType;
                mechanic = spell.m_effectMechanic[i] ? spell.m_effectMechanic[i] : spell.m_mechanic;
            }
        }

        if (type == NumTypes) {
            continue;
        }

        Entry entry;
        entry.type = type;
        entry.spellId = aura->m_spellId;
        entry.text = MechanicText(mechanic);

        if (!entry.text) {
            entry.text = s_types[type].text;
        }

        entry.timed = (aura->m_flags & 0x20) && aura->m_duration > 0;
        entry.durationMs = entry.timed ? aura->m_duration : 0;
        entry.startMs = entry.timed ? static_cast<uint32_t>(aura->m_endTime) - entry.durationMs : 0;
        entry.lockoutSchool = 0;
        entry.displayType = DisplayType(type);
        entry.auraSlot = slot;

        if (entry.displayType) {
            Insert(entries, count, entry, now);
        }
    }

    for (uint32_t i = 0; player && i < s_numLockouts; i++) {
        s_lockouts[i].displayType = DisplayType(SchoolInterrupt);

        if (s_lockouts[i].displayType) {
            Insert(entries, count, s_lockouts[i], now);
        }
    }

    bool changed = count != s_numEntries;
    bool added[kMaxEntries];

    for (uint32_t i = 0; i < count; i++) {
        added[i] = true;

        for (uint32_t j = 0; j < s_numEntries; j++) {
            if (SameEntry(entries[i], s_entries[j])) {
                added[i] = false;
                changed = changed || i != j || !SameTimes(entries[i], s_entries[j]);
                break;
            }
        }

        changed = changed || added[i];
    }

    memcpy(s_entries, entries, sizeof(entries[0]) * count);
    s_numEntries = count;

    for (uint32_t i = 0; i < count; i++) {
        if (added[i]) {
            FrameScript_SignalEvent(SCRIPT_EVENT_LOSS_OF_CONTROL_ADDED, "%s%d", "player", i + 1);
        }
    }

    if (changed) {
        FrameScript_SignalEvent(SCRIPT_EVENT_LOSS_OF_CONTROL_UPDATE, "%s", "player");
    }
}

// The list as it is now: lockouts that ran out since the last change are gone.
uint32_t CurrentCount() {
    uint32_t now = OsGetAsyncTimeMs();

    for (uint32_t i = 0; i < s_numEntries; i++) {
        if (s_entries[i].auraSlot < 0 && RemainingMs(s_entries[i], now) <= 0) {
            Rebuild(ClntObjMgrGetActivePlayerObj());
            break;
        }
    }

    return s_numEntries;
}

// Whether the control keeps the player from using the spell.
bool Blocks(const Entry& entry, CGUnit_C* player, const SpellRec& spell) {
    bool silences = spell.m_preventionType == 1 && !Spell_C_CancelsSilence(player, &spell, nullptr);
    bool pacifies = spell.m_preventionType == 2 && !Spell_C_CancelsPacify(player, &spell, nullptr);
    bool anyControl = (spell.m_attributesExG & 0x100000) != 0;

    switch (entry.type) {
        case Possess:
        case Charm:
            return !Spell_C_CancelsCharm(player, &spell, nullptr);
        case Confuse:
            return !(spell.m_attributesExE & 0x40000) && !anyControl && !Spell_C_CancelsConfuse(player, &spell, nullptr);
        case Fear:
            return !(spell.m_attributesExE & 0x20000) && !anyControl && !Spell_C_CancelsFear(player, &spell, nullptr);
        case Stun:
            return !(spell.m_attributesExE & 0x8) && !anyControl && !Spell_C_CancelsStun(player, &spell, nullptr);
        case PacifySilence:
            return silences || pacifies;
        case Silence:
            return silences;
        case SchoolInterrupt:
            return spell.m_preventionType == 1 && (static_cast<uint32_t>(spell.m_schoolMask) & entry.lockoutSchool);
        case Pacify:
            return pacifies;
        case Disarm:
            // A spell that needs a weapon in hand.
            return spell.m_equippedItemClass == 2;
        default:
            return false;
    }
}

// The loss-of-control cooldown of a spell: the timed control that blocks it for longest.
int32_t PushSpellCooldown(lua_State* L, int32_t spellId) {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    SpellRec spell;

    if (!player || spellId <= 0 || !CurrentCount() || !g_spellDB.GetRecord(spellId, &spell)) {
        return 0;
    }

    uint32_t now = OsGetAsyncTimeMs();
    const Entry* best = nullptr;

    for (uint32_t i = 0; i < s_numEntries; i++) {
        const Entry& entry = s_entries[i];

        if (entry.timed && RemainingMs(entry, now) > 0 && (!best || RemainingMs(entry, now) > RemainingMs(*best, now)) && Blocks(entry, player, spell)) {
            best = &entry;
        }
    }

    if (!best) {
        return 0;
    }

    lua_pushnumber(L, best->startMs * 0.001);
    lua_pushnumber(L, best->durationMs * 0.001);
    return 2;
}

// CenturionLossOfControl_GetCount(): C_LossOfControl.GetActiveLossOfControlDataCount.
int32_t Script_GetCount(lua_State* L) {
    lua_pushnumber(L, CurrentCount());
    return 1;
}

// CenturionLossOfControl_GetData(index) -> locType, spellID, textKey, iconTexture, startTime,
// timeRemaining, duration, lockoutSchool, priority, displayType, auraInstanceID, or nothing.
// textKey is the end of a LOSS_OF_CONTROL_DISPLAY_ string. The three times are nil for a control
// with no end. The Lua side makes C_LossOfControl.GetActiveLossOfControlData's table of it.
int32_t Script_GetData(lua_State* L) {
    uint32_t index = lua_isnumber(L, 1) ? static_cast<uint32_t>(lua_tonumber(L, 1)) : 0;

    if (!index || index > CurrentCount()) {
        return 0;
    }

    const Entry& entry = s_entries[index - 1];
    SpellRec spell;
    const char* icon = nullptr;

    if (g_spellDB.GetRecord(entry.spellId, &spell)) {
        SpellIconRec* iconRec = g_spellIconDB.GetRecord(spell.m_spellIconID);
        icon = iconRec ? iconRec->m_textureFilename : nullptr;
    }

    lua_pushstring(L, s_types[entry.type].name);
    lua_pushnumber(L, entry.spellId);
    lua_pushstring(L, entry.text);

    if (icon) {
        lua_pushstring(L, icon);
    } else {
        lua_pushnil(L);
    }

    if (entry.timed) {
        int32_t remaining = RemainingMs(entry, OsGetAsyncTimeMs());
        lua_pushnumber(L, entry.startMs * 0.001);
        lua_pushnumber(L, (remaining > 0 ? remaining : 0) * 0.001);
        lua_pushnumber(L, entry.durationMs * 0.001);
    } else {
        lua_pushnil(L);
        lua_pushnil(L);
        lua_pushnil(L);
    }

    lua_pushnumber(L, entry.lockoutSchool);
    lua_pushnumber(L, s_types[entry.type].priority);
    lua_pushnumber(L, entry.displayType);

    if (entry.auraSlot >= 0) {
        lua_pushnumber(L, entry.auraSlot + 1);
    } else {
        lua_pushnil(L);
    }

    return 11;
}

// CenturionLossOfControl_GetSpellCooldown(spellID) -> startTime, duration, or nothing.
int32_t Script_GetSpellCooldown(lua_State* L) {
    return PushSpellCooldown(L, lua_isnumber(L, 1) ? static_cast<int32_t>(lua_tonumber(L, 1)) : 0);
}

// CenturionLossOfControl_GetActionCooldown(action) -> startTime, duration, or nothing.
int32_t Script_GetActionCooldown(lua_State* L) {
    int32_t action = lua_isnumber(L, 1) ? static_cast<int32_t>(lua_tonumber(L, 1)) : 0;

    if (action < 1) {
        return 0;
    }

    int32_t petSpell;
    int32_t spellId = CGActionBar::GetSpell(action - 1, petSpell);
    return petSpell ? 0 : PushSpellCooldown(L, spellId);
}

// CenturionLossOfControl_Refresh(): forgets what Lua was told and sends it again (the frames were
// just built, or a display CVar changed).
int32_t Script_Refresh(lua_State* L) {
    s_numEntries = 0;
    Rebuild(ClntObjMgrGetActivePlayerObj());
    return 0;
}
}

void RegisterScriptFunctions() {
    s_numEntries = 0;
    FrameScript_RegisterFunction("CenturionLossOfControl_GetCount", &Script_GetCount);
    FrameScript_RegisterFunction("CenturionLossOfControl_GetData", &Script_GetData);
    FrameScript_RegisterFunction("CenturionLossOfControl_GetSpellCooldown", &Script_GetSpellCooldown);
    FrameScript_RegisterFunction("CenturionLossOfControl_GetActionCooldown", &Script_GetActionCooldown);
    FrameScript_RegisterFunction("CenturionLossOfControl_Refresh", &Script_Refresh);
}

void UnregisterScriptFunctions() {
    s_numEntries = 0;
    FrameScript_UnregisterFunction("CenturionLossOfControl_GetCount");
    FrameScript_UnregisterFunction("CenturionLossOfControl_GetData");
    FrameScript_UnregisterFunction("CenturionLossOfControl_GetSpellCooldown");
    FrameScript_UnregisterFunction("CenturionLossOfControl_GetActionCooldown");
    FrameScript_UnregisterFunction("CenturionLossOfControl_Refresh");
}

void OnPlayerAurasChanged(CGUnit_C* player) {
    Rebuild(player);
}

void OnInterrupt(const WOWGUID& target, int32_t spellId, int32_t interruptedSpellId) {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    SpellRec spell;
    SpellRec interrupted;

    if (!player || !(target == ClntObjMgrGetActivePlayer()) || !g_spellDB.GetRecord(spellId, &spell) || !g_spellDB.GetRecord(interruptedSpellId, &interrupted)) {
        return;
    }

    // The server locks the school of the cast it stopped for the interrupt's own duration.
    SpellDurationRec* duration = g_spellDurationDB.GetRecord(spell.m_durationIndex);

    if (!duration || duration->m_duration <= 0 || !interrupted.m_schoolMask || interrupted.m_preventionType != 1) {
        return;
    }

    uint32_t now = OsGetAsyncTimeMs();
    DropExpiredLockouts(now);

    Entry entry;
    entry.type = SchoolInterrupt;
    entry.spellId = spellId;
    entry.text = s_types[SchoolInterrupt].text;
    entry.timed = true;
    entry.startMs = now;
    entry.durationMs = duration->m_duration;
    entry.lockoutSchool = interrupted.m_schoolMask;
    entry.displayType = 2;
    entry.auraSlot = -1;

    // A second interrupt by the same spell takes the first one's place.
    uint32_t at = s_numLockouts < kMaxLockouts ? s_numLockouts : 0;

    for (uint32_t i = 0; i < s_numLockouts; i++) {
        if (s_lockouts[i].spellId == spellId) {
            at = i;
            break;
        }
    }

    s_lockouts[at] = entry;

    if (at == s_numLockouts) {
        s_numLockouts++;
    }

    // Forget the old one first, so Lua hears of this one as new.
    for (uint32_t i = 0; i < s_numEntries; i++) {
        if (s_entries[i].auraSlot < 0 && s_entries[i].spellId == spellId) {
            s_entries[i].spellId = 0;
        }
    }

    Rebuild(player);
}
}
