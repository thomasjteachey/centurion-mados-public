#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHTLOOKS_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHTLOOKS_H

#include <cstdint>
#include "WoW/Source/Glue/CharacterFightScene.h"

class CCharacterComponent;
class CHARACTER_INFO;
class CM2Model;

// Claude FIGHT: what a fighter looks like. An account's own characters come as the server lists them, made-up ones are
// written in the same form, and both are dressed here.
namespace CharacterFightLooks {
    // How the weapon is held, which decides the animations.
    enum Hold { HOLD_FISTS, HOLD_ONE, HOLD_PAIR, HOLD_TWO, HOLD_LONG, HOLD_BOW, HOLD_GUN };

    struct Body {
        CCharacterComponent* component;
        CharacterFightScene::Thing thing;
        Hold hold;              // what is in the hands now
        Hold shoots;            // the bow, gun or crossbow somebody has, HOLD_FISTS = none
        bool bullets;           // a gun, not a crossbow, which is held like one
        float scale;
        float radius;
        float height;
        bool complete;          // nothing of it is missing any more
        bool tabard;            // its guild's colours have not come from the server yet
        uint32_t asked;         // when they were last looked for
        uint32_t started;
    };

    bool IsHorde(int32_t race);

    // Somebody who might fight on a side: race, class, gear of the class and a face of its own. The same seed is the
    // same one again.
    void Invent(CHARACTER_INFO& info, bool horde, int32_t classID, uint32_t seed);

    // Without a server a guild's colours cannot be asked for yet: Refresh does it later.
    bool Build(Body& body, const CHARACTER_INFO& info, bool invented, bool server);

    // Who shoots takes the other weapons in hand for a fight at arm's length, and the bow again for the next shot.
    void Draw(Body& body, const CHARACTER_INFO& info, bool melee);

    // Whether there is a dagger in a hand (INVSLOT_MAINHAND or INVSLOT_OFFHAND).
    bool HoldsDagger(const CHARACTER_INFO& info, int32_t slot);

    // What a creature holds in its hands.
    void Equip(CM2Model* model, const CHARACTER_INFO& info);

    // True once it can be shown; it is put together by the component thread.
    bool Complete(Body& body);

    // Every frame: the guild's colours as soon as they are there, and whatever has changed is painted on the body.
    void Refresh(Body& body, const CHARACTER_INFO& info);
    void Free(Body& body);

    // The beast somebody has turned into.
    struct Shape {
        int32_t display;        // 0 = none
        CharacterFightScene::Thing thing;
        float scale;
    };

    void Turn(Shape& shape, int32_t display);

    // Its files have been read, so that it can take the body's place.
    bool Seen(const Shape& shape);
}

#endif
