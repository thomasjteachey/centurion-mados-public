// What the server's world answers (Host/PlayerbotHost.h), out of the state that PlayerbotFight.inl keeps.

PlayerbotData::Source* s_source;
uint32 s_now = 1000000;
uint32 s_dice = 1;
Map s_map;
Battleground s_battleground;
Group s_groups[2];
MotionMaster s_motion;
std::unique_ptr<Player> s_players[PlayerbotFight::MOST];
std::vector<std::unique_ptr<Pet>> s_pets;
std::vector<std::unique_ptr<TalentEntry>> s_talents;
std::unordered_set<uint32> s_talentRanks;       // the spells of all of them
std::unordered_map<uint32, std::unique_ptr<SpellInfo>> s_spells;
std::unordered_map<uint32, std::vector<uint32> const*> s_chainOf;
std::vector<std::unique_ptr<std::vector<uint32>>> s_chains;

std::vector<TalentEntry const*> sTalentStore;
ChrClassesStore sChrClassesStore;

#include "WoW/Source/Playerbot/Data/PlayerbotRanks.inl"
#include "WoW/Source/Playerbot/Data/PlayerbotBuilds.inl"

uint32 GameTime::GetGameTimeMS() { return s_now; }

float Dice() {
    s_dice = s_dice * 1664525u + 1013904223u;
    return (s_dice >> 8) * (1.0f / 16777216.0f);
}

float frand(float least, float most) { return least + (most - least) * Dice(); }
int32 irand(int32 least, int32 most) { return std::min(most, least + int32(Dice() * (most - least + 1))); }
uint32 urand(uint32 least, uint32 most) { return uint32(irand(int32(least), int32(most))); }
bool roll_chance_i(int32 chance) { return Dice() * 100.0f < chance; }
bool roll_chance_f(float chance) { return Dice() * 100.0f < chance; }

// --- spells ---

SpellMgr* SpellMgr::instance() {
    static SpellMgr one;
    return &one;
}

void FillSpell(SpellInfo& to, PlayerbotData::Spell const& from) {
    to.Id = from.id;
    to.Category = from.category;
    to.Dispel = from.dispel;
    to.Mechanic = from.mechanic;
    uint32* attributes[8] = {&to.Attributes, &to.AttributesEx, &to.AttributesEx2, &to.AttributesEx3, &to.AttributesEx4, &to.AttributesEx5, &to.AttributesEx6, &to.AttributesEx7};

    for (int i = 0; i < 8; i++) {
        *attributes[i] = from.attributes[i];
    }

    to.Stances = from.stances;
    to.StancesNot = from.stancesNot;
    to.Targets = from.targets;
    to.TargetCreatureType = from.targetCreatureType;
    to.FacingCasterFlags = from.facing;
    to.CasterAuraState = from.casterAuraState;
    to.TargetAuraState = from.targetAuraState;
    to.CasterAuraStateNot = from.casterAuraStateNot;
    to.TargetAuraStateNot = from.targetAuraStateNot;
    to.CasterAuraSpell = from.casterAuraSpell;
    to.TargetAuraSpell = from.targetAuraSpell;
    to.ExcludeCasterAuraSpell = from.excludeCasterAuraSpell;
    to.ExcludeTargetAuraSpell = from.excludeTargetAuraSpell;
    to.CastTime = from.castTime;
    to.RecoveryTime = from.recovery;
    to.CategoryRecoveryTime = from.categoryRecovery;
    to.StartRecoveryCategory = from.startRecoveryCategory;
    to.StartRecoveryTime = from.startRecovery;
    to.InterruptFlags = from.interruptFlags;
    to.AuraInterruptFlags = from.auraInterruptFlags;
    to.ChannelInterruptFlags = from.channelInterruptFlags;
    to.ProcFlags = from.procFlags;
    to.ProcChance = from.procChance;
    to.ProcCharges = from.procCharges;
    to.MaxLevel = from.maxLevel;
    to.BaseLevel = from.baseLevel;
    to.SpellLevel = from.spellLevel;
    to.Duration = from.duration;
    to.DurationMost = from.durationMost;
    to.PowerType = Powers(from.powerType);
    to.ManaCost = from.powerCost;
    to.ManaCostPercentage = from.powerCostPercent;
    to.Range.ID = 1;
    to.Range.Flags = from.rangeFlags;

    for (int i = 0; i < 2; i++) {
        to.Range.RangeMin[i] = from.rangeMin[i];
        to.Range.RangeMax[i] = from.rangeMax[i];
        to.TotemCategory[i] = from.totemCategory[i];
    }

    to.RangeEntry = &to.Range;
    to.Speed = from.speed;
    to.StackAmount = from.stacks;

    for (size_t i = 0; i < to.Reagent.size(); i++) {
        to.Reagent[i] = from.reagent[i];
        to.ReagentCount[i] = from.reagentCount[i];
    }

    to.EquippedItemClass = from.itemClass;
    to.EquippedItemSubClassMask = from.itemSubclasses;
    to.EquippedItemInventoryTypeMask = from.itemPlaces;
    to.Name = from.name ? from.name : "";
    to.RankText = from.rank ? from.rank : "";
    to.SpellName.fill(to.Name.c_str());
    to.SpellIconID = from.icon;
    to.SpellFamilyName = from.family;
    to.DmgClass = from.defense;
    to.PreventionType = from.prevention;
    to.SchoolMask = from.school ? from.school : 1;

    for (int i = 0; i < 3; i++) {
        to.SpellFamilyFlags[i] = from.familyFlags[i];
        auto const& part = from.effects[i];
        SpellEffectInfo& effect = to._effects[i];
        effect._spellInfo = &to;
        effect.EffectIndex = SpellEffIndex(i);
        effect.Effect = SpellEffects(part.effect);
        effect.ApplyAuraName = AuraType(part.aura);
        effect.Amplitude = part.period;
        effect.DieSides = part.dieSides;
        effect.RealPointsPerLevel = part.perLevel;
        effect.BasePoints = part.basePoints;
        effect.PointsPerComboPoint = part.perCombo;
        effect.ValueMultiplier = part.amplitude;
        effect.MiscValue = part.misc;
        effect.MiscValueB = part.miscB;
        effect.Mechanic = Mechanics(part.mechanic);
        effect.TargetA.target = Targets(part.targetA);
        effect.TargetB.target = Targets(part.targetB);
        effect.Radius = part.radius;
        effect.ChainTarget = part.chain;
        effect.ItemType = part.itemType;
        effect.TriggerSpell = part.trigger;

        for (int k = 0; k < 3; k++) {
            effect.SpellClassMask[k] = part.mask[k];
        }

        switch (effect.ApplyAuraName) {
            case SPELL_AURA_MOD_CONFUSE:
            case SPELL_AURA_MOD_CHARM:
            case SPELL_AURA_MOD_FEAR:
            case SPELL_AURA_MOD_STUN:
            case SPELL_AURA_MOD_ROOT:
                to.AttributesCu |= SPELL_ATTR0_CU_AURA_CC;
                break;
            default:
                break;
        }
    }

    // As the server's list has it: what only works from behind says so nowhere in the tables.
    if (to.AttributesEx2 == 0x100000 && (to.AttributesEx & 0x200) == 0x200) {
        to.AttributesCu |= SPELL_ATTR0_CU_REQ_CASTER_BEHIND_TARGET;
    }
}

