#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHTGROUND_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHTGROUND_H

#include <cstdint>
#include <vector>
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C3Vector.h"

// Claude FIGHT: where in CharacterFight's map one can walk: cells round the flag that can be reached from it on foot,
// found once by looking at the map itself.
namespace CharacterFightGround {
    // Forgets everything and starts at a point one can stand next to.
    void Start(const C3Vector& middle);

    // Goes on looking for some milliseconds; true when there is nothing left to look at.
    bool Look(uint32_t milliseconds);

    // Room for a fight.
    bool Enough();

    // Cells one can stand on.
    int32_t Size();

    bool Walkable(const C2Vector& at);
    float Height(const C2Vector& at, float before);

    // The walkable point nearest to one, on the way from it to the middle.
    C2Vector Reachable(const C2Vector& at);

    // Whether one can walk straight from a point to another: on ground all the way, and through nothing.
    bool Straight(const C2Vector& from, const C2Vector& to);

    // Whether nothing at all stands in a step from a place at a height, looked at in the map itself. The cells are too coarse
    // for the corner of a wall that lies between their middles.
    bool Clear(const C2Vector& from, float height, const C2Vector& to);

    // The corners of the way there, the end last; empty if there is none.
    void Way(const C2Vector& from, const C2Vector& to, std::vector<C2Vector>& corners);

    // The same from the middle of a cell to that of the next, where nothing can stand in it.
    void SafeWay(const C2Vector& from, float height, const C2Vector& to, std::vector<C2Vector>& corners);
}

#endif
