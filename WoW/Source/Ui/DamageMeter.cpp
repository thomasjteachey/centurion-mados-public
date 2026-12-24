#include "WoW/Source/Ui/DamageMeter.h"
#include "WoW/Source/Ui/DamageMeterCore.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/Event/Event.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Os/TimeManager.h"
#include "WoW/Source/DB/DBClient/CreatureStats_C.h"
#include "WoW/Source/DB/DBClient/DBCacheInstances.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/ChrClassesRec.h"
#include "WoW/Source/DB/Rec/MapRec.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/Game/GameClient/NameCache.h"
#include "WoW/Source/Object/ObjectClient/AuraData.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/ObjectClient/UnitCombatLog_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/GameUI.h"
#include "WoW/Source/Ui/InstanceEncounter_C.h"
#include "WoW/Source/Ui/PartyFrame.h"
#include "WoW/Source/Ui/RaidInfo.h"
#include "WoW/Source/Ui/Types.h"

#include <unordered_map>

namespace DamageMeter {
namespace {
// Indices into the client's combat log event names (UnitCombatLog_C.cpp s_combatLogEventNames).
enum LogEvent : int32_t {
    LogEnvironmentalDamage = 0,
    LogSwingDamage = 1,
    LogSwingMissed = 2,
    LogRangeDamage = 3,
    LogRangeMissed = 4,
    LogSpellMissed = 8,
    LogSpellDamage = 9,
    LogSpellHeal = 10,
    LogSpellInterrupt = 17,
    LogAuraApplied = 21,
    LogAuraRemoved = 24,
    LogAuraRefresh = 25,
    LogSpellDispel = 26,
    LogSpellStolen = 27,
    LogPeriodicMissed = 33,
    LogPeriodicDamage = 34,
    LogPeriodicHeal = 35,
    LogDamageShield = 40,
    LogDamageShieldMissed = 41,
    LogDamageSplit = 42,
    LogUnitDied = 44,
    LogUnitDestroyed = 45,
    LogBuildingDamage = 47,
    LogUnitDissipates = 49,
};

constexpr int32_t kMissAbsorb = 10;          // g_spellMissStrings: "ABSORB"
constexpr int32_t kAutoAttackSpell = 6603;   // what a white melee hit is listed as
constexpr int32_t kAuraSchoolAbsorb = 69;
constexpr int32_t kAuraManaShield = 97;
constexpr uint32_t kUnitFlagInCombat = 0x80000;
constexpr uint32_t kCreatureTypeFlagBoss = 0x4;
constexpr uint32_t kPollMs = 200;

const char* const kEnvironmentalTypes[6] = { "FATIGUE", "DROWNING", "FALLING", "LAVA", "SLIME", "FIRE" };
const char* const kClassifications[6] = { "normal", "elite", "rareelite", "worldboss", "rare", "trivial" };

Meter s_meter;
ShieldTracker s_shields;
// Pets seen with their owner: a pet that has left view is still its owner's.
std::unordered_map<uint64_t, uint64_t> s_owners;
std::unordered_map<int32_t, bool> s_absorbSpells;
bool s_pollRegistered;
uint32_t s_lastPoll;
uint64_t s_lastPlayer;
bool s_inWorld;
int32_t s_lastMap = -1;
int32_t s_lastInstanceMap = -1;
uint32_t s_worldVisits;
bool s_encounterNamed;

double Now() {
    static uint32_t last = OsGetAsyncTimeMs();
    static double seconds = 0.0;
    const uint32_t ms = OsGetAsyncTimeMs();
    seconds += static_cast<uint32_t>(ms - last) / 1000.0;
    last = ms;
    return seconds;
}

bool IsPlayerGuid(uint64_t guid) {
    const uint32_t high = static_cast<uint32_t>(guid >> 32);
    return !(high & 0xF0000000) && ((high & 0xF07FFFFF) | static_cast<uint32_t>(guid));
}

// A creature's or vehicle's guid carries its entry; a pet's carries its pet number instead.
uint32_t CreatureIdFromGuid(uint64_t guid) {
    const uint32_t type = static_cast<uint32_t>(guid >> 32) & 0xF0F00000;
    if (type == 0xF0300000 || type == 0xF0500000) {
        return static_cast<uint32_t>(guid >> 24) & 0xFFFFFF;
    }
    return 0;
}

CGUnit_C* UnitPtr(uint64_t guid) {
    return static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(WOWGUID{ guid }, TYPEMASK_UNIT, __FILE__, __LINE__));
}

uint8_t FactionOfRace(uint32_t race) {
    switch (race) {
        case 1: case 3: case 4: case 7: case 11:
            return 1;
        case 2: case 5: case 6: case 8: case 10:
            return 2;
        default:
            return 0;
    }
}

void FillPlayer(Unit& unit, uint64_t guid, CGUnit_C* object) {
    unit.guid = guid;
    unit.creatureId = 0;
    unit.isLocalPlayer = guid == ClntObjMgrGetActivePlayer().m_guid;

    if (object) {
        unit.classId = object->m_unit->m_unitFieldBytes0[1];
        unit.faction = FactionOfRace(object->m_unit->m_unitFieldBytes0[0]);
        if (unit.name.empty()) {
            const char* name = object->GetObjectName();
            if (name) {
                unit.name = name;
            }
        }
        return;
    }

    WOWGUID none = WOWGUID();
    NameCache* record = g_nameDBCache.GetRecord(guid, none, nullptr, nullptr, false);
    if (record) {
        unit.classId = static_cast<uint8_t>(record->m_class);
        unit.faction = FactionOfRace(record->m_race);
        if (unit.name.empty()) {
            unit.name = record->m_name;
        }
    }
}

// One side of a log entry as the meter counts it: a pet, guardian or totem of a player becomes
// that player, with the pet kept as the unit that acted.
Unit Resolve(const WOWGUID& guid, const char* name, uint32_t flags) {
    Unit unit;
    if (!guid.m_guid) {
        return unit;
    }
    unit.guid = guid.m_guid;
    unit.flags = flags;
    if (name) {
        unit.name = name;
    }

    CGUnit_C* object = UnitPtr(guid.m_guid);

    if (IsPlayerGuid(guid.m_guid)) {
        FillPlayer(unit, guid.m_guid, object);
        return unit;
    }

    unit.creatureId = object ? object->m_obj->m_entryID : CreatureIdFromGuid(guid.m_guid);

    uint32_t rank = 0;
    uint32_t typeFlags = 0;
    if (object) {
        rank = object->GetCreatureClassification();
        typeFlags = object->m_creatureCacheEntry ? object->m_creatureCacheEntry->m_typeFlags : 0;
    } else if (unit.creatureId) {
        WOWGUID none = WOWGUID();
        CreatureStats_C* creature = g_creatureDBCache.GetRecord(static_cast<int32_t>(unit.creatureId), none, nullptr, nullptr, false);
        if (creature) {
            rank = creature->m_rank;
            typeFlags = creature->m_typeFlags;
        }
    }
    unit.classification = rank <= 5 ? static_cast<uint8_t>(rank) : 0;
    unit.isBoss = (flags & FlagHostile) && (rank == 3 || (typeFlags & kCreatureTypeFlagBoss));

    uint64_t owner = 0;
    if (object) {
        owner = object->GetCharmerOrCreatorGuid()->m_guid;
        if (owner && !IsPlayerGuid(owner)) {
            // a guardian of a pet, a totem's own summon
            CGUnit_C* ownerUnit = UnitPtr(owner);
            owner = ownerUnit ? ownerUnit->GetCharmerOrCreatorGuid()->m_guid : 0;
        }
        if (owner && IsPlayerGuid(owner)) {
            if (s_owners.size() > 4096) {
                s_owners.clear();
            }
            s_owners[guid.m_guid] = owner;
        } else {
            owner = 0;
        }
    } else if (flags & (FlagTypePet | FlagTypeGuardian)) {
        auto known = s_owners.find(guid.m_guid);
        if (known != s_owners.end()) {
            owner = known->second;
        }
    }

    if (!owner) {
        return unit;
    }

    Unit credited;
    credited.flags = flags;
    FillPlayer(credited, owner, UnitPtr(owner));
    credited.petGuid = unit.guid;
    credited.petCreatureId = unit.creatureId;
    credited.petName = unit.name;
    return credited;
}

bool IsAbsorbSpell(int32_t spellId) {
    auto known = s_absorbSpells.find(spellId);
    if (known != s_absorbSpells.end()) {
        return known->second;
    }
    bool absorb = false;
    SpellRec spell;
    if (g_spellDB.GetRecord(spellId, &spell)) {
        for (int32_t i = 0; i < 3; i++) {
            if (spell.m_effectAura[i] == kAuraSchoolAbsorb || spell.m_effectAura[i] == kAuraManaShield) {
                absorb = true;
            }
        }
    }
    s_absorbSpells[spellId] = absorb;
    return absorb;
}

// Part of a hit on dest went into a shield: credit whoever put the shield there.
void CreditAbsorb(const WOWGUID& destGuid, const Unit& dest, int64_t amount, double now) {
    if (amount <= 0 || !destGuid.m_guid) {
        return;
    }
    Unit caster;
    int32_t spellId = 0;
    if (!s_shields.Credit(destGuid.m_guid, now, caster, spellId)) {
        // A shield from before this unit came into view: its aura is still readable.
        CGUnit_C* unit = UnitPtr(destGuid.m_guid);
        if (!unit) {
            return;
        }
        const uint32_t count = unit->GetAuraCount();
        bool found = false;
        for (uint32_t i = 0; i < count && !found; i++) {
            AuraData* aura = unit->GetAura(i);
            if (aura && aura->m_spellId && aura->m_creator.m_guid && IsAbsorbSpell(aura->m_spellId)) {
                caster = Resolve(aura->m_creator, nullptr, GetCombatLogFlags(aura->m_creator));
                spellId = aura->m_spellId;
                found = true;
            }
        }
        if (!found) {
            return;
        }
    }

    Event event;
    event.kind = Kind::Absorb;
    event.time = now;
    event.source = caster;
    event.dest = dest;
    event.spellId = spellId;
    event.amount = amount;
    s_meter.OnEvent(event);
}

void Flush() {
    const Changes changes = s_meter.TakeChanges();
    if (changes.reset) {
        FrameScript_SignalEvent(SCRIPT_EVENT_DAMAGE_METER_RESET, nullptr);
    }
    for (int32_t type = 0; type < NumTypes; type++) {
        if (changes.types & (1u << type)) {
            // 0 is for the windows on Overall, the id for those on that session.
            FrameScript_SignalEvent(SCRIPT_EVENT_DAMAGE_METER_COMBAT_SESSION_UPDATED, "%d%d", type, 0);
            if (changes.sessionId) {
                FrameScript_SignalEvent(SCRIPT_EVENT_DAMAGE_METER_COMBAT_SESSION_UPDATED, "%d%d", type, changes.sessionId);
            }
        }
    }
    if (changes.currentChanged) {
        FrameScript_SignalEvent(SCRIPT_EVENT_DAMAGE_METER_CURRENT_SESSION_UPDATED, nullptr);
    }
}

void ResetAll() {
    s_meter.Reset();
    s_shields.Clear();
}

bool InCombat(const WOWGUID& guid) {
    CGUnit_C* unit = guid.m_guid ? UnitPtr(guid.m_guid) : nullptr;
    return unit && (unit->m_unit->m_unitFieldFlags & kUnitFlagInCombat);
}

// The player, a pet or any group member in view is flagged in combat.
bool GroupInCombat(CGPlayer_C* player) {
    if (player->m_unit->m_unitFieldFlags & kUnitFlagInCombat) {
        return true;
    }
    if (InCombat(player->m_unit->m_unitFieldSummon) || InCombat(player->m_unit->m_unitFieldCharm)) {
        return true;
    }
    for (const WOWGUID& member : CGPartyInfo::m_members) {
        if (InCombat(member)) {
            return true;
        }
    }
    for (CGRaidMember* member : CGRaidInfo::m_members) {
        if (member && InCombat(member->m_guid)) {
            return true;
        }
    }
    return false;
}

// The player is in a world they were not in at the last look.
void EnterWorld(int32_t mapId, double now) {
    s_worldVisits++;
    MapRec* map = g_mapDB.GetRecord(mapId);
    const int32_t instanceType = map ? map->m_instanceType : 0;
    // A battleground, an arena, or a Violet Hold run (a battleground map on Centurion).
    const bool match = instanceType == 3 || instanceType == 4;

    if (instanceType != 0) {
        // The client is not told instance ids, so "a new instance" is an instanced map other than
        // the last one, or any match. Walking back into the same dungeon keeps the numbers.
        const bool fresh = match || mapId != s_lastInstanceMap;
        s_lastInstanceMap = mapId;
        const CVar* reset = CVar::Lookup("damageMeterResetOnNewInstance");
        if (fresh && reset && reset->m_intValue) {
            ResetAll();
        }
    }

    s_meter.SetMatch(match ? s_worldVisits : 0, match && map->m_mapName ? map->m_mapName : "", match, now);
}

// A boss in the encounter frames names the fight.
void NoteEncounterBoss(double now) {
    const uint32_t slots = CGInstanceEncounter_C::GetNumBossSlots();
    bool any = false;
    for (uint32_t i = 0; i < slots; i++) {
        const WOWGUID boss = CGInstanceEncounter_C::GetBoss(i);
        if (!boss.m_guid) {
            continue;
        }
        any = true;
        if (s_encounterNamed) {
            break;
        }
        CGUnit_C* unit = UnitPtr(boss.m_guid);
        const char* name = unit ? unit->GetObjectName() : nullptr;
        if (name && *name) {
            s_meter.NoteBoss(name, now);
            s_encounterNamed = true;
            break;
        }
    }
    if (!any) {
        s_encounterNamed = false;
    }
}

int32_t Poll(const void*, void*) {
    const uint32_t ms = OsGetAsyncTimeMs();
    if (ms - s_lastPoll < kPollMs) {
        return 1;
    }
    s_lastPoll = ms;
    const double now = Now();

    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    if (!player) {
        // a loading screen
        if (s_inWorld) {
            s_inWorld = false;
            s_meter.SetGroupInCombat(false, now);
        }
        s_meter.Tick(now);
        return 1;
    }

    const uint64_t guid = player->m_obj->m_guid.m_guid;
    if (guid != s_lastPlayer) {
        // another character: nothing of the last one's is theirs
        s_lastPlayer = guid;
        s_meter = Meter();
        s_shields.Clear();
        s_owners.clear();
        s_lastInstanceMap = -1;
        s_lastMap = -1;
        s_inWorld = false;
    }

    const int32_t mapId = CGGameUI::m_iCurrentMapID;
    if (!s_inWorld || mapId != s_lastMap) {
        s_inWorld = true;
        s_lastMap = mapId;
        EnterWorld(mapId, now);
    }

    s_meter.SetGroupInCombat(GroupInCombat(player), now);
    NoteEncounterBoss(now);
    s_meter.Tick(now);
    Flush();
    return 1;
}

// ---- Lua ------------------------------------------------------------------------------------

const char* ClassFile(uint8_t classId) {
    if (!classId) {
        return "";
    }
    ChrClassesRec* record = g_chrClassesDB.GetRecord(classId);
    return record && record->m_filename ? record->m_filename : "";
}

const char* Classification(uint8_t classification) {
    return kClassifications[classification <= 5 ? classification : 0];
}

void SetString(lua_State* L, const char* key, const std::string& value) {
    lua_pushstring(L, value.c_str());
    lua_setfield(L, -2, key);
}

void SetNumber(lua_State* L, const char* key, double value) {
    lua_pushnumber(L, value);
    lua_setfield(L, -2, key);
}

void SetBool(lua_State* L, const char* key, bool value) {
    lua_pushboolean(L, value);
    lua_setfield(L, -2, key);
}

void PushSession(lua_State* L, const CombatSession& session) {
    lua_createtable(L, 0, 4);
    lua_createtable(L, static_cast<int>(session.sources.size()), 0);
    int index = 1;
    for (const CombatSource& source : session.sources) {
        lua_createtable(L, 0, 13);
        if (source.guid) {
            char text[20];
            lua_pushstring(L, GUIDToHexString(WOWGUID{ source.guid }, text));
            lua_setfield(L, -2, "sourceGUID");
        }
        if (source.creatureId) {
            SetNumber(L, "sourceCreatureID", source.creatureId);
        }
        SetString(L, "name", source.name);
        SetString(L, "classFilename", ClassFile(source.classId));
        // 3.3.5 has no specializations: the Lua shows the class icon.
        SetNumber(L, "specIconID", 0);
        SetNumber(L, "totalAmount", source.totalAmount);
        SetNumber(L, "amountPerSecond", source.amountPerSecond);
        SetBool(L, "isLocalPlayer", source.isLocalPlayer);
        SetNumber(L, "deathRecapID", source.deathRecapId);
        SetNumber(L, "deathTimeSeconds", source.deathTimeSeconds);
        SetString(L, "classification", Classification(source.classification));
        SetNumber(L, "sourceDisplayType", source.displayType);
        if (source.faction) {
            SetString(L, "factionGroup", source.faction == 1 ? "Alliance" : "Horde");
        }
        lua_rawseti(L, -2, index++);
    }
    lua_setfield(L, -2, "combatSources");
    SetNumber(L, "maxAmount", session.maxAmount);
    SetNumber(L, "totalAmount", session.totalAmount);
    if (session.hasDuration) {
        SetNumber(L, "durationSeconds", session.durationSeconds);
    }
}

void PushSessionSource(lua_State* L, const CombatSessionSource& source) {
    lua_createtable(L, 0, 3);
    lua_createtable(L, static_cast<int>(source.spells.size()), 0);
    int index = 1;
    for (const CombatSpell& spell : source.spells) {
        lua_createtable(L, 0, 8);
        SetNumber(L, "spellID", spell.spellId);
        SetNumber(L, "totalAmount", spell.totalAmount);
        SetNumber(L, "amountPerSecond", spell.amountPerSecond);
        SetString(L, "creatureName", spell.creatureName);
        SetNumber(L, "overkillAmount", spell.overkillAmount);
        // The 3.3.5 server says nothing about what could have been avoided.
        SetBool(L, "isAvoidable", false);
        SetBool(L, "isDeadly", spell.overkillAmount > 0);
        lua_createtable(L, 0, 7);
        SetString(L, "unitName", spell.unitName);
        SetString(L, "unitClassFilename", ClassFile(spell.unitClassId));
        SetString(L, "classification", Classification(spell.unitClassification));
        SetBool(L, "isPet", spell.isPet);
        SetBool(L, "isMob", spell.isMob);
        SetNumber(L, "amount", spell.totalAmount);
        SetNumber(L, "specIconID", 0);
        lua_setfield(L, -2, "combatSpellDetails");
        lua_rawseti(L, -2, index++);
    }
    lua_setfield(L, -2, "combatSpells");
    SetNumber(L, "maxAmount", source.maxAmount);
    SetNumber(L, "totalAmount", source.totalAmount);
}

int32_t IntArg(lua_State* L, int index, const char* usage) {
    if (!lua_isnumber(L, index)) {
        luaL_error(L, "Usage: %s", usage);
    }
    return static_cast<int32_t>(lua_tonumber(L, index));
}

// The (sourceGUID, sourceCreatureID) pair a source row is asked for by.
void SourceArgs(lua_State* L, int index, uint64_t& guid, uint32_t& creatureId) {
    guid = 0;
    creatureId = 0;
    if (lua_type(L, index) == LUA_TSTRING) {
        guid = StringToGuid(lua_tostring(L, index)).m_guid;
    }
    if (lua_isnumber(L, index + 1)) {
        creatureId = static_cast<uint32_t>(lua_tonumber(L, index + 1));
    }
}

// C_DamageMeter.GetAvailableCombatSessions() -> { { sessionID, name, durationSeconds }, ... }
int32_t Script_GetAvailableCombatSessions(lua_State* L) {
    const std::vector<AvailableSession> sessions = s_meter.GetAvailableSessions(Now());
    lua_createtable(L, static_cast<int>(sessions.size()), 0);
    int index = 1;
    for (const AvailableSession& session : sessions) {
        lua_createtable(L, 0, 3);
        SetNumber(L, "sessionID", session.sessionId);
        SetString(L, "name", session.name);
        SetNumber(L, "durationSeconds", session.durationSeconds);
        lua_rawseti(L, -2, index++);
    }
    return 1;
}

// C_DamageMeter.GetCombatSessionFromID(sessionID, type) -> session
int32_t Script_GetCombatSessionFromID(lua_State* L) {
    const char* usage = "C_DamageMeter.GetCombatSessionFromID(sessionID, type)";
    const int32_t sessionId = IntArg(L, 1, usage);
    const int32_t type = IntArg(L, 2, usage);
    CombatSession session;
    s_meter.GetSessionFromId(sessionId, type, Now(), session);
    PushSession(L, session);
    return 1;
}

// C_DamageMeter.GetCombatSessionFromType(sessionType, type) -> session
int32_t Script_GetCombatSessionFromType(lua_State* L) {
    const char* usage = "C_DamageMeter.GetCombatSessionFromType(sessionType, type)";
    const int32_t sessionType = IntArg(L, 1, usage);
    const int32_t type = IntArg(L, 2, usage);
    CombatSession session;
    s_meter.GetSessionFromType(sessionType, type, Now(), session);
    PushSession(L, session);
    return 1;
}

// C_DamageMeter.GetCombatSessionSourceFromID(sessionID, type, sourceGUID, sourceCreatureID) -> sessionSource
int32_t Script_GetCombatSessionSourceFromID(lua_State* L) {
    const char* usage = "C_DamageMeter.GetCombatSessionSourceFromID(sessionID, type, sourceGUID, sourceCreatureID)";
    const int32_t sessionId = IntArg(L, 1, usage);
    const int32_t type = IntArg(L, 2, usage);
    uint64_t guid;
    uint32_t creatureId;
    SourceArgs(L, 3, guid, creatureId);
    CombatSessionSource source;
    s_meter.GetSourceFromId(sessionId, type, guid, creatureId, Now(), source);
    PushSessionSource(L, source);
    return 1;
}

// C_DamageMeter.GetCombatSessionSourceFromType(sessionType, type, sourceGUID, sourceCreatureID) -> sessionSource
int32_t Script_GetCombatSessionSourceFromType(lua_State* L) {
    const char* usage = "C_DamageMeter.GetCombatSessionSourceFromType(sessionType, type, sourceGUID, sourceCreatureID)";
    const int32_t sessionType = IntArg(L, 1, usage);
    const int32_t type = IntArg(L, 2, usage);
    uint64_t guid;
    uint32_t creatureId;
    SourceArgs(L, 3, guid, creatureId);
    CombatSessionSource source;
    s_meter.GetSourceFromType(sessionType, type, guid, creatureId, Now(), source);
    PushSessionSource(L, source);
    return 1;
}

// C_DamageMeter.GetSessionDurationSeconds(sessionType) -> seconds | nil
int32_t Script_GetSessionDurationSeconds(lua_State* L) {
    const int32_t sessionType = IntArg(L, 1, "C_DamageMeter.GetSessionDurationSeconds(sessionType)");
    double seconds = 0.0;
    if (s_meter.GetSessionDuration(sessionType, Now(), seconds)) {
        lua_pushnumber(L, seconds);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

// C_DamageMeter.IsDamageMeterAvailable() -> isAvailable, failureReason
int32_t Script_IsDamageMeterAvailable(lua_State* L) {
    lua_pushboolean(L, 1);
    lua_pushstring(L, "");
    return 2;
}

// C_DamageMeter.ResetAllCombatSessions()
int32_t Script_ResetAllCombatSessions(lua_State*) {
    ResetAll();
    Flush();
    return 0;
}

const char* RecapLine(DamageLine line) {
    switch (line) {
        case DamageLine::Swing:
            return "SWING_DAMAGE";
        case DamageLine::Range:
            return "RANGE_DAMAGE";
        case DamageLine::Environmental:
            return "ENVIRONMENTAL_DAMAGE";
        default:
            return "SPELL_DAMAGE";
    }
}

// C_DeathRecap.GetRecapEvents(recapID) -> the hits before that death, the killing blow first
int32_t Script_GetRecapEvents(lua_State* L) {
    const Recap* recap = lua_isnumber(L, 1) ? s_meter.GetRecap(static_cast<int32_t>(lua_tonumber(L, 1))) : nullptr;
    lua_createtable(L, recap ? static_cast<int>(recap->events.size()) : 0, 0);
    if (!recap) {
        return 1;
    }
    int index = 1;
    for (const RecapEvent& hit : recap->events) {
        lua_createtable(L, 0, 12);
        SetNumber(L, "timestamp", hit.timestamp);
        SetString(L, "event", RecapLine(hit.line));
        if (hit.line != DamageLine::Swing && hit.line != DamageLine::Environmental) {
            SetNumber(L, "spellId", hit.spellId);
            SpellRec spell;
            if (g_spellDB.GetRecord(hit.spellId, &spell) && spell.m_name) {
                SetString(L, "spellName", spell.m_name);
            }
        }
        if (hit.line == DamageLine::Environmental) {
            SetString(L, "environmentalType", hit.environmentalType);
        }
        if (!hit.sourceName.empty()) {
            SetString(L, "sourceName", hit.sourceName);
        }
        SetNumber(L, "amount", static_cast<double>(hit.amount));
        SetNumber(L, "overkill", static_cast<double>(hit.overkill));
        SetNumber(L, "absorbed", static_cast<double>(hit.absorbed));
        SetNumber(L, "resisted", static_cast<double>(hit.resisted));
        SetNumber(L, "blocked", static_cast<double>(hit.blocked));
        SetNumber(L, "school", hit.school);
        SetNumber(L, "currentHP", static_cast<double>(hit.currentHealth));
        lua_rawseti(L, -2, index++);
    }
    return 1;
}

// C_DeathRecap.GetRecapMaxHealth(recapID) -> maxHealth
int32_t Script_GetRecapMaxHealth(lua_State* L) {
    const Recap* recap = lua_isnumber(L, 1) ? s_meter.GetRecap(static_cast<int32_t>(lua_tonumber(L, 1))) : nullptr;
    lua_pushnumber(L, recap ? static_cast<double>(recap->maxHealth) : 0.0);
    return 1;
}

// C_DeathRecap.HasRecapEvents(recapID) -> hasEvents
int32_t Script_HasRecapEvents(lua_State* L) {
    const Recap* recap = lua_isnumber(L, 1) ? s_meter.GetRecap(static_cast<int32_t>(lua_tonumber(L, 1))) : nullptr;
    lua_pushboolean(L, recap && !recap->events.empty());
    return 1;
}

struct TableFunction {
    const char* m_name;
    lua_CFunction m_method;
};

const TableFunction s_damageMeterFunctions[] = {
    { "GetAvailableCombatSessions", &Script_GetAvailableCombatSessions },
    { "GetCombatSessionFromID", &Script_GetCombatSessionFromID },
    { "GetCombatSessionFromType", &Script_GetCombatSessionFromType },
    { "GetCombatSessionSourceFromID", &Script_GetCombatSessionSourceFromID },
    { "GetCombatSessionSourceFromType", &Script_GetCombatSessionSourceFromType },
    { "GetSessionDurationSeconds", &Script_GetSessionDurationSeconds },
    { "IsDamageMeterAvailable", &Script_IsDamageMeterAvailable },
    { "ResetAllCombatSessions", &Script_ResetAllCombatSessions },
};

const TableFunction s_deathRecapFunctions[] = {
    { "GetRecapEvents", &Script_GetRecapEvents },
    { "GetRecapMaxHealth", &Script_GetRecapMaxHealth },
    { "HasRecapEvents", &Script_HasRecapEvents },
};

template <size_t N>
void RegisterTable(const char* name, const TableFunction (&functions)[N]) {
    lua_State* L = FrameScript_GetContext();
    lua_createtable(L, 0, static_cast<int>(N));
    for (const TableFunction& function : functions) {
        lua_pushcfunction(L, function.m_method);
        lua_setfield(L, -2, function.m_name);
    }
    lua_setglobal(L, name);
}

Event DamageEvent(const CombatLogEntry& entry, double now, DamageLine line) {
    const int32_t* values = entry.m_info.m_values;
    Event event;
    event.kind = Kind::Damage;
    event.time = now;
    event.source = Resolve(entry.m_sourceGuid, entry.m_sourceName, entry.m_sourceFlags);
    event.dest = Resolve(entry.m_destGuid, entry.m_destName, entry.m_destFlags);
    event.line = line;
    event.spellId = line == DamageLine::Swing ? kAutoAttackSpell : entry.m_spellId;
    event.amount = values[1];
    event.overkill = values[2] > 0 ? values[2] : 0;
    event.school = values[3];
    event.absorbed = values[4];
    event.resisted = values[5];
    event.blocked = values[6];

    CGUnit_C* dest = UnitPtr(entry.m_destGuid.m_guid);
    if (dest) {
        event.destHealth = dest->m_unit->m_unitFieldHealth;
        event.destMaxHealth = dest->m_unit->m_unitFieldMaxhealth;
    }
    return event;
}
}

void OnCombatLogEntry(const CombatLogEntry& entry) {
    const double now = Now();
    const int32_t* values = entry.m_info.m_values;

    switch (entry.m_event) {
        case LogEnvironmentalDamage: {
            Event event = DamageEvent(entry, now, DamageLine::Environmental);
            event.spellId = 0;
            if (values[0] >= 0 && values[0] < 6) {
                event.environmentalType = kEnvironmentalTypes[values[0]];
            }
            s_meter.OnEvent(event);
            CreditAbsorb(entry.m_destGuid, event.dest, event.absorbed, now);
            break;
        }

        case LogSwingDamage:
        case LogRangeDamage:
        case LogSpellDamage:
        case LogPeriodicDamage:
        case LogDamageShield:
        case LogDamageSplit: {
            const DamageLine line = entry.m_event == LogSwingDamage ? DamageLine::Swing
                                  : entry.m_event == LogRangeDamage ? DamageLine::Range
                                                                    : DamageLine::Spell;
            const Event event = DamageEvent(entry, now, line);
            s_meter.OnEvent(event);
            CreditAbsorb(entry.m_destGuid, event.dest, event.absorbed, now);
            break;
        }

        case LogBuildingDamage: {
            Event event = DamageEvent(entry, now, DamageLine::Spell);
            event.noVictim = true;
            s_meter.OnEvent(event);
            break;
        }

        case LogSwingMissed:
        case LogRangeMissed:
        case LogSpellMissed:
        case LogPeriodicMissed:
        case LogDamageShieldMissed: {
            // A hit a shield took whole is logged as a miss.
            if ((entry.m_infoFlags & 0x4) && values[0] == kMissAbsorb && (entry.m_infoFlags & 0x2000)) {
                CreditAbsorb(entry.m_destGuid, Resolve(entry.m_destGuid, entry.m_destName, entry.m_destFlags), values[4], now);
            }
            break;
        }

        case LogSpellHeal:
        case LogPeriodicHeal: {
            Event event;
            event.kind = Kind::Heal;
            event.time = now;
            event.source = Resolve(entry.m_sourceGuid, entry.m_sourceName, entry.m_sourceFlags);
            event.dest = Resolve(entry.m_destGuid, entry.m_destName, entry.m_destFlags);
            event.spellId = entry.m_spellId;
            event.amount = values[0];
            event.overheal = values[1];
            s_meter.OnEvent(event);
            break;
        }

        case LogSpellInterrupt:
        case LogSpellDispel:
        case LogSpellStolen: {
            Event event;
            event.kind = entry.m_event == LogSpellInterrupt ? Kind::Interrupt : Kind::Dispel;
            event.time = now;
            event.source = Resolve(entry.m_sourceGuid, entry.m_sourceName, entry.m_sourceFlags);
            event.dest = Resolve(entry.m_destGuid, entry.m_destName, entry.m_destFlags);
            event.spellId = entry.m_spellId;
            s_meter.OnEvent(event);
            break;
        }

        case LogAuraApplied:
        case LogAuraRefresh: {
            if (entry.m_sourceGuid.m_guid && entry.m_destGuid.m_guid && IsAbsorbSpell(entry.m_spellId)) {
                s_shields.Applied(entry.m_destGuid.m_guid, Resolve(entry.m_sourceGuid, entry.m_sourceName, entry.m_sourceFlags), entry.m_spellId, now);
            }
            break;
        }

        case LogAuraRemoved: {
            if (entry.m_destGuid.m_guid && IsAbsorbSpell(entry.m_spellId)) {
                s_shields.Removed(entry.m_destGuid.m_guid, entry.m_sourceGuid.m_guid, entry.m_spellId, now);
            }
            break;
        }

        case LogUnitDied:
        case LogUnitDestroyed:
        case LogUnitDissipates: {
            Event event;
            event.kind = Kind::Death;
            event.time = now;
            event.dest = Resolve(entry.m_destGuid, entry.m_destName, entry.m_destFlags);
            s_meter.OnEvent(event);
            break;
        }

        default:
            break;
    }
}

void RegisterScriptFunctions() {
    RegisterTable("C_DamageMeter", s_damageMeterFunctions);
    RegisterTable("C_DeathRecap", s_deathRecapFunctions);
    if (!s_pollRegistered) {
        s_pollRegistered = true;
        EventRegister(EVENT_ID_IDLE, Poll);
    }
}

void UnregisterScriptFunctions() {
    if (s_pollRegistered) {
        s_pollRegistered = false;
        EventUnregister(EVENT_ID_IDLE, Poll);
    }
    FrameScript_UnregisterFunction("C_DamageMeter");
    FrameScript_UnregisterFunction("C_DeathRecap");
}
}
