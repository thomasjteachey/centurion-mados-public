#ifndef WOW_SOURCE_PLAYERBOT_PLAYERBOTFIGHT_H
#define WOW_SOURCE_PLAYERBOT_PLAYERBOTFIGHT_H

#include <cstdint>
#include <vector>
#include "WoW/Source/Playerbot/PlayerbotData.h"

// Claude BOTS: a fight between two teams of the realm's bots, without the realm. What everybody casts, at whom, and when
// they run up or away is decided by the server's own code (Shared/); here the spells do what the game's tables say of
// them, with the health and gear of a level 60 character. Who asks moves the bodies: it says where everybody is and gets
// told where they want to go. Nothing of the client is needed (Tools/playerbot/test runs it in a console).
namespace PlayerbotFight {

constexpr int32_t MOST = 32;

enum Arms { ARMS_NONE, ARMS_ONE, ARMS_SHIELD, ARMS_PAIR, ARMS_TWO, ARMS_STAFF };
enum Shot { SHOT_NONE, SHOT_BOW, SHOT_WAND };
enum Blade { BLADE_GUESS, BLADE_DAGGER, BLADE_OTHER };     // in the right hand; a rogue without a dagger cannot backstab

enum Kind {
    KIND_CAST,                              // begins to cast; seconds, a channel if amount is 1
    KIND_STOP,                              // what it was casting comes to nothing
    KIND_GO,                                // the spell leaves its hands
    KIND_THROW,                             // it flies to the other one; seconds
    KIND_LAND,                              // it has reached the other one
    KIND_SWING,                             // with a weapon; amount is 1 for the left hand
    KIND_MISS,                              // the other one dodges or parries it
    KIND_SHOOT,                             // with a bow, a gun or a wand; seconds until it lands
    KIND_HURT,                              // who is the one hurt; amount
    KIND_HEAL,
    KIND_FALL,
    KIND_AURA,                              // it has come under a spell, or stays under it for longer
    KIND_AURA_END,
    KIND_LEAP,                              // charges, blinks or is thrown to a place; seconds, 0 = at once
    KIND_JUMP,                              // jumps along its way, to cast at somebody behind it in the air; seconds until it lands
};

struct Event {
    Kind kind;
    int32_t who;
    int32_t other;                          // -1 = nobody
    int32_t spell;
    float amount;
    float seconds;
    float to[3];
};

enum Wish { WISH_NONE, WISH_REACH, WISH_FLEE, WISH_STAND, WISH_BEHIND, WISH_STRAY };

struct Order {
    Wish wish;                              // WISH_NONE: on as before, or stand if there is nothing to go on with
    int32_t who;                            // from whom or to whom
    float range;
};

struct State {
    float health;                           // 0 to 1
    float power;
    int32_t enemy;                          // whom it fights, -1 = nobody
    int32_t form;                           // a druid's or shaman's, 0 = its own
    bool owlkin;                            // the moonkin with Empowered Moonkin
    float speed;                            // 1 = running
    bool stands;                            // cannot take a step
    bool helpless;                          // stunned, asleep or changed into something
    bool afraid;
    bool changed;                           // a sheep
    bool hidden;                            // cannot be seen but by its own
    bool fights;
    bool healer;
    int32_t aim;                            // whom it turns to at once, in the air or standing, -1 = nobody
    bool turns;                             // it is in the air for that, and its way is not to be changed
    bool waits;                             // it is to stop now, not when it looks again where to go
};

// A fight on the ground the source knows. Only one at a time. In an endless one nobody dies or runs out of mana: a blow that
// would kill gives all the health back instead, so that there is still somebody to heal.
void Begin(PlayerbotData::Source* source, uint32_t seed, bool endless = false);
void End();

// Somebody comes in, fresh; tree 0 to 2 is the talents (as the bots count them), -1 any. With talents of its own, given as
// their spells, it plays those and tree does not matter, unless they say nothing of what it is.
void Join(int32_t slot, int32_t team, int32_t classID, int32_t raceID, int32_t tree, Arms arms, Shot shot, float radius, const std::vector<int32_t>& talents = {}, Blade blade = BLADE_GUESS);
void Leave(int32_t slot);
bool There(int32_t slot);

// Where it is now, whether it runs, and which way it looks; room is how far its way goes straight on.
void Place(int32_t slot, float x, float y, float z, float facing, bool runs, float room = 0.0f);

// What a team does for whoever has come in since the last time, before the doors open: blessings, armors, stances.
void Prepare();

// It takes a flag or the like, and does nothing else until this is said again with false.
void Occupy(int32_t slot, bool busy);

// What happens in the time until now. The events stay until the next step.
const std::vector<Event>& Step(uint32_t milliseconds);

Order Wants(int32_t slot);
State Look(int32_t slot);
const char* TreeOf(int32_t slot);

// For the test: what the bot has decided last, and why.
const char* Thought(int32_t slot);

}

#endif
