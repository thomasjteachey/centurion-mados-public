#include "WoW/Source/Object/ObjectClient/UnitRagdoll.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Ragdoll.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/World.h"

// Claude RAGDOLL: see UnitRagdoll.h.

namespace {

constexpr uint32_t kMaxActive = 10;         // bodies still moving at once; further deaths play the animation
constexpr float kMaxDistance = 70.0f;       // yd from the camera
constexpr uint32_t kPendingMs = 2000;

struct Pending {
    WOWGUID guid;
    uint32_t time;
};

CVar* s_ragdollDeaths;
CVar* s_ragdollTune;
std::vector<Pending> s_pending;
std::vector<WOWGUID> s_forced;      // self-test harness: units made limp while alive

bool Forced(const WOWGUID& guid) {
    for (const WOWGUID& forced : s_forced) {
        if (forced == guid) {
            return true;
        }
    }

    return false;
}

// "bend=11,fold=70,drag=1.2,friction=0.55,leash=0.5,radius=0.09,push=2,lift=0.4": only what is named changes.
float Tune(const char* name, float value) {
    const char* text = s_ragdollTune ? s_ragdollTune->m_stringValue.m_str : nullptr;

    if (!text) {
        return value;
    }

    const size_t length = strlen(name);

    for (const char* at = strstr(text, name); at; at = strstr(at + 1, name)) {
        if ((at == text || at[-1] == ',') && at[length] == '=') {
            return static_cast<float>(atof(at + length + 1));
        }
    }

    return value;
}

bool Enabled() {
    return s_ragdollDeaths && s_ragdollDeaths->m_intValue != 0;
}

bool Ground(const C3Vector& pos, float up, float down, float* height) {
    const C3Vector top(pos.x, pos.y, pos.z + up);
    const C3Vector bottom(pos.x, pos.y, pos.z - down);
    C3Vector hit;
    float fraction = 1.0f;

    if (!World::Intersect(top, bottom, &hit, &fraction, 0x100111, nullptr)) {
        return false;
    }

    *height = hit.z;
    return true;
}

bool TakePending(const WOWGUID& guid) {
    const uint32_t now = FrameTime::s_curTimeMs;
    bool found = false;

    for (size_t i = s_pending.size(); i-- > 0;) {
        if (s_pending[i].guid == guid) {
            found = true;
        } else if (now - s_pending[i].time < kPendingMs) {
            continue;
        }

        s_pending[i] = s_pending.back();
        s_pending.pop_back();
    }

    return found;
}

bool CanStart(CGUnit_C* unit, CM2Model* model) {
    if (CM2Ragdoll::ActiveCount() >= kMaxActive || unit->m_mountModel || model->m_attachParent || !model->IsLoaded(0, 0)) {
        return false;
    }

    // A drowned body floats: that is the animation's job.
    if (unit->m_movement && (unit->m_movement->m_flags & MOVEMENTFLAG_SWIMMING)) {
        return false;
    }

    const C3Vector* camera = World::GetCamPos();

    if (camera) {
        const float dx = model->m_worldTransform.d0 - camera->x;
        const float dy = model->m_worldTransform.d1 - camera->y;
        const float dz = model->m_worldTransform.d2 - camera->z;

        if (dx * dx + dy * dy + dz * dz > kMaxDistance * kMaxDistance) {
            return false;
        }
    }

    return true;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only. MadosQARagdollSecure(text) runs the text as secure code, so an unattended
// scenario can target and attack (what otherwise needs a key press).
int32_t Script_QaSecure(lua_State* L) {
    const char* source = lua_tolstring(L, 1, nullptr);

    if (!source) {
        return 0;
    }

    const char* taint = lua_tainted;
    const auto closure = lua_taintedclosure;
    lua_tainted = nullptr;
    lua_taintedclosure = {};
    FrameScript_Execute(source, "MadosQARagdollSecure", nullptr);
    lua_taintedclosure = closure;
    lua_tainted = taint;
    return 0;
}

// MadosQARagdoll(unit) makes that unit limp although it lives (to try the body out without a kill);
// MadosQARagdoll("clear") stands them all up again.
int32_t Script_QaRagdoll(lua_State* L) {
    const char* token = lua_tolstring(L, 1, nullptr);
    WOWGUID guid;

    if (!token || !strcmp(token, "clear")) {
        s_forced.clear();
    } else if (Script_GetGUIDFromToken(token, guid, false) && !Forced(guid)) {
        s_forced.push_back(guid);
        s_pending.push_back(Pending{guid, FrameTime::s_curTimeMs});
    }

    return 0;
}

// MadosQARagdollInfo(unit or "0x..." GUID): nil without a body, else asleep, bodies, particles, size, age, hips' distance
// from their place, and the unit's own position x, y, z.
int32_t Script_QaRagdollInfo(lua_State* L) {
    WOWGUID guid;
    CGUnit_C* unit = nullptr;

    const char* token = lua_tolstring(L, 1, nullptr);
    bool known = false;

    if (token && token[0] == '0' && token[1] == 'x') {
        guid.m_guid = strtoull(token, nullptr, 16);     // as the combat log gives it: a corpse is no longer a target
        known = true;
    } else if (token) {
        known = Script_GetGUIDFromToken(token, guid, false);
    }

    if (known) {
        unit = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__));
    }

