#pragma once

#include <cstdint>

class CM2Model;
class CM2Scene;

namespace HD::VulkanOutline {
    // Selects a color channel only while the native draw path replays mask batches.
    extern uint32_t g_maskChannel;

    void DrawMask(CM2Scene& scene, const CM2Model* target, int32_t targetReaction,
                  const CM2Model* hover, int32_t hoverReaction);
    void SetResolvedJitter(bool resolved);
    bool Shutdown();
}
