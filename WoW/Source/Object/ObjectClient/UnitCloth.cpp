#include "WoW/Source/Object/ObjectClient/UnitCloth.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Model2/M2Cloth.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/HD/HdGrassWind.h"
#include "WoW/Source/WorldClient/MapWeather.h"
#include "WoW/Source/WorldClient/World.h"

// Claude CLOTH: see UnitCloth.h.

namespace {

constexpr uint32_t kMost = 16;              // characters at once, the nearest
constexpr float kReach = 40.0f;             // yd from the camera
constexpr float kKeep = 1.15f;              // one that has it keeps it this much further out

CVar* s_clothPhysics;

// This frame.
uint32_t s_frameTime = 0;
float s_elapsed = 0.0f;
float s_cutoff = kReach;                    // from the last frame's crowd
C3Vector s_wind;                            // yd/s
float s_seconds = 0.0f;
std::vector<float> s_crowd;                 // distances of the characters that could have it
uint32_t s_active = 0, s_activeBefore = 0;

float Strength() {
    const float value = s_clothPhysics ? s_clothPhysics->m_floatValue : 0.0f;
    return value > 0.0f ? std::min(value, 1.0f) : 0.0f;       // not a number: off
}

// The wind the grass bends in, stronger in bad weather.
C3Vector Wind() {
    float x, y, force;

    if (!HD::GrassWindBlows(&x, &y, &force)) {
        return C3Vector();
    }

    float speed = 1.7f * std::min(force, 3.0f);

    if (World::s_weather && World::s_weather->GetType() != 0 && std::isfinite(World::s_weather->m_intensity)) {
        speed += 4.0f * std::min(std::max(World::s_weather->m_intensity, 0.0f), 1.0f);
    }

    return C3Vector(x * speed, y * speed, 0.0f);
}

void NewFrame() {
    if (s_frameTime == FrameTime::s_curTimeMs) {
        return;
    }

    s_frameTime = FrameTime::s_curTimeMs;
    s_elapsed = CGWorldFrame::s_currentWorldFrame ? CGWorldFrame::s_currentWorldFrame->m_elapsedSec : 0.0f;
    s_seconds = fmodf(s_seconds + s_elapsed, 3600.0f);
    s_cutoff = kReach;

    if (s_crowd.size() > kMost) {
        std::nth_element(s_crowd.begin(), s_crowd.begin() + (kMost - 1), s_crowd.end());
        s_cutoff = std::min(kReach, s_crowd[kMost - 1]);
    }

    s_crowd.clear();
    s_activeBefore = s_active;
    s_active = 0;
    s_wind = Wind();
}

// Gusts that travel with the wind: neighbours do not flutter as one.
C3Vector WindAt(const C3Vector& at) {
    const float along = (at.x * s_wind.x + at.y * s_wind.y) * 0.12f;
    const float gust = 0.75f + 0.4f * sinf(0.9f * s_seconds - along) + 0.25f * sinf(2.3f * s_seconds - 1.7f * along + 1.0f);
    const float veer = 0.35f * sinf(0.53f * s_seconds + 0.05f * at.x);
    return C3Vector((s_wind.x - s_wind.y * veer) * gust, (s_wind.y + s_wind.x * veer) * gust, 0.0f);
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only. MadosQAClothInfo(unit): nil without swinging cloth, else for the cape, the robe, the tabard and
// the hair in turn: nodes, the farthest any is from its animated place, the average (yd).
int32_t Script_QaClothInfo(lua_State* L) {
    const char* token = lua_tolstring(L, 1, nullptr);
    WOWGUID guid;
    CGUnit_C* unit = nullptr;

    if (token && Script_GetGUIDFromToken(token, guid, false)) {
        unit = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__));
    }

    if (!unit || !unit->m_worldModel || !unit->m_worldModel->m_cloth) {
        lua_pushnil(L);
        return 1;
    }

