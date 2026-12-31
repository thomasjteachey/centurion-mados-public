#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITCRUNCH_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITCRUNCH_H

#include <cstdint>

class ATTACKROUNDINFO;
class CGUnit_C;
struct WOWGUID;

// Claude CRUNCH: big hits feel heavy. CVar crunch, 0 (off) to 1. Three things, all of them only drawn:
//   - a critical melee hit or melee ability holds the poses of the two units in it for a few hundredths of a second
//     (Engine/Source/Model2/M2PoseHold.h says why nothing else notices);
//   - a hit the player deals or takes kicks the camera, by how much of the victim's full health it took;
//   - metal on metal sparks: a parry, a shield, mail and plate.
// White hits come at the moment the swing lands ($CAH, CGUnit_C::HandleCombatAnimEvent). An ability's damage comes from
// the server as its animation starts, so it waits for that animation to land.
namespace UnitCrunch {
    void RegisterCVars();
    // Self-test builds only: the harness's Lua functions. Call once the Lua state exists.
    void RegisterScripts();
    // A swing landed on this unit (or was parried, blocked, dodged...).
    void OnRound(CGUnit_C* victim, const ATTACKROUNDINFO& info);
    // A spell or ability did damage.
    void OnSpellDamage(const WOWGUID& victim, const WOWGUID& attacker, uint32_t spellId, uint32_t damage, uint32_t blocked, bool crit, bool periodic);
    // An ability was parried (4) or blocked (5): the server's miss reasons.
    void OnSpellMiss(CGUnit_C* victim, const WOWGUID& attacker, uint32_t reason);
    // This unit's attack animation reached the moment it lands.
    void OnContact(CGUnit_C* attacker);
    // Once a frame.
    void Update();
    // How long until the attack animation this unit is in lands, in ms; 0 when none is about to.
    uint32_t UntilContact(const CGUnit_C* unit);
}

#endif
