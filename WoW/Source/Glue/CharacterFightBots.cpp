#include "WoW/Source/Glue/CharacterFightBots.h"
#include <cmath>
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/ChrClassesRec.h"
#include "WoW/Source/DB/Rec/SpellCastTimesRec.h"
#include "WoW/Source/DB/Rec/SpellDurationRec.h"
#include "WoW/Source/DB/Rec/SpellRadiusRec.h"
#include "WoW/Source/DB/Rec/SpellRangeRec.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/DB/Rec/SpellShapeshiftFormRec.h"
#include "WoW/Source/DB/Rec/TalentRec.h"
#include "WoW/Source/Glue/CharacterFightGround.h"
#include "WoW/Source/Glue/CharacterFightMap.h"
#include "WoW/Source/Playerbot/PlayerbotData.h"

namespace {

constexpr uint32_t WALLS = 0x100171;

class Client : public PlayerbotData::Source {
public:
    bool GetSpell(int32_t id, PlayerbotData::Spell& to) override {
        SpellRec from;

        if (!g_spellDB.GetRecord(id, &from)) {
            return false;
        }

        to = PlayerbotData::Spell{};
        to.id = id;
        to.category = from.m_category;
        to.dispel = from.m_dispelType;
        to.mechanic = from.m_mechanic;
        const int32_t attributes[8] = {from.m_attributes, from.m_attributesEx, from.m_attributesExB, from.m_attributesExC, from.m_attributesExD, from.m_attributesExE, from.m_attributesExF, from.m_attributesExG};

        for (int32_t i = 0; i < 8; i++) {
            to.attributes[i] = static_cast<uint32_t>(attributes[i]);
            to.reagent[i] = from.m_reagent[i];
            to.reagentCount[i] = from.m_reagentCount[i];
        }

        to.stances = from.m_shapeshiftMask[0];
        to.stancesNot = from.m_shapeshiftExclude[0];
        to.targets = from.m_targets;
        to.targetCreatureType = from.m_targetCreatureType;
        to.facing = from.m_facingCasterFlags;
        to.casterAuraState = from.m_casterAuraState;
        to.targetAuraState = from.m_targetAuraState;
        to.casterAuraStateNot = from.m_excludeCasterAuraState;
        to.targetAuraStateNot = from.m_excludeTargetAuraState;
        to.casterAuraSpell = from.m_casterAuraSpell;
        to.targetAuraSpell = from.m_targetAuraSpell;
        to.excludeCasterAuraSpell = from.m_excludeCasterAuraSpell;
        to.excludeTargetAuraSpell = from.m_excludeTargetAuraSpell;
        const SpellCastTimesRec* time = g_spellCastTimesDB.GetRecord(from.m_castingTimeIndex);
        to.castTime = time ? time->m_base : 0;
        to.recovery = from.m_recoveryTime;
        to.categoryRecovery = from.m_categoryRecoveryTime;
        to.interruptFlags = from.m_interruptFlags;
        to.auraInterruptFlags = from.m_auraInterruptFlags;
        to.channelInterruptFlags = from.m_channelInterruptFlags;
        to.procFlags = from.m_procTypeMask;
        to.procChance = from.m_procChance;
        to.procCharges = from.m_procCharges;
        to.maxLevel = from.m_maxLevel;
        to.baseLevel = from.m_baseLevel;
        to.spellLevel = from.m_spellLevel;
        const SpellDurationRec* duration = g_spellDurationDB.GetRecord(from.m_durationIndex);
        to.duration = duration ? duration->m_duration : 0;
        to.durationMost = duration ? duration->m_maxDuration : 0;
        to.powerType = from.m_powerType;
        to.powerCost = from.m_manaCost;
        to.powerCostPercent = from.m_manaCostPct;

        if (const SpellRangeRec* range = g_spellRangeDB.GetRecord(from.m_rangeIndex)) {
            to.rangeFlags = range->m_flags;

            for (int32_t i = 0; i < 2; i++) {
                to.rangeMin[i] = range->m_rangeMin[i];
                to.rangeMax[i] = range->m_rangeMax[i];
            }
        }

        to.speed = from.m_speed;
        to.stacks = from.m_cumulativeAura;
        to.itemClass = from.m_equippedItemClass;
        to.itemSubclasses = from.m_equippedItemSubclass;
        to.itemPlaces = from.m_equippedItemInvTypes;
        const int32_t* masks[3] = {from.m_effectSpellClassMaskA, from.m_effectSpellClassMaskB, from.m_effectSpellClassMaskC};

        for (int32_t i = 0; i < 3; i++) {
            PlayerbotData::Spell::Effect& effect = to.effects[i];
            const SpellRadiusRec* radius = g_spellRadiusDB.GetRecord(from.m_effectRadiusIndex[i]);
            effect.effect = from.m_effect[i];
            effect.dieSides = from.m_effectDieSides[i];
            effect.basePoints = from.m_effectBasePoints[i];
            effect.mechanic = from.m_effectMechanic[i];
            effect.targetA = from.m_implicitTargetA[i];
            effect.targetB = from.m_implicitTargetB[i];
            effect.aura = from.m_effectAura[i];
            effect.period = from.m_effectAuraPeriod[i];
            effect.chain = from.m_effectChainTargets[i];
            effect.itemType = from.m_effectItemType[i];
            effect.misc = from.m_effectMiscValue[i];
            effect.miscB = from.m_effectMiscValueB[i];
            effect.trigger = from.m_effectTriggerSpell[i];
            effect.perLevel = from.m_effectRealPointsPerLevel[i];
            effect.perCombo = from.m_effectPointsPerCombo[i];
            effect.amplitude = from.m_effectAmplitude[i];
            effect.radius = radius ? radius->m_radius : 0.0f;

            for (int32_t k = 0; k < 3; k++) {
                effect.mask[k] = static_cast<uint32_t>(masks[i][k]);
                to.familyFlags[k] = static_cast<uint32_t>(from.m_spellClassMask[k]);
            }
        }

        to.icon = from.m_spellIconID;
        to.name = from.m_name ? from.m_name : "";
        to.rank = from.m_nameSubtext ? from.m_nameSubtext : "";
        to.startRecoveryCategory = from.m_startRecoveryCategory;
        to.startRecovery = from.m_startRecoveryTime;
        to.family = from.m_spellClassSet;
        to.defense = from.m_defenseType;
        to.prevention = from.m_preventionType;
        to.school = from.m_schoolMask;
        to.totemCategory[0] = from.m_requiredTotemCategoryID[0];
        to.totemCategory[1] = from.m_requiredTotemCategoryID[1];
        return true;
    }

