#ifndef ENGINE_SOURCE_GX_GX_DYNAMIC_SCALE_H
#define ENGINE_SOURCE_GX_GX_DYNAMIC_SCALE_H

#include <cstdint>

// Centurion (WoW Forever parity): Target FPS.
//
// Forever's "useTargetFPS" / "targetFPS" ask the client to give up graphics quality when the frame rate
// falls below a chosen figure, and its "DynamicRenderScale" does it with the render resolution, when the
// graphics card is what limits the frame rate and never below "DynamicRenderScaleMin". Here the world is
// drawn into a smaller image and stretched to the window before the interface, which stays at full
// resolution.
//
// The policy (how fast it steps, where it stops, how it recovers) is GxDynamicScalePolicy.h. This file owns
// the cvars and the clock; the renderer feeds it the GPU's frame time and asks for the size of the frame.
namespace GxDynamicScale {
    struct Status {
        float scale = 1.0f;       // render scale in use, 1 = the window's resolution
        bool steering = false;    // Target FPS is choosing the scale
        float gpuMs = 0.0f;       // GPU time of a frame, last measuring window
        float frameMs = 0.0f;     // time from frame to frame, last measuring window
        uint32_t changes = 0;     // scale changes since the client started
    };

    // "useTargetFPS", "targetFPS", "DynamicRenderScale", "DynamicRenderScaleMin", "RenderScale". Safe to repeat.
    void RegisterCVars();

    // Once per world frame, before the world is drawn. `gpuMs` is the newest whole-frame GPU time and
    // `gpuSample` a counter that changes when that figure is a new one (0: the GPU cannot be timed).
    // True: draw the world at width x height (smaller than, or with a test load equal to, the window).
    // False: draw straight to the window as before.
    bool FrameSize(uint32_t nativeWidth, uint32_t nativeHeight, double gpuMs, uint64_t gpuSample, uint32_t& width, uint32_t& height);

    // What the renderer really did with the frame: the world's size over the window's on each axis
    // (1, 1 when the world went straight to the window).
    void NoteApplied(float scaleX, float scaleY);
    void AppliedScale(float& scaleX, float& scaleY);

    // The smaller world image could not be made: full resolution, and no new attempt for a while.
    void NoteFailure();

    void GetStatus(Status& status);

    // Self-test harness: extra GPU passes over the world image each frame (0 = none).
    void SetTestLoad(int32_t passes);
    int32_t TestLoad();
}

#endif
