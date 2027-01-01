#ifndef WOW_SOURCE_WORLDCLIENT_ARENASCREEN_H
#define WOW_SOURCE_WORLDCLIENT_ARENASCREEN_H

#include "WoW/Source/Object/WGUID.h"

// The screen over the Gurubashi Arena: four sides, and on each the YouTube video everybody there watches together.
// The realm says where it hangs, what is on and since when, and takes the gold; the messages are in tc-lplus,
// scripts/Custom/custom_arena_screen.cpp. VideoPlayer.cpp plays the video. The window is
// Gameplay/Realm/Modules/CenturionArenaScreen.lua.
namespace ArenaScreen {
    void Reset();                           // another map
    void Leave();                           // out of the world: the browser goes too
    void Prepare();                         // before the world is drawn
    void Render();                          // with the solid things of the world
    // An addon message of the realm. True: it was ours alone and the Lua side need not see it.
    bool OnAddonMessage(const char* prefix, const char* message, WOWGUID sender);
    void RegisterScriptFunctions();
    void UnregisterScriptFunctions();
}

#endif
