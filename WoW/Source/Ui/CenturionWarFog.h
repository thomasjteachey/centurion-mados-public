#ifndef WOW_SOURCE_UI_CENTURION_WAR_FOG_H
#define WOW_SOURCE_UI_CENTURION_WAR_FOG_H

// Centurion: Warcraft III's fog of war for Balin's Tomb. The server keeps what the party sees on a grid
// and hides the enemies outside it (TrinityCore: Battlegrounds/Zones/BattlegroundBLTFog.h, which documents
// the lines); here the ground nobody sees is darkened and the ground nobody ever saw is black.
namespace CenturionWarFog {
    // The map the player stands on has a fog of war, and this renderer can draw it.
    bool IsActive();
    // Over the finished world, before the names (CGWorldFrame::OnWorldRender).
    void Render();

    // CenturionWarFog(line): one line of the server's, without its "FOG:". Without a line it returns
    // whether the fog is up, the cells seen now and the cells ever seen.
    void RegisterScriptFunctions();
    void UnregisterScriptFunctions();
}

#endif
