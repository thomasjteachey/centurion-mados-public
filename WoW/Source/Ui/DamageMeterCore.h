#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

// The counting behind C_DamageMeter (WoW Forever's Blizzard_DamageMeter reads everything from
// that API). This half knows nothing about the client: Ui/DamageMeter.cpp turns each combat log
// entry into an Event and asks it for the tables the Lua wants. It builds on its own for the unit
// test (tc-lplus clientedits/mados/test_damage_meter.cpp).
namespace DamageMeter {

// Enum.DamageMeterType
enum Type : int32_t {
    DamageDone = 0,
    Dps = 1,
    HealingDone = 2,
    Hps = 3,
    Absorbs = 4,
    Interrupts = 5,
    Dispels = 6,
    DamageTaken = 7,
    AvoidableDamageTaken = 8,
    Deaths = 9,
    EnemyDamageTaken = 10,
    NumTypes = 11,
};

// Enum.DamageMeterSessionType
enum SessionType : int32_t {
    Overall = 0,
    Current = 1,
    Expired = 2,
};

// Enum.DamageMeterSourceDisplayType
enum SourceDisplayType : int32_t {
    DisplayNone = 0,
    DisplayAlly = 1,
    DisplayEnemy = 2,
};

// Enum.DamageMeterStorageType: what is counted. Several meter types read one storage.
enum Storage : int32_t {
    StoreDamage = 0,
    StoreHealingAndAbsorbs = 1,
    StoreAbsorbs = 2,
    StoreInterrupts = 3,
    StoreDispels = 4,
    StoreDamageTaken = 5,
    StoreAvoidableDamageTaken = 6,
    StoreDeaths = 7,
    StoreEnemyDamageTaken = 8,
    NumStorage = 9,
};

Storage StorageFor(int32_t type);

// Combat log unit flags (COMBATLOG_OBJECT_*), as the 3.3.5 client sets them.
enum UnitFlags : uint32_t {
    FlagMine = 0x1,
    FlagParty = 0x2,
    FlagRaid = 0x4,
    FlagOutsider = 0x8,
    FlagGroup = FlagMine | FlagParty | FlagRaid,
    FlagFriendly = 0x10,
    FlagNeutral = 0x20,
    FlagHostile = 0x40,
    FlagControlPlayer = 0x100,
    FlagControlNpc = 0x200,
    FlagTypePlayer = 0x400,
    FlagTypeNpc = 0x800,
    FlagTypePet = 0x1000,
    FlagTypeGuardian = 0x2000,
    FlagTypeObject = 0x4000,
};

// One side of a combat log entry. A pet, guardian, totem or trap is credited to its owner: guid,
// name, classId and the rest then describe the owner, and petGuid / petName the unit that acted.
struct Unit {
    uint64_t guid = 0;
    uint32_t creatureId = 0;      // creatures only; players have 0
    std::string name;
    uint32_t flags = 0;           // of the unit that acted
    uint8_t classId = 0;          // ChrClasses id of a player, 0 for a creature
    uint8_t classification = 0;   // 0 normal, 1 elite, 2 rare elite, 3 world boss, 4 rare, 5 trivial
    uint8_t faction = 0;          // 0 none, 1 Alliance, 2 Horde
    bool isLocalPlayer = false;
    bool isBoss = false;          // a hostile boss: an unnamed session takes its name
    uint64_t petGuid = 0;
    uint32_t petCreatureId = 0;
    std::string petName;
};

enum class Kind : uint8_t {
    Damage,       // amount is what landed (the log's amount, overkill included)
    Heal,         // amount, overheal
    Absorb,       // source's shield took amount off a hit on dest; spellId is the shield
    Interrupt,    // spellId interrupted a cast of dest
    Dispel,       // spellId removed or stole an aura of dest
    Death,        // dest died
};

// Which log line a damage event came from: the death recap names them differently.
enum class DamageLine : uint8_t {
    Swing,
    Range,
    Spell,
    Environmental,
};

struct Event {
    Kind kind = Kind::Damage;
    double time = 0;              // seconds, any steady clock
    Unit source;                  // guid 0: no source (the environment)
    Unit dest;
    int32_t spellId = 0;
    int64_t amount = 0;
    int64_t overkill = 0;
    int64_t overheal = 0;
    // Damage only, for the death recap.
    DamageLine line = DamageLine::Spell;
    int32_t school = 0;
    int64_t absorbed = 0;
    int64_t resisted = 0;
    int64_t blocked = 0;
    int64_t destHealth = 0;       // after the hit, 0 when unknown
    int64_t destMaxHealth = 0;
    std::string environmentalType;
    // The source may not count as damage done (a destructible building has no victim to list).
    bool noVictim = false;
};

// ---- what C_DamageMeter returns ------------------------------------------------------------

// DamageMeterAvailableCombatSession
struct AvailableSession {
    int32_t sessionId = 0;
    std::string name;             // empty: the Lua shows "Combat <id>"
    double durationSeconds = 0;
};

// DamageMeterCombatSource
struct CombatSource {
    uint64_t guid = 0;            // 0: a creature, known by creatureId
    uint32_t creatureId = 0;
    std::string name;
    uint8_t classId = 0;
    uint8_t classification = 0;
    uint8_t faction = 0;
    bool isLocalPlayer = false;
    int32_t displayType = DisplayNone;
    double totalAmount = 0;
    double amountPerSecond = 0;
    int32_t deathRecapId = 0;
    double deathTimeSeconds = 0;
};

// DamageMeterCombatSession
struct CombatSession {
    std::vector<CombatSource> sources;
    double maxAmount = 0;
    double totalAmount = 0;
    double durationSeconds = 0;
    bool hasDuration = false;
};

// DamageMeterCombatSpell, with its DamageMeterCombatSpellUnitDetails
struct CombatSpell {
    int32_t spellId = 0;
    double totalAmount = 0;
    double amountPerSecond = 0;
    std::string creatureName;     // the pet that cast it
    double overkillAmount = 0;
    std::string unitName;         // the other unit, where the row is about one
    uint8_t unitClassId = 0;
    uint8_t unitClassification = 0;
    bool isPet = false;
    bool isMob = false;
};

// DamageMeterCombatSessionSource
struct CombatSessionSource {
    std::vector<CombatSpell> spells;
    double maxAmount = 0;
    double totalAmount = 0;
};

// C_DeathRecap: the hits that led to a death, the killing blow first.
struct RecapEvent {
    double timestamp = 0;
    DamageLine line = DamageLine::Spell;
    int32_t spellId = 0;
    std::string environmentalType;
    int64_t amount = 0;
    int64_t overkill = 0;
    int64_t absorbed = 0;
    int64_t resisted = 0;
    int64_t blocked = 0;
    int32_t school = 0;
    std::string sourceName;
    int64_t currentHealth = 0;
};

struct Recap {
    int32_t id = 0;
    int64_t maxHealth = 0;
    std::vector<RecapEvent> events;
};

// What changed since the last TakeChanges: the client turns it into Forever's three events.
struct Changes {
    uint32_t types = 0;           // bit per Type whose numbers moved
    int32_t sessionId = 0;        // the session they moved in
    bool currentChanged = false;  // DAMAGE_METER_CURRENT_SESSION_UPDATED
    bool reset = false;           // DAMAGE_METER_RESET
};

// Whose shield took a hit. The 3.3.5 log says how much of a hit was absorbed but not by which
// shield, so the shields on each unit are followed from their aura lines: a hit is credited to the
// shield that just broke, or else to the oldest one still up.
class ShieldTracker {
public:
    // The aura's removal reaches the client just before the hit that broke it.
    static constexpr double kBrokenGrace = 1.0;

