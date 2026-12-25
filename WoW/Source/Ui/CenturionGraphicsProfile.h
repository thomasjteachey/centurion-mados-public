#ifndef WOW_SOURCE_UI_CENTURION_GRAPHICS_PROFILE_H
#define WOW_SOURCE_UI_CENTURION_GRAPHICS_PROFILE_H

#include <cstdint>

// Centurion (WoW Forever parity): a second set of graphics settings for raids and battlegrounds.
//
// Forever keeps each graphics cvar twice: "farclip" is the base value and "RAIDfarclip" the raid and
// battleground value, with "RAIDsettingsEnabled" choosing whether the second set is used at all. Here
// every setting of the Effects and Mados HD pages that the client can change while it runs has such a
// twin. While the player is in a raid or a battleground with the option ticked, the twin's value is put
// in force as an override of the base cvar (CVar::SetOverride), so the base cvar keeps what the player
// chose for everywhere else, in the options screen and in Config.wtf.
namespace CenturionGraphicsProfile {
    // Registers "RAIDsettingsEnabled", "raidGraphicsQuality" and a "RAID<name>" twin for every managed
    // cvar that exists by now. Cheap and safe to call again: renderer cvars appear at different times.
    void EnsureCVars();

    // The map is about to load (CWorld::LoadMap): choose the set before the map reads its settings.
    void OnLoadMap(int32_t mapID);
    // The player is in the world (also after a UI reload, which loads no map).
    void OnEnterWorld();
    // The player left the world: the base values are in force again before anything is saved.
    void OnLeaveWorld();

    // Every frame of the game UI. Renderer cvars are registered when the world is first drawn, after the
    // first map load, so the choice is made again a little later.
    void OnIdle();

    // True while the raid and battleground values are in force.
    bool IsRaidSetActive();

    void RegisterScriptFunctions();
    void UnregisterScriptFunctions();
}

#endif
