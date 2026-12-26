#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_BODYSHAPE_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_BODYSHAPE_H

// Claude SOFT: the body shape settings (Engine/Source/Model2/M2Soft.h). Only what this client draws, on every character of
// a playable race it draws. CVars, 0 (as the models are) to 1: chestSize, chestJiggle, bulgeSize.
namespace BodyShape {
    // Any number of times; the character list has them as well as the world.
    void RegisterCVars();
    // Self-test builds only: the harness's Lua function. Call once the Lua state exists.
    void RegisterScripts();
}

#endif