    void Applied(uint64_t dest, const Unit& caster, int32_t spellId, double now);
    // casterGuid 0: whoever cast it.
    void Removed(uint64_t dest, uint64_t casterGuid, int32_t spellId, double now);
    bool Credit(uint64_t dest, double now, Unit& caster, int32_t& spellId);
    void Clear();

private:
    struct Shield {
        Unit caster;
        uint64_t casterGuid = 0;  // of the unit that cast it, not of its owner
        int32_t spellId = 0;
        double removedAt = -1;
    };

    std::unordered_map<uint64_t, std::vector<Shield>> m_shields;
};

class Meter {
public:
    // How long a session outlasts its last sign of combat. The hit that starts a fight reaches the
    // client before the combat flag does, and a group member can still be fighting.
    static constexpr double kCombatGrace = 2.0;
    // Sessions kept for the menu. Older ones only remain in Overall.
    static constexpr size_t kMaxSessions = 30;
    static constexpr size_t kRecapEvents = 5;
    static constexpr size_t kMaxRecaps = 200;
    // A boss named this long before the fight opens still names it.
    static constexpr double kBossLead = 10.0;

    Meter();

    // Whether the player or anyone in the group is flagged in combat.
    void SetGroupInCombat(bool inCombat, double now);
    // A battleground, an arena match or a Violet Hold run: all of its fighting is one session
    // with its name. key tells one match from the next (0 = not in one).
    void SetMatch(uint32_t key, const std::string& name, bool listEnemyPlayers, double now);
    // The encounter frame engaged a boss.
    void NoteBoss(const std::string& name, double now);
    void OnEvent(const Event& event);
    // Call often: closes a session whose fight has ended.
    void Tick(double now);
    void Reset();

