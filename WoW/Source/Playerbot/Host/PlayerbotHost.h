#pragma once

// The part of the server that the bots' decisions (Shared/) look at, for a client that has no server: players with
// spells, auras, power and cooldowns, on one map in one battleground. What nobody on that map ever has (vehicles, bags,
// duels, guilds, real people) is there only to say so. PlayerbotFight.cpp moves all of it.

#include "Define.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <list>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include "PlayerbotHostBase.h"
#include "SharedDefines.h"
#include "SpellAuraDefines.h"
#include "UnitDefines.h"
#include "ItemDefines.h"
#include "PetDefines.h"
#include "PlayerbotHostEnums.h"

#define TC_LOG_DEBUG(...) ((void)0)
#define TC_LOG_INFO(...) ((void)0)
#define TC_LOG_WARN(...) ((void)0)
#define TC_LOG_ERROR(...) ((void)0)

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

class Aura;
class AuraApplication;
class AuraEffect;
class Battleground;
class Creature;
class GameObject;
class Item;
class Map;
class Pet;
class Player;
class SpellInfo;
class Totem;
class Unit;
class Vehicle;
class WorldObject;
class WorldSession;

enum ZLiquidStatus : uint32 { LIQUID_MAP_NO_WATER = 0, LIQUID_MAP_ABOVE_WATER = 1, LIQUID_MAP_WATER_WALK = 2, LIQUID_MAP_IN_WATER = 4, LIQUID_MAP_UNDER_WATER = 8 };
constexpr uint32 MAP_LIQUID_STATUS_IN_CONTACT = 14;
constexpr uint8 MAP_LIQUID_TYPE_MAGMA = 4, MAP_LIQUID_TYPE_SLIME = 8, MAP_ALL_LIQUIDS = 15;
enum MovementGeneratorType : uint8 { IDLE_MOTION_TYPE = 0, EFFECT_MOTION_TYPE = 16 };

constexpr uint32 SPELL_PREPARATION = 44521;
constexpr uint32 SPELL_ARENA_PREPARATION = 32727;

namespace GameTime { uint32 GetGameTimeMS(); }
int32 irand(int32 least, int32 most);
uint32 urand(uint32 least, uint32 most);
float frand(float least, float most);
bool roll_chance_i(int32 chance);
bool roll_chance_f(float chance);

constexpr uint32 IN_MILLISECONDS = 1000;
constexpr uint32 MINUTE = 60;
constexpr uint32 PLAYER_FLAGS = 150;
constexpr uint32 MAX_CREATURE_SPELLS = 8;
constexpr uint32 CURRENT_MAX_SPELL = 4;

inline uint32 getMSTimeDiff(uint32 before, uint32 now) { return now - before; }

// --- spells ---

enum SpellCustomAttributes : uint32 {
    SPELL_ATTR0_CU_ENCHANT_PROC = 0x1,
    SPELL_ATTR0_CU_CONE_BACK = 0x2,
    SPELL_ATTR0_CU_AURA_CC = 0x40,
    SPELL_ATTR0_CU_REQ_CASTER_BEHIND_TARGET = 0x20000,
};

enum SpellSpecificType {
    SPELL_SPECIFIC_NORMAL,
    SPELL_SPECIFIC_SEAL,
    SPELL_SPECIFIC_AURA,
    SPELL_SPECIFIC_STING,
    SPELL_SPECIFIC_CURSE,
    SPELL_SPECIFIC_ASPECT,
    SPELL_SPECIFIC_WARLOCK_ARMOR,
    SPELL_SPECIFIC_MAGE_ARMOR,
    SPELL_SPECIFIC_ELEMENTAL_SHIELD,
    SPELL_SPECIFIC_MAGE_POLYMORPH,
    SPELL_SPECIFIC_JUDGEMENT,
    SPELL_SPECIFIC_WARLOCK_CORRUPTION,
    SPELL_SPECIFIC_HAND,
};

enum SpellModOp { SPELLMOD_DAMAGE = 0, SPELLMOD_DURATION = 1, SPELLMOD_RANGE = 5, SPELLMOD_CRITICAL_CHANCE = 7, SPELLMOD_CASTING_TIME = 10, SPELLMOD_COOLDOWN = 11, SPELLMOD_COST = 14, SPELLMOD_DOT = 22 };
enum SpellRangeFlag { SPELL_RANGE_DEFAULT = 0, SPELL_RANGE_MELEE = 1, SPELL_RANGE_RANGED = 2 };
enum SpellState { SPELL_STATE_NULL, SPELL_STATE_PREPARING, SPELL_STATE_CASTING, SPELL_STATE_FINISHED, SPELL_STATE_IDLE, SPELL_STATE_DELAYED };

struct flag96 {
    uint32 part[3] = {0, 0, 0};
    uint32 operator[](size_t i) const { return part[i]; }
    uint32& operator[](size_t i) { return part[i]; }
    bool HasFlag(uint32 a, uint32 b = 0, uint32 c = 0) const { return (part[0] & a) || (part[1] & b) || (part[2] & c); }
    explicit operator bool() const { return part[0] || part[1] || part[2]; }
    flag96 operator&(flag96 const& o) const { flag96 r; for (int i = 0; i < 3; i++) r.part[i] = part[i] & o.part[i]; return r; }
};

struct SpellChainNode {
    SpellInfo const* prev = nullptr;
    SpellInfo const* next = nullptr;
    SpellInfo const* first = nullptr;
    SpellInfo const* last = nullptr;
    uint8 rank = 0;
};

struct SpellRangeEntry {
    uint32 ID = 0;
    float RangeMin[2] = {0.0f, 0.0f};
    float RangeMax[2] = {0.0f, 0.0f};
    uint32 Flags = 0;
};

