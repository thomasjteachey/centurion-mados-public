#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITRAGDOLL_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITRAGDOLL_H

#include <cstdint>

class C3Vector;
class CGUnit_C;
struct WOWGUID;

// Claude RAGDOLL: units die as limp bodies (Engine/Source/Model2/M2Ragdoll.h) instead of playing the death
// animation. Only what this client draws: the unit stays where the server has it, and the body is tied to
// that place. CVar ragdollDeaths (1 = on).
namespace UnitRagdoll {
    void RegisterCVars();
    // Self-test builds only: the harness's Lua functions. Call once the Lua state exists.
    void RegisterScripts();
    // A combat packet told of a blow with overkill: damage past the victim's last health. It comes ahead of
    // the update that takes the health to zero, and decides which way and how hard the body goes.
    void OnBlow(const WOWGUID& victim, const WOWGUID& attacker, int32_t overkill);
    // The unit's health just reached zero.
    void OnDeath(CGUnit_C* unit);
    // Once a frame for every unit, before the scene animates.
    void PreAnimate(CGUnit_C* unit);
    // The ground a body lies on under `pos`: see M2RagdollParams::ground.
    bool Ground(const C3Vector& pos, float up, float down, float* height);
}

#endif
