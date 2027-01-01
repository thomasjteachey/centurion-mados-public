#ifndef WOW_SOURCE_WORLDCLIENT_ARENALIVE_H
#define WOW_SOURCE_WORLDCLIENT_ARENALIVE_H

#include <cstdint>
#include <vector>
#include "Engine/Source/Tempest/C2Vector.h"

class CGxTex;

// What is on the arena screen while nobody has a video on: a battleground, an arena match, a duel or a fight somewhere on
// the realm, from above and live. The realm says twice a second who stands where (tc-lplus, custom_arena_live.cpp has the
// lines); here it becomes a picture of a few hundred quads, drawn by the graphics card right on the screen's sides, so it
// moves at the game's own pace and nothing is copied. ArenaScreen.cpp puts the quads on the sides.
namespace ArenaLive {
    constexpr float WIDE = 16.0f;       // the picture, from its upper left corner
    constexpr float HIGH = 9.0f;

    struct Quad {
        C2Vector at[4];                 // upper left, upper right, lower left, lower right
        C2Vector uv[4];
        uint32_t color;                 // a r g b
    };

    struct Layer {
        CGxTex* texture;
        uint32_t depth;                 // the higher ones lie in front
        std::vector<Quad> quads;
    };

    bool OnMessage(const char* text);   // behind SCREEN:. False: not one of ours
    void Clear();                       // nothing is on
    void Leave();                       // the textures go too
    bool On();
    const char* Title();
    const std::vector<Layer>& Picture(uint32_t now);
}

#endif