void LearnRanks() {
    std::unique_ptr<std::vector<uint32>> chain(new std::vector<uint32>);

    for (int spell : RANKS) {
        if (spell) {
            chain->push_back(spell);
            continue;
        }

        for (uint32 rank : *chain) {
            s_chainOf[rank] = chain.get();
        }

        s_chains.push_back(std::move(chain));
        chain.reset(new std::vector<uint32>);
    }
}

SpellInfo const* SpellMgr::GetSpellInfo(uint32 id) const {
    auto known = s_spells.find(id);

    if (known != s_spells.end()) {
        return known->second.get();
    }

    PlayerbotData::Spell row = {};

    if (!id || !s_source || !s_source->GetSpell(int32(id), row)) {
        s_spells[id] = nullptr;
        return nullptr;
    }

    SpellInfo* spell = new SpellInfo;
    s_spells[id].reset(spell);
    FillSpell(*spell, row);
    auto chain = s_chainOf.find(id);

    if (chain != s_chainOf.end()) {
        // The ranks around it have to be there too: read from the first to the last, and tied together at the end.
        std::vector<SpellInfo*> ranks;

        for (uint32 rank : *chain->second) {
            auto there = s_spells.find(rank);

            if (there == s_spells.end()) {
                PlayerbotData::Spell other = {};

                if (!s_source->GetSpell(int32(rank), other)) {
                    s_spells[rank] = nullptr;
                    continue;
                }

                SpellInfo* made = new SpellInfo;
                s_spells[rank].reset(made);
                FillSpell(*made, other);
                there = s_spells.find(rank);
            }

            if (there->second) {
                ranks.push_back(there->second.get());
            }
        }

        for (size_t i = 0; i < ranks.size(); i++) {
            ranks[i]->Chain = {i ? ranks[i - 1] : nullptr, i + 1 < ranks.size() ? ranks[i + 1] : nullptr, ranks.front(), ranks.back(), uint8(i + 1)};
            ranks[i]->ChainEntry = &ranks[i]->Chain;
        }
    }

    return spell;
}

uint32 SpellMgr::GetNextSpellInChain(uint32 id) const {
    SpellInfo const* spell = GetSpellInfo(id);
    SpellInfo const* next = spell ? spell->GetNextRankSpell() : nullptr;
    return next ? next->Id : 0;
}

ChrClassesEntry const* ChrClassesStore::LookupEntry(uint32 id) const {
    static std::map<uint32, ChrClassesEntry> all;
    auto found = all.find(id);

    if (found == all.end()) {
        found = all.emplace(id, ChrClassesEntry{uint32(s_source ? s_source->GetClassFamily(int32(id)) : 0)}).first;
    }

    return &found->second;
}

bool SpellEffectInfo::IsAreaAura() const {
    switch (Effect) {
        case SPELL_EFFECT_PERSISTENT_AREA_AURA:
        case SPELL_EFFECT_APPLY_AREA_AURA_PARTY:
        case SPELL_EFFECT_APPLY_AREA_AURA_RAID:
        case SPELL_EFFECT_APPLY_AREA_AURA_FRIEND:
        case SPELL_EFFECT_APPLY_AREA_AURA_ENEMY:
        case SPELL_EFFECT_APPLY_AREA_AURA_PET:
        case SPELL_EFFECT_APPLY_AREA_AURA_OWNER:
            return true;
        default:
            return false;
    }
}

int32 SpellEffectInfo::CalcValue(WorldObject const* caster, int32 const* basePoints) const {
    float value = float(basePoints ? *basePoints : BasePoints);

    if (caster && RealPointsPerLevel != 0.0f) {
        const int32 level = _spellInfo->MaxLevel ? std::min(60, int32(_spellInfo->MaxLevel)) : 60;
        value += std::max(0, level - int32(_spellInfo->SpellLevel)) * RealPointsPerLevel;
    }

    value += DieSides > 1 ? 0.5f * (1 + DieSides) : float(DieSides);
    return int32(value);
}

