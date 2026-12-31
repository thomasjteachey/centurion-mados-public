#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITLOOSE_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITLOOSE_H

#include <cstdint>

class C3Vector;
class CGUnit_C;
class CM2Model;
class PendingSpellCastData;
class SpellRec;
struct WOWGUID;

// Claude LOOSE: what a unit held as its body went limp (UnitRagdoll.h) leaves its hands and falls to the ground beside
// it: weapons, shields, bows. And explosions nearby shove the bodies and the weapons that already lie there. Only what
// this client draws, and only with a limp body: the same slider caps both (UnitRagdoll::Share).
//
// An item that lies on the ground is still the hand's (Engine/Source/Model2/M2LooseItem.h): it fades, hides and goes
// away with its unit. What is on the back or the hip stays there.
namespace UnitLoose {
    // The rest of the interface is for UnitRagdoll. Drop: the body was just made, and starts with this push.
    void Drop(CGUnit_C* unit, CM2Model* model, const C3Vector& push);
    // Before the body's step: the explosions of this frame.
    void Shove(CM2Model* model);
    // After it.
    void Step(CM2Model* model, float elapsed, const C3Vector& anchor);
    // Alive again: back in the hands at once.
    void Return(CM2Model* model);
    // Its unit left the client's world (UnitRagdoll::OnDisable), and whether any of it was still on the move then.
    void Suspend(CM2Model* model);
    bool Suspended(const CM2Model* model);

    // Self-test builds only: the harness's Lua functions.
    void RegisterScripts();
    // True while something the dead unit held lies on the ground.
    bool Dropped(const CGUnit_C* unit);
    // A spell was cast, and lands in `delay` ms. source: the unit or the object it comes from.
    void OnSpellGo(const SpellRec* spell, const PendingSpellCastData& data, const WOWGUID& source, uint32_t delay);
}

#endif
