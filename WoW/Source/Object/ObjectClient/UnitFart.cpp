#include "WoW/Source/Object/ObjectClient/UnitFart.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Model2/M2Gesture.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/Rec/SpellVisualEffectNameRec.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/Effect_C.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/Types.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/WorldClient/FrameTime.h"

// Claude GESTURE: see UnitFart.h.

namespace {

constexpr uint32_t kFart = 39;                  // EmotesText.dbc
constexpr uint32_t kSquat = 395;                // Emotes.dbc, ONESHOT_JUMPEND
constexpr uint32_t kMoving = 0x2E0100F;         // the movement flags the attack code calls moving
constexpr uint32_t kSquatRelease = 250;         // ms
constexpr uint32_t kCloudMs = 4500;             // it is fed this long, and takes another second and a half to thin out
constexpr float kCloudMiddle = 1.07f;           // yd over its model's own place
constexpr float kCloudHips = 1.15f;             // the height of the hips the cloud is made for
constexpr uint32_t kScales = 12;                // an eighth to one and a half of that

struct Waiting {
    WOWGUID guid;
    uint32_t at;                // FrameTime: the cloud is due
    uint32_t anim;              // the animation the pose lies on
    bool posed;
    bool released;
};

std::vector<Waiting> s_waiting;

struct Tally {
    uint32_t clouds, poses, cut;
    C3Vector place;
} s_tally;

CGUnit_C* Unit(const WOWGUID& guid) {
    return guid.m_guid ? static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__)) : nullptr;
}

bool Moves(const CGUnit_C* unit) {
    return unit->m_movement && (unit->m_movement->m_flags & kMoving);
}

// Nothing the pose would get in the way of.
bool Stands(CGUnit_C* unit) {
    const CM2Model* model = unit->m_worldModel;
    return model && (model->m_fFlags & 1) && !model->m_ragdoll && !model->m_lastAnimTime && !unit->m_mountModel && !Moves(unit)
        && !unit->IsDeadOrGhost() && !unit->GetClientStandState() && !unit->IsInCombat() && !unit->m_unit->m_unitChannelSpell;
}

// ------------------------------------------------------------------ the cloud

const SpellVisualEffectNameRec* CloudRecord(float scale) {
    static SpellVisualEffectNameRec s_records[kScales];
    const uint32_t size = static_cast<uint32_t>(std::min(std::max(lroundf(scale * 8.0f), 1l), static_cast<long>(kScales))) - 1;
    SpellVisualEffectNameRec& record = s_records[size];

    if (!record.m_fileName) {
        record.m_id = 0;
        record.m_name = "Fart";
        record.m_fileName = "Spells\\DiseaseCloud.mdx";
        record.m_areaEffectSize = 1.0f;
        record.m_scale = record.m_minAllowedScale = record.m_maxAllowedScale = (size + 1) / 8.0f;
    }

    return &record;
}

// The cloud is fed for as long as the model's first sequence plays; what is in the air by then thins out by itself (the
// engine keeps the model for that).
void CloudDone(CM2Model* model, uint32_t, uint32_t, int32_t interrupted, uint32_t, uint64_t param) {
    CEffect* effect = reinterpret_cast<CEffect*>(static_cast<uintptr_t>(param));

    if (interrupted || !effect || effect->m_model != model) {
        return;
    }

    model->SetEmittersEnabled(0);
    effect->MoveToDestroyList();
}

void CloudLoaded(CM2Model* model, void*) {
    // The sequence is 667 ms long.
    model->SetBoneSequence(0xFFFFFFFF, 0, 0xFFFFFFFF, 0, 667.0f / kCloudMs, 0, 1);
}