bool SpellInfo::HasEffect(SpellEffects wanted) const {
    return std::any_of(_effects.begin(), _effects.end(), [wanted](SpellEffectInfo const& e) { return e.Effect == wanted; });
}

bool SpellInfo::HasAura(AuraType wanted) const {
    return std::any_of(_effects.begin(), _effects.end(), [wanted](SpellEffectInfo const& e) { return e.IsAura(wanted); });
}

bool SpellInfo::IsRangedWeaponSpell() const {
    return (EquippedItemClass == ITEM_CLASS_WEAPON && (EquippedItemSubClassMask & ((1 << ITEM_SUBCLASS_WEAPON_BOW) | (1 << ITEM_SUBCLASS_WEAPON_GUN) | (1 << ITEM_SUBCLASS_WEAPON_CROSSBOW)))) || (Attributes & SPELL_ATTR0_REQ_AMMO);
}

bool IsForEnemies(Targets target) {
    switch (target) {
        case TARGET_UNIT_TARGET_ENEMY:
        case TARGET_UNIT_SRC_AREA_ENEMY:
        case TARGET_UNIT_DEST_AREA_ENEMY:
        case TARGET_DEST_DYNOBJ_ENEMY:
        case TARGET_UNIT_CONE_ENEMY_24:
        case TARGET_UNIT_CONE_ENEMY_54:
        case TARGET_UNIT_CONE_ENEMY_104:
        case TARGET_DEST_TARGET_ENEMY:
            return true;
        default:
            return false;
    }
}

bool IsArea(Targets target) {
    switch (target) {
        case TARGET_UNIT_SRC_AREA_ENEMY:
        case TARGET_UNIT_DEST_AREA_ENEMY:
        case TARGET_DEST_DYNOBJ_ENEMY:
        case TARGET_UNIT_CONE_ENEMY_24:
        case TARGET_UNIT_CONE_ENEMY_54:
        case TARGET_UNIT_CONE_ENEMY_104:
            return true;
        default:
            return false;
    }
}

bool SpellInfo::IsPositive() const {
    if (Attributes & SPELL_ATTR0_NEGATIVE_1) {
        return false;
    }

    return std::none_of(_effects.begin(), _effects.end(), [](SpellEffectInfo const& e) { return e.IsEffect() && (IsForEnemies(e.TargetA.target) || IsForEnemies(e.TargetB.target)); });
}

bool SpellInfo::IsTargetingArea() const {
    return std::any_of(_effects.begin(), _effects.end(), [](SpellEffectInfo const& e) { return e.IsEffect() && (IsArea(e.TargetA.target) || IsArea(e.TargetB.target)); });
}

bool SpellInfo::NeedsExplicitUnitTarget() const {
    return std::any_of(_effects.begin(), _effects.end(), [](SpellEffectInfo const& e) { return e.TargetA.target == TARGET_UNIT_TARGET_ENEMY || e.TargetA.target == TARGET_UNIT_TARGET_ALLY || e.TargetA.target == TARGET_UNIT_TARGET_ANY; });
}

SpellCastResult SpellInfo::CheckShapeshift(uint32 form) const {
    const uint64 mask = form ? uint64(1) << (form - 1) : 0;

    if (mask & StancesNot) {
        return SPELL_FAILED_NOT_SHAPESHIFT;
    }

    if (mask & Stances) {
        return SPELL_CAST_OK;
    }

    PlayerbotData::Form shape = {};
    bool shifted = false;

    if (form) {
        if (!s_source->GetForm(int32(form), shape)) {
            return SPELL_CAST_OK;
        }

        shifted = !(shape.flags & 1);
    }

    if (shifted) {
        if (HasAttribute(SPELL_ATTR0_NOT_SHAPESHIFT)) {
            return SPELL_FAILED_NOT_SHAPESHIFT;
        }

        if (Stances) {
            return SPELL_FAILED_ONLY_SHAPESHIFT;
        }
    } else if (!HasAttribute(SPELL_ATTR2_NOT_NEED_SHAPESHIFT) && Stances) {
        return SPELL_FAILED_ONLY_SHAPESHIFT;
    }

    return form && (shape.flags & 0x400) ? SPELL_FAILED_ONLY_SHAPESHIFT : SPELL_CAST_OK;
}

uint32 SpellInfo::GetAllEffectsMechanicMask() const {
    uint32 mask = Mechanic ? 1u << Mechanic : 0;

    for (SpellEffectInfo const& effect : _effects) {
        mask |= effect.IsEffect() && effect.Mechanic ? 1u << effect.Mechanic : 0;
    }

    return mask;
}

