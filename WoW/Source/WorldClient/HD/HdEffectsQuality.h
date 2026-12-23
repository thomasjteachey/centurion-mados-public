// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>

namespace HD::CataViewDistance { void RefreshEffects(); }

namespace HD::Effects {
enum Level : uint32_t { Low, Fair, Good, High, Ultra, Custom };
// Published at the world boundary before any render stages take their snapshot.
inline Level current = Custom;
// Only the world pass overrides this. Portraits and character previews use their own lights.
inline float pointLightStrength = 1.0f;
float ReadPointLightStrength();

inline Level Detect(float farClip, float environment, float density, float radius) {
    // The stock 3.3.5 GraphicsQualityLevels table has no archived master
    // quality CVar. Use its stable world sliders. Shadow limits vary by GPU.
    // Texture and projected-spell choices are independent of the render budget.
    struct Values { float farClip, environment, density, radius; };
    constexpr Values presets[] = {
        {177, .50f, 16, 70}, {507, .75f, 24, 80}, {727, 1.f, 48, 120},
        {1057, 1.25f, 56, 130}, {1277, 1.50f, 64, 140}
    };
    for (unsigned i=0; i<Custom; ++i) {
        const auto& p=presets[i];
        if (farClip==p.farClip && environment==p.environment &&
            density==p.density && radius==p.radius) return Level(i);
    }
    return Custom;
}
inline const char* Name() {
    constexpr const char* names[]={"Low","Fair","Good","High","Ultra","Custom"};
    return names[current];
}
inline bool UseLumen() { return current>=Good; }
inline bool UseLumenLights() { return UseLumen() && pointLightStrength > 0.0f; }
inline uint32_t ObjectLevel(uint32_t saved) {
    return !UseLumen() ? 0u : current==Good ? std::min(saved,1u) : saved;
}
inline uint32_t AOQuality(uint32_t saved) {
    return std::min(saved, current<=Fair ? 0u : unsigned(current)-1);
}
template<class Controls> inline void LimitLighting(Controls& c) {
    // The Forever pass owns volumetric fog even with older Lumenveil presets.
    c.fog = false;
    if (!UseLumenLights()) {
        c.lamps=c.halos=c.spells=false;
    } else if (current==Good || current==High) {
        // Lumenveil quality is inverted. 3 is the fastest setting.
        c.quality=std::max(c.quality, current==Good ? 3 : 2);
        c.lampCount=std::min(c.lampCount, current==Good ? 32 : 64);
        if (current==Good) c.lampCubes=0;
    }
}
}