struct SpellImplicitTargetInfo {
    Targets target = Targets(0);
    Targets GetTarget() const { return target; }
};

class SpellEffectInfo {
public:
    SpellInfo const* _spellInfo = nullptr;
    SpellEffIndex EffectIndex = EFFECT_0;
    SpellEffects Effect = SpellEffects(0);
    AuraType ApplyAuraName = AuraType(0);
    uint32 Amplitude = 0;
    int32 DieSides = 0;
    float RealPointsPerLevel = 0.0f;
    int32 BasePoints = 0;
    float PointsPerComboPoint = 0.0f;
    float ValueMultiplier = 0.0f;
    int32 MiscValue = 0;
    int32 MiscValueB = 0;
    Mechanics Mechanic = Mechanics(0);
    SpellImplicitTargetInfo TargetA;
    SpellImplicitTargetInfo TargetB;
    float Radius = 0.0f;
    uint32 ChainTarget = 0;
    uint32 ItemType = 0;
    uint32 TriggerSpell = 0;
    flag96 SpellClassMask;

    bool IsEffect() const { return Effect != 0; }
    bool IsEffect(SpellEffects effect) const { return Effect == effect; }
    bool IsAura() const { return (Effect == SPELL_EFFECT_APPLY_AURA || IsAreaAura()) && ApplyAuraName != 0; }
    bool IsAura(AuraType aura) const { return IsAura() && ApplyAuraName == aura; }
    bool IsAreaAura() const;
    bool HasRadius() const { return Radius > 0.0f; }
    float CalcRadius(WorldObject const* = nullptr) const { return Radius; }
    int32 CalcValue(WorldObject const* caster = nullptr, int32 const* basePoints = nullptr) const;
};

class SpellInfo {
public:
    uint32 Id = 0;
    uint32 Category = 0;
    uint32 Dispel = 0;
    uint32 Mechanic = 0;
    uint32 Attributes = 0, AttributesEx = 0, AttributesEx2 = 0, AttributesEx3 = 0, AttributesEx4 = 0, AttributesEx5 = 0, AttributesEx6 = 0, AttributesEx7 = 0;
    uint32 AttributesCu = 0;
    uint64 Stances = 0, StancesNot = 0;
    uint32 Targets = 0, TargetCreatureType = 0;
    uint32 FacingCasterFlags = 0;
    uint32 CasterAuraState = 0, TargetAuraState = 0, CasterAuraStateNot = 0, TargetAuraStateNot = 0;
    uint32 CasterAuraSpell = 0, TargetAuraSpell = 0, ExcludeCasterAuraSpell = 0, ExcludeTargetAuraSpell = 0;
    int32 CastTime = 0;
    uint32 RecoveryTime = 0, CategoryRecoveryTime = 0, StartRecoveryCategory = 0, StartRecoveryTime = 0;
    uint32 InterruptFlags = 0, AuraInterruptFlags = 0, ChannelInterruptFlags = 0;
    uint32 ProcFlags = 0, ProcChance = 0, ProcCharges = 0;
    uint32 MaxLevel = 0, BaseLevel = 0, SpellLevel = 0;
    int32 Duration = 0, DurationMost = 0;
    Powers PowerType = POWER_MANA;
    uint32 ManaCost = 0, ManaCostPercentage = 0;
    SpellRangeEntry const* RangeEntry = nullptr;
    SpellRangeEntry Range;
    float Speed = 0.0f;
    uint32 StackAmount = 0;
    std::array<int32, MAX_SPELL_REAGENTS> Reagent{};
    std::array<uint32, MAX_SPELL_REAGENTS> ReagentCount{};
    int32 EquippedItemClass = -1, EquippedItemSubClassMask = 0, EquippedItemInventoryTypeMask = 0;
    std::array<uint32, 2> TotemCategory{};
    std::array<char const*, 16> SpellName{};
    std::string Name, RankText;
    uint32 SpellIconID = 0;
    uint32 SpellFamilyName = 0;
    flag96 SpellFamilyFlags;
    uint32 DmgClass = 0, PreventionType = 0;
    int32 AreaGroupId = 0;
    uint32 SchoolMask = 0;
    std::array<SpellEffectInfo, MAX_SPELL_EFFECTS> _effects;
    SpellChainNode const* ChainEntry = nullptr;
    SpellChainNode Chain;