SpellSpecificType SpellInfo::GetSpellSpecific() const {
    switch (SpellFamilyName) {
        case SPELLFAMILY_MAGE:
            if ((SpellFamilyFlags[0] & 0x1000000) && HasAura(SPELL_AURA_MOD_CONFUSE)) {
                return SPELL_SPECIFIC_MAGE_POLYMORPH;
            }

            return SpellIconID == 1711 || SpellIconID == 181 ? SPELL_SPECIFIC_MAGE_ARMOR : SPELL_SPECIFIC_NORMAL;
        case SPELLFAMILY_WARLOCK:
            if (Dispel == DISPEL_CURSE) {
                return SPELL_SPECIFIC_CURSE;
            }

            return (SpellFamilyFlags[1] & 0x20000020) || Id == 687 || Id == 696 || Id == 706 || Id == 1086 || (Id >= 11733 && Id <= 11735) ? SPELL_SPECIFIC_WARLOCK_ARMOR : SPELL_SPECIFIC_NORMAL;
        case SPELLFAMILY_HUNTER:
            if (Dispel == DISPEL_POISON) {
                return SPELL_SPECIFIC_STING;
            }

            return SpellFamilyFlags.HasFlag(0x00380000, 0x00440000, 0x00001010) || Id == 13161 || Id == 13162 || Id == 20043 || Id == 20190 ? SPELL_SPECIFIC_ASPECT : SPELL_SPECIFIC_NORMAL;
        case SPELLFAMILY_PALADIN:
            if ((SpellFamilyFlags[1] & 0x26000C00) || (SpellFamilyFlags[0] & 0x0A000000) || Id == 20308 || Id == 21082 || Id == 20162 || (Id >= 20305 && Id <= 20307)) {
                return SPELL_SPECIFIC_SEAL;
            }

            if (Id == 1044 || Id == 1022 || Id == 5599 || Id == 10278 || Id == 6940 || Id == 20729) {
                return SPELL_SPECIFIC_HAND;
            }

            return (SpellFamilyFlags[2] & 0x20) || Id == 20218 ? SPELL_SPECIFIC_AURA : SPELL_SPECIFIC_NORMAL;
        case SPELLFAMILY_SHAMAN:
            return (SpellFamilyFlags[1] & 0x420) || (SpellFamilyFlags[0] & 0x400) || Id == 23552 ? SPELL_SPECIFIC_ELEMENTAL_SHIELD : SPELL_SPECIFIC_NORMAL;
        default:
            return SPELL_SPECIFIC_NORMAL;
    }
}

AuraStateType SpellInfo::GetAuraState() const {
    if (GetSpellSpecific() == SPELL_SPECIFIC_SEAL) {
        return AURA_STATE_JUDGEMENT;
    }

    if (SpellFamilyName == SPELLFAMILY_WARLOCK && ((SpellFamilyFlags[0] & 4) || (SpellFamilyFlags[2] & 2))) {
        return AURA_STATE_CONFLAGRATE;
    }

    if (SpellFamilyName == SPELLFAMILY_DRUID && (SpellFamilyFlags[0] & 0x400)) {
        return AURA_STATE_FAERIE_FIRE;
    }

    if (SpellFamilyName == SPELLFAMILY_DRUID && (SpellFamilyFlags[0] & 0x50)) {
        return AURA_STATE_SWIFTMEND;
    }

    if (SpellFamilyName == SPELLFAMILY_ROGUE && (SpellFamilyFlags[0] & 0x10000)) {
        return AURA_STATE_DEADLY_POISON;
    }

    if (Dispel == DISPEL_ENRAGE) {
        return AURA_STATE_ENRAGE;
    }

    if (GetAllEffectsMechanicMask() & 1 << MECHANIC_BLEED) {
        return AURA_STATE_BLEEDING;
    }

    return (SchoolMask & SPELL_SCHOOL_MASK_FROST) && (HasAura(SPELL_AURA_MOD_STUN) || HasAura(SPELL_AURA_MOD_ROOT)) ? AURA_STATE_FROZEN : AURA_STATE_NONE;
}

// A player's mana without gear, by class, as the game's own table for level 60 has it.
int32 BaseMana(uint8 classID) {
    static int32 const mana[12] = {0, 0, 1512, 1720, 0, 1436, 0, 1520, 1213, 1373, 0, 1244};
    return classID < 12 ? mana[classID] : 0;
}

int32 SpellInfo::CalcPowerCost(WorldObject const* caster, SpellSchoolMask) const {
    Unit const* unit = caster ? caster->ToUnit() : nullptr;

    if (!unit) {
        return 0;
    }

    if (HasAttribute(SPELL_ATTR1_DRAIN_ALL_POWER)) {
        return PowerType == POWER_HEALTH ? int32(unit->GetHealth()) : unit->GetPower(PowerType);
    }

    int32 cost = int32(ManaCost);

    if (ManaCostPercentage) {
        const int32 whole = PowerType == POWER_HEALTH ? 1700 : PowerType == POWER_MANA ? BaseMana(unit->GetClass()) : unit->GetMaxPower(PowerType);
        cost += whole * int32(ManaCostPercentage) / 100;
    }

    Player const* player = unit->ToPlayer();
    return std::max(0, player ? int32(player->Modified(this, SPELLMOD_COST, float(cost))) : cost);
}

DiminishingGroup SpellInfo::GetDiminishingReturnsGroupForSpell(bool triggered) const {
    if (IsPositive()) {
        return DIMINISHING_NONE;
    }

    const uint32 mechanics = GetAllEffectsMechanicMask();

    if (mechanics & (1 << MECHANIC_POLYMORPH | 1 << MECHANIC_SAPPED | 1 << MECHANIC_KNOCKOUT)) {
        return DIMINISHING_DISORIENT;
    }

    if (mechanics & (1 << MECHANIC_FEAR | 1 << MECHANIC_CHARM | 1 << MECHANIC_TURN)) {
        return DIMINISHING_FEAR;
    }

    if (mechanics & 1 << MECHANIC_HORROR) {
        return DIMINISHING_HORROR;
    }

    if (mechanics & 1 << MECHANIC_STUN) {
        return triggered ? DIMINISHING_STUN : DIMINISHING_CONTROLLED_STUN;
    }

    if ((mechanics & 1 << MECHANIC_ROOT) || HasAura(SPELL_AURA_MOD_ROOT)) {
        return triggered ? DIMINISHING_ROOT : DIMINISHING_CONTROLLED_ROOT;
    }

    return mechanics & 1 << MECHANIC_SILENCE ? DIMINISHING_SILENCE : DIMINISHING_NONE;
}

