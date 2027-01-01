#ifndef WOW_SOURCE_WORLDCLIENT_ARENALIVE_H
#define WOW_SOURCE_WORLDCLIENT_ARENALIVE_H

#include <cstdint>

class CGxTex;

// What is on the arena screen while nobody has a video on: a battleground, an arena match, a duel or a fight somewhere on
// the realm, live, or a saved arena match. The realm is the camera crew and says five times a second what is to be seen (tc-lplus,
// custom_arena_live.cpp has the lines); ArenaStage.cpp draws the fighters and the place, and here the score, the names and
// the title are put over it. ArenaScreen.cpp hangs the picture over the arena.
namespace ArenaLive {
    bool OnMessage(const char* text);   // behind SCREEN:. False: not one of ours
    void Clear();                       // nothing is on
    void Leave();                       // the textures go too
    bool On();
    const char* Title();
    bool IsReplay();
    // Before the world is drawn. `pixels`: how wide a side of the screen is on the player's.
    void Draw(uint32_t now, float pixels);
    CGxTex* Picture();                  // 16 to 9, whatever its size; nullptr: nothing is to be seen yet
    const char* Report();               // for tests: what it takes
}

#endif
