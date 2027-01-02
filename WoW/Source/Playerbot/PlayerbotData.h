#ifndef WOW_SOURCE_PLAYERBOT_PLAYERBOTDATA_H
#define WOW_SOURCE_PLAYERBOT_PLAYERBOTDATA_H

#include <cstdint>
#include <vector>

// Claude BOTS: what the bots have to know of the game's own tables and of the ground they stand on. The client gives them
// both (CharacterFight); a test gives them the tables' files and a flat field.
namespace PlayerbotData {

struct Spell {
    int32_t id, category, dispel, mechanic;
    uint32_t attributes[8];
    uint32_t stances, stancesNot;
    int32_t targets, targetCreatureType;
    uint32_t facing;                        // 1: the target has to be in front
    int32_t casterAuraState, targetAuraState, casterAuraStateNot, targetAuraStateNot;
    int32_t casterAuraSpell, targetAuraSpell, excludeCasterAuraSpell, excludeTargetAuraSpell;
    int32_t castTime;                       // milliseconds
    int32_t recovery, categoryRecovery;
    uint32_t interruptFlags, auraInterruptFlags, channelInterruptFlags;
    uint32_t procFlags;
    int32_t procChance, procCharges;
    int32_t maxLevel, baseLevel, spellLevel;
    int32_t duration;                       // milliseconds, -1 = until it is taken off
    int32_t durationMost;
    int32_t powerType, powerCost, powerCostPercent;
    int32_t rangeFlags;
    float rangeMin[2], rangeMax[2];         // against enemies, for friends
    float speed;
    int32_t stacks;
    int32_t reagent[8], reagentCount[8];
    int32_t itemClass, itemSubclasses, itemPlaces;
    struct Effect {
        int32_t effect, dieSides, basePoints, mechanic, targetA, targetB, aura, period, chain, itemType, misc, miscB, trigger;
        float perLevel, perCombo, amplitude, radius;
        uint32_t mask[3];
    } effects[3];
    int32_t icon;
    const char* name;
    const char* rank;
    int32_t startRecoveryCategory, startRecovery;
    int32_t family;
    uint32_t familyFlags[3];
    int32_t defense, prevention;
    uint32_t school;
    int32_t totemCategory[2];
};

struct Talent {
    int32_t id, tab;
    int32_t ranks[5];
};

struct Form {
    uint32_t flags;
    int32_t roundTime;
};

class Source {
public:
    virtual ~Source() = default;
    virtual bool GetSpell(int32_t id, Spell& spell) = 0;
    virtual void GetTalents(std::vector<Talent>& talents) = 0;
    virtual bool GetForm(int32_t id, Form& form) = 0;
    virtual int32_t GetClassFamily(int32_t classID) = 0;

    // Whether one sees from a point to another, both at the height of the eyes.
    virtual bool Sees(const float (&from)[3], const float (&to)[3]) = 0;

    // The farthest point one can walk to straight ahead, on the ground.
    virtual void Leap(const float (&from)[3], float facing, float distance, float (&to)[3]) = 0;
};

}

#endif
