#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITBATTLEWEAR_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITBATTLEWEAR_H

#include <cstdint>
#include "WoW/Source/Object/Types.h"

class C3Vector;
class CGUnit_C;
struct WOWGUID;

// Claude WEAR: battle wear. Players (and copies of players) get bloody in close fights, muddy from the feet up on bare
// and wet ground, and snowed on; deep water and coming back to life clean them, and it all fades by itself. Only what
// this client draws, worked out from what it sees: nothing is sent, and two players may see a character a little
// differently. CVar battleWear: 0 = off, up to 1 = full. The drawing: Engine/Source/Model2/M2BattleWear.h.
namespace UnitBattleWear {
    void RegisterCVars();
    // Self-test builds only: the harness's Lua functions. Call once the Lua state exists.
    void RegisterScripts();
    // Once a frame for every unit, before the scene animates.
    void PreAnimate(CGUnit_C* unit);
    // Leaving the game: the next realm's players have the same guids.
    void Leave();
    // A blow as the server tells it. Melee swings, and physical abilities when the two stand close. Both get some, all over.
    // Everything reaches this through UnitBloodSpray, which keeps the blows whose blood flies: those stain by the drop.
    void OnBlow(const WOWGUID& victim, const WOWGUID& attacker, int32_t damage, bool critical, bool swing);
    // Whether any wear is shown at all.
    bool Shows();
    // Blood has landed on a character, at a place in the world. kind: UnitBlood.dbc.
    void OnDrop(CGUnit_C* unit, const C3Vector& at, float amount, uint32_t kind);
}

#endif
