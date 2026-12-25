#include "WoW/Source/Ui/DamageMeterCore.h"

#include <algorithm>
#include <cstdio>

namespace DamageMeter {
namespace {
constexpr uint32_t kAllTypes = (1u << NumTypes) - 1;

std::string Hex(uint64_t value) {
    char text[20];
    std::snprintf(text, sizeof(text), "%llx", static_cast<unsigned long long>(value));
    return text;
}

// The unit that acted, where a Unit is credited to its owner.
Unit Acting(const Unit& unit) {
    if (!unit.petGuid) {
        return unit;
    }
    Unit self = unit;
    self.guid = unit.petGuid;
    self.creatureId = unit.petCreatureId;
    self.name = unit.petName;
    self.classId = 0;
    self.classification = 0;
    self.isLocalPlayer = false;
    self.petGuid = 0;
    self.petCreatureId = 0;
    self.petName.clear();
    return self;
}

bool IsGroup(const Unit& unit) {
    return (unit.flags & FlagGroup) != 0;
}

template <typename Row>
void SortRows(std::vector<Row>& rows, const std::vector<uint64_t>& order) {
    std::vector<size_t> index(rows.size());
    for (size_t i = 0; i < index.size(); i++) {
        index[i] = i;
    }
    std::stable_sort(index.begin(), index.end(), [&](size_t a, size_t b) {
        if (rows[a].totalAmount != rows[b].totalAmount) {
            return rows[a].totalAmount > rows[b].totalAmount;
        }
        return order[a] < order[b];
    });
    std::vector<Row> sorted;
    sorted.reserve(rows.size());
    for (size_t i : index) {
        sorted.push_back(std::move(rows[i]));
    }
    rows.swap(sorted);
}
}

Storage StorageFor(int32_t type) {
    switch (type) {
        case DamageDone:
        case Dps:
            return StoreDamage;
        case HealingDone:
        case Hps:
            return StoreHealingAndAbsorbs;
        case Absorbs:
            return StoreAbsorbs;
        case Interrupts:
            return StoreInterrupts;
        case Dispels:
            return StoreDispels;
        case DamageTaken:
            return StoreDamageTaken;
        case AvoidableDamageTaken:
            return StoreAvoidableDamageTaken;
        case Deaths:
            return StoreDeaths;
        case EnemyDamageTaken:
            return StoreEnemyDamageTaken;
        default:
            return NumStorage;
    }
}

void ShieldTracker::Applied(uint64_t dest, const Unit& caster, int32_t spellId, double now) {
    (void)now;
    const uint64_t casterGuid = caster.petGuid ? caster.petGuid : caster.guid;
    std::vector<Shield>& shields = m_shields[dest];
    for (Shield& shield : shields) {
        if (shield.spellId == spellId && shield.casterGuid == casterGuid) {
            // cast again: the same shield, still in its place in the queue
            shield.removedAt = -1;
            shield.caster = caster;
            return;
        }
    }
    Shield shield;
    shield.caster = caster;
    shield.casterGuid = casterGuid;
    shield.spellId = spellId;
    shields.push_back(std::move(shield));
}

void ShieldTracker::Removed(uint64_t dest, uint64_t casterGuid, int32_t spellId, double now) {
    auto found = m_shields.find(dest);
    if (found == m_shields.end()) {
        return;
    }
    for (Shield& shield : found->second) {
        if (shield.spellId == spellId && shield.removedAt < 0 && (!casterGuid || shield.casterGuid == casterGuid)) {
            shield.removedAt = now;
            return;
        }
    }
}

bool ShieldTracker::Credit(uint64_t dest, double now, Unit& caster, int32_t& spellId) {
    auto found = m_shields.find(dest);
    if (found == m_shields.end()) {
        return false;
    }
    std::vector<Shield>& shields = found->second;
    shields.erase(std::remove_if(shields.begin(), shields.end(), [&](const Shield& shield) {
        return shield.removedAt >= 0 && now - shield.removedAt > kBrokenGrace;
    }), shields.end());
    if (shields.empty()) {
        m_shields.erase(found);
        return false;
    }
    const Shield* pick = nullptr;
    for (const Shield& shield : shields) {
        if (shield.removedAt >= 0) {
            pick = &shield;
            break;
        }
    }
    if (!pick) {
        pick = &shields.front();
    }
    caster = pick->caster;
    spellId = pick->spellId;
    return true;
}

void ShieldTracker::Clear() {
    m_shields.clear();
}

bool Meter::Session::HasData() const {
    if (!this->deaths.empty()) {
        return true;
    }
    for (const auto& sources : this->storage) {
        if (!sources.empty()) {
            return true;
        }
    }
    return false;
}

double Meter::Session::Duration(double now) const {
    double seconds = this->closedSeconds;
    if (this->open && now > this->stretchStart) {
        seconds += now - this->stretchStart;
    }
    return seconds;
}

Meter::Meter() = default;

std::string Meter::SourceKey(const Unit& unit) {
    if (unit.creatureId) {
        return "c" + std::to_string(unit.creatureId);
    }
    if (unit.guid) {
        return "p" + Hex(unit.guid);
    }
    return "n" + unit.name;
}

// Whose numbers the meter shows: the player's group, and in a match the enemy team's players.
bool Meter::Listed(const Unit& unit, int32_t& displayType) const {
    if (unit.flags & FlagGroup) {
        displayType = DisplayAlly;
        return true;
    }
    if (m_listEnemyPlayers && (unit.flags & FlagControlPlayer) && (unit.flags & FlagHostile)) {
        displayType = DisplayEnemy;
        return true;
    }
    displayType = DisplayNone;
    return false;
}

// A hit between the group and someone outside it is a fight.
bool Meter::OpensSession(const Event& event) const {
    if (event.kind != Kind::Damage || !event.source.guid || !event.dest.guid) {
        return false;
    }
    return IsGroup(event.source) != IsGroup(event.dest);
}

Meter::Session* Meter::OpenSession() {
    if (m_sessions.empty() || !m_sessions.back().open) {
        return nullptr;
    }
    return &m_sessions.back();
}

int32_t Meter::OpenSessionId() const {
    return m_sessions.empty() || !m_sessions.back().open ? 0 : m_sessions.back().id;
}

int32_t Meter::CurrentSessionId() const {
    return m_sessions.empty() ? 0 : m_sessions.back().id;
}

void Meter::Open(double now) {
    m_lastActivity = now;
    m_overall.open = true;
    m_overall.stretchStart = now;

    if (m_matchKey && !m_sessions.empty() && m_sessions.back().matchKey == m_matchKey) {
        // The match goes on: its session takes the next stretch of fighting too.
        Session& session = m_sessions.back();
        session.open = true;
        session.stretchStart = now;
        return;
    }

    Session session;
    session.id = m_nextId++;
    session.matchKey = m_matchKey;
    session.open = true;
    session.stretchStart = now;
    if (m_matchKey) {
        session.name = m_matchName;
    } else if (!m_bossName.empty() && now - m_bossTime <= kBossLead) {
        session.name = m_bossName;
    }
    m_bossName.clear();
    m_sessions.push_back(std::move(session));
    while (m_sessions.size() > kMaxSessions) {
        m_sessions.pop_front();
    }
    if (m_history.size() > 512) {
        m_history.clear();
    }
    m_changes.currentChanged = true;
}

void Meter::Close(double now) {
    Session* session = this->OpenSession();
    if (!session) {
        return;
    }
    const double stretch = std::max(0.0, now - session->stretchStart);
    session->closedSeconds += stretch;
    session->open = false;
    m_overall.closedSeconds += std::max(0.0, now - m_overall.stretchStart);
    m_overall.open = false;

    // The last numbers per second are final now.
    m_changes.types |= kAllTypes;
    m_changes.sessionId = session->id;

    if (!session->HasData() && !session->matchKey) {
        // Flagged in combat and nothing happened: not a fight worth a line in the menu.
        m_overall.closedSeconds = std::max(0.0, m_overall.closedSeconds - stretch);
        m_nextId = session->id;
        m_sessions.pop_back();
        m_changes.sessionId = 0;
        m_changes.currentChanged = true;
    }
}

void Meter::SetGroupInCombat(bool inCombat, double now) {
    const bool was = m_groupInCombat;
    m_groupInCombat = inCombat;
    if (inCombat) {
        if (!this->OpenSession()) {
            this->Open(now);
        }
        m_lastActivity = now;
    } else if (was && this->OpenSession() && now > m_lastActivity) {
        // Only the moment combat ends: this is asked every poll, and the fight closes a while after.
        m_lastActivity = now;
    }
}

void Meter::SetMatch(uint32_t key, const std::string& name, bool listEnemyPlayers, double now) {
    if (key == m_matchKey) {
        if (key) {
            m_matchName = name;
            m_listEnemyPlayers = listEnemyPlayers;
            if (!name.empty() && !m_sessions.empty() && m_sessions.back().matchKey == key && m_sessions.back().name.empty()) {
                m_sessions.back().name = name;
            }
        }
        return;
    }
    // Leaving or entering a match ends whatever was being counted.
    if (this->OpenSession()) {
        this->Close(m_groupInCombat ? now : m_lastActivity);
    }
    m_matchKey = key;
    m_matchName = key ? name : std::string();
    m_listEnemyPlayers = key && listEnemyPlayers;
}

void Meter::NoteBoss(const std::string& name, double now) {
    if (name.empty()) {
        return;
    }
    Session* session = this->OpenSession();
    if (session) {
        if (!session->matchKey && session->name.empty()) {
            session->name = name;
        }
        return;
    }
    m_bossName = name;
    m_bossTime = now;
}

void Meter::Tick(double now) {
    if (!this->OpenSession()) {
        return;
    }
    if (m_groupInCombat) {
        m_lastActivity = now;
    } else if (now - m_lastActivity >= kCombatGrace) {
        this->Close(m_lastActivity);
    }
}

void Meter::Reset() {
    m_sessions.clear();
    m_overall = Session();
    m_nextId = 1;
    m_order = 0;
    m_bossName.clear();
    m_bossTime = -1e9;
    m_history.clear();
    m_recaps.clear();
    m_changes = Changes();
    m_changes.reset = true;
    // m_groupInCombat stays: a fight in progress opens session 1 at the next sign of it.
}

void Meter::Dirty(int32_t type) {
    m_changes.types |= 1u << type;
    m_changes.sessionId = this->OpenSessionId();
}

void Meter::AddTo(Session& session, Storage storage, const Unit& who, int32_t displayType, const std::string& spellKey, const SpellStat& row, double amount, double overkill) {
    auto inserted = session.storage[storage].try_emplace(SourceKey(who));
    SourceStat& source = inserted.first->second;
    if (inserted.second) {
        source.guid = who.creatureId ? 0 : who.guid;
        source.creatureId = who.creatureId;
        source.order = ++m_order;
    }
    // A name the client had to ask the server for is empty on the first lines.
    if (!who.name.empty()) {
        source.name = who.name;
    }
    if (who.classId) {
        source.classId = who.classId;
    }
    if (who.faction) {
        source.faction = who.faction;
    }
    source.classification = who.classification;
    source.isLocalPlayer = who.isLocalPlayer;
    source.displayType = displayType;
    source.total += amount;

    auto spell = source.spells.try_emplace(spellKey, row);
    spell.first->second.amount += amount;
    spell.first->second.overkill += overkill;
    if (!row.unitName.empty()) {
        spell.first->second.unitName = row.unitName;
    }
}

void Meter::Add(Storage storage, const Unit& who, int32_t displayType, const std::string& spellKey, const SpellStat& row, double amount, double overkill) {
    Session* session = this->OpenSession();
    if (!session) {
        return;
    }
    this->AddTo(*session, storage, who, displayType, spellKey, row, amount, overkill);
    this->AddTo(m_overall, storage, who, displayType, spellKey, row, amount, overkill);
}

void Meter::RecordDeath(const Event& event, int32_t displayType) {
    Session* session = this->OpenSession();
    if (!session) {
        return;
    }
    const Unit& who = event.dest;

    Recap recap;
    recap.id = m_nextRecapId++;
    auto history = m_history.find(who.guid);
    if (history != m_history.end()) {
        recap.maxHealth = history->second.maxHealth;
        // the killing blow first
        recap.events.assign(history->second.events.rbegin(), history->second.events.rend());
        m_history.erase(history);
    }
    m_recaps.push_back(std::move(recap));
    while (m_recaps.size() > kMaxRecaps) {
        m_recaps.pop_front();
    }

    Death death;
    death.guid = who.guid;
    death.name = who.name;
    death.classId = who.classId;
    death.faction = who.faction;
    death.isLocalPlayer = who.isLocalPlayer;
    death.displayType = displayType;
    death.recapId = m_recaps.back().id;
    death.timeSeconds = session->Duration(event.time);
    session->deaths.push_back(death);
    m_overall.deaths.push_back(death);
    this->Dirty(Deaths);
}

// Training dummies have a health of 1 to 3 and shrug off every blow, but the server still calls
// all of it beyond that health overkill. There it is the damage done. Two older dummies do the
// same with the health of a level 1 creature.
static bool OutlivesEveryBlow(const Event& event) {
    constexpr uint32_t kTheramoreCombatDummy = 4952;
    constexpr uint32_t kHellfireTrainingDummy = 17578;
    const uint32_t entry = event.dest.creatureId;
    return entry && ((event.destMaxHealth > 0 && event.destMaxHealth <= 3) || entry == kTheramoreCombatDummy || entry == kHellfireTrainingDummy);
}

void Meter::OnEvent(const Event& event) {
    const bool fight = this->OpensSession(event);
    if (!this->OpenSession()) {
        if (!fight) {
            return;
        }
        this->Open(event.time);
    }
    if (fight && event.time > m_lastActivity) {
        m_lastActivity = event.time;
    }

    int32_t sourceDisplay = DisplayNone;
    int32_t destDisplay = DisplayNone;
    const bool sourceListed = event.source.guid && this->Listed(event.source, sourceDisplay);
    const bool destListed = event.dest.guid && this->Listed(event.dest, destDisplay);
    const bool sourceGroup = IsGroup(event.source);
    const bool destGroup = IsGroup(event.dest);
    const std::string spell = std::to_string(event.spellId);

    switch (event.kind) {
        case Kind::Damage: {
            if ((event.dest.isBoss && sourceGroup) || (event.source.isBoss && destGroup)) {
                this->NoteBoss(event.dest.isBoss ? event.dest.name : event.source.name, event.time);
            }

            const double overkill = OutlivesEveryBlow(event) ? 0.0 : static_cast<double>(std::max<int64_t>(0, event.overkill));
            const double amount = std::max(0.0, static_cast<double>(event.amount) - overkill);
            Unit attacker = Acting(event.source);
            if (!attacker.guid && attacker.name.empty()) {
                // falling, drowning, lava: the row is named after what did it
                attacker.name = event.environmentalType;
            }
            const Unit victim = Acting(event.dest);

            if (sourceListed) {
                // Not damage done: hits on the source's own side.
                const bool ownSide = sourceDisplay == DisplayAlly ? destGroup : !destGroup;
                if (!ownSide || event.noVictim) {
                    SpellStat row;
                    row.spellId = event.spellId;
                    row.creatureName = event.source.petName;
                    this->Add(StoreDamage, event.source, sourceDisplay, spell + "|" + event.source.petName, row, amount, overkill);
                    this->Dirty(DamageDone);
                    this->Dirty(Dps);

                    if (sourceDisplay == DisplayAlly && event.dest.guid && !event.noVictim) {
                        // Who hurt this enemy: one row per group member.
                        SpellStat who;
                        who.unitName = event.source.name;
                        who.unitClassId = event.source.classId;
                        this->Add(StoreEnemyDamageTaken, victim, DisplayEnemy, SourceKey(event.source), who, amount, overkill);
                        this->Dirty(EnemyDamageTaken);
                    }
                }
            }

            // A pet's wounds are not its owner's.
            if (destListed && !event.dest.petGuid && !event.noVictim) {
                SpellStat row;
                row.spellId = event.spellId;
                row.unitName = attacker.name;
                row.unitClassId = attacker.classId;
                row.unitClassification = attacker.classification;
                row.isPet = event.source.petGuid != 0 || (event.source.flags & (FlagTypePet | FlagTypeGuardian)) != 0;
                row.isMob = (event.source.flags & FlagControlNpc) != 0;
                this->Add(StoreDamageTaken, event.dest, destDisplay, spell + "|" + SourceKey(attacker), row, amount, overkill);
                this->Dirty(DamageTaken);

                if (event.dest.flags & FlagTypePlayer) {
                    History& history = m_history[event.dest.guid];
                    RecapEvent hit;
                    hit.timestamp = event.time;
                    hit.line = event.line;
                    hit.spellId = event.spellId;
                    hit.environmentalType = event.environmentalType;
                    hit.amount = event.amount;
                    hit.overkill = event.overkill;
                    hit.absorbed = event.absorbed;
                    hit.resisted = event.resisted;
                    hit.blocked = event.blocked;
                    hit.school = event.school;
                    hit.sourceName = attacker.name;
                    hit.currentHealth = event.destHealth;
                    history.events.push_back(std::move(hit));
                    while (history.events.size() > kRecapEvents) {
                        history.events.pop_front();
                    }
                    if (event.destMaxHealth > 0) {
                        history.maxHealth = event.destMaxHealth;
                    }
                }
            }
            break;
        }

        case Kind::Heal: {
            const double amount = static_cast<double>(event.amount - std::max<int64_t>(0, event.overheal));
            if (sourceListed && amount > 0) {
                SpellStat row;
                row.spellId = event.spellId;
                row.creatureName = event.source.petName;
                this->Add(StoreHealingAndAbsorbs, event.source, sourceDisplay, spell + "|" + event.source.petName, row, amount, 0);
                this->Dirty(HealingDone);
                this->Dirty(Hps);
            }
            break;
        }

        case Kind::Absorb: {
            if (sourceListed && event.amount > 0) {
                SpellStat row;
                row.spellId = event.spellId;
                row.creatureName = event.source.petName;
                const double amount = static_cast<double>(event.amount);
                this->Add(StoreHealingAndAbsorbs, event.source, sourceDisplay, spell + "|" + event.source.petName, row, amount, 0);
                this->Add(StoreAbsorbs, event.source, sourceDisplay, spell + "|" + event.source.petName, row, amount, 0);
                this->Dirty(HealingDone);
                this->Dirty(Hps);
                this->Dirty(Absorbs);
            }
            break;
        }

        case Kind::Interrupt:
        case Kind::Dispel: {
            if (sourceListed) {
                SpellStat row;
                row.spellId = event.spellId;
                row.creatureName = event.source.petName;
                const bool interrupt = event.kind == Kind::Interrupt;
                this->Add(interrupt ? StoreInterrupts : StoreDispels, event.source, sourceDisplay, spell + "|" + event.source.petName, row, 1, 0);
                this->Dirty(interrupt ? Interrupts : Dispels);
            }
            break;
        }

        case Kind::Death: {
            if (destListed && !event.dest.petGuid && (event.dest.flags & FlagTypePlayer)) {
                this->RecordDeath(event, destDisplay);
            } else {
                m_history.erase(event.dest.guid);
            }
            break;
        }
    }
}

Changes Meter::TakeChanges() {
    Changes changes = m_changes;
    m_changes = Changes();
    return changes;
}

const Meter::Session* Meter::Find(int32_t sessionId) const {
    for (const Session& session : m_sessions) {
        if (session.id == sessionId) {
            return &session;
        }
    }
    return nullptr;
}

const Meter::Session* Meter::ByType(int32_t sessionType) const {
    if (sessionType == Overall) {
        return &m_overall;
    }
    if (sessionType == Current && !m_sessions.empty()) {
        return &m_sessions.back();
    }
    return nullptr;
}

std::vector<AvailableSession> Meter::GetAvailableSessions(double now) const {
    std::vector<AvailableSession> list;
    list.reserve(m_sessions.size());
    for (const Session& session : m_sessions) {
        AvailableSession entry;
        entry.sessionId = session.id;
        entry.name = session.name;
        entry.durationSeconds = session.Duration(now);
        list.push_back(std::move(entry));
    }
    return list;
}

void Meter::FillSession(const Session& session, int32_t type, bool overall, double now, CombatSession& out) const {
    const double duration = session.Duration(now);
    out.durationSeconds = duration;
    out.hasDuration = true;

    if (type == Deaths) {
        for (const Death& death : session.deaths) {
            CombatSource row;
            row.guid = death.guid;
            row.name = death.name;
            row.classId = death.classId;
            row.faction = death.faction;
            row.isLocalPlayer = death.isLocalPlayer;
            row.displayType = death.displayType;
            row.totalAmount = 1;
            row.deathRecapId = death.recapId;
            // Overall has no clock a death could be timed on.
            row.deathTimeSeconds = overall ? -1 : death.timeSeconds;
            out.sources.push_back(std::move(row));
        }
        out.totalAmount = static_cast<double>(out.sources.size());
        out.maxAmount = out.sources.empty() ? 0 : 1;
        return;
    }

    const Storage storage = StorageFor(type);
    if (storage >= NumStorage) {
        return;
    }
    std::vector<uint64_t> order;
    for (const auto& entry : session.storage[storage]) {
        const SourceStat& source = entry.second;
        CombatSource row;
        row.guid = source.guid;
        row.creatureId = source.creatureId;
        row.name = source.name;
        row.classId = source.classId;
        row.classification = source.classification;
        row.faction = source.faction;
        row.isLocalPlayer = source.isLocalPlayer;
        row.displayType = source.displayType;
        row.totalAmount = source.total;
        row.amountPerSecond = duration > 0 ? source.total / duration : 0;
        out.totalAmount += source.total;
        out.sources.push_back(std::move(row));
        order.push_back(source.order);
    }
    SortRows(out.sources, order);
    out.maxAmount = out.sources.empty() ? 0 : out.sources.front().totalAmount;
}

void Meter::FillSource(const Session& session, int32_t type, uint64_t guid, uint32_t creatureId, double now, CombatSessionSource& out) const {
    const Storage storage = StorageFor(type);
    if (storage >= NumStorage || storage == StoreDeaths) {
        return;
    }
    Unit who;
    who.guid = guid;
    who.creatureId = creatureId;
    auto found = session.storage[storage].find(SourceKey(who));
    if (found == session.storage[storage].end()) {
        return;
    }
    const double duration = session.Duration(now);
    std::vector<uint64_t> order;
    uint64_t next = 0;
    // Rows that tie keep the order of their keys, which does not move between two calls.
    std::vector<const std::pair<const std::string, SpellStat>*> entries;
    for (const auto& entry : found->second.spells) {
        entries.push_back(&entry);
    }
    std::sort(entries.begin(), entries.end(), [](const auto* a, const auto* b) { return a->first < b->first; });
    for (const auto* entry : entries) {
        const SpellStat& spell = entry->second;
        CombatSpell row;
        row.spellId = spell.spellId;
        row.totalAmount = spell.amount;
        row.amountPerSecond = duration > 0 ? spell.amount / duration : 0;
        row.creatureName = spell.creatureName;
        row.overkillAmount = spell.overkill;
        row.unitName = spell.unitName;
        row.unitClassId = spell.unitClassId;
        row.unitClassification = spell.unitClassification;
        row.isPet = spell.isPet;
        row.isMob = spell.isMob;
        out.totalAmount += spell.amount;
        out.spells.push_back(std::move(row));
        order.push_back(next++);
    }
    SortRows(out.spells, order);
    out.maxAmount = out.spells.empty() ? 0 : out.spells.front().totalAmount;
}

bool Meter::GetSessionFromType(int32_t sessionType, int32_t type, double now, CombatSession& out) const {
    out = CombatSession();
    const Session* session = this->ByType(sessionType);
    if (!session) {
        return false;
    }
    this->FillSession(*session, type, sessionType == Overall, now, out);
    return true;
}

bool Meter::GetSessionFromId(int32_t sessionId, int32_t type, double now, CombatSession& out) const {
    out = CombatSession();
    const Session* session = this->Find(sessionId);
    if (!session) {
        return false;
    }
    this->FillSession(*session, type, false, now, out);
    return true;
}

bool Meter::GetSourceFromType(int32_t sessionType, int32_t type, uint64_t guid, uint32_t creatureId, double now, CombatSessionSource& out) const {
    out = CombatSessionSource();
    const Session* session = this->ByType(sessionType);
    if (!session) {
        return false;
    }
    this->FillSource(*session, type, guid, creatureId, now, out);
    return true;
}

bool Meter::GetSourceFromId(int32_t sessionId, int32_t type, uint64_t guid, uint32_t creatureId, double now, CombatSessionSource& out) const {
    out = CombatSessionSource();
    const Session* session = this->Find(sessionId);
    if (!session) {
        return false;
    }
    this->FillSource(*session, type, guid, creatureId, now, out);
    return true;
}

bool Meter::GetSessionDuration(int32_t sessionType, double now, double& seconds) const {
    const Session* session = this->ByType(sessionType);
    if (!session) {
        seconds = 0;
        return false;
    }
    seconds = session->Duration(now);
    return true;
}

const Recap* Meter::GetRecap(int32_t recapId) const {
    for (const Recap& recap : m_recaps) {
        if (recap.id == recapId) {
            return &recap;
        }
    }
    return nullptr;
}

}
