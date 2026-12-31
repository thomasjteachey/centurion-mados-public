#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHTOBJECTS_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHTOBJECTS_H

#include <cstdint>

// Claude FIGHT: what stands in a battleground or an arena besides the map itself: gates, elevators, pillars, flags, runes.
// The realm places those, so that a map by itself has holes where the Ring of Valor has its elevators.
namespace CharacterFightObjects {
    // Begins to read those of a map, along with the map.
    void Start(int32_t mapID);

    // Every frame once the map is there, until it returns true: they stand, and the solid ones can be walked on.
    bool Stand();

    // How many stand, and how many do not (yet).
    int32_t Count(int32_t& missing);

    void Stop();
}

#endif
