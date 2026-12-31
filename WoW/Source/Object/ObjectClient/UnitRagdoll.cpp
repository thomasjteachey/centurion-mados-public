#include "WoW/Source/Object/ObjectClient/UnitRagdoll.h"
#include "WoW/Source/Object/ObjectClient/UnitFlop.h"
#include "WoW/Source/Object/ObjectClient/UnitLoose.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Model2/M2LooseItem.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Ragdoll.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/CGWorldStateInfo.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/World.h"

// Claude RAGDOLL: see UnitRagdoll.h.

namespace {

constexpr uint32_t kMaxActive = 10;         // bodies still moving at once, at full physics; further deaths play the animation
constexpr float kMaxDistance = 70.0f;       // yd from the camera
constexpr uint32_t kPendingMs = 2000;
constexpr uint32_t kBlowMs = 1000;

// The world states a server tells its throws' settings in (DeathThrow.h there): the hardest throw's distance in
// hundredths of a yard plus 1, and the overkill that throws so far in thousandths of full health.
constexpr int32_t kDistanceWorldState = 45100;
constexpr int32_t kFullOverkillWorldState = 45101;
// Where a server says nothing of them.
constexpr float kFullDistance = 20.0f;
constexpr float kFullOverkill = 0.5f;

struct Blow {
    WOWGUID victim;
    WOWGUID attacker;
    int32_t overkill;
    uint32_t time;
};

struct Pending {
    WOWGUID guid;
    uint32_t time;
    WOWGUID attacker;       // none: nobody's blow, or one that only just killed
    float overkill;         // as a part of the unit's full health
};

// Somebody who went limp alive (UnitFlop.h).
struct Flopped {
    WOWGUID guid;
    uint32_t tried;         // when a body was last asked for: not every form can be one, and there may be too many
    bool flying;
};

constexpr uint32_t kFlopRetryMs = 500;

CVar* s_ragdollDeaths;
CVar* s_ragdollTune;
std::vector<Blow> s_blows;
std::vector<Pending> s_pending;
std::vector<Flopped> s_flopped;
std::vector<WOWGUID> s_forced;      // self-test harness: units made limp while alive

bool Forced(const WOWGUID& guid) {
    for (const WOWGUID& forced : s_forced) {
        if (forced == guid) {
            return true;
        }
    }

    return false;
}

Flopped* FindFlopped(const WOWGUID& guid) {
    for (Flopped& flopped : s_flopped) {
        if (flopped.guid == guid) {
            return &flopped;
        }
    }

    return nullptr;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
struct Thrown {
    WOWGUID guid;
    float overkill;
    float distance;
    C3Vector push;
};

Thrown s_lastThrown;                // self-test harness: the last body's start
#endif

// "bend=11,fold=70,drag=1.2,friction=0.55,leash=0.5,radius=0.09,topple=1.2,push=0.25,lift=0.07": only what is
// named changes.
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

// The Death Physics slider: 0 = off, 1 = all of it.
float Level() {
    return s_ragdollDeaths ? std::clamp(s_ragdollDeaths->m_floatValue, 0.0f, 1.0f) : 0.0f;
}

bool Enabled() {
    return Level() > 0.0f;
}

}

uint32_t UnitRagdoll::Share(uint32_t most) {
    const float level = Level();
    return level > 0.0f ? std::max(static_cast<uint32_t>(ceilf(static_cast<float>(most) * level - 0.001f)), 1u) : 0;
}

bool UnitRagdoll::Ground(const C3Vector& pos, float up, float down, float* height) {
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

namespace {

float FullDistance() {
    const int32_t value = GetWorldState(kDistanceWorldState);
    return value > 0 ? std::min(static_cast<float>(value - 1) * 0.01f, 60.0f) : kFullDistance;
}

float FullOverkill() {
    const int32_t value = GetWorldState(kFullOverkillWorldState);
    return value > 0 ? static_cast<float>(value) * 0.001f : kFullOverkill;
}

// The server's own reckoning (DeathThrow::OnUnitKilled) of how far this blow throws this body, if nothing is in
// the way: yards.
float ThrowDistance(const CGUnit_C* unit, float overkill) {
    const float reach = unit->m_unit->m_unitFieldCombatreach;
    const float size = reach > 1.5f ? 1.5f / reach : 1.0f;
    return FullDistance() * std::min(overkill / FullOverkill(), 1.0f) * size;
}

// Level, unit length: away from the killer; without one, or right on top of it, backwards.
bool ThrowDirection(const CM2Model* model, const WOWGUID& attacker, float* x, float* y) {
    const C44Matrix& world = model->m_worldTransform;

    if (attacker.m_guid) {
        CGUnit_C* killer = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(attacker, TYPEMASK_UNIT, __FILE__, __LINE__));

        if (killer) {
            const C3Vector from = killer->GetPosition();
            const float dx = world.d0 - from.x;
            const float dy = world.d1 - from.y;
            const float distance = sqrtf(dx * dx + dy * dy);

            if (distance > 0.05f) {
                *x = dx / distance;
                *y = dy / distance;
                return true;
            }
        }
    }

    const float length = sqrtf(world.a0 * world.a0 + world.a1 * world.a1);

    if (length <= 1.0e-5f) {
        return false;
    }

    *x = -world.a0 / length;
    *y = -world.a1 / length;
    return true;
}

bool TakePending(const WOWGUID& guid, Pending* taken) {
    const uint32_t now = FrameTime::s_curTimeMs;
    bool found = false;

    for (size_t i = s_pending.size(); i-- > 0;) {
        if (s_pending[i].guid == guid) {
            *taken = s_pending[i];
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
    if (CM2Ragdoll::ActiveCount() >= UnitRagdoll::Share(kMaxActive) || unit->m_mountModel || model->m_attachParent || !model->IsLoaded(0, 0)) {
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
        s_pending.push_back(Pending{guid, FrameTime::s_curTimeMs, WOWGUID{}, 0.0f});
    }

    return 0;
}

// MadosQARagdollInfo(unit or "0x..." GUID): nil without a body, else asleep, bodies, particles, size, age, hips' distance
// from their place, the unit's own position x, y, z, and its name's x, y, z.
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
    const C3Vector name = unit->GetNamePosition();
    lua_pushnumber(L, name.x);
    lua_pushnumber(L, name.y);
    lua_pushnumber(L, name.z);
    return 12;
}

// MadosQARagdollThrow(): the last body made: its GUID, the overkill that killed it as a part of its full health, how
// far that throws it, and the push it got (x, y, z); then the server's settings: the farthest throw and its overkill.
int32_t Script_QaRagdollThrow(lua_State* L) {
    char guid[24];
    snprintf(guid, sizeof(guid), "0x%016llX", static_cast<unsigned long long>(s_lastThrown.guid.m_guid));
    lua_pushstring(L, guid);
    lua_pushnumber(L, s_lastThrown.overkill);
    lua_pushnumber(L, s_lastThrown.distance);
    lua_pushnumber(L, s_lastThrown.push.x);
    lua_pushnumber(L, s_lastThrown.push.y);
    lua_pushnumber(L, s_lastThrown.push.z);
    lua_pushnumber(L, FullDistance());
    lua_pushnumber(L, FullOverkill());
    return 8;
}
#endif

}

void UnitRagdoll::RegisterCVars() {
    if (!s_ragdollDeaths) {
        s_ragdollDeaths = CVar::Register("ragdollDeaths", "Claude RAGDOLL: how many limp bodies and dropped weapons may move at once: 1 = 10 and 16, 0.5 = half of that, 0 = none, the death animation only", 1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
        s_ragdollTune = CVar::Register("ragdollTune", "Claude RAGDOLL: tuning for the next bodies, name=value pairs separated by commas (bend, fold, drag, friction, leash, radius, topple, push, lift); empty = the defaults", 0, "", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }
}

void UnitRagdoll::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQARagdollSecure", &Script_QaSecure);
    FrameScript_RegisterFunction("MadosQARagdoll", &Script_QaRagdoll);
    FrameScript_RegisterFunction("MadosQARagdollInfo", &Script_QaRagdollInfo);
    FrameScript_RegisterFunction("MadosQARagdollThrow", &Script_QaRagdollThrow);
    UnitLoose::RegisterScripts();
#endif
}

void UnitRagdoll::OnBlow(const WOWGUID& victim, const WOWGUID& attacker, int32_t overkill) {
    if (overkill <= 0 || !Enabled()) {
        return;
    }

    const uint32_t now = FrameTime::s_curTimeMs;
    s_blows.erase(std::remove_if(s_blows.begin(), s_blows.end(), [&](const Blow& blow) {
        return blow.victim == victim || now - blow.time >= kBlowMs;
    }), s_blows.end());

    if (s_blows.size() < 64) {
        s_blows.push_back(Blow{victim, attacker, overkill, now});
    }
}

void UnitRagdoll::OnDeath(CGUnit_C* unit) {
    if (!Enabled() || s_pending.size() >= 64) {
        return;
    }

    Pending pending{unit->m_obj->m_guid, FrameTime::s_curTimeMs, WOWGUID{}, 0.0f};

    for (size_t i = 0; i < s_blows.size(); i++) {
        if (s_blows[i].victim == pending.guid) {
            const uint32_t health = unit->m_unit->m_unitFieldMaxhealth;

            if (pending.time - s_blows[i].time < kBlowMs && health) {
                pending.attacker = s_blows[i].attacker;
                pending.overkill = static_cast<float>(s_blows[i].overkill) / static_cast<float>(health);
            }

            s_blows.erase(s_blows.begin() + i);
            break;
        }
    }

    s_pending.push_back(pending);
}

void UnitRagdoll::OnDisable(CGUnit_C* unit) {
    if (unit->m_worldModel && unit->m_worldModel->m_ragdoll) {
        unit->m_worldModel->m_ragdoll->Suspend();
        UnitLoose::Suspend(unit->m_worldModel);
    }
}

void UnitRagdoll::OnReenable(CGUnit_C* unit) {
    if (!unit->m_worldModel || !unit->m_worldModel->m_ragdoll) {
        return;
    }

    if (unit->m_worldModel->m_ragdoll->Suspended() || UnitLoose::Suspended(unit->m_worldModel)) {
        unit->m_worldModel->SetRagdoll(nullptr);
        UnitLoose::Return(unit->m_worldModel);
    }
}

void UnitRagdoll::PreAnimate(CGUnit_C* unit) {
    CM2Model* model = unit->m_worldModel;

    if (!model) {
        return;
    }

    Pending death{};
    bool pending = !s_pending.empty() && TakePending(unit->m_obj->m_guid, &death);
    const bool flop = unit->m_unit && UnitFlop::Down(unit);
    Flopped* flopped = s_flopped.empty() ? nullptr : FindFlopped(unit->m_obj->m_guid);

    if (flop && !flopped) {
        s_flopped.push_back(Flopped{unit->m_obj->m_guid, FrameTime::s_curTimeMs - kFlopRetryMs, true});
        flopped = &s_flopped.back();
    } else if (!flop && flopped) {
        *flopped = s_flopped.back();
        s_flopped.pop_back();
        flopped = nullptr;
    }

    if (flop && !model->m_ragdoll && FrameTime::s_curTimeMs - flopped->tried >= kFlopRetryMs) {
        flopped->tried = FrameTime::s_curTimeMs;
        death.guid = flopped->guid;
        pending = true;
    }

    if (!model->m_ragdoll && !pending) {
        return;
    }

    if (!Enabled() || !unit->m_unit || (unit->m_unit->m_unitFieldHealth > 0 && !flop && !(s_forced.size() && Forced(unit->m_obj->m_guid)))) {
        // Alive again (or switched off): the animation takes the bones back.
        model->SetRagdoll(nullptr);
        UnitLoose::Return(model);
        return;
    }

    if (!model->m_ragdoll) {
        if (!CanStart(unit, model)) {
            return;
        }

        // The body starts from the pose the unit died in and topples away from its killer, the harder the more
        // the blow overkilled it. The server throws the unit itself by the same reckoning, and the unit's
        // movement carries the body along; the push on top of that turns it over. It goes by the throw's speed
        // along the ground, as the server has it: 18.7 yd/s for 20 yards.
        M2RagdollParams params;
        params.ground = &UnitRagdoll::Ground;
        const float distance = ThrowDistance(unit, death.overkill);
        const float speed = sqrtf(distance * 19.29f / 1.1f);
        float x, y;

        if (flop) {
            // The way they were going, head first; from a stand, forwards or backwards as it comes.
            const CMovementShared& movement = unit->m_movementData;
            const float length = hypotf(movement.m_moveDir2D.x, movement.m_moveDir2D.y);
            const bool going = length > 0.01f && ((movement.m_flags & 0xF) || movement.IsFalling());
            const float facing = unit->GetFacing() + (rand() & 1 ? 3.1415927f : 0.0f);
            const float push = going ? 1.5f + 0.35f * std::min(movement.m_currentSpeed, 14.0f) : 1.4f;
            params.push = going ? C3Vector(movement.m_moveDir2D.x / length * push, movement.m_moveDir2D.y / length * push, 0.6f)
                                : C3Vector(cosf(facing) * push, sinf(facing) * push, 0.1f);
        } else if (ThrowDirection(model, death.attacker, &x, &y)) {
            const float push = Tune("topple", 1.2f) + Tune("push", 0.25f) * speed;
            params.push = C3Vector(x * push, y * push, 0.2f + Tune("lift", 0.07f) * speed);
        }

#ifdef MADOS_DEV_CLIENT_AUTOMATION
        s_lastThrown = Thrown{death.guid, death.overkill, distance, params.push};
#endif

        params.bendStiffness = Tune("bend", params.bendStiffness);
        params.bendMinCos = cosf(Tune("fold", 70.0f) * 0.017453292f);
        params.drag = Tune("drag", params.drag);
        params.friction = Tune("friction", params.friction);
        params.leash = Tune("leash", params.leash);
        params.radius = Tune("radius", params.radius);

        model->Animate();
        const C3Vector name = unit->GetNamePosition();
        CM2Ragdoll* ragdoll = CM2Ragdoll::Create(model, params);

        if (ragdoll) {
            ragdoll->SetLabel(name);
        }

        model->SetRagdoll(ragdoll);

        if (!flop) {
            UnitLoose::Drop(unit, model, params.push);
        }

        return;
    }

    const float elapsed = CGWorldFrame::s_currentWorldFrame ? CGWorldFrame::s_currentWorldFrame->m_elapsedSec : 0.0f;
    C3Vector anchor(model->m_worldTransform.d0, model->m_worldTransform.d1, model->m_worldTransform.d2);

    if (!unit->m_vehiclePassenger && unit->m_movement && !unit->m_movement->m_transportGuid) {
        // The model is moved to the unit only after this (CGUnit_C::Animate). Where it still stands is a frame
        // old, and a body in flight would jerk with every frame that is longer or shorter than the one before.
        anchor = unit->GetPosition();
    }

    CM2Ragdoll::SetFrameRays(Share(CM2Ragdoll::kFrameRays));
    CM2LooseItem::SetFrameRays(Share(CM2LooseItem::kFrameRays));
    UnitLoose::Shove(model);

    if (flop) {
        // Each time they leave the ground again they turn over: a body that rolls does not slide on its back.
        const CMovementShared& movement = unit->m_movementData;
        const bool flying = movement.IsFalling() != 0;
        const float length = hypotf(movement.m_moveDir2D.x, movement.m_moveDir2D.y);

        if (flying && !flopped->flying && length > 0.01f) {
            const C3Vector behind(anchor.x - movement.m_moveDir2D.x / length, anchor.y - movement.m_moveDir2D.y / length, anchor.z);
            model->m_ragdoll->Shove(behind, 1.0f + 0.3f * std::min(movement.m_currentSpeed, 14.0f));
        }

        flopped->flying = flying;
    }

    model->m_ragdoll->Step(elapsed, anchor);
    model->m_ragdoll->MoveLabel(elapsed);
    UnitLoose::Step(model, elapsed, anchor);
}
