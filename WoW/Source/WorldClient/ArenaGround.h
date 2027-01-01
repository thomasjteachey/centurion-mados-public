#ifndef WOW_SOURCE_WORLDCLIENT_ARENAGROUND_H
#define WOW_SOURCE_WORLDCLIENT_ARENAGROUND_H

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"

// A piece of any map, read from its files next to the map the player is on: CMap can only hold that one. It is for a picture
// (ArenaStage.cpp), so it has what is seen and nothing to walk on: the ground with its textures and shadows, buildings, water,
// and where the trees and boxes stand. The light is painted on, which makes it a few dozen draws for the graphics card.
namespace ArenaGround {
    struct Vertex {                     // GxVBF_PCT2
        C3Vector p;                     // from Place::middle
        uint32_t color;                 // 0xAARRGGBB
        C2Vector t0;
        C2Vector t1;                    // on the atlas, of the ground only
    };

    enum Blend : uint8_t {              // as EGxBlend
        OPAQUE_,
        KEY,
        ALPHA,
        ADD,
    };

    struct Mesh {
        std::string texture;            // empty: only the color
        Blend blend = OPAQUE_;
        bool atlas = false;             // how much of it is seen stands in the atlas
        bool bothSides = false;
        bool foggy = true;
        uint8_t order = 0;              // drawn from low to high
        std::vector<Vertex> vertices;
        std::vector<uint16_t> indices;
    };

    struct Doodad {
        std::string file;
        C44Matrix at;                   // in the world
        float away = 0.0f;              // from the middle
    };

    constexpr uint32_t ATLAS = 1024;    // pixels wide
    constexpr uint32_t CELL = 64;

    struct Place {
        C3Vector middle;
        std::vector<Mesh> meshes;
        std::vector<Doodad> doodads;    // the nearest first
        std::vector<uint32_t> atlas;    // ATLAS by atlasHigh, only its alpha counts
        uint32_t atlasHigh = 0;
    };

    struct Sun {
        C3Vector from;                  // where it stands, length 1
        C3Vector color;
        C3Vector ambient;
    };

    // Reads what is within `reach` yards of the middle. Takes a while: for a thread of its own. False: it was stopped or
    // there is nothing.
    bool Build(const std::string& directory, const C3Vector& middle, float reach, const Sun& sun, const std::atomic<bool>& stop, Place& place);
}

#endif
