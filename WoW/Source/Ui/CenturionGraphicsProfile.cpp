#include "WoW/Source/Ui/CenturionGraphicsProfile.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/IConsole.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Gx/GxDynamicScale.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/MapRec.h"
#include "WoW/Source/Ui/GameUI.h"

namespace CenturionGraphicsProfile {
namespace {
// Every setting of the Effects and Mados HD pages that the client applies while it runs. The settings
// those pages only apply at the next start (texture resolution, texture filtering, player textures,
// terrain blending) have one value for the whole session and so no raid and battleground twin.
const char* const kManaged[] = {
    // Effects page
    "farclip",
    "environmentDetail",
    "groundEffectDensity",
    "groundEffectDist",
    "extShadowQuality",
    "particleDensity",
    "weatherDensity",
    "specular",
    "ffxGlow",
    "ffxDeath",
    "projectedTextures",
    // Mados HD page
    "hdCataViewDistance",
    "hdCataViewQuality",
    "hdCataViewFar",
    "hdObjDist",
    "hdLitObjDist",
    "hdLvQuality",
    "hdPointLights",
    "hdPointLightStrength",
    "hdLvLamps",
    "hdLvLampCount",
    "hdLvSpells",
    "hdLvSpellGain",
    "hdFogDensity",
    "hdAO",
    "hdAOQuality",
    "hdAOStrength",
    "hdSunShadows",
    "hdSunQuality",
    "hdSunStrength",
    "hdSunContact",
    "hdSunContactStrength",
    "hdBloom",
    "hdBloomStrength",
    "hdRays",
    "hdRaysStrength",
    "hdGradeStrength",
    "hdParticles",
};

constexpr const char* kPrefix = "RAID";
constexpr int32_t kNoTestInstance = -1;

CVar* s_enabled;
CVar* s_quality;
bool s_inWorld;
bool s_active;
int32_t s_mapID = -1;
// Self-test harness: an instance type to use in place of the map's own.
int32_t s_testInstance = kNoTestInstance;
// Frames until the choice is made again, and how often that was done since the map load.
uint32_t s_recheckFrames;
uint32_t s_rechecks;
constexpr uint32_t kRecheckFrames[] = { 30, 300, 1500 };

void TwinName(const char* name, char* buffer, uint32_t size) {
    SStrPrintf(buffer, size, "%s%s", kPrefix, name);
}

// A cvar the client really has: one only read from Config.wtf has no code behind it.
CVar* Registered(const char* name) {
    CVar* var = CVar::Lookup(name);

    return var && (var->m_flags & 0x80000000) ? var : nullptr;
}

int32_t InstanceType() {
    if (s_testInstance != kNoTestInstance) {
        return s_testInstance;
    }

    if (s_mapID < 0) {
        return 0;
    }

    const MapRec* map = g_mapDB.GetRecord(s_mapID);

    return map ? map->m_instanceType : 0;
}

// The rule. Forever describes the option as a second set of settings for raids and battlegrounds: raid
// maps (instance type 2) and battleground maps (type 3). Dungeons (1) and arenas (4) use the base set.
bool WantsRaidSet(bool enabled) {
    if (!enabled || !s_inWorld) {
        return false;
    }

    const int32_t type = InstanceType();

    return type == 2 || type == 3;
}

void Apply(bool active) {
    const bool changed = active != s_active;
    s_active = active;

    for (const char* name : kManaged) {
        CVar* base = Registered(name);

        if (!base) {
            continue;
        }

        if (!active) {
            base->ClearOverride();
            continue;
        }

        char twinName[64];
        TwinName(name, twinName, sizeof(twinName));
        CVar* twin = Registered(twinName);
        const char* value = twin ? twin->m_stringValue.m_str : nullptr;

        if (value && *value) {
            base->SetOverride(value);
        } else {
            base->ClearOverride();
        }
    }

    if (changed) {
        ConsolePrintf(active ? "Graphics: raid and battleground settings in use." : "Graphics: base settings in use.");
    }
}

void Evaluate() {
    Apply(WantsRaidSet(s_enabled && s_enabled->m_intValue != 0));
}

bool EnabledCallback(CVar*, const char*, const char* value, void*) {
    // The new value is not stored yet.
    Apply(WantsRaidSet(value && SStrToInt(value) != 0));

    return true;
}

// A raid and battleground value changed. When that set is in use the engine takes the new value now.
bool TwinCallback(CVar* twin, const char*, const char* value, void*) {
    if (!s_active || !value || !*value || !twin || !twin->m_key.m_str) {
        return true;
    }

    CVar* base = Registered(twin->m_key.m_str + SStrLen(kPrefix));

    if (base) {
        base->SetOverride(value);
    }

    return true;
}

int32_t Script_GetGraphicsProfile(lua_State* L) {
    // The options screen asks before it shows the tabs: every twin that can exist by now does.
    EnsureCVars();
    Evaluate();
    lua_pushstring(L, s_active ? "raid" : "base");
    lua_pushnumber(L, InstanceType());
    lua_pushnumber(L, s_mapID);

    return 3;
}

// GetCVarInUse("name"): the value the engine is using right now. GetCVar returns the base value, which
// differs while the raid and battleground set is in force.
int32_t Script_GetCVarInUse(lua_State* L) {
    if (!lua_isstring(L, 1)) {
        return luaL_error(L, "Usage: GetCVarInUse(\"cvar\")");
    }

    CVar* var = CVar::Lookup(lua_tostring(L, 1));

    if (!var || (var->m_flags & 0x40) || !var->m_stringValue.m_str) {
        lua_pushnil(L);
    } else {
        lua_pushstring(L, var->m_stringValue.m_str);
    }

    return 1;
}

// GetDynamicRenderScale(): scale in use (1 = full resolution), whether Target FPS is steering it, the
// last GPU frame time and the last frame interval in milliseconds, and the number of scale changes.
int32_t Script_GetDynamicRenderScale(lua_State* L) {
    GxDynamicScale::Status status;
    GxDynamicScale::GetStatus(status);
    lua_pushnumber(L, status.scale);
    lua_pushboolean(L, status.steering);
    lua_pushnumber(L, status.gpuMs);
    lua_pushnumber(L, status.frameMs);
    lua_pushnumber(L, status.changes);

    return 5;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only. MadosQAGraphicsProfile(type) treats the current map as instance type `type`
// (2 = raid, 3 = battleground) and re-runs the same rule a map load runs; with no argument the map's own
// type counts again.
int32_t Script_MadosQAGraphicsProfile(lua_State* L) {
    s_testInstance = lua_isnumber(L, 1) ? static_cast<int32_t>(lua_tonumber(L, 1)) : kNoTestInstance;
    EnsureCVars();
    Evaluate();

    return 0;
}

// Self-test harness only. MadosQAGpuLoad(n) makes the GPU do n extra full-size passes over the world
// image each frame, so a machine whose GPU is otherwise idle becomes GPU bound.
int32_t Script_MadosQAGpuLoad(lua_State* L) {
    GxDynamicScale::SetTestLoad(lua_isnumber(L, 1) ? static_cast<int32_t>(lua_tonumber(L, 1)) : 0);

    return 0;
}
#endif
}

void EnsureCVars() {
    if (!s_enabled) {
        s_enabled = CVar::Register("RAIDsettingsEnabled", "1 = use the RAID<name> graphics settings in raids and battlegrounds", 0x1, "0", EnabledCallback, CATEGORY_GRAPHICS, false, nullptr, false);
    }

    if (!s_quality) {
        // The level the preset slider of the Raid and Battleground tab shows; the options screen keeps it.
        s_quality = CVar::Register("raidGraphicsQuality", "Raid graphics quality preset shown in the options", 0x1, "0", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }

    for (const char* name : kManaged) {
        CVar* base = Registered(name);

        if (!base) {
            continue;
        }

        char twinName[64];
        TwinName(name, twinName, sizeof(twinName));

        if (Registered(twinName)) {
            continue;
        }

        // A value from Config.wtf is the player's own. Without one the twin starts as a copy of the base
        // value. Its default is empty so that a chosen value is always written to Config.wtf, even when it
        // equals the base default.
        const bool saved = CVar::Lookup(twinName) != nullptr;
        char help[256];
        SStrPrintf(help, sizeof(help), "Raid and battleground value of \"%s\"", name);
        CVar* twin = CVar::Register(twinName, help, 0x1, "", TwinCallback, CATEGORY_GRAPHICS, false, nullptr, false);

        if (twin && (!saved || !twin->m_stringValue.m_str || !*twin->m_stringValue.m_str)) {
            const char* value = base->UserValue();

            if (value && *value) {
                twin->Set(value, true, false, false, true);
            }
        }
    }
}

void OnLoadMap(int32_t mapID) {
    s_mapID = mapID;
    s_inWorld = true;
    s_rechecks = 0;
    s_recheckFrames = kRecheckFrames[0];
    EnsureCVars();
    Evaluate();
}

void OnEnterWorld() {
    s_mapID = CGGameUI::m_iCurrentMapID;
    s_inWorld = true;
    s_rechecks = 0;
    s_recheckFrames = kRecheckFrames[0];
    EnsureCVars();
    Evaluate();
}

void OnLeaveWorld() {
    s_inWorld = false;
    s_recheckFrames = 0;
    Apply(false);
}

void OnIdle() {
    if (!s_recheckFrames || --s_recheckFrames || !s_inWorld) {
        return;
    }

    EnsureCVars();
    Evaluate();

    if (++s_rechecks < sizeof(kRecheckFrames) / sizeof(kRecheckFrames[0])) {
        s_recheckFrames = kRecheckFrames[s_rechecks];
    }
}

bool IsRaidSetActive() {
    return s_active;
}

void RegisterScriptFunctions() {
    FrameScript_RegisterFunction("GetGraphicsProfile", &Script_GetGraphicsProfile);
    FrameScript_RegisterFunction("GetCVarInUse", &Script_GetCVarInUse);
    FrameScript_RegisterFunction("GetDynamicRenderScale", &Script_GetDynamicRenderScale);
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQAGraphicsProfile", &Script_MadosQAGraphicsProfile);
    FrameScript_RegisterFunction("MadosQAGpuLoad", &Script_MadosQAGpuLoad);
#endif
}

void UnregisterScriptFunctions() {
    FrameScript_UnregisterFunction("GetGraphicsProfile");
    FrameScript_UnregisterFunction("GetCVarInUse");
    FrameScript_UnregisterFunction("GetDynamicRenderScale");
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_UnregisterFunction("MadosQAGraphicsProfile");
    FrameScript_UnregisterFunction("MadosQAGpuLoad");
#endif
}
}
