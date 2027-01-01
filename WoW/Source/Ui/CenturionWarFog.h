#ifndef WOW_SOURCE_UI_CENTURION_WAR_FOG_H
#define WOW_SOURCE_UI_CENTURION_WAR_FOG_H

// Centurion: Warcraft III's fog of war for Balin's Tomb. The server keeps what the party sees on a grid
// and hides the enemies outside it (TrinityCore: Battlegrounds/Zones/BattlegroundBLTFog.h, which documents
// the lines); here the ground nobody sees is darkened and the ground nobody ever saw is black, in the world,
// on the minimap (CGMinimapFrame::Render) and on the world map and the zone map (CENTURION_Balin.lua).
class C2Vector;
class CGxTex;

namespace CenturionWarFog {
    // The map the player stands on has a fog of war, and this renderer can draw it.
    bool IsActive();
    // Over the finished world, before the names (CGWorldFrame::OnWorldRender).
    void Render();

    // The darkness as a picture for the maps, or null where there is no fog: black, its alpha the darkness. Draw it
    // over the map with alpha blending; beyond its edges it goes on in full black.
    CGxTex* MapTexture();
    // Where a place in the world lies on that picture.
    C2Vector MapCoords(float x, float y);

    // CenturionWarFog(line): one line of the server's, without its "FOG:". Without a line it returns
    // whether the fog is up, the cells seen now and the cells ever seen.
    void RegisterScriptFunctions();
    void UnregisterScriptFunctions();
}

#endif
