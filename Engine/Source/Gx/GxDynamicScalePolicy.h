#ifndef ENGINE_SOURCE_GX_GX_DYNAMIC_SCALE_POLICY_H
#define ENGINE_SOURCE_GX_GX_DYNAMIC_SCALE_POLICY_H

#include <algorithm>
#include <cmath>
#include <cstdint>

// Centurion (WoW Forever parity): how Target FPS moves the render scale. Plain arithmetic with no engine
// types, so it can be compiled and exercised on its own.
//
// Forever's data files give the rule (the render scale goes down when the GPU is the limit, never below
// DynamicRenderScaleMin, default 0.333333) but not the pace, which lives in its executable. The pace here is
// ours:
//  - Frames are measured in windows of half a second and at least 8 frames (or two seconds and 3 frames, when
//    the frame rate is that low). A lone frame longer than a quarter of a second is a loading hitch and is left
//    out, as are the frames right after a scale change.
//  - Lower: when a window's frame rate is more than 3% under the target and the GPU is the limit (its time is
//    at least 80% of the frame's), the scale drops straight to the size predicted to fit, at least one step.
//    GPU time is taken as proportional to the pixel count, which is pessimistic, so one drop usually suffices.
//  - Raise: one step at a time, and only when the GPU time predicted at the higher step still leaves 15% of
//    the target's frame time free, and at least two seconds after the last change.
//  - No seesaw: a drop within four seconds of a raise doubles the wait before the next raise (up to 16 s);
//    the wait returns to two seconds after twenty seconds without a drop.
//  - A CPU-bound client is never scaled down: resolution would not help it.
namespace GxDynamicScalePolicy {
    constexpr float kStep = 0.05f;             // the scale moves on a grid of 5% steps
    constexpr double kWindowMs = 500.0;
    constexpr uint32_t kWindowFrames = 8;
    constexpr double kSlowWindowMs = 2000.0;
    constexpr uint32_t kSlowWindowFrames = 3;
    constexpr double kHitchMs = 250.0;
    constexpr uint32_t kHitchRun = 3;          // this many long frames in a row are the frame rate, not a hitch
    constexpr uint32_t kSettleFrames = 4;      // GPU figures arrive two frames late; the resize itself is slow
    constexpr double kBelowTarget = 1.03;
    constexpr double kGpuBound = 0.80;
    constexpr double kDropFill = 0.92;         // a drop aims at 92% of the target's frame time
    constexpr double kRaiseFill = 0.85;
    constexpr double kRaiseWaitMs = 2000.0;
    constexpr double kRaiseWaitMaxMs = 16000.0;
    constexpr double kSeesawMs = 4000.0;
    constexpr double kCalmMs = 20000.0;

    struct State {
        float scale = 1.0f;
        double windowMs = 0.0;
        double frameSum = 0.0;
        uint32_t frames = 0;
        double gpuSum = 0.0;
        uint32_t gpuFrames = 0;
        uint32_t settle = 0;
        uint32_t longFrames = 0;
        double sinceChangeMs = 1.0e9;
        double sinceRaiseMs = 1.0e9;
        double sinceDropMs = 1.0e9;
        double raiseWaitMs = kRaiseWaitMs;
        double lastGpuMs = 0.0;
        double lastFrameMs = 0.0;
        uint32_t changes = 0;
    };

    inline float Snap(float scale, float low, float high) {
        scale = std::floor(scale / kStep + 0.5f) * kStep;

        return std::max(low, std::min(high, scale));
    }

    inline void Restart(State& s) {
        s.windowMs = s.frameSum = s.gpuSum = 0.0;
        s.frames = s.gpuFrames = 0;
    }

    inline void SetScale(State& s, float scale) {
        if (scale == s.scale) {
            return;
        }

        if (scale > s.scale) {
            s.sinceRaiseMs = 0.0;
        } else {
            if (s.sinceRaiseMs < kSeesawMs) {
                s.raiseWaitMs = std::min(kRaiseWaitMaxMs, s.raiseWaitMs * 2.0);
            }

            s.sinceDropMs = 0.0;
        }

        s.scale = scale;
        s.sinceChangeMs = 0.0;
        s.settle = kSettleFrames;
        s.changes++;
        Restart(s);
    }

    // One world frame. `frameMs` is the time since the previous frame; `gpuMs` is a new GPU frame time or
    // a negative number when there is none this frame. `low`..`high` is the allowed range of the scale.
    // Returns the scale to draw the next frame at.
    inline float Step(State& s, double frameMs, double gpuMs, double targetFps, float low, float high) {
        low = std::max(0.1f, std::min(low, high));

        if (s.scale > high || s.scale < low) {
            SetScale(s, std::max(low, std::min(high, s.scale)));
        }

        s.sinceChangeMs += frameMs;
        s.sinceRaiseMs += frameMs;
        s.sinceDropMs += frameMs;

        if (s.sinceDropMs > kCalmMs) {
            s.raiseWaitMs = kRaiseWaitMs;
        }

        if (frameMs > kHitchMs) {
            if (++s.longFrames < kHitchRun) {
                Restart(s);
                return s.scale;
            }
        } else {
            s.longFrames = 0;
        }

        if (s.settle) {
            s.settle--;
            return s.scale;
        }

        s.windowMs += frameMs;
        s.frameSum += frameMs;
        s.frames++;

        if (gpuMs >= 0.0) {
            s.gpuSum += gpuMs;
            s.gpuFrames++;
        }

        const bool full = s.windowMs >= kWindowMs && s.frames >= kWindowFrames;
        const bool slow = s.windowMs >= kSlowWindowMs && s.frames >= kSlowWindowFrames;

        if (!full && !slow) {
            return s.scale;
        }

        const double frame = s.frameSum / s.frames;
        const double gpu = s.gpuFrames ? s.gpuSum / s.gpuFrames : -1.0;
        Restart(s);
        s.lastFrameMs = frame;
        s.lastGpuMs = gpu < 0.0 ? 0.0 : gpu;

        if (gpu < 0.0 || targetFps < 1.0) {
            return s.scale;
        }

        const double target = 1000.0 / targetFps;

        if (frame > target * kBelowTarget && gpu >= frame * kGpuBound) {
            if (s.scale > low) {
                const float wanted = s.scale * static_cast<float>(std::sqrt(target * kDropFill / gpu));
                // Down to the grid, and at least one step.
                float next = std::floor(wanted / kStep + 0.001f) * kStep;
                next = std::min(next, s.scale - kStep);
                SetScale(s, std::max(low, std::min(high, next)));
            }

            return s.scale;
        }

        if (s.scale < high && s.sinceChangeMs >= s.raiseWaitMs) {
            const float next = std::min(high, Snap(s.scale + kStep, low, high));
            const double predicted = gpu * (static_cast<double>(next) * next) / (static_cast<double>(s.scale) * s.scale);

            if (next > s.scale && predicted <= target * kRaiseFill) {
                SetScale(s, next);
            }
        }

        return s.scale;
    }
}

#endif
