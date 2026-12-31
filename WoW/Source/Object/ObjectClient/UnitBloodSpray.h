#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITBLOODSPRAY_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITBLOODSPRAY_H

#include <cstdint>

class ATTACKROUNDINFO;
class CGUnit_C;
struct WOWGUID;

// Claude SPRAY: blood flies out of whoever is hit, falls, and lands on who stands in its way. CVar bloodSpray, 1 or 0.
//
// A blow that lands throws drops from where it strikes: most along the swing and past the victim, some back at the
// attacker, some down the victim's own body; more and faster for a big hit or a critical one. Each falls by itself. One
// that meets a body is gone there and leaves its stain at that place (UnitBattleWear::OnDrop, as long as battle wear is
// shown); one that meets the ground is gone. The victim's own kind of blood decides the colour, UnitBlood.dbc as for the
// game's own spurt, which this takes the place of; what has none here keeps that spurt. Only drawn: nothing is sent, and nothing in the game waits for it.
//
// Off, every blow goes straight to battle wear as it did before, and nothing is made, loaded or looked up here.
namespace UnitBloodSpray {
    void RegisterCVars();
    // Self-test builds only: the harness's Lua functions. Call once the Lua state exists.
    void RegisterScripts();
    bool On();
    // The kind of blood this unit has, UnitBlood.dbc, 0 for none. The game gives everybody some, red when it knows no better:
    // here elementals, machines, totems, bones and ghosts have none.
    uint32_t KindOf(CGUnit_C* unit);
    // The server tells of a swing: its blood waits until the swing lands. With no blood that flies, battle wear has it now.
    void OnSwing(const ATTACKROUNDINFO& info);
    // A swing landed. True: its blood is seen to, the game's own spurt is not wanted.
    bool OnRound(CGUnit_C* victim, const ATTACKROUNDINFO& info);
    // A physical ability did damage. It waits for the attacker's animation to land.
    void OnAbility(const WOWGUID& victim, const WOWGUID& attacker, int32_t damage, bool crit);
    // This unit's attack animation reached the moment it lands.
    void OnContact(CGUnit_C* attacker);
    // Once a frame, when the units have moved.
    void Update();
    // Behind the last of the world's see-through models.
    void Render();
    // Leaving the game.
    void Leave();
}

#endif
