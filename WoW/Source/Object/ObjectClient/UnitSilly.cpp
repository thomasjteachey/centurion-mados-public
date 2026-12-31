#include "WoW/Source/Object/ObjectClient/UnitSilly.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Model2/M2Silly.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/UnitCombat_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/World.h"

// Claude SILLY: see UnitSilly.h.

namespace {

constexpr uint32_t kMost = 40;              // units at once, the nearest
constexpr float kReach = 60.0f;             // yd from the camera
constexpr float kKeep = 1.15f;              // one that has it keeps it this much further out
constexpr uint32_t kOld = 400;              // ms: what nobody was there for is forgotten
constexpr uint32_t kNameAttachment = 18;
constexpr uint32_t kPassive = 0x40;         // SpellRec::m_attributes

struct Event {
    WOWGUID unit;
    uint32_t at;
    bool swing;
    C3Vector shove;                         // yd/s
};

CVar* s_sillyMovement;
std::vector<Event> s_events;

// This frame.
uint32_t s_frameTime = 0;
float s_elapsed = 0.0f;
float s_cutoff = kReach;                    // from the last frame's crowd
std::vector<float> s_crowd;                 // distances of the units that could have it
uint32_t s_active = 0, s_activeBefore = 0;

uint32_t Mode() {
    const int32_t value = s_sillyMovement ? s_sillyMovement->m_intValue : 0;
    return value > 0 && value <= 3 ? static_cast<uint32_t>(value) : 0;
}

CGUnit_C* Unit(const WOWGUID& guid) {
    return guid.m_guid ? static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__)) : nullptr;
}

void NewFrame() {
    if (s_frameTime == FrameTime::s_curTimeMs) {
        return;
    }

    s_frameTime = FrameTime::s_curTimeMs;
    s_elapsed = CGWorldFrame::s_currentWorldFrame ? CGWorldFrame::s_currentWorldFrame->m_elapsedSec : 0.0f;
    s_cutoff = kReach;

    if (s_crowd.size() > kMost) {
        std::nth_element(s_crowd.begin(), s_crowd.begin() + (kMost - 1), s_crowd.end());
        s_cutoff = std::min(kReach, s_crowd[kMost - 1]);
    }

    s_crowd.clear();
    s_activeBefore = s_active;
    s_active = 0;
    s_events.erase(std::remove_if(s_events.begin(), s_events.end(), [](const Event& event) { return s_frameTime - event.at > kOld; }), s_events.end());
}

void Shove(const WOWGUID& victim, const WOWGUID& attacker, bool crit) {
    CGUnit_C* hurt = Unit(victim);

    if (!hurt) {
        return;
    }

    const float strength = crit ? 9.0f : 5.0f;
    C3Vector way(0.0f, 0.0f, 0.0f);

    if (CGUnit_C* from = victim == attacker ? nullptr : Unit(attacker)) {
        way = hurt->GetPosition() - from->GetPosition();
        way.z = 0.0f;
        const float length = sqrtf(way.x * way.x + way.y * way.y);
        way = length > 0.01f ? way * (strength / length) : C3Vector(strength, 0.0f, 0.0f);
    }

    way.z = crit ? -4.0f : -2.0f;           // and a little squashed
    s_events.push_back({victim, FrameTime::s_curTimeMs, false, way});
}