    void GetTalents(std::vector<PlayerbotData::Talent>& talents) override {
        for (int32_t i = 0; i < g_talentDB.m_numRecords; i++) {
            const TalentRec* talent = g_talentDB.GetRecordByIndex(i);

            if (talent) {
                const int32_t* rank = talent->m_spellRank;
                talents.push_back({talent->m_id, talent->m_tabID, {rank[0], rank[1], rank[2], rank[3], rank[4]}});
            }
        }
    }

    bool GetForm(int32_t id, PlayerbotData::Form& form) override {
        const SpellShapeshiftFormRec* rec = g_spellShapeshiftFormDB.GetRecord(id);

        if (rec) {
            form.flags = static_cast<uint32_t>(rec->m_flags);
            form.roundTime = rec->m_combatRoundTime;
        }

        return rec != nullptr;
    }

    int32_t GetClassFamily(int32_t classID) override {
        const ChrClassesRec* rec = g_chrClassesDB.GetRecord(classID);
        return rec ? rec->m_spellClassSet : 0;
    }

    bool Sees(const float (&from)[3], const float (&to)[3]) override {
        return CharacterFightMap::Reach(C3Vector(from[0], from[1], from[2]), C3Vector(to[0], to[1], to[2]), WALLS) > 0.97f;
    }

    void Leap(const float (&from)[3], float facing, float distance, float (&to)[3]) override {
        for (int32_t i = 0; i < 3; i++) {
            to[i] = from[i];
        }

        for (float way = 0.5f; way <= distance; way += 0.5f) {
            const C2Vector at(from[0] + std::cos(facing) * way, from[1] + std::sin(facing) * way);

            if (!CharacterFightGround::Straight(C2Vector(to[0], to[1]), at) || !CharacterFightGround::Clear(C2Vector(to[0], to[1]), to[2], at)) {
                break;
            }

            to[0] = at.x;
            to[1] = at.y;
            to[2] = CharacterFightGround::Height(at, to[2]);
        }
    }
};

int32_t DefenseOf(int32_t spellID) {
    SpellRec spell;
    return spellID > 0 && g_spellDB.GetRecord(spellID, &spell) ? spell.m_defenseType : 0;
}

}

PlayerbotData::Source* CharacterFightBots::Knowledge() {
    static Client client;
    return &client;
}

int32_t CharacterFightBots::DisplayOf(int32_t form, int32_t raceID, bool sheep, bool owlkin) {
    constexpr int32_t SHEEP = 856;

    if (sheep) {
        return SHEEP;
    }

    // Empowered Moonkin, as the server shows it (Unit::GetModelForForm).
    if (owlkin) {
        return raceID == 6 ? 5927 : 12237;
    }

    // The table knows the night elf's beasts only; the server tells the others apart.
    if (raceID == 6) {
        switch (form) {
            case 1: return 8571;
            case 5:
            case 8: return 2289;
            case 31: return 15375;
            default: break;
        }
    }

    const SpellShapeshiftFormRec* rec = form > 0 ? g_spellShapeshiftFormDB.GetRecord(form) : nullptr;
    return rec ? rec->m_creatureDisplayID[0] : 0;
}

bool CharacterFightBots::IsBlow(int32_t spellID) {
    return DefenseOf(spellID) == 2;
}

bool CharacterFightBots::IsShot(int32_t spellID) {
    return DefenseOf(spellID) == 3;
}

bool CharacterFightBots::IsForward(int32_t spellID) {
    SpellRec spell;
    return spellID > 0 && g_spellDB.GetRecord(spellID, &spell) && (spell.m_facingCasterFlags & 1);
}

bool CharacterFightBots::IsBackstab(int32_t spellID) {
    SpellRec spell;
    return spellID > 0 && g_spellDB.GetRecord(spellID, &spell) && spell.m_name && !SStrCmp(spell.m_name, "Backstab", STORM_MAX_STR);
}
