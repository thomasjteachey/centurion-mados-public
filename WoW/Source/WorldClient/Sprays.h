#ifndef WOW_SOURCE_WORLDCLIENT_SPRAYS_H
#define WOW_SOURCE_WORLDCLIENT_SPRAYS_H

#include <cstdint>
#include "WoW/Source/Object/WGUID.h"

// Sprays: a player stamps an emblem on the wall or the ground they look at, and the players near by see it.
// The realm switches it on (world state 45120) and checks every spray; the messages are in tc-lplus,
// game/Miscellaneous/Sprays.h. The window that picks the emblem is Gameplay/Realm/Modules/CenturionSprays.lua.
namespace Sprays {
    constexpr uint32_t EMBLEMS = 12;        // 1 to 12, drawn for this and free to everybody: Interface\Centurion\Sprays
    constexpr uint32_t FIRST_ICON = 101;    // from here on WoW's own icons, won from the Random Spray box
    extern const char* const s_icons[];     // SprayIcons.cpp
    extern const uint32_t s_iconCount;

    void Reset();                           // another map: nothing of the old one stays
    void Render();                          // after the ground and the buildings, before models, water and smoke
    // An addon message of the realm. True: it was ours alone and the Lua side need not see it.
    bool OnAddonMessage(const char* prefix, const char* message, WOWGUID sender);
    void RegisterScriptFunctions();
    void UnregisterScriptFunctions();
}

#endif
