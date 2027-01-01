#ifndef WOW_SOURCE_WORLDCLIENT_INNPICTURES_H
#define WOW_SOURCE_WORLDCLIENT_INNPICTURES_H

#include "WoW/Source/Object/WGUID.h"

// The pictures on the walls of the inns: a bot sketched a player in a fight, and here it hangs with the name under it. The
// realm keeps what was to be seen at that moment (who, in what clothes, how they stood, and where) and says which pictures hang
// near by; the messages are in tc-lplus, scripts/Custom/custom_painter.cpp. This client sets the fight up once more, on the
// stage of the arena screen (ArenaStage.cpp), takes one picture of it, and has it painted over (OilPaint.cpp). Each is made
// once, when somebody comes near, and kept.
namespace InnPictures {
    void Reset();                           // another map
    void Leave();                           // out of the world
    void Prepare();                         // before the world is drawn
    void Render();                          // with the solid things of the world
    // An addon message of the realm. True: it was ours alone and the Lua side need not see it.
    bool OnAddonMessage(const char* prefix, const char* message, WOWGUID sender);
    void RegisterScriptFunctions();
    void UnregisterScriptFunctions();
}

#endif