    if (!unit || !unit->m_worldModel || !unit->m_worldModel->m_ragdoll) {
        lua_pushnil(L);
        return 1;
    }

    const CM2Model* model = unit->m_worldModel;
    uint32_t bodies, particles;
    float size, age, away;
    model->m_ragdoll->Describe(bodies, particles, size, age, away);
    lua_pushboolean(L, model->m_ragdoll->Asleep());
    lua_pushnumber(L, bodies);
    lua_pushnumber(L, particles);
    lua_pushnumber(L, size);
    lua_pushnumber(L, age);
    lua_pushnumber(L, away);
    lua_pushnumber(L, model->m_worldTransform.d0);
    lua_pushnumber(L, model->m_worldTransform.d1);
    lua_pushnumber(L, model->m_worldTransform.d2);
    return 9;
}
#endif

}

void UnitRagdoll::RegisterCVars() {
    if (!s_ragdollDeaths) {
        s_ragdollDeaths = CVar::Register("ragdollDeaths", "Claude RAGDOLL: 1 = units die as limp bodies, 0 = the death animation", 1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
        s_ragdollTune = CVar::Register("ragdollTune", "Claude RAGDOLL: tuning for the next bodies, name=value pairs separated by commas (bend, fold, drag, friction, leash, radius, push, lift); empty = the defaults", 0, "", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }
}

void UnitRagdoll::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQARagdollSecure", &Script_QaSecure);
    FrameScript_RegisterFunction("MadosQARagdoll", &Script_QaRagdoll);
    FrameScript_RegisterFunction("MadosQARagdollInfo", &Script_QaRagdollInfo);
#endif
}

void UnitRagdoll::OnDeath(CGUnit_C* unit) {
    if (!Enabled() || s_pending.size() >= 64) {
        return;
    }

    s_pending.push_back(Pending{unit->m_obj->m_guid, FrameTime::s_curTimeMs});
}

void UnitRagdoll::PreAnimate(CGUnit_C* unit) {
    CM2Model* model = unit->m_worldModel;

    if (!model) {
        return;
    }

    const bool pending = !s_pending.empty() && TakePending(unit->m_obj->m_guid);

    if (!model->m_ragdoll && !pending) {
        return;
    }

    if (!Enabled() || !unit->m_unit || (unit->m_unit->m_unitFieldHealth > 0 && !(s_forced.size() && Forced(unit->m_obj->m_guid)))) {
        // Alive again (or switched off): the animation takes the bones back.
        model->SetRagdoll(nullptr);
        return;
    }

    if (!model->m_ragdoll) {
        if (!CanStart(unit, model)) {
            return;
        }

        // The body starts from the pose the unit died in and topples backwards; a unit the server throws
        // is carried off by its own movement.
        M2RagdollParams params;
        params.ground = &Ground;
        const C44Matrix& world = model->m_worldTransform;
        const float length = sqrtf(world.a0 * world.a0 + world.a1 * world.a1);

        const float push = Tune("push", 2.0f);

        if (length > 1.0e-5f) {
            params.push = C3Vector(-world.a0 / length * push, -world.a1 / length * push, Tune("lift", 0.4f));
        }

        params.bendStiffness = Tune("bend", params.bendStiffness);
        params.bendMinCos = cosf(Tune("fold", 70.0f) * 0.017453292f);
        params.drag = Tune("drag", params.drag);
        params.friction = Tune("friction", params.friction);
        params.leash = Tune("leash", params.leash);
        params.radius = Tune("radius", params.radius);

        model->Animate();
        model->SetRagdoll(CM2Ragdoll::Create(model, params));
        return;
    }

    const float elapsed = CGWorldFrame::s_currentWorldFrame ? CGWorldFrame::s_currentWorldFrame->m_elapsedSec : 0.0f;
    model->m_ragdoll->Step(elapsed, C3Vector(model->m_worldTransform.d0, model->m_worldTransform.d1, model->m_worldTransform.d2));
}
