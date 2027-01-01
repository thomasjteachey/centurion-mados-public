#include "WoW/Source/Ui/CenturionWarFog.h"
#include "Engine/Source/Frame/CSimpleTexture.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/FrameScript/FrameScript_Object.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Gx/Types.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/WorldMapAreaRec.h"
#include "WoW/Source/Ui/WorldMap.h"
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
constexpr uint32_t kSheet = 256;            // the maps' darkness: a picture of the whole grid, this many pixels a side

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
    bool sheetOld = true;                   // and the maps' picture was not made from them yet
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
        s_fog.sheetOld = true;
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
            s_fog.sheetOld = true;
        }
    }
}

// ---------------------------------------------------------------- the maps

uint32_t s_sheet[kSheet * kSheet];          // black, as thick as the ground is dark; row 0 the southernmost
CTexture* s_sheetTexture = nullptr;

void SheetTexels(EGxTexCommand command, uint32_t, uint32_t, uint32_t, uint32_t, void*, uint32_t& stride, const void*& texels) {
    if (command == GxTex_Latch) {
        stride = kSheet * sizeof(uint32_t);
        texels = s_sheet;
    }
}

// Where a pixel of the sheet falls among the cells, and the four it is mixed from: a cubic B-spline, the same soft
// edge as the world's (WarFog.comp).
struct Mix {
    uint32_t cell[4];
    float weight[4];
};

void MakeMixes(Mix (&mixes)[kSheet], uint32_t cells) {
    for (uint32_t n = 0; n < kSheet; ++n) {
        const float at = (n + 0.5f) * cells / kSheet - 0.5f;
        const float base = std::floor(at);
        const float f = at - base;
        const float g = 1.0f - f;
        mixes[n].weight[0] = g * g * g / 6.0f;
        mixes[n].weight[1] = 2.0f / 3.0f - 0.5f * f * f * (2.0f - f);
        mixes[n].weight[2] = 2.0f / 3.0f - 0.5f * g * g * (2.0f - g);
        mixes[n].weight[3] = f * f * f / 6.0f;
        for (int32_t k = 0; k < 4; ++k) {
            mixes[n].cell[k] = static_cast<uint32_t>(std::clamp(static_cast<int32_t>(base) - 1 + k, 0, static_cast<int32_t>(cells) - 1));
        }
    }
}

float Smooth(float t) {
    return t * t * (3.0f - 2.0f * t);
}

void DrawSheet() {
    static Mix across[kSheet];
    static Mix up[kSheet];
    static uint32_t width = 0;
    static uint32_t height = 0;
    static std::vector<float> rows;         // the cells' rows, already as wide as the sheet
    if (width != s_fog.width || height != s_fog.height) {
        width = s_fog.width;
        height = s_fog.height;
        MakeMixes(across, width);
        MakeMixes(up, height);
        rows.resize(size_t(height) * kSheet);
    }
    for (uint32_t j = 0; j < height; ++j) {
        const float* light = &s_fog.light[size_t(j) * width];
        for (uint32_t x = 0; x < kSheet; ++x) {
            const Mix& m = across[x];
            rows[size_t(j) * kSheet + x] = light[m.cell[0]] * m.weight[0] + light[m.cell[1]] * m.weight[1]
                + light[m.cell[2]] * m.weight[2] + light[m.cell[3]] * m.weight[3];
        }
    }
    for (uint32_t y = 0; y < kSheet; ++y) {
        const Mix& m = up[y];
        for (uint32_t x = 0; x < kSheet; ++x) {
            float light = 0.0f;
            // The outermost pixels stay black: the maps stretch them over everything beyond the grid.
            if (x && y && x < kSheet - 1 && y < kSheet - 1) {
                float seen = 0.0f;
                for (uint32_t k = 0; k < 4; ++k) {
                    seen += rows[size_t(m.cell[k]) * kSheet + x] * m.weight[k];
                }
                seen = std::clamp(seen, 0.0f, 1.0f);
                light = seen < kExplored ? Smooth(seen * 2.0f) * kExploredLight
                                         : kExploredLight + (1.0f - kExploredLight) * Smooth(seen * 2.0f - 1.0f);
            }
            s_sheet[y * kSheet + x] = static_cast<uint32_t>((1.0f - light) * 255.0f + 0.5f) << 24;
        }
    }
}

bool IsUp() {
    return s_fog.on && s_fog.map == s_mapId;
}

// The picture as it is now. The maps show the fog with every renderer, also where the world's own darkness is missing.
CTexture* Sheet() {
    Advance();
    const bool old = s_fog.sheetOld;
    if (old) {
        DrawSheet();
        s_fog.sheetOld = false;
    }
    if (!s_sheetTexture) {
        s_sheetTexture = TextureCreate(kSheet, kSheet, GxTex_Argb8888, GxTex_Argb8888, CGxTexFlags(GxTex_Linear, 0, 0, 0, 0, 0, 1),
            nullptr, SheetTexels, "WarFogMap", 0);
    } else if (old) {
        if (CGxTex* texture = TextureGetGxTex(s_sheetTexture, 1, nullptr)) {
            GxTexUpdate(texture, 0, 0, kSheet, kSheet, 1);
        }
    }
    return s_sheetTexture;
}

// CenturionWarFogMap(texture): makes an interface texture the darkness over the map the world map shows now, and
// returns its left, right, top and bottom texture coordinates; nothing if that map has no fog.
int32_t Script_CenturionWarFogMap(lua_State* L) {
    CSimpleTexture* region = static_cast<CSimpleTexture*>(FrameScript_GetObjectThis(L, CSimpleTexture::GetObjectType()));
    if (!IsUp() || CGWorldMap::GetCurrentDungeonMap() > 0) {
        return 0;
    }
    const WorldMapAreaRec* area = g_worldMapAreaDB.GetRecord(CGWorldMap::GetCurrentAreaID());
    if (!area || area->m_mapID != s_fog.map) {
        return 0;
    }
    CTexture* sheet = Sheet();
    if (!sheet) {
        return 0;
    }
    if (region->m_texture != sheet) {
        region->SetTexture(sheet);
    }
    const C2Vector topLeft = MapCoords(area->m_locTop, area->m_locLeft);
    const C2Vector bottomRight = MapCoords(area->m_locBottom, area->m_locRight);
    lua_pushnumber(L, topLeft.x);
    lua_pushnumber(L, bottomRight.x);
    lua_pushnumber(L, topLeft.y);
    lua_pushnumber(L, bottomRight.y);
    return 4;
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

CGxTex* MapTexture() {
    CTexture* sheet = IsUp() ? Sheet() : nullptr;
    return sheet ? TextureGetGxTex(sheet, 1, nullptr) : nullptr;
}

C2Vector MapCoords(float x, float y) {
    return C2Vector((s_fog.y - y) / (s_fog.cell * s_fog.width), (x - s_fog.x) / (s_fog.cell * s_fog.height));
}

void RegisterScriptFunctions() {
    FrameScript_RegisterFunction("CenturionWarFogMap", &Script_CenturionWarFogMap);
    FrameScript_RegisterFunction("CenturionWarFog", &Script_CenturionWarFog);
}

void UnregisterScriptFunctions() {
    FrameScript_UnregisterFunction("CenturionWarFogMap");
    FrameScript_UnregisterFunction("CenturionWarFog");
}
}