    bool HasEffect(SpellEffects effect) const;
    bool HasAura(AuraType aura) const;
    bool HasAttribute(SpellAttr0 a) const { return (Attributes & a) != 0; }
    bool HasAttribute(SpellAttr1 a) const { return (AttributesEx & a) != 0; }
    bool HasAttribute(SpellAttr2 a) const { return (AttributesEx2 & a) != 0; }
    bool HasAttribute(SpellAttr3 a) const { return (AttributesEx3 & a) != 0; }
    bool HasAttribute(SpellAttr4 a) const { return (AttributesEx4 & a) != 0; }
    bool HasAttribute(SpellAttr5 a) const { return (AttributesEx5 & a) != 0; }
    bool HasAttribute(SpellCustomAttributes a) const { return (AttributesCu & a) != 0; }
    bool IsPassive() const { return HasAttribute(SPELL_ATTR0_PASSIVE); }
    bool IsPositive() const;
    bool IsChanneled() const { return HasAttribute(SpellAttr1(SPELL_ATTR1_CHANNELED_1 | SPELL_ATTR1_CHANNELED_2)); }
    bool IsMoveAllowedChannel() const { return IsChanneled() && !(ChannelInterruptFlags & (AURA_INTERRUPT_FLAG_MOVE | AURA_INTERRUPT_FLAG_TURNING)); }
    bool NeedsComboPoints() const { return HasAttribute(SpellAttr1(SPELL_ATTR1_REQ_COMBO_POINTS1 | SPELL_ATTR1_REQ_COMBO_POINTS2)); }
    bool IsAutoRepeatRangedSpell() const { return HasAttribute(SPELL_ATTR2_AUTOREPEAT_FLAG); }
    bool IsNextMeleeSwingSpell() const { return (Attributes & (SPELL_ATTR0_ON_NEXT_SWING | SPELL_ATTR0_ON_NEXT_SWING_2)) != 0; }
    bool IsRangedWeaponSpell() const;
    bool WouldDropBattlegroundFlag() const { return false; }
    bool IsTargetingArea() const;
    bool CheckTargetCreatureType(Unit const*) const { return true; }
    bool NeedsExplicitUnitTarget() const;
    SpellCastResult CheckShapeshift(uint32 form) const;
    SpellCastResult CheckLocation(uint32, uint32, uint32, Player const* = nullptr, bool = true) const { return SPELL_CAST_OK; }
    SpellSchoolMask GetSchoolMask() const { return SpellSchoolMask(SchoolMask); }
    uint32 GetAllEffectsMechanicMask() const;
    static uint32 GetDispelMask(DispelType type) { return type == DISPEL_ALL ? DISPEL_ALL_MASK : 1u << type; }
    AuraStateType GetAuraState() const;
    SpellSpecificType GetSpellSpecific() const;
    float GetMinRange(bool positive = false) const { return Range.RangeMin[positive ? 1 : 0]; }
    float GetMaxRange(bool positive = false, WorldObject const* = nullptr) const { return Range.RangeMax[positive ? 1 : 0]; }
    int32 GetDuration() const { return Duration; }
    int32 GetMaxDuration() const { return DurationMost; }
    uint32 CalcCastTime() const { return uint32(std::max(0, CastTime)); }
    uint32 GetRecoveryTime() const { return std::max(RecoveryTime, CategoryRecoveryTime); }
    int32 CalcPowerCost(WorldObject const* caster, SpellSchoolMask mask) const;
    uint8 GetRank() const { return ChainEntry ? ChainEntry->rank : 1; }
    SpellInfo const* GetFirstRankSpell() const { return ChainEntry ? ChainEntry->first : this; }
    SpellInfo const* GetNextRankSpell() const { return ChainEntry ? ChainEntry->next : nullptr; }
    SpellInfo const* GetPrevRankSpell() const { return ChainEntry ? ChainEntry->prev : nullptr; }
    std::array<SpellEffectInfo, MAX_SPELL_EFFECTS> const& GetEffects() const { return _effects; }
    SpellEffectInfo const& GetEffect(SpellEffIndex index) const { return _effects[index]; }
    DiminishingGroup GetDiminishingReturnsGroupForSpell(bool triggered) const;
};

struct SpellProcEntry { uint32 ProcFlags = 0; uint32 Charges = 0; float Chance = 0.0f; };

class SpellMgr {
public:
    static SpellMgr* instance();
    SpellInfo const* GetSpellInfo(uint32 id) const;
    uint32 GetSpellIdForDifficulty(uint32 id, WorldObject const*) const { return id; }
    uint32 GetNextSpellInChain(uint32 id) const;
    SpellProcEntry const* GetSpellProcEntry(uint32) const { return nullptr; }
};
#define sSpellMgr SpellMgr::instance()

struct SpellCastTargets {
    ObjectGuid unit;
    ObjectGuid GetUnitTargetGUID() const { return unit; }
};

class Spell {
public:
    SpellInfo const* m_spellInfo = nullptr;
    SpellCastTargets m_targets;
    uint32 state = SPELL_STATE_FINISHED;
    int32 castTime = 0;                     // milliseconds
    int32 left = 0;
    float toTick = 0.0f;                    // of a channel, seconds
    int32 ticks = 0;
    int32 combo = 0;

    SpellInfo const* GetSpellInfo() const { return m_spellInfo; }
    uint32 getState() const { return state; }
    int32 GetCastTime() const { return castTime; }
    int32 GetCastTimeElapsed() const { return castTime - left; }
};

class SpellHistory {
public:
    std::unordered_map<uint32, uint32> until;
    std::unordered_map<uint32, uint32> categoryUntil;
    uint32 globalUntil = 0;
    uint32 schoolUntil[7] = {};

    bool HasCooldown(uint32 spellId, uint32 = 0) const;
    bool HasCooldown(SpellInfo const* spell, uint32 = 0) const { return HasCooldown(spell->Id); }
    bool HasGlobalCooldown(SpellInfo const* spell) const { return spell->StartRecoveryTime && globalUntil > GameTime::GetGameTimeMS(); }
    bool IsSchoolLocked(SpellSchoolMask mask) const;
    void Clear() { *this = SpellHistory(); }
};

// --- auras ---

class AuraEffect {
public:
    Aura* m_base = nullptr;
    uint8 index = 0;
    int32 amount = 0;
    float toTick = 0.0f;                    // seconds

    Aura* GetBase() const { return m_base; }
    uint32 GetId() const;
    SpellInfo const* GetSpellInfo() const;
    SpellEffectInfo const& GetSpellEffectInfo() const;
    int32 GetAmount() const { return amount; }
    int32 GetMiscValue() const;
    AuraType GetAuraType() const;
    ObjectGuid GetCasterGUID() const;
    Unit* GetCaster() const;
    uint8 GetEffIndex() const { return index; }
};

class Aura {
public:
    SpellInfo const* info = nullptr;
    ObjectGuid caster;
    Unit* owner = nullptr;
    int32 duration = 0;                     // milliseconds left, -1 = for ever
    int32 durationMost = 0;
    uint8 stacks = 1;
    int32 charges = 0;
    bool ended = false;
    int32 hurt = 0;                         // what its owner has taken under it
    AuraEffect effects[MAX_SPELL_EFFECTS];