bool SpellHistory::HasCooldown(uint32 spellId, uint32) const {
    auto own = until.find(spellId);

    if (own != until.end() && own->second > s_now) {
        return true;
    }

    SpellInfo const* spell = sSpellMgr->GetSpellInfo(spellId);

    if (!spell) {
        return false;
    }

    auto shared = spell->Category ? categoryUntil.find(spell->Category) : categoryUntil.end();
    return (shared != categoryUntil.end() && shared->second > s_now) || (spell->PreventionType == SPELL_PREVENTION_TYPE_SILENCE && IsSchoolLocked(spell->GetSchoolMask()));
}

bool SpellHistory::IsSchoolLocked(SpellSchoolMask mask) const {
    for (int i = 0; i < 7; i++) {
        if ((mask & 1 << i) && schoolUntil[i] > s_now) {
            return true;
        }
    }

    return false;
}

// --- who is where ---

Unit* UnitOf(ObjectGuid const& guid) {
    const uint64 value = guid.GetRawValue();

    if (value >= 1 && value <= uint64(PlayerbotFight::MOST)) {
        return s_players[value - 1].get();
    }

    return nullptr;
}

int32 SlotOf(Unit const* unit) {
    return unit && unit->ToPlayer() ? int32(unit->GetGUID().GetRawValue()) - 1 : -1;
}

Unit* ObjectAccessor::GetUnit(WorldObject const&, ObjectGuid const& guid) { return UnitOf(guid); }
Player* ObjectAccessor::GetPlayer(WorldObject const&, ObjectGuid const& guid) { return FindConnectedPlayer(guid); }
Player* ObjectAccessor::GetPlayer(Map const*, ObjectGuid const& guid) { return FindConnectedPlayer(guid); }

Player* ObjectAccessor::FindConnectedPlayer(ObjectGuid const& guid) {
    Unit* unit = UnitOf(guid);
    return unit ? unit->ToPlayer() : nullptr;
}

Map* WorldObject::FindMap() const { return &s_map; }

bool WorldObject::IsWithinLOSInMap(WorldObject const* other) const {
    if (!other || other == this) {
        return other != nullptr;
    }

    // Asked over and over for the same two within one step, and dear.
    static std::unordered_map<uint64, std::pair<uint32, bool>> seen;
    const uint64 a = m_guid.GetRawValue();
    const uint64 b = other->m_guid.GetRawValue();
    auto& known = seen[std::min(a, b) << 32 | std::max(a, b)];

    if (known.first != s_now) {
        known.first = s_now;
        known.second = s_source->Sees({m_positionX, m_positionY, m_positionZ + 1.8f}, {other->m_positionX, other->m_positionY, other->m_positionZ + 1.8f});
    }

    return known.second;
}

Position WorldObject::GetFirstCollisionPosition(float distance, float angle) const {
    float to[3];
    s_source->Leap({m_positionX, m_positionY, m_positionZ}, m_orientation + angle, distance, to);
    return Position(to[0], to[1], to[2], m_orientation);
}

bool WorldObject::IsValidAttackTarget(WorldObject const* target, SpellInfo const*) const {
    Unit const* self = ToUnit();
    Unit const* other = target ? target->ToUnit() : nullptr;

    if (!self || !other || !other->IsAlive() || self->team == other->team || other->HasAuraType(SPELL_AURA_MOD_UNATTACKABLE)) {
        return false;
    }

    return !other->HasStealthAura() || GetExactDist(other) < 7.0f;
}

bool WorldObject::IsValidAssistTarget(WorldObject const* target, SpellInfo const*) const {
    Unit const* self = ToUnit();
    Unit const* other = target ? target->ToUnit() : nullptr;
    return self && other && other->IsAlive() && self->team == other->team;
}

float WorldObject::GetSpellMaxRangeForTarget(Unit const* target, SpellInfo const* spell) const { return spell->GetMaxRange(!IsValidAttackTarget(target)); }
float WorldObject::GetSpellMinRangeForTarget(Unit const* target, SpellInfo const* spell) const { return spell->GetMinRange(!IsValidAttackTarget(target)); }

// --- everybody ---

Unit::~Unit() {
    for (auto& ref : combat.refs) {
        delete ref.second;
    }
}

void Unit::Index() {
    applied.clear();
    applications.clear();
    byType.clear();
    shapeForm = 0;

    for (auto const& aura : auras) {
        if (aura->ended) {
            continue;
        }

        applications.emplace_back(new AuraApplication{aura.get()});
        applied.emplace(aura->GetId(), applications.back().get());

        for (AuraEffect& effect : aura->effects) {
            SpellEffectInfo const& info = aura->info->_effects[effect.index];

            if (!info.IsAura()) {
                continue;
            }

            byType[info.ApplyAuraName].push_back(&effect);

            if (info.ApplyAuraName == SPELL_AURA_MOD_SHAPESHIFT) {
                shapeForm = uint32(info.MiscValue);
            }
        }
    }
}

Unit::AuraEffectList const& Unit::GetAuraEffectsByType(AuraType type) const {
    static AuraEffectList const none;
    auto found = byType.find(type);
    return found == byType.end() ? none : found->second;
}

int32 Unit::SumOf(AuraType type) const {
    int32 sum = 0;

    for (AuraEffect const* effect : GetAuraEffectsByType(type)) {
        sum += effect->amount;
    }

    return sum;
}

int32 Unit::MostOf(AuraType type) const {
    int32 most = 0;

    for (AuraEffect const* effect : GetAuraEffectsByType(type)) {
        most = std::max(most, effect->amount);
    }

    return most;
}

int32 Unit::LeastOf(AuraType type) const {
    int32 least = 0;

    for (AuraEffect const* effect : GetAuraEffectsByType(type)) {
        least = std::min(least, effect->amount);
    }

    return least;
}

float Unit::ShareOf(AuraType type, int32 mask) const {
    float share = 1.0f;

    for (AuraEffect const* effect : GetAuraEffectsByType(type)) {
        if (!mask || !effect->GetMiscValue() || (effect->GetMiscValue() & mask)) {
            share *= std::max(0.0f, 1.0f + effect->amount * 0.01f);
        }
    }

    return share;
}

