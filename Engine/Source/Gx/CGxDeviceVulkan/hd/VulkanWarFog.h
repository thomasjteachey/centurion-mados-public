#pragma once

#include <cstdint>

// Centurion: a fog of war laid over the finished world (Balin's Tomb). The caller owns the map of what
// is seen (WoW/Source/Ui/CenturionWarFog.cpp); this draws it.
namespace HD::VulkanWarFog {
    struct Mask {
        const uint8_t* texels;      // width * height, row 0 the southernmost: 255 seen, 128 explored, 0 never seen
        uint32_t width, height;
        float cell;                 // yards
        float x, y;                 // the south-west corner in the world; columns run east (y falls)
        float explored;             // the light explored ground keeps, 0..1
        bool changed;               // since the last call
    };

    // Darkens what is on the back buffer now. Once a frame, on the render thread, in the world's own pass.
    void World(const Mask& mask, float cameraX, float cameraY);
    bool Shutdown();
}