    bool IsPermanent() const { return durationMost < 0; }
    SpellInfo const* GetSpellInfo() const { return info; }
    uint32 GetId() const { return info->Id; }
    ObjectGuid GetCasterGUID() const { return caster; }
    int32 GetDuration() const { return duration; }
    int32 GetMaxDuration() const { return durationMost; }
    uint8 GetStackAmount() const { return stacks; }
    uint8 GetCharges() const { return uint8(charges); }
    bool HasEffectType(AuraType type) const { return info->HasAura(type); }
};

class AuraApplication {
public:
    Aura* base = nullptr;
    Aura* GetBase() const { return base; }
    bool IsPositive() const { return base->info->IsPositive(); }
    bool HasEffect(uint8 index) const { return base->info->_effects[index].IsAura(); }
};

inline uint32 AuraEffect::GetId() const { return m_base->info->Id; }
inline SpellInfo const* AuraEffect::GetSpellInfo() const { return m_base->info; }
inline SpellEffectInfo const& AuraEffect::GetSpellEffectInfo() const { return m_base->info->_effects[index]; }
inline int32 AuraEffect::GetMiscValue() const { return GetSpellEffectInfo().MiscValue; }
inline AuraType AuraEffect::GetAuraType() const { return GetSpellEffectInfo().ApplyAuraName; }
inline ObjectGuid AuraEffect::GetCasterGUID() const { return m_base->caster; }

class DispelableAura {
public:
    DispelableAura(Aura* aura, int32 chance, uint8 charges) : m_aura(aura), m_chance(chance), m_charges(charges) {}
    Aura* GetAura() const { return m_aura; }

private:
    Aura* m_aura;
    int32 m_chance;
    uint8 m_charges;
};
using DispelChargesList = std::vector<DispelableAura>;

// --- who and what there is on the map ---

class WorldObject : public WorldLocation {
public:
    virtual ~WorldObject() = default;
    ObjectGuid m_guid;

    ObjectGuid const& GetGUID() const { return m_guid; }
    uint32 GetEntry() const { return 0; }
    uint32 GetMapId() const { return 0; }
    uint32 GetZoneId() const { return 0; }
    uint32 GetAreaId() const { return 0; }
    void GetZoneAndAreaId(uint32& zone, uint32& area) const { zone = area = 0; }
    uint32 GetPhaseMask() const { return 1; }
    bool IsInWorld() const { return true; }
    bool IsOutdoors() const { return false; }
    bool IsInWater() const { return false; }
    Map* FindMap() const;
    Map* GetMap() const { return FindMap(); }
    virtual float GetCombatReach() const { return 0.0f; }
    float GetCollisionHeight() const { return 2.0f; }
    float GetDistance(WorldObject const* other) const { return std::max(0.0f, GetExactDist(other) - GetCombatReach() - other->GetCombatReach()); }
    float GetDistance2d(WorldObject const* other) const { return std::max(0.0f, GetExactDist2d(other) - GetCombatReach() - other->GetCombatReach()); }
    bool IsInMap(WorldObject const*) const { return true; }
    bool IsWithinDistInMap(WorldObject const* other, float distance, bool = true) const { return other && GetDistance(other) <= distance; }
    bool IsWithinLOSInMap(WorldObject const* other) const;
    float GetMapWaterOrGroundLevel(float, float, float z, float* = nullptr) const { return z; }
    Position GetFirstCollisionPosition(float distance, float angle) const;
    virtual Unit* ToUnit() { return nullptr; }
    virtual Unit const* ToUnit() const { return nullptr; }
    virtual Player* ToPlayer() { return nullptr; }
    virtual Player const* ToPlayer() const { return nullptr; }
    virtual Creature* ToCreature() { return nullptr; }
    virtual Creature const* ToCreature() const { return nullptr; }
    virtual TypeID GetTypeId() const { return TYPEID_OBJECT; }
    template <class T> void GetGameObjectListWithEntryInGrid(T&, uint32, float) const {}
    Player* GetSpellModOwner() const { return nullptr; }
    bool IsValidAttackTarget(WorldObject const* target, SpellInfo const* = nullptr) const;
    bool IsValidAssistTarget(WorldObject const* target, SpellInfo const* = nullptr) const;
    bool IsHostileTo(WorldObject const* other) const { return IsValidAttackTarget(other); }
    bool IsFriendlyTo(WorldObject const* other) const { return !IsHostileTo(other); }
    float GetSpellMaxRangeForTarget(Unit const* target, SpellInfo const* spell) const;
    float GetSpellMinRangeForTarget(Unit const* target, SpellInfo const* spell) const;
};

class GameObject : public WorldObject {
public:
    struct Template {
        struct { uint32 spellId = 0; uint32 charges = 0; } spellcaster;
        uint32 entry = 0;
    };
    GameobjectTypes GetGoType() const { return GAMEOBJECT_TYPE_GENERIC; }
    Template const* GetGOInfo() const { return nullptr; }
    uint32 GetUseCount() const { return 0; }
    bool isSpawned() const { return false; }
    ObjectGuid GetOwnerGUID() const { return ObjectGuid::Empty; }
    Unit* GetOwner() const { return nullptr; }
};

using GameObjectTemplate = GameObject::Template;

struct PvPCombatReference {
    Unit* other = nullptr;
    bool IsSuppressedFor(Unit const*) const { return false; }
    Unit* GetOther(Unit const*) const { return other; }
};

class CombatManager {
public:
    std::unordered_map<uint64, PvPCombatReference*> refs;
    std::unordered_map<uint64, PvPCombatReference*> const& GetPvPCombatRefs() const { return refs; }
    std::unordered_map<uint64, PvPCombatReference*> const& GetPvECombatRefs() const { static std::unordered_map<uint64, PvPCombatReference*> const none; return none; }
};