bool Unit::HasMechanic(uint32 mechanic) const { return HasAuraWithMechanic(1u << mechanic); }

Powers Unit::GetPowerType() const {
    switch (classID) {
        case CLASS_WARRIOR: return POWER_RAGE;
        case CLASS_ROGUE: return POWER_ENERGY;
        case CLASS_DRUID: return shapeForm == FORM_CAT ? POWER_ENERGY : shapeForm == FORM_BEAR || shapeForm == FORM_DIREBEAR ? POWER_RAGE : POWER_MANA;
        default: return POWER_MANA;
    }
}

Unit* Unit::GetVictim() const { return UnitOf(victim); }

bool Unit::HasUnitState(uint32 mask) const {
    uint32 state = 0;
    state |= HasAuraType(SPELL_AURA_MOD_STUN) ? UNIT_STATE_STUNNED : 0;
    state |= HasAuraType(SPELL_AURA_MOD_ROOT) ? UNIT_STATE_ROOT : 0;
    state |= HasAuraType(SPELL_AURA_MOD_FEAR) ? UNIT_STATE_FLEEING : 0;
    state |= HasAuraType(SPELL_AURA_MOD_CONFUSE) ? UNIT_STATE_CONFUSED : 0;
    state |= GetCurrentSpell(CURRENT_GENERIC_SPELL) || GetCurrentSpell(CURRENT_CHANNELED_SPELL) ? UNIT_STATE_CASTING : 0;
    state |= walks ? UNIT_STATE_MOVING : 0;
    state |= jumps ? UNIT_STATE_JUMPING : 0;
    return (state & mask) != 0;
}

bool Unit::HasUnitFlag(UnitFlags flags) const {
    uint32 mine = 0;
    mine |= HasAuraType(SPELL_AURA_MOD_SILENCE) || HasAuraType(SPELL_AURA_MOD_PACIFY_SILENCE) ? UNIT_FLAG_SILENCED : 0;
    mine |= HasAuraType(SPELL_AURA_MOD_PACIFY) || HasAuraType(SPELL_AURA_MOD_PACIFY_SILENCE) ? UNIT_FLAG_PACIFIED : 0;
    return (mine & flags) != 0;
}

Aura* Unit::GetAura(uint32 spellId, ObjectGuid caster) const {
    for (auto range = applied.equal_range(spellId); range.first != range.second; ++range.first) {
        Aura* aura = range.first->second->base;

        if (caster.IsEmpty() || aura->caster == caster) {
            return aura;
        }
    }

    return nullptr;
}

bool Unit::HasAura(uint32 spellId, ObjectGuid caster) const { return GetAura(spellId, caster) != nullptr; }
bool Unit::HasAuraType(AuraType type) const { return byType.count(type) != 0; }

bool Unit::HasAuraWithMechanic(uint32 mask) const {
    return std::any_of(applications.begin(), applications.end(), [mask](auto const& a) { return (a->base->info->GetAllEffectsMechanicMask() & mask) != 0; });
}

bool Unit::HasAuraState(AuraStateType state, SpellInfo const*, Unit const* caster) const {
    if (state == AURA_STATE_NONE) {
        return true;
    }

    if (state == AURA_STATE_HEALTHLESS_20_PERCENT) {
        return HealthBelowPct(20);
    }

    if (state == AURA_STATE_HEALTHLESS_35_PERCENT) {
        return HealthBelowPct(35);
    }

    if (state == AURA_STATE_HEALTH_ABOVE_75_PERCENT) {
        return !HealthBelowPct(75);
    }

    if (state < 32 && aftermath[state] > s_now) {
        return true;
    }

    return std::any_of(applications.begin(), applications.end(), [&](auto const& a) {
        return a->base->info->GetAuraState() == state && (state != AURA_STATE_CONFLAGRATE || !caster || a->base->caster == caster->GetGUID());
    });
}

bool Unit::HasBreakableByDamageCrowdControlAura(Unit*) const {
    for (AuraType type : {SPELL_AURA_MOD_CONFUSE, SPELL_AURA_MOD_FEAR, SPELL_AURA_MOD_STUN, SPELL_AURA_MOD_ROOT, SPELL_AURA_TRANSFORM}) {
        for (AuraEffect const* effect : GetAuraEffectsByType(type)) {
            if (effect->GetSpellInfo()->AuraInterruptFlags & AURA_INTERRUPT_FLAG_TAKE_DAMAGE) {
                return true;
            }
        }
    }

    return false;
}

void Unit::GetDispellableAuraList(WorldObject const* caster, uint32 mask, DispelChargesList& list, bool) const {
    const bool friendly = caster && caster->ToUnit() && caster->ToUnit()->team == team;

    // Magic both ways, but only what is bad for a friend and good for an enemy.
    for (auto const& application : applications) {
        SpellInfo const* spell = application->base->info;

        if (spell->Dispel && (SpellInfo::GetDispelMask(DispelType(spell->Dispel)) & mask) && !spell->IsPassive() && spell->IsPositive() != friendly) {
            list.emplace_back(application->base, 100, 1);
        }
    }
}

void Unit::RemoveAurasDueToSpell(uint32 spellId) {
    for (auto const& aura : auras) {
        aura->ended = aura->ended || aura->GetId() == spellId;
    }

    Index();
}

void Unit::RemoveAurasByType(AuraType type) {
    for (auto const& aura : auras) {
        aura->ended = aura->ended || aura->info->HasAura(type);
    }

    Index();
}

