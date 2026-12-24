#include "Engine/Source/Gx/GxDynamicScale.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/Gx/GxDynamicScalePolicy.h"
#include "Engine/Source/Os/TimeManager.h"
#include <algorithm>
#include <cmath>

namespace GxDynamicScale {
namespace {
// Forever's slider runs from 8 to 200 FPS.
constexpr int32_t kTargetMin = 8;
constexpr int32_t kTargetMax = 200;
// A gap this long between two world frames is a loading screen: measuring starts again.
constexpr double kGapMs = 1000.0;
// After a failure to make the smaller world image: full resolution for this long.
constexpr double kFailureMs = 30000.0;
// Below this the world image is too small to be worth stretching.
constexpr float kScaleFloor = 0.25f;

CVar* s_useTarget;
CVar* s_target;
CVar* s_dynamic;
CVar* s_dynamicMin;
CVar* s_renderScale;

GxDynamicScalePolicy::State s_state;
int64_t s_lastQpc;
uint64_t s_lastGpuSample;
double s_blockedMs;
bool s_steering;
float s_appliedX = 1.0f;
float s_appliedY = 1.0f;
int32_t s_testLoad;

float Clamp(float value, float low, float high) {
    return std::max(low, std::min(high, value));
}

// "RenderScale": the scale the player asks for, and the ceiling of the dynamic one. Never above 1: this
// client does not supersample.
float Ceiling() {
    return s_renderScale ? Clamp(s_renderScale->m_floatValue, kScaleFloor, 1.0f) : 1.0f;
}
}

void RegisterCVars() {
    if (s_useTarget) {
        return;
    }

    // Forever's cvar names, our help texts. Two defaults differ from Forever's and are listed in the port notes:
    // useTargetFPS is 0 here (Forever 1) and DynamicRenderScale is 1 (Forever 0), so the Target FPS box of
    // the options screen is the one switch, and nothing changes for a player who never ticks it.
    s_useTarget = CVar::Register("useTargetFPS", "1 = hold the frame rate set in targetFPS", 0x1, "0", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    s_target = CVar::Register("targetFPS", "Frame rate Target FPS tries to hold (8 to 200)", 0x1, "60", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    s_dynamic = CVar::Register("DynamicRenderScale", "1 = Target FPS may lower the world's render resolution when the graphics card is the limit; a size change can cost a short hitch", 0x1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    s_dynamicMin = CVar::Register("DynamicRenderScaleMin", "Floor of the render scale Target FPS may go down to", 0x1, "0.333333", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    s_renderScale = CVar::Register("RenderScale", "Resolution the world is drawn at, as a share of the window's (0.25 to 1)", 0x1, "1.000000", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
}

bool FrameSize(uint32_t nativeWidth, uint32_t nativeHeight, double gpuMs, uint64_t gpuSample, uint32_t& width, uint32_t& height) {
    RegisterCVars();

    const int64_t now = OsQpcNow();
    const int64_t frequency = OsQpcFrequency();
    double frameMs = s_lastQpc && frequency > 0 ? static_cast<double>(now - s_lastQpc) * 1000.0 / static_cast<double>(frequency) : kGapMs;
    s_lastQpc = now;

    const float high = Ceiling();
    const bool wanted = s_useTarget->m_intValue != 0 && s_dynamic->m_intValue != 0 && gpuSample != 0;

    if (s_blockedMs > 0.0) {
        s_blockedMs -= frameMs;
    }

    s_steering = wanted && s_blockedMs <= 0.0;

    if (frameMs >= kGapMs) {
        GxDynamicScalePolicy::Restart(s_state);
        frameMs = 0.0;
    }

    // Without steering the range is the player's own scale alone: the frames are still measured (the status
    // shows them) and nothing moves.
    const bool fresh = gpuSample != s_lastGpuSample;
    const float low = s_steering ? Clamp(s_dynamicMin->m_floatValue, kScaleFloor, high) : high;
    const double target = static_cast<double>(std::max(kTargetMin, std::min(kTargetMax, s_target->m_intValue)));
    GxDynamicScalePolicy::Step(s_state, frameMs, fresh && gpuMs >= 0.0 ? gpuMs : -1.0, target, low, high);
    s_lastGpuSample = gpuSample;

    // After a failure the world goes straight to the window until the wait is over.
    const float scale = s_blockedMs > 0.0 ? 1.0f : s_state.scale;

    if (scale >= 0.999f && s_testLoad <= 0) {
        return false;
    }

    // Even sizes: the half-resolution passes of the HD effects divide them again.
    width = std::max(2u, static_cast<uint32_t>(std::lround(nativeWidth * scale)) & ~1u);
    height = std::max(2u, static_cast<uint32_t>(std::lround(nativeHeight * scale)) & ~1u);
    width = std::min(width, nativeWidth);
    height = std::min(height, nativeHeight);

    return true;
}

void NoteApplied(float scaleX, float scaleY) {
    s_appliedX = scaleX;
    s_appliedY = scaleY;
}

void AppliedScale(float& scaleX, float& scaleY) {
    scaleX = s_appliedX;
    scaleY = s_appliedY;
}

void NoteFailure() {
    s_blockedMs = kFailureMs;
}

void GetStatus(Status& status) {
    status.scale = s_appliedX;
    status.steering = s_steering;
    status.gpuMs = static_cast<float>(s_state.lastGpuMs);
    status.frameMs = static_cast<float>(s_state.lastFrameMs);
    status.changes = s_state.changes;
}

void SetTestLoad(int32_t passes) {
    s_testLoad = std::max(0, std::min(passes, 8192));
}

int32_t TestLoad() {
    return s_testLoad;
}
}
