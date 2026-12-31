#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_KILLCAM_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_KILLCAM_H

#include <cstdint>

class CGCamera;
class CGObject_C;
class CGUnit_C;
class PlaySpellVisuaKitData;
struct WOWGUID;

// Claude KILLCAM: after the player dies, the last seconds once more from behind the killer. CVar killCam (on by default,
// 0 = off).
//
// While it is on, the client keeps about five seconds of how every unit near the player was drawn: one matrix per
// bone, the place, the missiles in flight and the spell effects that started. Half a second after the death the camera
// goes behind the killer, shows the body fall, and then draws the same units with those poses again. Only what this
// client had already been told is in there, so nobody who was hidden from it can show up.
//
// Nothing of the game itself stops or changes: units keep their real places (GetPosition), packets are handled as
// ever, and it ends at once when the player moves, releases, presses Escape, is raised or offered a resurrection. The
// button and the words on screen are CenturionKillCam.lua.
namespace KillCam {
    void RegisterCVars();
    void RegisterScripts();

    // What decides whose side is shown: damage to the player, and the player's death.
    void OnBlow(const WOWGUID& victim, const WOWGUID& attacker, int32_t overkill);
    void OnDeath(CGUnit_C* unit);

    // CGWorldFrame::OnWorldUpdate, in this order. Frame: before the camera moves; takes the last frame's poses.
    void Frame();
    void PlaceCamera(CGCamera* camera);
    void PlaceWorld();

    // Something else takes the screen (Play of the Game): it is over, or does not begin any more for this death.
    void Stop();
    // A movement key, both mouse buttons or the stick went down: it is over once it is on screen.
    void OnMove();

    // Before the map and its units go: another map, back to the character list, or graphics packs switched in the world.
    void Leave();

    // A unit is about to be drawn, its model already at its real place. Returns whether it is drawn at all.
    int32_t Pose(CGObject_C* object, int32_t visible);
    // True while the unit stands in the picture where it once was: its real place must not reach the map.
    bool Holds(const CGObject_C* object);
    // True while a recorded spell effect is started again: no animation, no sheathing, no waiting.
    bool Replaying();
    // Every spell effect that starts on an object. True: not now, the picture is of an earlier moment.
    bool OnVisualKit(CGObject_C* object, const PlaySpellVisuaKitData& data);
}

#endif