class MotionMaster {
public:
    MovementGeneratorType GetCurrentMovementGeneratorType() const { return MovementGeneratorType(0); }
};

namespace G3D {
struct Vector3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vector3() = default;
    Vector3(float x, float y, float z) : x(x), y(y), z(z) {}
    Vector3 operator-(Vector3 const& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vector3 operator+(Vector3 const& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vector3 operator*(float f) const { return {x * f, y * f, z * f}; }
    float length() const { return std::sqrt(x * x + y * y + z * z); }
};
}

namespace Movement {
class MoveSpline {
public:
    bool active = false;
    G3D::Vector3 to;
    bool Initialized() const { return active; }
    bool Finalized() const { return !active; }
    G3D::Vector3 CurrentDestination() const { return to; }
    G3D::Vector3 FinalDestination() const { return to; }

    // Of one piece, straight to where it ends.
    struct Path {
        G3D::Vector3 to;
        int32 last() const { return 1; }
        G3D::Vector3 const& getPoint(int32) const { return to; }
    };
    int32 _currentSplineIdx() const { return 0; }
    Path _Spline() const { return {to}; }
};
}

class Vehicle {
public:
    Unit* GetPassenger(int8) const { return nullptr; }
};

class CharmInfo;

class Unit : public WorldObject {
public:
    using AuraApplicationMap = std::multimap<uint32, AuraApplication*>;
    using AuraEffectList = std::vector<AuraEffect*>;

    ~Unit() override;

    // --- what the fight keeps of everybody ---
    int32 team = 0;
    uint8 classID = 0;
    uint8 raceID = 0;
    int32 health = 1;
    int32 healthMost = 1;
    int32 power[MAX_POWERS] = {};
    int32 powerMost[MAX_POWERS] = {};
    float reach = 1.5f;
    uint32 combatUntil = 0;
    ObjectGuid victim;                      // whom it swings at
    ObjectGuid target;                      // whom it has selected
    ObjectGuid comboTarget;
    int32 combo = 0;
    bool walks = false;                     // is on its way somewhere
    bool jumps = false;                     // and turns to somebody in the air (JumpTurn)
    uint32 shapeForm = 0;
    std::vector<std::unique_ptr<Aura>> auras;
    std::vector<std::unique_ptr<Aura>> endedAuras;
    std::vector<std::unique_ptr<AuraApplication>> applications;
    AuraApplicationMap applied;
    std::map<uint32, AuraEffectList> byType;
    SpellHistory history;
    Spell spells[CURRENT_MAX_SPELL];
    uint32 aftermath[32] = {};              // until when an aura state lasts that no aura gives
    CombatManager combat;
    std::unordered_map<uint32, std::pair<uint32, uint32>> diminishing;  // group to how often and until when
    std::array<std::multimap<uint32, uint32>, 8> m_spellImmune;
    ObjectGuid m_SummonSlot[MAX_SUMMON_SLOT];
    std::unordered_set<uint32> petSpells;

    void Index();                           // after its auras have changed
    int32 SumOf(AuraType type) const;
    int32 MostOf(AuraType type) const;      // of the ones that make it faster
    int32 LeastOf(AuraType type) const;     // of the ones that make it slower
    float ShareOf(AuraType type, int32 mask = 0) const;     // percentages multiplied
    bool HasMechanic(uint32 mechanic) const;

