#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITFLOP_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITFLOP_H

#include <cstdint>

class CGUnit_C;

// The flop key: the player goes limp, tumbles on the way they were going and down whatever is steep enough, and lies
// there until they move or jump. The realm allows it (world state 45125; never in a fight, a battleground or an arena) and makes
// them get up when a fight starts; tc-lplus, game/Miscellaneous/Flop.h.
//
// For the realm and for clients that know nothing of this the player sleeps on the ground, with a mark in the byte of
// UNIT_FIELD_BYTES_1 that only pets use. This client draws a limp body instead (UnitRagdoll). The tumble is the
// player's own movement: a small launch each time they come down, sent like the answer to a knock back.
namespace UnitFlop {
    // Limp right now. For the player on this client from the moment the realm says so until they stand up here.
    bool Down(const CGUnit_C* unit);
    // The jump key, or a movement key pressed anew: true when the player lay there and gets up now.
    bool GetUp();
    // The realm has set the player's stand state; call it after the state is set.
    void OnStandState(uint32_t standState);
    // Once a frame.
    void Update();
    void RegisterScripts();
}

#endif
