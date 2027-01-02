#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHTMAP_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHTMAP_H

#include <cstdint>
#include "Engine/Source/Tempest/C3Vector.h"

class CSimpleModelFFX;

// Claude FIGHT: a real map behind the character screen, with nobody logged in. The game's own world is drawn in place of
// the screen's background model: a hidden world frame holds the camera, the map streams in without a loading screen, and
// both are gone again before a character enters the world. Whoever fights there is CharacterFight's business.
namespace CharacterFightMap {
    // Whether this client has the map and is where one can be opened (no world of its own yet).
    bool Possible(int32_t mapID);

    // Starts to read the map round a point; it is not there yet when this returns.
    bool Start(int32_t mapID, const C3Vector& at);

    // Everything put into the scene has to be taken out of it first.
    void Stop();

    bool Running();

    // Connecting to a realm has deleted the account's settings. Made ready behind the login screen, the map is there
    // already, and its camera goes on reading them.
    void OptionsDeleted();

    // For CMap::Load: this map must not hold up the screen until it has been read.
    bool Streams();

    // The map round the point has been read, or as much of it as is worth waiting for.
    bool Ready();

    // How many frames of it have been drawn since it was opened.
    int32_t Frames();

    // It has been read for longer than anybody should look at a loading picture.
    bool TooLong();

    // Something is being read.
    bool Reads();

    // For the self-test: as if pictures were being read all the time (1), or the ground as well (2). 0 ends it.
    void Pretend(int32_t what);

    void Look(const C3Vector& from, const C3Vector& at, float fov);

    // Where a point of the map is in the frame, 0 to 1 from its bottom left corner; false behind the camera.
    bool Project(const C3Vector& point, float& x, float& y);

    // The ground between two heights.
    bool Ground(float x, float y, float top, float bottom, float& z);

    // How far one gets from a point to another before something is in the way, 0 to 1.
    float Reach(const C3Vector& from, const C3Vector& to, uint32_t flags);

    // Draws the map in place of the character screen's model; false if there is none to draw.
    bool Render(CSimpleModelFFX* frame);

    // Behind a loading picture nobody waits for the next frame: more is read at a time, and Hurry takes it in at once.
    void Hasten(bool wanted);
    void Hurry();

    // The map is read by being looked at. On another screen that happens behind the picture of that screen, which is drawn
    // over it afterwards, as long as this is wanted.
    void WorkBehind(bool wanted);
}

#endif