Spell* Unit::GetCurrentSpell(uint32 type) const {
    return type < CURRENT_MAX_SPELL && spells[type].state != SPELL_STATE_FINISHED ? const_cast<Spell*>(&spells[type]) : nullptr;
}

bool Unit::IsNonMeleeSpellCast(bool, bool skipChanneled, bool skipAutorepeat, bool, bool) const {
    return GetCurrentSpell(CURRENT_GENERIC_SPELL) || (!skipChanneled && GetCurrentSpell(CURRENT_CHANNELED_SPELL)) || (!skipAutorepeat && GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL));
}

bool Unit::IsPolymorphed() const { return HasMechanic(MECHANIC_POLYMORPH); }

bool Unit::isTotalImmune() const {
    int32 schools = 0;

    for (AuraEffect const* effect : GetAuraEffectsByType(SPELL_AURA_SCHOOL_IMMUNITY)) {
        schools |= effect->GetMiscValue();
    }

    return (schools & 0x7F) == 0x7F;
}

bool Unit::IsImmunedToSpell(SpellInfo const* spell, WorldObject const*) const {
    if (spell->HasAttribute(SPELL_ATTR0_UNAFFECTED_BY_INVULNERABILITY)) {
        return false;
    }

    for (AuraType type : {SPELL_AURA_SCHOOL_IMMUNITY, SPELL_AURA_DAMAGE_IMMUNITY}) {
        for (AuraEffect const* effect : GetAuraEffectsByType(type)) {
            if (!spell->IsPositive() && (effect->GetMiscValue() & spell->SchoolMask) == int32(spell->SchoolMask)) {
                return true;
            }
        }
    }

    for (AuraEffect const* effect : GetAuraEffectsByType(SPELL_AURA_MECHANIC_IMMUNITY)) {
        if (spell->Mechanic && uint32(effect->GetMiscValue()) == spell->Mechanic) {
            return true;
        }
    }

    return false;
}

DiminishingLevels Unit::GetDiminishing(DiminishingGroup group) const {
    auto found = diminishing.find(group);
    return found == diminishing.end() || found->second.second < s_now ? DIMINISHING_LEVEL_1 : DiminishingLevels(std::min<uint32>(found->second.first, DIMINISHING_LEVEL_IMMUNE));
}

uint32 Unit::GetCreatureTypeMask() const {
    switch (shapeForm) {
        case FORM_CAT:
        case FORM_TRAVEL:
        case FORM_AQUA:
        case FORM_BEAR:
        case FORM_DIREBEAR:
        case FORM_GHOSTWOLF:
            return 1 << (CREATURE_TYPE_BEAST - 1);
        default:
            return raceID == RACE_UNDEAD_PLAYER && false ? 1 << (CREATURE_TYPE_UNDEAD - 1) : 1 << (CREATURE_TYPE_HUMANOID - 1);
    }
}

std::vector<Unit*> Unit::getAttackers() const {
    std::vector<Unit*> all;

    for (auto const& player : s_players) {
        if (player && player->IsAlive() && player->victim == m_guid) {
            all.push_back(player.get());
        }
    }

    return all;
}

MotionMaster* Unit::GetMotionMaster() const { return &s_motion; }
Player* Unit::GetCharmerOrOwnerPlayerOrPlayerItself() const { return const_cast<Player*>(ToPlayer()); }

float Unit::ModSpellCastTime(SpellInfo const* spell, int32 time) const {
    time = ToPlayer() ? int32(ToPlayer()->Modified(spell, SPELLMOD_CASTING_TIME, float(time))) : time;

    if (time <= 0 || spell->IsRangedWeaponSpell()) {
        return float(std::max(0, time));
    }

    return time / std::max(0.2f, ShareOf(SPELL_AURA_MOD_CASTING_SPEED_NOT_STACK));
}

Creature::Template const* Creature::GetCreatureTemplate() const {
    static Template const one;
    return &one;
}

// --- players ---

float Player::Modified(SpellInfo const* spell, int32 op, float value) const {
    if (!spell) {
        return value;
    }

    float flat = 0.0f;
    float share = 1.0f;

    for (SpellModifier const& mod : talentMods) {
        if (mod.op == op && mod.Affects(spell)) {
            flat += mod.percent ? 0.0f : mod.amount;
            share *= mod.percent ? 1.0f + mod.amount * 0.01f : 1.0f;
        }
    }

    for (AuraType type : {SPELL_AURA_ADD_FLAT_MODIFIER, SPELL_AURA_ADD_PCT_MODIFIER}) {
        for (AuraEffect const* effect : GetAuraEffectsByType(type)) {
            const SpellModifier mod = {effect->GetSpellInfo(), effect->index, effect->GetMiscValue(), type == SPELL_AURA_ADD_PCT_MODIFIER, float(effect->amount)};

            if (mod.op == op && mod.Affects(spell)) {
                flat += mod.percent ? 0.0f : mod.amount;
                share *= mod.percent ? std::max(0.0f, 1.0f + mod.amount * 0.01f) : 1.0f;
            }
        }
    }

    return (value + flat) * share;
}

BattlegroundQueueTypeId Player::GetBattlegroundQueueTypeId(uint32) const { return BATTLEGROUND_QUEUE_NONE; }
Battleground* Player::GetBattleground(bool) const { return &s_battleground; }
Group* Player::GetGroup() const { return &s_groups[team ? 1 : 0]; }

uint32 Battleground::GetPlayerTeam(ObjectGuid const& guid) const {
    Unit* unit = UnitOf(guid);
    return unit && unit->team ? HORDE : ALLIANCE;
}

// It only has to be another one for everybody: it gives a bot its own pace to interrupt at.
std::string Battleground::GetPlayerDisplayName(Player const* player) { return std::to_string(player->classID * 1000 + player->raceID * 100 + SlotOf(player)); }