    // --- what the bots ask ---
    Unit* ToUnit() override { return this; }
    Unit const* ToUnit() const override { return this; }
    TypeID GetTypeId() const override { return TYPEID_UNIT; }
    float GetCombatReach() const override { return reach; }
    uint8 GetClass() const { return classID; }
    uint8 GetRace() const { return raceID; }
    uint8 GetLevel() const { return 60; }
    char const* GetName() const { return ""; }
    bool IsAlive() const { return health > 0; }
    uint32 GetHealth() const { return uint32(std::max(0, health)); }
    uint32 GetMaxHealth() const { return uint32(healthMost); }
    float GetHealthPct() const { return 100.0f * GetHealth() / healthMost; }
    bool HealthBelowPct(int32 pct) const { return GetHealthPct() < pct; }
    int32 GetPower(Powers type) const { return type >= 0 && type < MAX_POWERS ? power[type] : 0; }
    int32 GetMaxPower(Powers type) const { return type >= 0 && type < MAX_POWERS ? powerMost[type] : 0; }
    float GetPowerPct(Powers type) const { return GetMaxPower(type) ? 100.0f * GetPower(type) / GetMaxPower(type) : 0.0f; }
    Powers GetPowerType() const;
    bool IsInCombat() const { return combatUntil > GameTime::GetGameTimeMS(); }
    bool IsInCombatWith(Unit const* other) const { return other && combat.refs.count(other->GetGUID().GetRawValue()) != 0; }
    Unit* GetVictim() const;
    ObjectGuid GetTarget() const { return target; }
    bool HasUnitState(uint32 mask) const;
    bool HasUnitFlag(UnitFlags flags) const;
    bool HasAura(uint32 spellId, ObjectGuid caster = ObjectGuid::Empty) const;
    Aura* GetAura(uint32 spellId, ObjectGuid caster = ObjectGuid::Empty) const;
    bool HasAuraType(AuraType type) const;
    bool HasAuraTypeWithAffectMask(AuraType, SpellInfo const*) const { return false; }
    bool HasAuraWithMechanic(uint32 mask) const;
    bool HasAuraState(AuraStateType state, SpellInfo const* spell = nullptr, Unit const* caster = nullptr) const;
    bool HasStealthAura() const { return HasAuraType(SPELL_AURA_MOD_STEALTH); }
    bool HasInvisibilityAura() const { return HasAuraType(SPELL_AURA_MOD_INVISIBILITY); }
    bool HasBreakableByDamageCrowdControlAura(Unit* exclude = nullptr) const;
    AuraApplicationMap const& GetAppliedAuras() const { return applied; }
    AuraApplicationMap& GetAppliedAuras() { return applied; }
    AuraEffectList const& GetAuraEffectsByType(AuraType type) const;
    void GetDispellableAuraList(WorldObject const* caster, uint32 mask, DispelChargesList& list, bool = false) const;
    void RemoveAurasDueToSpell(uint32 spellId);
    void RemoveAurasByType(AuraType type);
    SpellHistory* GetSpellHistory() { return &history; }
    SpellHistory const* GetSpellHistory() const { return &history; }
    Spell* GetCurrentSpell(uint32 type) const;
    bool IsNonMeleeSpellCast(bool, bool = false, bool = false, bool = false, bool = true) const;
    ShapeshiftForm GetShapeshiftForm() const { return ShapeshiftForm(shapeForm); }
    bool IsMounted() const { return false; }
    bool IsPolymorphed() const;
    bool IsCharmed() const { return false; }
    virtual bool IsTotem() const { return false; }
    bool IsWalking() const { return false; }
    bool IsInFlight() const { return false; }
    bool IsFalling() const { return false; }
    bool isMoving() const { return walks; }
    bool IsWithinMeleeRange(Unit const* other) const { return other && GetExactDist(other) <= GetMeleeRange(other); }
    float GetMeleeRange(Unit const* other) const { return std::max(5.0f, reach + other->reach + 4.0f / 3.0f); }
    bool isTotalImmune() const;
    bool IsImmunedToSpell(SpellInfo const* spell, WorldObject const* caster) const;
    uint8 GetComboPoints(ObjectGuid const& guid) const { return guid == comboTarget ? uint8(combo) : 0; }
    uint8 GetComboPoints(Unit const* who) const { return who ? GetComboPoints(who->GetGUID()) : 0; }
    uint8 GetComboPoints() const { return uint8(combo); }
    DiminishingLevels GetDiminishing(DiminishingGroup group) const;
    uint32 GetCreatureTypeMask() const;
    uint32 GetHealthFiveSecondsAgo() const { return GetHealth(); }
    std::vector<Unit*> getAttackers() const;
    bool CanUseAttackType(uint8) const { return !HasAuraType(SPELL_AURA_MOD_DISARM); }
    CombatManager const& GetCombatManager() const { return combat; }
    MotionMaster* GetMotionMaster() const;
    Vehicle* GetVehicle() const { return nullptr; }
    Vehicle* GetVehicleKit() const { return nullptr; }
    Unit* GetCharmerOrOwner() const { return nullptr; }
    Player* GetCharmerOrOwnerPlayerOrPlayerItself() const;
    float ModSpellCastTime(SpellInfo const* spell, int32 time) const;
    void StopMoving() { walks = false; }
    SpellCastResult CastSpell(WorldObject*, uint32, bool = false) { return SPELL_FAILED_ERROR; }
    bool HasSpell(uint32 id) const { return petSpells.count(id) != 0; }
};

class Creature : public Unit {
public:
    Creature* ToCreature() override { return this; }
    Creature const* ToCreature() const override { return this; }
    bool isWorldBoss() const { return false; }
    bool IsDungeonBoss() const { return false; }
    struct Template {
        uint32 flags_extra = 0;
        bool HasFlagsExtra(uint32) const { return false; }
        bool IsTameable(bool) const { return true; }
    };
    Template const* GetCreatureTemplate() const;
    Totem* ToTotem();
    Totem const* ToTotem() const;
};
using CreatureTemplate = Creature::Template;

class Totem : public Creature {
public:
    bool IsTotem() const override { return true; }
    uint32 GetSpell(uint8 = 0) const { return 0; }
};
inline Totem* Creature::ToTotem() { return static_cast<Totem*>(this); }
inline Totem const* Creature::ToTotem() const { return static_cast<Totem const*>(this); }

// It is said to be about, so that nobody goes on calling it; there is none to be seen.
class Pet : public Creature {
public:
    static std::pair<PetStable::PetInfo const*, PetSaveMode> GetLoadPetInfo(PetStable const&, uint32, uint32, bool) { return {nullptr, PetSaveMode(0)}; }
    bool isTemporarySummoned() const { return false; }
};

// --- things in hand ---

struct _Spell { int32 SpellId = 0; uint32 SpellTrigger = 0; };

struct ItemTemplate {
    uint32 ItemId = 0;
    uint32 Class = 0;
    uint32 SubClass = 0;
    uint32 InventoryType = 0;
    uint32 RequiredLevel = 0;
    uint32 RangedModRange = 100;
    std::array<_Spell, MAX_ITEM_PROTO_SPELLS> Spells;
};

class Item {
public:
    ItemTemplate proto;
    uint32 enchantment = 0;
    ItemTemplate const* GetTemplate() const { return &proto; }
    uint32 GetEntry() const { return proto.ItemId; }
    uint32 GetEnchantmentId(uint32) const { return enchantment; }
};

class Bag : public Item {
public:
    uint32 GetBagSize() const { return 0; }
    Item* GetItemByPos(uint8) const { return nullptr; }
};

// What a talent or an aura changes about some spells.
struct SpellModifier {
    SpellInfo const* from = nullptr;
    uint8 index = 0;
    int32 op = 0;
    bool percent = false;
    float amount = 0.0f;
    bool Affects(SpellInfo const* spell) const { return spell != from && spell->SpellFamilyName == from->SpellFamilyName && bool(spell->SpellFamilyFlags & from->_effects[index].SpellClassMask); }
};

struct PlayerSpell { uint32 state = 0; bool active = true; bool dependent = false; bool disabled = false; };
using PlayerSpellMap = std::unordered_map<uint32, PlayerSpell>;
struct DuelInfo { Player* Opponent = nullptr; DuelState State = DuelState(0); };

struct GroupReference {
    Player* source = nullptr;
    GroupReference* after = nullptr;
    Player* GetSource() const { return source; }
    GroupReference* next() const { return after; }
};

class Group {
public:
    std::vector<GroupReference> members;
    GroupReference const* GetFirstMember() const { return members.empty() ? nullptr : &members.front(); }
    GroupReference* GetFirstMember() { return members.empty() ? nullptr : &members.front(); }
};

class Player : public Unit {
public:
    PlayerSpellMap known;
    std::unordered_set<uint32> talents;
    Item hands[3];                          // right, left, ranged
    bool holds[3] = {};
    Pet* pet = nullptr;
    std::unique_ptr<DuelInfo> duel;
    Movement::MoveSpline* movespline = nullptr;
    std::unordered_map<uint32, uint32> pauses;              // the bots' own cooldown tokens
    std::unordered_map<uint64, uint32> curses;
    std::vector<SpellModifier> talentMods;
    std::string status;                                     // what has come of its last decision, in the executor's words

