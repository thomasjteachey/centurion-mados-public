#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITRAGDOLL_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITRAGDOLL_H

class CGUnit_C;

// Claude RAGDOLL: units die as limp bodies (Engine/Source/Model2/M2Ragdoll.h) instead of playing the death
// animation. Only what this client draws: the unit stays where the server has it, and the body is tied to
// that place. CVar ragdollDeaths (1 = on).
namespace UnitRagdoll {
    void RegisterCVars();
    // Self-test builds only: the harness's Lua functions. Call once the Lua state exists.
    void RegisterScripts();
    // The unit's health just reached zero.
    void OnDeath(CGUnit_C* unit);
    // Once a frame for every unit, before the scene animates.
    void PreAnimate(CGUnit_C* unit);
}

#endif
