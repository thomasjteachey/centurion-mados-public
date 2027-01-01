#ifndef WOW_SOURCE_WORLDCLIENT_ARENASTAGE_H
#define WOW_SOURCE_WORLDCLIENT_ARENASTAGE_H

#include <cstdint>
#include <string>
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C3Vector.h"

class CGxTex;

// The fight on the arena screen as a camera there would see it: the fighters with their gear, animations and spells, in front
// of a piece of the map they are on (ArenaGround.cpp), on a stage of its own next to the world the player is in. The realm
// tells what to show (ArenaLive.cpp reads it), and everything is drawn a third of a second later, so that what comes five
// times a second can be drawn as one movement.
namespace ArenaStage {
    void Open(int32_t map, float room);  // `room`: what is kept free over the names, of the picture's height
    void Close();                       // nobody is on it any more
    void Leave();                       // and its models and textures go too

    // The lines of tc-lplus, custom_arena_live.cpp, behind the number of the scene.
    void Look(uint32_t n, const std::string& looks);    // from his class to his items
    void Move(const char* text, uint32_t now);
    void Do(const char* text);

    // Between the two the picture is drawn into, and ArenaLive puts its letters over it. `pixels`: how wide it is on the
    // player's screen. False: there is nothing new to draw, or nothing at all yet.
    bool Begin(uint32_t now, float pixels);
    void End();
    CGxTex* Picture();                  // the last one; nullptr: there is none yet

    struct Tag {
        C2Vector above;                 // his head, from 0 to 1 in the picture, 0 0 is the upper left
        float away;                     // yards from the camera
        float health;
        bool alive;
        bool flag;
        bool seen;                      // he is in the picture
    };
    Tag Where(uint32_t n);

    // For a picture that has to be right the first time (InnPictures.cpp): what is still to come until everybody is dressed and, for who is
    // patient, all of the scenery is there. Empty: nothing.
    const char* Lacks(bool patient);
    bool Stands(uint32_t n, C3Vector& at, float& tall);     // where he was last drawn. False: he is not

    const char* Report();               // for tests: what it takes
}

#endif
