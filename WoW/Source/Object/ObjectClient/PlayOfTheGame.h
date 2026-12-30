#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_PLAYOFTHEGAME_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_PLAYOFTHEGAME_H

#include <cstdint>

class C3Vector;
class CGCamera;
class CGObject_C;
struct WOWGUID;

// Claude POTG: when a battleground or arena is decided, its best few seconds once more, with the name of whoever did
// it, before the podium and the scoreboard. CVar playOfTheGame (1 = on, the default); the realm has to have the feature.
//
// The server records the match and sends the few seconds as a list of ordinary server packets about stand-ins: units
// under GUIDs that exist nowhere else (PlayOfTheGameClip.h). Behind a black card the client makes them, has the land
// around them loaded and catches up with what they were doing; then the packets are handled one after the other at
// their times, by the same code as ever, while a camera follows the star. Everybody real keeps their place and goes on
// being updated, they are only not drawn. At the end the stand-ins are destroyed and the camera is where it was.
//
// The card, the words and the buttons are CenturionPlayOfTheGame.lua.
namespace PlayOfTheGame {
    void RegisterCVars();
    void RegisterScripts();

    // CGWorldFrame::OnWorldUpdate, in this order. Frame: before the camera moves; what the stand-ins do now.
    void Frame();
    void PlaceCamera(CGCamera* camera);
    // Around where the land is loaded and kept.
    void PlaceWorld(C3Vector* position);

    // The camera is with the play: the ears are too.
    bool Showing();
    // Whether an object is drawn, before it is.
    int32_t Pose(CGObject_C* object, int32_t visible);
    // Somebody who is nobody: no combat log, no place among the arena's opponents.
    bool IsStandIn(const WOWGUID& guid);

    // Before the map and its units go: another map, back to the character list, or graphics packs switched in the world.
    void Leave();
}

#endif