    std::vector<AvailableSession> GetAvailableSessions(double now) const;
    bool GetSessionFromType(int32_t sessionType, int32_t type, double now, CombatSession& out) const;
    bool GetSessionFromId(int32_t sessionId, int32_t type, double now, CombatSession& out) const;
    bool GetSourceFromType(int32_t sessionType, int32_t type, uint64_t guid, uint32_t creatureId, double now, CombatSessionSource& out) const;
    bool GetSourceFromId(int32_t sessionId, int32_t type, uint64_t guid, uint32_t creatureId, double now, CombatSessionSource& out) const;
    // False when there is nothing to time (no session of that type yet).
    bool GetSessionDuration(int32_t sessionType, double now, double& seconds) const;
    const Recap* GetRecap(int32_t recapId) const;

    Changes TakeChanges();

    // The session numbers are counting in, 0 when none is open.
    int32_t OpenSessionId() const;
    // The newest session, open or not; 0 before the first.
    int32_t CurrentSessionId() const;

private:
    struct SpellStat {
        int32_t spellId = 0;
        double amount = 0;
        double overkill = 0;
        std::string creatureName;
        std::string unitName;
        uint8_t unitClassId = 0;
        uint8_t unitClassification = 0;
        bool isPet = false;
        bool isMob = false;
    };

    struct SourceStat {
        uint64_t guid = 0;
        uint32_t creatureId = 0;
        std::string name;
        uint8_t classId = 0;
        uint8_t classification = 0;
        uint8_t faction = 0;
        bool isLocalPlayer = false;
        int32_t displayType = DisplayNone;
        double total = 0;
        uint64_t order = 0;       // first seen, for a steady order among equals
        std::unordered_map<std::string, SpellStat> spells;
    };

    struct Death {
        uint64_t guid = 0;
        std::string name;
        uint8_t classId = 0;
        uint8_t faction = 0;
        bool isLocalPlayer = false;
        int32_t displayType = DisplayNone;
        int32_t recapId = 0;
        double timeSeconds = 0;   // into the session
    };

    struct Session {
        int32_t id = 0;
        std::string name;
        uint32_t matchKey = 0;
        bool open = false;
        double closedSeconds = 0; // fighting time of the stretches already over
        double stretchStart = 0;  // of the stretch in progress
        std::unordered_map<std::string, SourceStat> storage[NumStorage];
        std::vector<Death> deaths;
        bool HasData() const;
        double Duration(double now) const;
    };

    struct History {
        std::deque<RecapEvent> events;
        int64_t maxHealth = 0;
    };

    static std::string SourceKey(const Unit& unit);
    bool Listed(const Unit& unit, int32_t& displayType) const;
    bool OpensSession(const Event& event) const;
    void Open(double now);
    void Close(double now);
    Session* OpenSession();
    void Add(Storage storage, const Unit& who, int32_t displayType, const std::string& spellKey, const SpellStat& row, double amount, double overkill);
    void AddTo(Session& session, Storage storage, const Unit& who, int32_t displayType, const std::string& spellKey, const SpellStat& row, double amount, double overkill);
    void Dirty(int32_t type);
    void RecordDeath(const Event& event, int32_t displayType);
    const Session* Find(int32_t sessionId) const;
    const Session* ByType(int32_t sessionType) const;
    void FillSession(const Session& session, int32_t type, bool overall, double now, CombatSession& out) const;
    void FillSource(const Session& session, int32_t type, uint64_t guid, uint32_t creatureId, double now, CombatSessionSource& out) const;

    std::deque<Session> m_sessions;   // oldest first; the last may be open
    Session m_overall;
    int32_t m_nextId = 1;
    uint64_t m_order = 0;
    bool m_groupInCombat = false;
    double m_lastActivity = 0;        // last sign of combat while a session is open
    uint32_t m_matchKey = 0;
    std::string m_matchName;
    bool m_listEnemyPlayers = false;
    std::string m_bossName;
    double m_bossTime = -1e9;
    std::unordered_map<uint64_t, History> m_history;
    std::deque<Recap> m_recaps;
    int32_t m_nextRecapId = 1;
    Changes m_changes;
};

}