void Cloud(CGUnit_C* unit) {
    CM2Model* model = unit->m_worldModel;
    CM2Gesture* gesture = model && !unit->m_mountModel ? model->Gesture() : nullptr;
    C3Vector place;
    float hips;

    if (gesture) {
        const C44Matrix& world = model->m_worldTransform;
        hips = gesture->HipHeight() * sqrtf(world.c0 * world.c0 + world.c1 * world.c1 + world.c2 * world.c2);
        place = gesture->Rear() * world;
    } else {
        const float facing = unit->GetSmoothFacing(), scale = unit->GetTrueScale();
        hips = kCloudHips * scale;
        place = unit->GetPosition();
        place.x -= 0.6f * scale * cosf(facing);
        place.y -= 0.6f * scale * sinf(facing);
        place.z += unit->m_mountModel ? 1.5f * hips : hips;
    }

    const SpellVisualEffectNameRec* record = CloudRecord(hips / kCloudHips);
    s_tally.clouds++;
    s_tally.place = place;
    place.z -= kCloudMiddle * record->m_scale;
    CEffect* effect = new (SMemAlloc(sizeof(CEffect), __FILE__, __LINE__, 0)) CEffect();
    effect->InitAtPosition(0, nullptr, record, 0x20, &CloudDone, &place, kCloudMs, WOWGUID{});

    if (effect->m_model) {
        effect->m_model->SetLoadedCallback(&CloudLoaded, effect);
    }

    effect->m_expireTime = FrameTime::s_curTimeMs + kCloudMs + 4000;     // should its sequence never end
    effect->Release();
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only. MadosQAFart([true]): clouds and poses so far, how many of the poses were cut short, where the last
// cloud was let out, and whether the player is posed right now. With true the player does it first, on this client only.
int32_t Script_QaFart(lua_State* L) {
    if (lua_toboolean(L, 1)) {
        UnitFart::OnTextEmote(ClntObjMgrGetActivePlayer(), kFart);
    }

    const CGUnit_C* player = Unit(ClntObjMgrGetActivePlayer());
    lua_pushnumber(L, s_tally.clouds);
    lua_pushnumber(L, s_tally.poses);
    lua_pushnumber(L, s_tally.cut);
    lua_pushnumber(L, s_tally.place.x);
    lua_pushnumber(L, s_tally.place.y);
    lua_pushnumber(L, s_tally.place.z);
    lua_pushboolean(L, player && player->m_worldModel && player->m_worldModel->Gesturing());
    return 7;
}
#endif

}

void UnitFart::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQAFart", &Script_QaFart);
#endif
}

void UnitFart::OnTextEmote(const WOWGUID& guid, uint32_t emote) {
    CGUnit_C* unit = emote == kFart ? Unit(guid) : nullptr;

    if (!unit) {
        return;
    }

    // One at a time.
    for (const Waiting& other : s_waiting) {
        if (other.guid == guid) {
            return;
        }
    }

    const uint32_t now = FrameTime::s_curTimeMs;
    Waiting waiting{ guid, now, 0, false, false };

    if (Stands(unit)) {
        CM2Model* model = unit->m_worldModel;

        if (CM2Gesture* gesture = model->Gesture()) {
            gesture->Start(model->m_scene->m_time);
            waiting.at = now + CM2Gesture::kRelease;
            waiting.anim = unit->GetCurrentTorsoAnimId();
            waiting.posed = true;
            s_tally.poses++;
        } else {
            unit->PlayEmoteAnimation(kSquat);
            waiting.at = now + kSquatRelease;
        }
    }

    s_waiting.push_back(waiting);
}

void UnitFart::Update() {
    for (size_t i = 0; i < s_waiting.size();) {
        Waiting& waiting = s_waiting[i];
        CGUnit_C* unit = Unit(waiting.guid);

        if (!unit) {
            s_waiting.erase(s_waiting.begin() + i);
            continue;
        }

        CM2Model* model = unit->m_worldModel;
        bool posed = waiting.posed && model && model->Gesturing();

        if (posed) {
            const uint32_t anim = unit->GetCurrentTorsoAnimId();

            // A step, a blow, a spell, a seat, another emote: the pose makes way for it.
            if (!Stands(unit) || (anim != waiting.anim && anim != ANIM_STAND)) {
                model->Gesture()->Stop(model->m_scene->m_time);
                posed = false;
                s_tally.cut++;
            }
        }

        // Cut short before its time, or its model was changed: the cloud comes there and then.
        if (!waiting.released && (static_cast<int32_t>(FrameTime::s_curTimeMs - waiting.at) >= 0 || (waiting.posed && !posed))) {
            waiting.released = true;
            Cloud(unit);
        }

        if (waiting.released && !posed) {
            s_waiting.erase(s_waiting.begin() + i);
        } else {
            i++;
        }
    }
}