    Player* ToPlayer() override { return this; }
    Player const* ToPlayer() const override { return this; }
    TypeID GetTypeId() const override { return TYPEID_PLAYER; }

    bool HasSpell(uint32 id) const { auto i = known.find(id); return i != known.end() && !i->second.disabled; }
    bool HasTalent(uint32 id, uint8) const { return talents.count(id) != 0; }
    uint8 GetActiveSpec() const { return 0; }
    PlayerSpellMap const& GetSpellMap() const { return known; }
    Pet* GetPet() const { return pet; }
    PetStable* GetPetStable() const { return nullptr; }
    uint32 GetTemporaryUnsummonedPetNumber() const { return 0; }
    bool CanTameExoticPets() const { return false; }
    bool CanNoReagentCast(SpellInfo const*) const { return true; }
    bool HasItemCount(uint32, uint32 = 1, bool = false) const { return true; }
    bool HasItemTotemCategory(uint32) const { return true; }
    bool HasItemFitToSpellRequirements(SpellInfo const* spell, Item const* = nullptr) const;
    Item* GetItemByPos(uint8 bag, uint8 slot) const;
    Item* GetItemByEntry(uint32) const { return nullptr; }
    Bag* GetBagByPos(uint8) const { return nullptr; }
    Item* GetWeaponForAttack(WeaponAttackType type, bool = false) const;
    uint32 GetItemCount(uint32, bool = false) const { return 20; }
    InventoryResult CanUseItem(Item const*, bool = true) const { return EQUIP_ERR_OK; }
    float Modified(SpellInfo const* spell, int32 op, float value) const;
    template <class T> void ApplySpellMod(uint32 id, SpellModOp op, T& value, Spell* = nullptr) const { value = T(Modified(sSpellMgr->GetSpellInfo(id), op, float(value))); }

