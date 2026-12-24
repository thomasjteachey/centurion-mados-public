#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITCLOTH_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITCLOTH_H

class CGUnit_C;

// Claude CLOTH: capes, robes, tabards and long hair swing with the character and the wind
// (Engine/Source/Model2/M2Cloth.h). Only what this client draws. CVar clothPhysics: 0 = off, up to 1 = full.
namespace UnitCloth {
    void RegisterCVars();
    // Self-test builds only: the harness's Lua functions. Call once the Lua state exists.
    void RegisterScripts();
    // Once a frame for every unit, before the scene animates.
    void PreAnimate(CGUnit_C* unit);
}

#endif