    for (uint32_t kind = 0; kind < M2ClothRig::Kinds; kind++) {
        uint32_t nodes;
        float most, average;
        unit->m_worldModel->m_cloth->Describe(kind, nodes, most, average);
        lua_pushnumber(L, nodes);
        lua_pushnumber(L, most);
        lua_pushnumber(L, average);
    }

    return 3 * M2ClothRig::Kinds;
}

// MadosQAClothCost(): microseconds a character and frame since the last call, how many times it ran, characters with
// swinging cloth last frame, characters near enough to be asked, and the wind (yd/s). The first call starts the clock.
int32_t Script_QaClothCost(lua_State* L) {
    const uint64_t spent = CM2Cloth::s_nanoseconds.exchange(0);
    const uint32_t runs = CM2Cloth::s_runs.exchange(0);
    CM2Cloth::s_measure = true;
    lua_pushnumber(L, runs ? spent / 1000.0 / runs : 0.0);
    lua_pushnumber(L, runs);
    lua_pushnumber(L, s_activeBefore);
    lua_pushnumber(L, static_cast<double>(s_crowd.size()));
    lua_pushnumber(L, sqrtf(s_wind.x * s_wind.x + s_wind.y * s_wind.y));
    return 5;
}
#endif

}

void UnitCloth::RegisterCVars() {
    if (!s_clothPhysics) {
        s_clothPhysics = CVar::Register("clothPhysics", "Claude CLOTH: how freely capes, robes, tabards and long hair swing: 0 = off, 0.5 = medium, 1 = full", 1, "0.5", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }

    HD::GrassWindRegister();
}

void UnitCloth::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQAClothInfo", &Script_QaClothInfo);
    FrameScript_RegisterFunction("MadosQAClothCost", &Script_QaClothCost);
#endif
}

void UnitCloth::PreAnimate(CGUnit_C* unit) {
    CM2Model* model = unit->m_worldModel;

    if (!model) {
        return;
    }

    const float strength = Strength();

    if (strength == 0.0f) {
        if (model->m_cloth) {
            model->SetCloth(nullptr);
        }

        return;
    }

    // Loaded, one of the character models, and not a limp body or one the scene animates without its bones.
    if (!(model->m_fFlags & 1) || !model->m_shared || !model->m_shared->m_clothRig || model->m_ragdoll || (model->m_fFlags & 0x1000)) {
        if (model->m_cloth) {
            model->SetCloth(nullptr);
        }

        return;
    }

    NewFrame();

    const C3Vector at = unit->GetPosition();
    const C3Vector* camera = World::GetCamPos();
    const bool own = unit->m_obj->m_guid == ClntObjMgrGetActivePlayer();
    float distance = 0.0f;

    if (camera && !own) {
        const float dx = at.x - camera->x, dy = at.y - camera->y, dz = at.z - camera->z;
        distance = sqrtf(dx * dx + dy * dy + dz * dz);
    }

    if (distance < kReach * kKeep) {
        s_crowd.push_back(distance);
    }

    const bool close = distance <= (model->m_cloth ? s_cutoff * kKeep : s_cutoff);

    if (!model->m_cloth) {
        if (!close) {
            return;
        }

        model->SetCloth(new CM2Cloth(model));
    } else if (!close && model->m_cloth->Faded() <= 0.0f) {
        model->SetCloth(nullptr);
        return;
    }

    const uint32_t flags = unit->m_movement ? unit->m_movement->m_flags : 0;
    M2ClothParams params;
    params.strength = strength;
    params.dt = s_elapsed;
    params.swimming = (flags & MOVEMENTFLAG_SWIMMING) != 0;
    params.grounded = !unit->m_mountModel && !model->m_attachParent
        && !(flags & (MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR | MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING));

    if (!params.swimming && unit->IsOutdoors()) {
        params.wind = WindAt(at);
    }

    model->m_cloth->Fade(close ? 1.0f : 0.0f);
    s_active += model->m_cloth->Prepare(params) ? 1 : 0;
}