    bool InBattleground() const { return true; }
    bool InArena() const { return false; }
    Battleground* GetBattleground(bool = false) const;
    uint32 GetBattlegroundId() const { return 1; }
    uint32 GetInstanceId() const { return 1; }
    bool IsInDisallowedMountForm() const { return shapeForm != 0; }
    BattlegroundTypeId GetBattlegroundTypeId() const { return BATTLEGROUND_AA; }
    BattlegroundQueueTypeId GetBattlegroundQueueTypeId(uint32) const;
    bool IsInvitedForBattlegroundQueueType(BattlegroundQueueTypeId const&) const { return false; }
    uint32 GetArenaTeamIdInvited() const { return 0; }
    uint32 GetTeam() const { return team ? HORDE : ALLIANCE; }
    TeamId GetTeamId() const { return team ? TEAM_HORDE : TEAM_ALLIANCE; }
    uint32 GetBGTeam() const { return GetTeam(); }
    TeamId GetBGTeamId() const { return GetTeamId(); }
    Group* GetGroup() const;
    bool IsInSameRaidWith(Player const* other) const { return team == other->team; }
    bool IsInRaidWith(Unit const* other) const { return team == other->team; }
    bool IsInSameGroupWith(Player const* other) const { return team == other->team; }
    bool IsGameMaster() const { return false; }
    bool IsSpectator() const { return false; }
    bool HasPlayerFlag(uint32) const { return false; }
    bool HasFlag(uint32, uint32) const { return false; }
    WorldSession* GetSession() const { return nullptr; }
};

class WorldSession {
public:
    bool IsVirtualSession() const { return true; }
    bool IsTransientPlayerSession() const { return true; }
};

// --- the place ---

struct MapReference {
    Player* source = nullptr;
    Player* GetSource() const { return source; }
};

struct LiquidData { uint32 type_flags = 0; uint32 entry = 0; float level = 0.0f; float depth_level = 0.0f; };
struct PositionFullTerrainStatus { uint32 areaId = 0; float floorZ = 0.0f; bool outdoors = false; ZLiquidStatus liquidStatus = ZLiquidStatus(0); Optional<LiquidData> liquidInfo; };

class Map {
public:
    struct Reference {
        MapReference reference;
        MapReference const* operator->() const { return &reference; }
    };
    class PlayerList {
    public:
        std::vector<MapReference> all;
        class const_iterator {
        public:
            MapReference const* at;
            MapReference const* operator->() const { return at; }
            MapReference const& operator*() const { return *at; }
            const_iterator& operator++() { ++at; return *this; }
            bool operator!=(const_iterator const& o) const { return at != o.at; }
            bool operator==(const_iterator const& o) const { return at == o.at; }
        };
        const_iterator begin() const { return {all.data()}; }
        const_iterator end() const { return {all.data() + all.size()}; }
        bool isEmpty() const { return all.empty(); }
        size_t getSize() const { return all.size(); }
    };
    PlayerList players;
    PlayerList const& GetPlayers() const { return players; }
    bool IsDungeon() const { return false; }
    bool IsBattlegroundOrArena() const { return true; }
    bool IsBattleground() const { return true; }
    ZLiquidStatus GetLiquidStatus(uint32, float, float, float, uint8, LiquidData* = nullptr, float = 0.0f) const { return ZLiquidStatus(0); }
    template <class... A> void GetFullTerrainStatusForPosition(A&&...) const {}
    GameObject* GetGameObject(ObjectGuid const&) const { return nullptr; }
};

enum class BattlegroundNodeStatus : uint8 { Neutral, FriendlyControlled, EnemyControlled, FriendlyContested, EnemyContested, FriendlyUnderAttack };
struct BattlegroundNodeObjective { uint32 NodeId = 0; BattlegroundNodeStatus Status = BattlegroundNodeStatus::Neutral; Position Location; ObjectGuid BannerGuid; float CaptureRadius = 0.0f; };
struct BattlegroundDropExit { Position IslandCentre; float IslandRadius = 0.0f; float IslandMinZ = 0.0f; Position Edge; Position Landing; };
struct BattlegroundBotOrders { Position Post; ObjectGuid Target; bool Retreat = false; bool Ride = false; uint32 RecallSpell = 0; };

class Battleground {
public:
    virtual ~Battleground() = default;
    static std::string GetPlayerDisplayName(Player const* player);
    BattlegroundStatus GetStatus() const { return STATUS_IN_PROGRESS; }
    BattlegroundTypeId GetTypeID(bool = false) const { return BATTLEGROUND_AA; }
    bool isArena() const { return false; }
    bool IsSquadMatch() const { return false; }
    bool AreTeammates(Player const* a, Player const* b) const { return a->team == b->team; }
    bool AreTeammates(ObjectGuid const&, ObjectGuid const&) const { return false; }
    uint32 GetPlayerTeam(ObjectGuid const& guid) const;
    ObjectGuid GetFlagPickerGUID(int32 = -1) const { return ObjectGuid::Empty; }
    ObjectGuid GetFlagPickupGUID(ObjectGuid const&) const { return ObjectGuid::Empty; }
    ObjectGuid GetFlagPickupGUID(Player const*) const { return ObjectGuid::Empty; }
    void GetObjectiveCarriers(std::vector<ObjectGuid>&) const {}
    template <class... A> bool GetNodeObjective(A&&...) const { return false; }
    template <class... A> void GetDropExits(A&&...) const {}
    bool GetBotOrders(Player*, BattlegroundBotOrders&) const { return false; }
    void const* GetTravelMap() const { return nullptr; }
    bool OwnsPreparationState(Player const*) const { return true; }     // so that nobody leaves the field to drink
    std::unordered_map<uint64, int> const& GetPlayers() const { static std::unordered_map<uint64, int> const none; return none; }
};

enum { BG_WS_FLAG_STATE_ON_BASE = 1 };
class BattlegroundWS : public Battleground { public: uint8 GetFlagState(uint32) const { return BG_WS_FLAG_STATE_ON_BASE; } };
class BattlegroundTP : public Battleground { public: uint8 GetFlagState(uint32) const { return BG_WS_FLAG_STATE_ON_BASE; } };
namespace BattlegroundMgr { inline uint8 BGArenaType(BattlegroundQueueTypeId const&) { return 0; } }

namespace ObjectAccessor {
Unit* GetUnit(WorldObject const& from, ObjectGuid const& guid);
Player* GetPlayer(WorldObject const& from, ObjectGuid const& guid);
Player* GetPlayer(Map const* map, ObjectGuid const& guid);
Player* FindConnectedPlayer(ObjectGuid const& guid);
Creature* GetCreature(WorldObject const& from, ObjectGuid const& guid);
inline GameObject* GetGameObject(WorldObject const&, ObjectGuid const&) { return nullptr; }
}

struct InstanceTemplate { bool AllowMount = false; };
class ObjectMgr {
public:
    InstanceTemplate const* GetInstanceTemplate(uint32) const { return nullptr; }
    CreatureTemplate const* GetCreatureTemplate(uint32) const { return nullptr; }
};
inline ObjectMgr* HostObjects() { static ObjectMgr one; return &one; }
#define sObjectMgr HostObjects()

// The settings of the realm: as they are written in the code, but for what turns the bots on.
class ConfigMgr {
public:
    bool GetBoolDefault(std::string const& name, bool value) const { return value || name.find("Enable") != std::string::npos || name.find("PvpC") != std::string::npos; }
    int32 GetIntDefault(std::string const&, int32 value) const { return value; }
    float GetFloatDefault(std::string const&, float value) const { return value; }
};
inline ConfigMgr* HostConfig() { static ConfigMgr one; return &one; }
#define sConfigMgr HostConfig()

enum { CONFIG_CENTURION_FEAR_OTHERS_BREAK_INSTANTLY };
class World { public: bool getBoolConfig(int) const { return true; } };
inline World* HostWorld() { static World one; return &one; }
#define sWorld HostWorld()

struct TalentEntry { uint32 ID = 0; uint32 TabID = 0; std::array<uint32, MAX_TALENT_RANK> SpellRank{}; };
extern std::vector<TalentEntry const*> sTalentStore;
struct ChrClassesEntry { uint32 SpellClassSet = 0; };
struct ChrClassesStore { ChrClassesEntry const* LookupEntry(uint32 id) const; };
extern ChrClassesStore sChrClassesStore;

namespace DoubleJump { constexpr uint32 SPELL_TALENT = 81540; }
