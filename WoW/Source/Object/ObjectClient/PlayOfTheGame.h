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
// The server records the match. As it ends it says who the play is about, and behind everything else that has to be sent
// then come the few seconds themselves: a list of ordinary server packets about stand-ins, units under GUIDs that exist
// nowhere else (PlayOfTheGameClip.h). A black card is up meanwhile; if they are not all here when it is over, there is no
// play. Behind it the client makes the stand-ins, has the land around them loaded and catches up with what they were
// doing. Then the packets are handled one after the other at their times, by the same code as ever, while a camera
// follows the star, until the player turns it: then it stays with the star and looks where they want. Everybody real keeps their place and goes on being updated, they are only not drawn. At the end the
// stand-ins are destroyed, what they were last heard doing fades out, and the camera is where it was. The clip is kept until
// the player leaves the match: the final scoreboard has a button to see it again.
//
// The card, the words and the buttons are CenturionPlayOfTheGame.lua.
namespace PlayOfTheGame {
    void RegisterCVars();
    void RegisterScripts();

    // CGWorldFrame::OnWorldUpdate, in this order. Frame: before the camera moves; what the stand-ins do now.
    void Frame();
    void PlaceCamera(CGCamera* camera);
    // CGCamera, whenever the mouse or a gamepad turns or zooms it: the play's camera is the one that is seen. Yaw to the
    // left and pitch down, yards away. False: there is no play, it is the player's own that moves.
    bool Turn(float yaw, float pitch);
    bool Zoom(float yards);
    // Around where the land is loaded and kept.
    void PlaceWorld(C3Vector* position);

    // The camera is with the play: the ears are too, and there is nobody to target.
    bool Showing();
    // Whether an object is drawn, before it is.
    int32_t Pose(CGObject_C* object, int32_t visible);
    // Somebody who is nobody: no combat log or damage meter, no place among the arena's opponents.
    bool IsStandIn(const WOWGUID& guid);

    // Before the map and its units go: another map, back to the character list, or graphics packs switched in the world.
    void Leave();
}

#endif