// `carries`: the animal under somebody, `rides`: that somebody.
void Clown(CM2Model* model, CGUnit_C* unit, uint32_t mode, bool rides) {
    const bool fit = model && (model->m_fFlags & 1) && !(model->m_fFlags & 0x1000) && model->m_shared && model->m_shared->m_data && !model->m_ragdoll;

    if (!fit) {
        if (model && model->m_silly) {
            model->SetSilly(nullptr);
        }

        return;
    }

    if (!model->m_silly) {
        if (!mode) {
            return;
        }

        const M2Data& data = *model->m_shared->m_data;
        CM2Silly* silly = CM2Silly::Create(data, static_cast<uint32_t>(unit->m_obj->m_guid.m_guid));

        if (!silly) {
            return;
        }

        const uint16_t name = kNameAttachment < data.m_attachmentIndicesById.m_count ? data.m_attachmentIndicesById[kNameAttachment] : 0xFFFF;

        if (name < data.m_attachments.m_count) {
            silly->SetLabel(data.m_attachments[name].m_position, data.m_attachments[name].m_bone);
        }

        model->SetSilly(silly);
    } else if (!mode && model->m_silly->Rests()) {
        model->SetSilly(nullptr);
        return;
    }

    const uint32_t flags = unit->m_movement ? unit->m_movement->m_flags : 0;
    const bool swims = (flags & (MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING)) != 0;
    CM2Silly::Params params;
    params.place = unit->GetPosition();
    params.dt = s_elapsed;
    params.wobble = (mode & 1) != 0;
    params.flail = (mode & 2) != 0;
    params.still = swims || unit->IsDeadOrGhost() || unit->GetClientStandState();
    params.air = (flags & (MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR)) != 0;
    params.fight = unit->IsInCombat() != 0;
    params.cast = unit->m_castingSpellId || unit->m_channelSpellId;
    params.rides = rides;
    params.carried = (flags & MOVEMENTFLAG_ONTRANSPORT) != 0 || unit->m_vehiclePassenger;
    model->m_silly->Prepare(params);
    s_active += mode ? 1 : 0;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only. MadosQASilly(unit): nil without it, else: has it arms and legs, how far the top is from where it
// belongs (body heights), how much it runs (0 to 1), its way of running, swings, blows taken, the mount has it too, units
// with it last frame.
int32_t Script_QaSilly(lua_State* L) {
    const char* token = lua_tolstring(L, 1, nullptr);
    WOWGUID guid;
    CGUnit_C* unit = token && Script_GetGUIDFromToken(token, guid, false) ? Unit(guid) : nullptr;

    if (!unit || !unit->m_worldModel || !unit->m_worldModel->m_silly) {
        lua_pushnil(L);
        return 1;
    }

    const CM2Silly& silly = *unit->m_worldModel->m_silly;
    lua_pushnumber(L, silly.Body());
    lua_pushnumber(L, silly.Lean());
    lua_pushnumber(L, silly.Run());
    lua_pushnumber(L, silly.Way());
    lua_pushnumber(L, silly.Swings());
    lua_pushnumber(L, silly.Shoves());
    lua_pushnumber(L, unit->m_mountModel && unit->m_mountModel->m_silly);
    lua_pushnumber(L, s_activeBefore);
    return 8;
}
#endif

}

void UnitSilly::RegisterCVars() {
    if (!s_sillyMovement) {
        s_sillyMovement = CVar::Register("sillyMovement", "Claude SILLY: everybody moves like a clown: 0 = off, 1 = bodies of jelly, 2 = silly running and fighting, 3 = both", 1, "0", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }
}

void UnitSilly::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQASilly", &Script_QaSilly);
#endif
}

void UnitSilly::PreAnimate(CGUnit_C* unit) {
    CM2Model* model = unit->m_worldModel;
    CM2Model* mount = unit->m_mountModel;
    uint32_t mode = Mode();

    if (!mode && !(model && model->m_silly) && !(mount && mount->m_silly)) {
        return;
    }

    NewFrame();

    const C3Vector at = unit->GetPosition();
    const C3Vector* camera = World::GetCamPos();
    float distance = 0.0f;

    if (camera && unit->m_obj->m_guid != ClntObjMgrGetActivePlayer()) {
        const float dx = at.x - camera->x, dy = at.y - camera->y, dz = at.z - camera->z;
        distance = sqrtf(dx * dx + dy * dy + dz * dz);
    }

    if (distance < kReach * kKeep) {
        s_crowd.push_back(distance);
    }

    if (distance > (model && model->m_silly ? s_cutoff * kKeep : s_cutoff)) {
        mode = 0;
    }

    Clown(model, unit, mode, mount != nullptr);

    if (mount) {
        Clown(mount, unit, mode, false);
    }

    for (size_t i = 0; i < s_events.size();) {
        if (s_events[i].unit != unit->m_obj->m_guid) {
            i++;
            continue;
        }

        if (mode && model && model->m_silly) {
            if (s_events[i].swing) {
                model->m_silly->Swing(model->m_scene->m_time);
            } else {
                model->m_silly->Shove(s_events[i].shove);
            }
        }

        s_events.erase(s_events.begin() + i);
    }
}

void UnitSilly::OnSwing(const WOWGUID& attacker) {
    if (Mode() & 2) {
        s_events.push_back({attacker, FrameTime::s_curTimeMs, true, C3Vector(0.0f, 0.0f, 0.0f)});
    }
}

void UnitSilly::OnRound(CGUnit_C* victim, const ATTACKROUNDINFO& info) {
    if ((Mode() & 1) && info.m_damage > 0) {
        Shove(victim->m_obj->m_guid, info.m_attacker, (info.m_hitInfo & 0x200) != 0);
    }
}

void UnitSilly::OnSpellGo(const WOWGUID& caster, const SpellRec& spell) {
    if (!(spell.m_attributes & kPassive)) {
        OnSwing(caster);
    }
}

void UnitSilly::OnSpellDamage(const WOWGUID& victim, const WOWGUID& attacker, uint32_t damage, bool crit, bool periodic) {
    if ((Mode() & 1) && damage && !periodic) {
        Shove(victim, attacker, crit);
    }
}
