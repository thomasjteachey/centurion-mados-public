#pragma once

#include <cstdint>

// Centurion: looks nobody needs. The finished world is drawn again as an old console, a pencil drawing or a model
// landscape would show it; the units' names and the interface come after and stay as they are.
namespace HD::VulkanSilly {
    enum Mode : uint32_t {
        MODE_NONE,
        MODE_PLAYSTATION,
        MODE_GAMEBOY,
        MODE_PENCIL,
        MODE_TOYS,
        NUM_MODES
    };

    // For the world drawn next. Once a frame, on the render thread.
    void SetMode(uint32_t mode);
    bool Shutdown();
}