Item* Player::GetItemByPos(uint8 bag, uint8 slot) const {
    const int32 hand = slot == EQUIPMENT_SLOT_MAINHAND ? 0 : slot == EQUIPMENT_SLOT_OFFHAND ? 1 : slot == EQUIPMENT_SLOT_RANGED ? 2 : -1;
    return bag == INVENTORY_SLOT_BAG_0 && hand >= 0 && holds[hand] ? const_cast<Item*>(&hands[hand]) : nullptr;
}

Item* Player::GetWeaponForAttack(WeaponAttackType type, bool) const {
    const int32 hand = type == BASE_ATTACK ? 0 : type == OFF_ATTACK ? 1 : 2;
    return holds[hand] && hands[hand].proto.Class == ITEM_CLASS_WEAPON ? const_cast<Item*>(&hands[hand]) : nullptr;
}

bool Player::HasItemFitToSpellRequirements(SpellInfo const* spell, Item const*) const {
    if (spell->EquippedItemClass < 0) {
        return true;
    }

    for (int32 hand = 0; hand < 3; hand++) {
        ItemTemplate const& item = hands[hand].proto;

        if (holds[hand] && int32(item.Class) == spell->EquippedItemClass && (!spell->EquippedItemSubClassMask || (spell->EquippedItemSubClassMask & 1 << item.SubClass))
            && (!spell->EquippedItemInventoryTypeMask || (spell->EquippedItemInventoryTypeMask & 1 << item.InventoryType))) {
            return true;
        }
    }

    return false;
}

// --- what the bots' own other parts say ---

namespace playerbot {

bool Forever::Active() { return false; }
std::vector<uint32> const* Forever::RanksOf(uint32) { return nullptr; }
uint32 Forever::KnownRank(Player const* player, uint32 id) { return ResolveKnownPlayerSpellInChain(player, id); }
uint32 Forever::KnownPetRank(Player const*, uint32) { return 0; }
bool Forever::IsRankOf(uint32 id, uint32 other) { return id == other; }
SpellInfo const* Forever::EffectiveSpell(Player const*, SpellInfo const* spell) { return spell; }
int32 Forever::CastTimeMs(Player const*, SpellInfo const* spell) { return spell ? int32(spell->CalcCastTime()) : 0; }
bool Forever::MeetsCastTimeLimit(Player const*, int32 time, int32 limit) { return limit < 0 || time <= limit; }
bool Forever::IsPureDispel(SpellInfo const*) { return true; }
uint8 Forever::TalentTree(Player const*) { return NO_TREE; }
bool Forever::IsStationaryChannel(uint32) { return false; }
bool Forever::IsOffGlobalCooldown(uint32) { return false; }

bool CtfCoordinator::GetOrders(Player const*, CtfBotOrders&) { return false; }
bool CtfCoordinator::IsTwoFlagCtf(Battleground const*) { return false; }
bool NodeCoordinator::GetOrders(Player const*, NodeBotOrders&) { return false; }
bool NodeCoordinator::IsNodeBattleground(Battleground const*) { return false; }
bool NodeCoordinator::IsBeyondHeldGround(Player const*, WorldObject const*) { return false; }
bool ObjectiveCoordinator::GetOrders(Player const*, ObjectiveBotOrders&) { return false; }
bool ObjectiveCoordinator::HasObjectives(Battleground const*) { return false; }
bool PveManager::MayProactivelyEngage(Player const*, Player const*) { return true; }
bool TravelRoutes::IsTakingLedge(Player const*) { return false; }
bool TravelRoutes::IsLeavingBase(Player const*) { return false; }
bool TravelRoutes::IsCuttingOff(Player const*) { return false; }
bool TravelRoutes::MayMountOnTheWay(Player const*) { return false; }

bool PvpClassActions::IsCasterSpellCooldownActive(Player const* player, uint32 id) {
    auto found = player->pauses.find(id);
    return found != player->pauses.end() && found->second > s_now;
}

void PvpClassActions::RegisterCasterSpellCooldown(Player const* player, uint32 id, std::chrono::milliseconds time) {
    const_cast<Player*>(player)->pauses[id] = s_now + uint32(time.count());
}

void PvpClassActions::RegisterCasterSpellCooldown(Player const* player, uint32 id, std::chrono::seconds time) {
    RegisterCasterSpellCooldown(player, id, std::chrono::duration_cast<std::chrono::milliseconds>(time));
}

bool PvpClassActions::IsWarlockCurseTargetCooldownActive(Player const* player, Unit const* target, uint32) {
    auto found = target ? player->curses.find(target->GetGUID().GetRawValue()) : player->curses.end();
    return found != player->curses.end() && found->second > s_now;
}

void PvpClassActions::RegisterWarlockCurseTargetCooldown(Player const* player, Unit const* target, uint32, std::chrono::seconds time) {
    const_cast<Player*>(player)->curses[target->GetGUID().GetRawValue()] = s_now + uint32(time.count()) * 1000;
}

bool PvpClassActions::CanFlankTarget(Unit const* attacker, Unit const* target) { return attacker && target; }
bool PvpClassActions::TryIssueShadowWraithFleeMovement(Player*, Unit*) { return false; }
std::string PvpClassActions::GetLastExecutionStatus(Player const* player) { return player->status; }
bool IsManagedRandomBot(Player const*) { return true; }
void Forever::Upkeep(Player*) {}
bool PvpClassActions::IsRefreshmentRefused(Player const*) { return true; }
bool PvpClassActions::IsCastWastedOnTargetImmunity(Unit const* caster, Unit const* target, SpellInfo const* spell) {
    return caster && target && spell && !spell->IsTargetingArea() && target->IsImmunedToSpell(spell, caster);
}

}
