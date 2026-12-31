#include "WoW/Source/WorldClient/HD/HdParticleWorld.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/Gx/GxSeam.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Services/HdParticles.h"
#include "WoW/Source/WorldClient/HD/HdEffectsQuality.h"
#include "WoW/Source/WorldClient/HD/HdLights.h"
#include "WoW/Source/WorldClient/World.h"
#ifdef WOWDECOMP_LUMEN
#include "Engine/Source/Gx/CGxDeviceVulkan/hd/HdLumenBridge.h"
#endif

namespace HD::Particles {
namespace {
int32_t s_wanted = 3;
CVar* s_info = nullptr;
std::vector<Light> s_lights;    // this frame's, gathered for the first batch that asks
bool s_gathered = false;

bool QualityCallback(CVar*, const char*, const char* value, void*) {
    s_wanted = value && value[0] >= '0' && value[0] <= '3' ? value[0] - '0' : 3;
    g_quality = s_wanted;
    return true;
}

bool KeepLight(void*, const CachedLight& light) {
    const float* c = light.colourTimesIntensity;

    if (c[0] + c[1] + c[2] > 0.01f && light.radius > 0.1f) {
        s_lights.push_back({{light.position[0], light.position[1], light.position[2]}, light.radius, {c[0], c[1], c[2]}});
    }

    return true;
}

void Gather() {
    s_gathered = true;
    s_lights.clear();
    const float strength = Effects::pointLightStrength;

    if (strength <= 0.0f || !World::s_m2Scene) {
        return;
    }

    CachedLightsInfo info;

    if (!ReadCachedLights(World::s_m2Scene, World::s_m2Scene->m_frameStamp, KeepLight, nullptr, info)) {
        s_lights.clear();
    }

#ifdef WOWDECOMP_LUMEN
    // The light a spell in flight throws has no lamp of its own among the models'.
    for (uint32_t i = 0; i < 12; i++) {
        Light light;

        if (!LumenBridge::MissileLight(i, light.position, light.colour, light.radius)) {
            break;
        }

        s_lights.push_back(light);
    }
#endif

    for (Light& light : s_lights) {
        for (float& c : light.colour) {
            c *= strength;
        }
    }
}

int32_t PickLights(const float* low, const float* high, Light* out) {
    if (!s_gathered) {
        Gather();
    }

    float scores[kLights];
    int32_t count = 0;

    for (const Light& light : s_lights) {
        float squared = 0.0f;

        for (uint32_t axis = 0; axis < 3; axis++) {
            const float d = light.position[axis] - std::clamp(light.position[axis], low[axis], high[axis]);
            squared += d * d;
        }

        if (!(squared < light.radius * light.radius)) {
            continue;
        }

        const float d = std::sqrt(squared);
        const float reach = std::min((light.radius - d) / (light.radius * 0.25f), 1.0f);
        const float score = (light.colour[0] + light.colour[1] + light.colour[2]) * reach / std::max(0.7f * d + 0.03f * d * d, 0.7f);
        int32_t at = count;

        while (at > 0 && scores[at - 1] < score) {
            at--;
        }

        if (at >= static_cast<int32_t>(kLights)) {
            continue;
        }

        count = std::min(count + 1, static_cast<int32_t>(kLights));

        for (int32_t i = count - 1; i > at; i--) {
            scores[i] = scores[i - 1];
            out[i] = out[i - 1];
        }

        scores[at] = score;
        out[at] = light;
    }

    return count;
}
}

void RegisterCVar() {
    CVar* var = CVar::Register("hdParticles", "Particle quality: 0 classic, 1 soft edges and smooth frames, 2 lit by the lights nearby, 3 hot air over fire spells", 1, "3", QualityCallback, CATEGORY_GRAPHICS, false, nullptr, false);

    if (var) {
        s_wanted = std::clamp(var->m_intValue, 0, 3);
        g_quality = s_wanted;
    }

    s_info = CVar::Register("hdParticlesInfo", "HD: what the last frame's particles were drawn with (read only)", 0, "off", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
}

static void Report() {
    static uint32_t s_frame = 0;
    static char s_last[128] = "";

    if (!s_info || ++s_frame % 16) {
        return;
    }

    char text[128];
    const Drawn& d = g_drawn;
    snprintf(text, sizeof(text), "level %d: batches %u, soft %u, layered %u, sunlit %u, lights %u, hot air %u", g_quality, d.batches, d.soft, d.layered, d.sunlit, d.nearLights, g_heatCount);

    if (strcmp(text, s_last)) {
        snprintf(s_last, sizeof(s_last), "%s", text);
        s_info->Set(text, true, false, false, false);
    }
}

void BeginWorld() {
    // Like the other HD effects: what the Effects slider's lowest two stops leave out stays out.
    g_quality = Effects::current <= Effects::Fair ? std::min(s_wanted, 1) : s_wanted;
    g_pickLights = PickLights;
    g_heatCount = 0;
    g_drawn = {};
    g_depth = false;
    g_world = true;
    s_gathered = false;
}

void AfterLiquids() {
    g_depth = g_gxCataWater.m_ready != 0;
}

void EndWorld() {
    Report();
    g_world = false;
    g_depth = false;
}
}
