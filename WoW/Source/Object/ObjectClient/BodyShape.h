#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_BODYSHAPE_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_BODYSHAPE_H

// Claude SOFT: body shapes (Engine/Source/Model2/M2Soft.h). The size is each character's own: picked on the character
// creation screen, kept by the server, sent with the character list and to everyone near (PLAYER_BYTES_2, second byte).
// How much the parts move by themselves is this client's: the CVar bodyJiggle, 0 (off) to 1.
namespace BodyShape {
    // Any number of times; the character screens have it as well as the world.
    void RegisterCVars();
    // Self-test builds only: the harness's Lua function. Call once the Lua state exists.
    void RegisterScripts();
}

#endif
