// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace MadosGraphics {
struct Hardware {
    uint32_t width = 0, height = 0;
    uint32_t threads = 0, ramMiB = 0, localMiB = 0;
    bool discrete = false;
};

bool QueryAdapter(Hardware& hw);
bool QueryHardware(Hardware& hw);

enum Level { Low, Fair, Good, High, Ultra };

inline Level Recommend(const Hardware& hw) {
    // A shared heap on an integrated adapter is not dedicated video memory.
    // Keep headroom for the desktop and streamed assets. Avoid assuming that
    // extra VRAM alone makes a high pixel count or long view distance cheap.
    // Claude AUTODETECT1 (23 dec 2026, owner): the monitor's size no longer picks the level (a 3440x1440 screen
    // always got High or Good). The client is held back by its main thread far more than by the GPU, and render
    // scale/FSR take care of big screens; the level follows the processor, memory and video memory only.
    if (hw.threads < 4 || hw.ramMiB < 5500 || (hw.discrete && hw.localMiB < 1800))
        return Low;
    if (!hw.discrete || hw.ramMiB < 7300 || hw.localMiB < 3500)
        return Fair;
    if (hw.threads < 8 || hw.ramMiB < 11000 || hw.localMiB < 7000)
        return Good;
    if (hw.threads >= 12 && hw.ramMiB >= 14500 && hw.localMiB >= 11000)
        return Ultra;
    return High;
}

struct Setting {
    const char* name;
    const char* values[5];
};

// Native CVar values behind the five Effects slider positions. The UI
// reverses both BaseMip and the terrain texture control (shadowLevel).
inline constexpr Setting settings[] = {
    {"farclip",               {"177","507","727","1057","1277"}},
    {"environmentDetail",     {"0.5","0.75","1","1.25","1.5"}},
    {"groundEffectDensity",   {"16","24","48","56","64"}},
    {"groundEffectDist",      {"70","80","120","130","140"}},
    {"extShadowQuality",      {"0","0","1","4","5"}},
    {"shadowLevel",           {"1","1","1","0","0"}},
    {"particleDensity",       {"0.1","0.4","0.6","0.8","1"}},
    {"baseMip",               {"1","1","0","0","0"}},
    {"textureFilteringMode",  {"0","1","2","4","5"}},
    {"weatherDensity",        {"0","0","2","3","3"}},
    {"componentTextureLevel", {"8","8","9","9","9"}},
    {"specular",              {"0","1","1","1","1"}},
    {"ffxGlow",               {"0","1","1","1","1"}},
    {"ffxDeath",              {"0","1","1","1","1"}},
    {"projectedTextures",     {"0","0","1","1","1"}},
    {"hdHDRWorld",            {"0","1","1","1","1"}},
    {"hdCataViewDistance",    {"0","0","1","1","1"}},
    {"hdAO",                  {"0","0","1","1","1"}},
    {"hdCataWater",           {"0","0","1","1","1"}},
    {"hdBloom",               {"0","0","0","1","1"}},
    {"hdSunShadows",          {"0","0","1","1","1"}} // Claude SUNON (23 dec 2026): HD sun shadows from Good up (owner)
};

// Claude AUTOCAP (23 dec 2026, owner): what auto-detect (first launch and the Auto Detect button) never goes above,
// for a steady frame rate on a client held back by its main thread. A preset or slider the player picks keeps its value.
// max < 0: auto-detect always sets value.
struct AutoCap { const char* name; float max; const char* value; };
inline constexpr AutoCap autoCaps[] = {
    {"farclip",          727.0f, "727"},
    {"extShadowQuality", 4.0f,   "4"},
    {"hdShadowFarEvery", -1.0f,  "8"},
};
// The value auto-detect sets for name when its preset says preset (nullptr = not in the preset table).
inline const char* AutoValue(const char* name, const char* preset) {
    for (const auto& cap : autoCaps) {
        if (std::strcmp(cap.name, name)) continue;
        if (cap.max < 0.0f || !preset || std::atof(preset) > cap.max) return cap.value;
        return preset;
    }
    return preset;
}
inline bool InSettings(const char* name) {
    for (const auto& option : settings) if (!std::strcmp(option.name, name)) return true;
    return false;
}

// Claude AUTOHD (23 dec 2026, owner): the Mados HD sliders auto-detect sets per level (first launch and the Auto
// Detect button). The Effects slider itself never touches these. The capped view distance (727 with High or Ultra's
// other values) is no stock preset, so HD::Effects reads those two levels as Custom and limits nothing: these values
// are then the only limit. hdCataViewFar 727 keeps the HD view inside the farclip cap (hdCataViewQuality 3 or 4 alone
// would draw to 1057 or 1250 yd). hdLvQuality is inverted (3 = fastest). hdObjDist stays Normal: more small objects
// and their shadows cost the main thread, which is what holds this client back.
// The strength sliders (looks, not speed) are not listed: the button puts them back to their CVar defaults (Lua).
inline constexpr Setting autoHd[] = {
    {"hdCataViewQuality", {"0","1","2","3","4"}},
    {"hdCataViewFar",     {"0","0","0","727","727"}},
    {"hdObjDist",         {"0","0","0","0","0"}},
    {"hdLitObjDist",      {"0","0","0","0","1"}},
    {"hdLvQuality",       {"3","3","3","2","1"}},
    {"hdLvLamps",         {"0","0","0","1","1"}},
    {"hdLvLampCount",     {"32","32","32","64","128"}},
    {"hdLvSpells",        {"0","0","0","1","1"}},
    {"hdAOQuality",       {"0","0","1","2","3"}},
    {"hdSunQuality",      {"0","0","0","1","1"}},
    {"hdSunContact",      {"0","0","0","1","1"}},
    {"hdRays",            {"0","0","0","1","1"}},
    {"hdParticles",       {"0","1","2","3","3"}}, // Claude PARTICLES
};

enum Action { Skip, Preserve, Detect };
inline Action Plan(int request, bool saved) {
    // -1 is an uninitialized profile, 0 is complete, 1 is an explicit rerun.
    if (request == 1) return Detect;
    if (request != -1) return Skip;
    return saved ? Preserve : Detect;
}
}
