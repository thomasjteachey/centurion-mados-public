#include "WoW/Source/Object/ObjectClient/UnitRagdoll.h"
#include <cmath>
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
std::vector<Pending> s_pending;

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
#endif

}

void UnitRagdoll::RegisterCVars() {
    if (!s_ragdollDeaths) {
        s_ragdollDeaths = CVar::Register("ragdollDeaths", "Claude RAGDOLL: 1 = units die as limp bodies, 0 = the death animation", 1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }

#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQARagdollSecure", &Script_QaSecure);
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

    if (!Enabled() || !unit->m_unit || unit->m_unit->m_unitFieldHealth > 0) {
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

        if (length > 1.0e-5f) {
            params.push = C3Vector(-world.a0 / length * 2.0f, -world.a1 / length * 2.0f, 0.4f);
        }

        model->Animate();
        model->SetRagdoll(CM2Ragdoll::Create(model, params));
        return;
    }

    const float elapsed = CGWorldFrame::s_currentWorldFrame ? CGWorldFrame::s_currentWorldFrame->m_elapsedSec : 0.0f;
    model->m_ragdoll->Step(elapsed, C3Vector(model->m_worldTransform.d0, model->m_worldTransform.d1, model->m_worldTransform.d2));
}
