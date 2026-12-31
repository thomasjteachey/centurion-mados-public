#include "WoW/Source/Ui/CenturionWarFog.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/Types.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "WoW/Source/WorldClient/Map.h"
#include "WoW/Source/WorldClient/World.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#ifdef WOWDECOMP_VULKAN
#include "Engine/Source/Gx/CGxDeviceVulkan/hd/VulkanWarFog.h"
#endif

namespace CenturionWarFog {
namespace {
constexpr float kExplored = 0.5f;           // a texel's value where somebody has been
constexpr float kExploredLight = 0.42f;     // and the light that ground keeps
constexpr float kFadeSeconds = 0.6f;        // from black to seen, and back
constexpr uint32_t kMaxSide = 512;

struct Fog {
    bool on = false;
    int32_t map = -1;
    uint32_t width = 0;
    uint32_t height = 0;
    float cell = 0.0f;
    float x = 0.0f;
    float y = 0.0f;
    std::vector<uint8_t> seen;              // a bit a cell, row after row
    std::vector<uint8_t> known;
    std::vector<float> goal;                // a value a cell
    std::vector<float> light;               // on its way to the goal
    std::vector<uint8_t> texels;
    bool regoal = false;                    // the bits changed
    bool moving = false;                    // the light has not arrived
    bool redrawn = true;                    // the texels changed and were not drawn yet
    uint32_t lastTime = 0;
} s_fog;

bool Has(const std::vector<uint8_t>& bits, uint32_t cell) {
    return (bits[cell >> 3] >> (cell & 7)) & 1;
}

void Start(const char* text) {
    uint32_t width = 0;
    uint32_t height = 0;
    float cell = 0.0f;
    float x = 0.0f;
    float y = 0.0f;
    if (std::sscanf(text, "%u:%u:%f:%f:%f", &width, &height, &cell, &x, &y) != 5 || !width || !height
        || width > kMaxSide || height > kMaxSide || (width * height) % 8 || !(cell > 0.0f)
        || !std::isfinite(cell) || !std::isfinite(x) || !std::isfinite(y)) {
        return;
    }

    // Asked again on the same map (an interface reload): the light stays and only what changed fades.
    const bool same = s_fog.on && s_fog.map == s_mapId && s_fog.width == width && s_fog.height == height;
    const size_t cells = size_t(width) * height;
    s_fog.on = true;
    s_fog.map = s_mapId;
    s_fog.width = width;
    s_fog.height = height;
    s_fog.cell = cell;
    s_fog.x = x;
    s_fog.y = y;
    s_fog.seen.assign(cells / 8, 0);
    s_fog.known.assign(cells / 8, 0);
    if (!same) {
        s_fog.goal.assign(cells, 0.0f);
        s_fog.light.assign(cells, 0.0f);
        s_fog.texels.assign(cells, 0);
        s_fog.redrawn = true;
        s_fog.lastTime = OsGetAsyncTimeMs();
    }
    s_fog.regoal = true;
}

int32_t Digit(char c) {
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}

// Four digits a change: a byte's index, then its new value.
void Change(const char* text, bool seen) {
    if (!s_fog.on) {
        return;
    }
    for (; text[0] && text[1] && text[2] && text[3]; text += 4) {
        const int32_t a = Digit(text[0]);
        const int32_t b = Digit(text[1]);
        const int32_t c = Digit(text[2]);
        const int32_t d = Digit(text[3]);
        if (a < 0 || b < 0 || c < 0 || d < 0) {
            return;
        }
        const size_t index = size_t(a) << 6 | size_t(b);
        const uint8_t value = static_cast<uint8_t>(c << 6 | d);
        if (index >= s_fog.known.size()) {
            continue;
        }
        if (seen) {
            s_fog.seen[index] = value;
        }
        s_fog.known[index] |= value;
        s_fog.regoal = true;
    }
}

void Stop() {
    s_fog.on = false;
    s_fog.map = -1;
}

// A cell is as bright as its brightest neighbour: the walls and trees round what is seen, which stand on
// cells of their own that nobody looks into, show their faces.
void SetGoals() {
    const int32_t width = static_cast<int32_t>(s_fog.width);
    const int32_t height = static_cast<int32_t>(s_fog.height);
    for (int32_t j = 0; j < height; ++j) {
        for (int32_t i = 0; i < width; ++i) {
            float best = 0.0f;
            for (int32_t y = std::max(j - 1, 0); y <= std::min(j + 1, height - 1) && best < 1.0f; ++y) {
                for (int32_t x = std::max(i - 1, 0); x <= std::min(i + 1, width - 1); ++x) {
                    const uint32_t cell = static_cast<uint32_t>(y * width + x);
                    if (Has(s_fog.seen, cell)) {
                        best = 1.0f;
                        break;
                    }
                    if (Has(s_fog.known, cell)) {
                        best = kExplored;
                    }
                }
            }
            s_fog.goal[size_t(j) * width + i] = best;
        }
    }
}

void Advance() {
    const uint32_t now = OsGetAsyncTimeMs();
    const float step = std::min(now - s_fog.lastTime, 200u) / (kFadeSeconds * 1000.0f);
    s_fog.lastTime = now;
    if (s_fog.regoal) {
        SetGoals();
        s_fog.regoal = false;
        s_fog.moving = true;
    }
    if (!s_fog.moving) {
        return;
    }
    s_fog.moving = false;
    for (size_t n = 0; n < s_fog.goal.size(); ++n) {
        const float away = s_fog.goal[n] - s_fog.light[n];
        if (away == 0.0f) {
            continue;
        }
        if (std::fabs(away) <= step) {
            s_fog.light[n] = s_fog.goal[n];
        } else {
            s_fog.light[n] += away > 0.0f ? step : -step;
            s_fog.moving = true;
        }
        const uint8_t texel = static_cast<uint8_t>(s_fog.light[n] * 255.0f + 0.5f);
        if (texel != s_fog.texels[n]) {
            s_fog.texels[n] = texel;
            s_fog.redrawn = true;
        }
    }
}

uint32_t Count(const std::vector<uint8_t>& bits) {
    uint32_t count = 0;
    for (uint8_t byte : bits) {
        for (; byte; byte &= byte - 1) {
            ++count;
        }
    }
    return count;
}

int32_t Script_CenturionWarFog(lua_State* L) {
    if (lua_type(L, 1) != LUA_TSTRING) {
        lua_pushboolean(L, IsActive());
        lua_pushnumber(L, s_fog.on ? Count(s_fog.seen) : 0);
        lua_pushnumber(L, s_fog.on ? Count(s_fog.known) : 0);
        return 3;
    }
    const char* line = lua_tostring(L, 1);
    if (line[0] == 'X') {
        Stop();
    } else if (line[0] && line[1] == ':') {
        switch (line[0]) {
            case 'S': Start(line + 2); break;
            case 'E': Change(line + 2, false); break;
            case 'D': Change(line + 2, true); break;
            default: break;
        }
    }
    return 0;
}
}

bool IsActive() {
#ifdef WOWDECOMP_VULKAN
    return s_fog.on && s_fog.map == s_mapId && g_theGxDevicePtr && g_theGxDevicePtr->DeviceApi() == GxApi_Vulkan;
#else
    return false;
#endif
}

void Render() {
#ifdef WOWDECOMP_VULKAN
    Advance();
    const HD::VulkanWarFog::Mask mask{
        s_fog.texels.data(), s_fog.width, s_fog.height, s_fog.cell, s_fog.x, s_fog.y, kExploredLight, s_fog.redrawn,
    };
    s_fog.redrawn = false;
    const C3Vector& camera = *World::GetCamPos();
    HD::VulkanWarFog::World(mask, camera.x, camera.y);
#endif
}

void RegisterScriptFunctions() {
    FrameScript_RegisterFunction("CenturionWarFog", &Script_CenturionWarFog);
}

void UnregisterScriptFunctions() {
    FrameScript_UnregisterFunction("CenturionWarFog");
}
}
