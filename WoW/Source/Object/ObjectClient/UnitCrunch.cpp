#include "WoW/Source/Object/ObjectClient/UnitCrunch.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Services/ParticleSystem2.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/CreatureDisplayInfoExtraRec.h"
#include "WoW/Source/DB/Rec/ItemDisplayInfoRec.h"
#include "WoW/Source/DB/Rec/ItemRec.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/DB/Rec/SpellVisualEffectNameRec.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/Effect_C.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/ObjectClient/UnitCombat_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Player.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Camera.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/World.h"

// Claude CRUNCH: see UnitCrunch.h.

namespace {

constexpr uint32_t kMoving = 0x2E0100F;         // the movement flags the attack code calls moving
constexpr uint32_t kMeleeAbility = 2;           // SpellRec::m_defenseType

// The freeze, ms.
constexpr float kHoldLeast = 15.0f, kHoldMost = 100.0f;
constexpr float kCatchUp = 2.5f;                // times as long as the hold
constexpr uint32_t kFlinch = 45;                // the victim's reaction gets going before it is held

// The kick. Yards at full strength for the biggest hit: about 0.6 of it is what the camera really moves.
constexpr float kKick = 0.42f;
constexpr float kKickFrom = 0.04f, kKickFull = 0.30f;       // the hit as a part of the victim's full health
constexpr float kKickLeastHealth = 0.5f;                    // a victim counts as having at least this part of the player's own
constexpr float kKickHertz = 5.0f, kKickDamping = 12.0f, kKickSeconds = 0.35f;
constexpr uint32_t kKickApart = 500;                        // ms from one kick's start to the next: they never add up

// The sparks: the forge in Dalaran.
constexpr float kSparkReach = 40.0f;            // yd from the camera
constexpr uint32_t kSparkCrowd = 8;             // other people's at once: this many in...
constexpr uint32_t kSparkCrowdMs = 600;

struct Blow {
    WOWGUID attacker;
    WOWGUID victim;
    uint32_t damage;
    bool melee;
    bool crit;
    bool offhand;
    bool parried;
    bool blocked;
};

struct Waiting {
    Blow blow;
    uint32_t until;             // the animation should have landed by now
};

CVar* s_crunch;
std::vector<Waiting> s_waiting;
uint32_t s_lastKick;
uint32_t s_crowdSparks[kSparkCrowd];
uint32_t s_crowdSpark;

struct Tally {
    uint32_t rounds, contacts, holds, kicks, sparks;
    uint32_t holdMs, contactAt;
    float kick, part;
    float sparksOff;            // yd, see Script_QaCrunch
    uint32_t sparksThrown;
    char spark;                 // P(arry), S(hield), A(rmor)
} s_tally;

float Strength() {
    const float value = s_crunch ? s_crunch->m_floatValue : 0.0f;
    return value > 0.0f ? std::min(value, 1.0f) : 0.0f;       // not a number: off
}

CGUnit_C* Unit(const WOWGUID& guid) {
    return guid.m_guid ? static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__)) : nullptr;
}

// ------------------------------------------------------------------ the freeze

// A unit that moves is held as well. Its upper body, where the swing or the flinch is: the legs run on, or they would
// slide over the ground. All of it when nothing up there moves for itself: an animal, which has only its head to spare,
// and a creature that never flinches.
bool HoldsLegs(const CGUnit_C* unit, bool flinches) {
    return !unit->m_movement || !(unit->m_movement->m_flags & kMoving) || unit->m_torsoKeyBone != 4 || (flinches && unit->DoNotPlayWoundAnim());
}

void Hold(CGUnit_C* unit, float strength, uint32_t delay) {
    CM2Model* model = unit ? unit->m_worldModel : nullptr;

    // m_lastAnimTime: a pose that stands still already (stunned in ice): its sequences are moved along with the clock.
    if (!model || !(model->m_fFlags & 1) || model->m_ragdoll || !model->m_scene || model->m_lastAnimTime) {
        return;
    }

    const uint32_t now = model->m_scene->m_time;

    // One at a time: a pose that has not caught up yet is left to.
    if (model->m_poseHold.Busy(now)) {
        return;
    }

    const float hold = kHoldLeast + (kHoldMost - kHoldLeast) * strength;
    model->m_poseHold.m_start = now + delay;
    model->m_poseHold.m_hold = static_cast<uint16_t>(hold);
    model->m_poseHold.m_catchUp = static_cast<uint16_t>(hold * kCatchUp);
    model->m_poseHold.m_root = HoldsLegs(unit, delay != 0);
    s_tally.holds++;
    s_tally.holdMs = static_cast<uint32_t>(hold);
}

// ------------------------------------------------------------------ the kick

// One direction of it. A shake starts at rest and swings to the positive side first: half a period on, to the other.
void Shake(CGCamera* camera, int32_t direction, float amount) {
    if (fabsf(amount) < 0.002f) {
        return;
    }

    const float skip = amount < 0.0f ? 0.5f / kKickHertz : 0.0f;
    camera->AddShake(camera->m_position, 1, direction, fabsf(amount) * expf(skip * kKickDamping), kKickHertz, kKickSeconds + skip, skip, kKickDamping);
}

void Kick(const Blow& blow, CGUnit_C* attacker, CGUnit_C* victim, float strength) {
    const WOWGUID self = ClntObjMgrGetActivePlayer();
    CGCamera* camera = CGWorldFrame::GetActiveCamera();

    if ((blow.attacker != self && blow.victim != self) || !camera || camera->m_targetGUID != self || !victim) {
        return;
    }

    CGUnit_C* player = Unit(self);

    if (!player) {
        return;
    }

    // A training dummy has 1 health and a rabbit not much more: a tap on one is no big hit.
    const float health = std::max({ static_cast<float>(victim->m_unit->m_unitFieldMaxhealth), kKickLeastHealth * player->m_unit->m_unitFieldMaxhealth, 1.0f });
    const float part = static_cast<float>(blow.damage) / health;
    const uint32_t now = FrameTime::s_curTimeMs;

    if (part < kKickFrom || (s_lastKick && now - s_lastKick < kKickApart)) {
        return;
    }

    // Along the blow: a hit dealt pulls the camera after it, one taken shoves it back.
    const float facing = player->GetSmoothFacing();
    float along = blow.attacker == self ? 1.0f : -1.0f;
    float aside = 0.0f;

    if (attacker && attacker != victim) {
        const C3Vector from = attacker->GetPosition();
        const C3Vector to = victim->GetPosition();
        const float dx = to.x - from.x, dy = to.y - from.y;
        const float length = sqrtf(dx * dx + dy * dy);

        if (length > 0.05f) {
            along = (dx * cosf(facing) + dy * sinf(facing)) / length;
            aside = (dy * cosf(facing) - dx * sinf(facing)) / length;
        }
    }

    const float size = std::min((part - kKickFrom) / (kKickFull - kKickFrom), 1.0f);
    const float kick = kKick * strength * (0.25f + 0.75f * size);
    Shake(camera, 0, along * kick);
    Shake(camera, 1, aside * kick);
    Shake(camera, 2, -0.45f * kick);
    s_lastKick = now ? now : 1;
    s_tally.kicks++;
    s_tally.kick = kick;
    s_tally.part = part;
}

// ------------------------------------------------------------------ the sparks

SpellVisualEffectNameRec* SparkRecord(uint32_t size) {
    static SpellVisualEffectNameRec s_records[3];

    if (!s_records[0].m_fileName) {
        constexpr float kScales[3] = { 0.13f, 0.18f, 0.24f };

        for (uint32_t i = 0; i < 3; i++) {
            s_records[i].m_id = 0;
            s_records[i].m_name = "Crunch sparks";
            s_records[i].m_areaEffectSize = 1.0f;
            s_records[i].m_scale = s_records[i].m_minAllowedScale = s_records[i].m_maxAllowedScale = kScales[i];
            s_records[i].m_fileName = "Spells\\Dalaran_ForgeArms_SmokeFX.mdx";
        }
    }

    return &s_records[size];
}

// The shower ends with the model's first sequence; what is in the air falls on (the engine keeps the model for that).
void SparksDone(CM2Model* model, uint32_t, uint32_t, int32_t interrupted, uint32_t, uint64_t param) {
    CEffect* effect = reinterpret_cast<CEffect*>(static_cast<uintptr_t>(param));

    if (interrupted || !effect || effect->m_model != model) {
        return;
    }

    if (model->m_shared->m_data->m_particles.m_count > 1) {
        CParticleEmitter2* sparks = model->m_particleEmitters[1];
        const C3Vector off(sparks->m_xform.d0 - effect->m_position.x, sparks->m_xform.d1 - effect->m_position.y,
            sparks->m_xform.d2 - effect->m_position.z);
        s_tally.sparksOff = std::max(s_tally.sparksOff, sqrtf(off.x * off.x + off.y * off.y + off.z * off.z));
        s_tally.sparksThrown = sparks->m_liveList.Count();
    }

    model->SetEmittersEnabled(0);
    effect->MoveToDestroyList();
}

void SparksLoaded(CM2Model* model, void* arg) {
    const CEffect* effect = static_cast<const CEffect*>(arg);

    // Emitter 0 is the forge's smoke.
    if (model->m_shared->m_data->m_particles.m_count > 1) {
        model->m_particleEmitters[0]->m_flags &= ~2u;
    }

    // The forge throws its sparks 15 yards up and from a point that swings about; these start at the blow.
    model->m_emitAtRoot = true;

    // The sequence is 100 ms long, and the shower as long as it plays.
    model->SetBoneSequence(0xFFFFFFFF, 0, 0xFFFFFFFF, 0, 100.0f / std::max<uint32_t>(effect->m_fadeTime, 1), 0, 1);
}

void Shower(const C3Vector& position, uint32_t size, float strength) {
    CEffect* effect = new (SMemAlloc(sizeof(CEffect), __FILE__, __LINE__, 0)) CEffect();
    const uint32_t length = static_cast<uint32_t>((40.0f + 90.0f * strength) * (1.0f + 0.35f * size));
    effect->InitAtPosition(0, nullptr, SparkRecord(size), 0x20, &SparksDone, &position, length, WOWGUID{});

    if (effect->m_model) {
        effect->m_model->SetLoadedCallback(&SparksLoaded, effect);
    }

    effect->m_expireTime = FrameTime::s_curTimeMs + 3000;       // should its sequence never end
    effect->Release();
    s_tally.sparks++;
}

bool Metal(const CGUnitVirtualItem* item) {
    return item && (item->m_material == 1 || item->m_material == 5 || item->m_material == 6);
}

// What is seen: a transmogrified chest counts for what it looks like, and an animal wears nothing.
bool WearsMetal(const CGUnit_C* unit) {
    if (unit->m_unit->m_unitFieldDisplayid != unit->m_unit->m_unitFieldNativedisplayid) {
        return false;
    }

    if (unit->m_obj->m_type & TYPEMASK_PLAYER) {
        const int32_t chest = static_cast<const CGPlayer_C*>(unit)->m_player->m_playerVisibleItems[4].m_itemId;
        const ItemRec* item = chest ? g_itemDB.GetRecord(abs(chest)) : nullptr;     // not the item cache: it asks the server
        return item && item->m_classID == 4 && (item->m_material == 5 || item->m_material == 6);
    }

    // An NPC that is dressed like a player. Most breastplates are in the shirt's place and make no sound of their own, so
    // what tells is the picture on the chest: "Plate_B_01Stormwind_Chest_TU".
    for (const int32_t slot : { 3, 2 }) {
        const int32_t display = unit->m_displayInfoExtra ? unit->m_displayInfoExtra->m_npcitemDisplay[slot] : 0;
        ItemDisplayInfoRec worn;

        if (!display || !g_itemDisplayInfoDB.GetRecord(display, &worn)) {
            continue;
        }

        for (const int32_t part : { 3, 4, 0 }) {        // the upper and lower chest, the upper arm
            const char* picture = worn.m_texture[part];

            if (picture && *picture) {
                return !SStrCmpI(picture, "plate_", 6) || !SStrCmpI(picture, "mail_", 5);
            }
        }
    }

    return false;
}

bool TakeCrowdPlace() {
    const uint32_t now = FrameTime::s_curTimeMs;
    uint32_t& oldest = s_crowdSparks[s_crowdSpark];

    if (oldest && now - oldest < kSparkCrowdMs) {
        return false;
    }

    oldest = now ? now : 1;
    s_crowdSpark = (s_crowdSpark + 1) % kSparkCrowd;
    return true;
}

void Sparks(const Blow& blow, CGUnit_C* attacker, CGUnit_C* victim, float strength) {
    if (!attacker || !victim || !victim->m_worldModel || !victim->m_worldModel->IsLoaded(0, 0) || !(victim->m_worldModel->m_fFlags & 8)) {
        return;
    }

    if (!Metal(attacker->GetAttackingWeapon(blow.offhand, true))) {
        return;
    }

    char kind;
    int32_t attachment;             // on the victim
    uint32_t size;

    if (blow.parried) {
        if (!victim->m_sheatheState || !Metal(victim->GetParryingItem(false))) {
            return;
        }

        kind = 'P';
        attachment = 1;             // the right hand
        size = 2;
    } else if (blow.blocked) {
        if (!Metal(victim->GetVirtualItem(1, false))) {
            return;
        }

        kind = 'S';
        attachment = 0;             // the shield
        size = 2;
    } else if (blow.damage && WearsMetal(victim)) {
        kind = 'A';
        attachment = 15;            // the chest, where blood comes from
        size = blow.crit ? 2 : blow.damage * 10 >= victim->m_unit->m_unitFieldMaxhealth ? 1 : 0;
    } else {
        return;
    }

    const C3Vector at = victim->GetPosition();
    const C3Vector from = attacker->GetPosition();
    const C3Vector* camera = World::GetCamPos();

    if (camera) {
        const float x = at.x - camera->x, y = at.y - camera->y, z = at.z - camera->z;

        if (x * x + y * y + z * z > kSparkReach * kSparkReach) {
            return;
        }
    }

    const WOWGUID self = ClntObjMgrGetActivePlayer();

    if (blow.attacker != self && blow.victim != self && !TakeCrowdPlace()) {
        return;
    }

    const float dx = from.x - at.x, dy = from.y - at.y;
    const float length = sqrtf(dx * dx + dy * dy);
    const float facing = victim->GetSmoothFacing();

    if (kind == 'A' && dx * cosf(facing) + dy * sinf(facing) < 0.0f) {
        attachment = 16;            // the back
    }

    const float scale = victim->GetTrueScale();
    C3Vector place = victim->m_worldModel->HasAttachment(attachment)
        ? victim->m_worldModel->GetAttachmentPosition(attachment) : C3Vector(at.x, at.y, at.z + 1.2f * scale);

    if (length > 0.05f) {
        // A little towards the weapon, clear of the armor.
        const float out = std::min(kind == 'P' ? 0.35f * scale : 0.15f * scale, 0.5f * length);
        place.x += dx / length * out;
        place.y += dy / length * out;
    }

    Shower(place, size, strength);
    s_tally.spark = kind;
}

// ------------------------------------------------------------------

void Land(const Blow& blow) {
    const float strength = Strength();

    if (strength == 0.0f) {
        return;
    }

    CGUnit_C* attacker = Unit(blow.attacker);
    CGUnit_C* victim = Unit(blow.victim);

    if (blow.melee && blow.crit && blow.damage && attacker != victim) {
        Hold(attacker, strength, 0);

        if (victim && static_cast<int32_t>(victim->m_unit->m_unitFieldHealth) > 0) {
            Hold(victim, strength, kFlinch);
        }
    }

    if (blow.damage) {
        Kick(blow, attacker, victim, strength);
    }

    if (blow.melee) {
        Sparks(blow, attacker, victim, strength);
    }
}

// "$CAH" or one of "$AH0".."$AH3": an attack animation lands.
bool IsContact(uint32_t eventId) {
    return eventId == 0x48414324 || (eventId & 0xFCFFFFFF) == 0x30484124;
}

// How long until the attack animation the unit is in lands, in ms; 0 when none is about to.
uint32_t LandsIn(const CGUnit_C* unit) {
    const CM2Model* model = unit ? unit->m_worldModel : nullptr;

    if (!model || !(model->m_fFlags & 1) || !model->m_scene || !model->m_bones) {
        return 0;
    }

    const M2Data* data = model->m_shared->m_data;
    uint32_t soonest = 0;

    for (uint32_t e = 0; e < data->m_events.m_count; e++) {
        const M2Event& event = data->m_events[e];

        if (!IsContact(event.m_eventId) || event.m_enabled.m_loopIndex != 0xFFFF) {
            continue;
        }

        for (uint16_t i = model->m_animListHead; i != 0xFFFF && i < data->m_bones.m_count; i = model->m_bones[i].m_animListNext) {
            const M2ModelBoneSeq& playing = model->m_bones[i].m_sequence;

            if (playing.m_finished || playing.m_speed <= 0.0f || playing.m_sequenceIndex >= event.m_enabled.m_sequenceTimes.m_count) {
                continue;
            }

            const M2Array<uint32_t>& times = event.m_enabled.m_sequenceTimes[playing.m_sequenceIndex];
            const int32_t since = static_cast<int32_t>(model->m_scene->m_time - playing.m_startTime);

            for (uint32_t k = 0; k < times.m_count; k++) {
                const float left = static_cast<float>(times[k]) * playing.m_invSpeed - static_cast<float>(since);

                if (left > 0.0f && left < 1000.0f && (!soonest || left < soonest)) {
                    soonest = static_cast<uint32_t>(left) + 1;
                }
            }
        }
    }

    return soonest;
}

// An ability: now, or when its animation lands.
void LandLater(const Blow& blow) {
    if (Strength() == 0.0f) {
        return;
    }

    const uint32_t left = blow.melee ? LandsIn(Unit(blow.attacker)) : 0;

    if (!left || s_waiting.size() >= 64) {
        Land(blow);
        return;
    }

    s_waiting.push_back(Waiting{blow, FrameTime::s_curTimeMs + left + 60});
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
CGUnit_C* UnitArgument(lua_State* L, int32_t index) {
    const char* token = lua_tolstring(L, index, nullptr);
    WOWGUID guid;
    return token && Script_GetGUIDFromToken(token, guid, false) ? Unit(guid) : nullptr;
}

// Self-test harness only. MadosQACrunch(): the strength, then so far: swings that landed, the moment of the last one (the
// clock of GetTime, ms), attack animations that landed, poses held, the last hold (ms), kicks, the last one (yd) and the
// part of full health that caused it, showers of sparks, the last one's cause (P, S or A), the
// farthest any of them began from its blow (yd) and how many sparks the last one threw.
int32_t Script_QaCrunch(lua_State* L) {
    lua_pushnumber(L, Strength());
    lua_pushnumber(L, s_tally.rounds);
    lua_pushnumber(L, s_tally.contactAt);
    lua_pushnumber(L, s_tally.contacts);
    lua_pushnumber(L, s_tally.holds);
    lua_pushnumber(L, s_tally.holdMs);
    lua_pushnumber(L, s_tally.kicks);
    lua_pushnumber(L, s_tally.kick);
    lua_pushnumber(L, s_tally.part);
    lua_pushnumber(L, s_tally.sparks);
    const char kind[2] = { s_tally.spark ? s_tally.spark : '-', 0 };
    lua_pushstring(L, kind);
    lua_pushnumber(L, s_tally.sparksOff);
    lua_pushnumber(L, s_tally.sparksThrown);
    return 13;
}

// MadosQACrunchPose(unit): how far its pose is behind (ms), the scene's time, and the moment of the root's animation and
// of the torso's that was last drawn.
int32_t Script_QaCrunchPose(lua_State* L) {
    const CGUnit_C* unit = UnitArgument(L, 1);
    const CM2Model* model = unit ? unit->m_worldModel : nullptr;

    if (!model || !(model->m_fFlags & 1)) {
        lua_pushnil(L);
        return 1;
    }

    const M2Data* data = model->m_shared->m_data;
    const uint32_t torso = static_cast<uint32_t>(unit->m_torsoKeyBone);
    const uint16_t bone = torso < data->m_boneIndicesById.m_count ? data->m_boneIndicesById[torso] : 0;
    lua_pushnumber(L, model->m_poseHold.Lag(model->m_scene->m_time));
    lua_pushnumber(L, model->m_scene->m_time);
    lua_pushnumber(L, model->m_bones[0].m_sequence.m_currentTime);
    lua_pushnumber(L, model->m_bones[bone < data->m_bones.m_count ? bone : 0].m_sequence.m_currentTime);
    return 4;
}

// MadosQACrunchRound(attacker, victim, kind, part, crit): plays an attack round that no server sent, the way a real one
// is played: kind "hit", "parry" or "block", the damage as a part of the victim's full health. For pictures.
int32_t Script_QaCrunchRound(lua_State* L) {
    CGUnit_C* attacker = UnitArgument(L, 1);
    CGUnit_C* victim = UnitArgument(L, 2);
    const char* kind = lua_tolstring(L, 3, nullptr);

    if (!attacker || !victim || !kind) {
        return 0;
    }

    ATTACKROUNDINFO info;
    memset(&info, 0, sizeof(info));
    info.m_attacker = attacker->m_obj->m_guid;
    info.m_target = victim->m_obj->m_guid;
    info.m_overkill = -1;
    info.m_victimState = !strcmp(kind, "parry") ? 3 : !strcmp(kind, "block") ? 5 : 1;
    info.m_blocked = info.m_victimState == 5 ? 10 : 0;

    if (info.m_victimState == 1) {
        info.m_damage = static_cast<int32_t>(lua_tonumber(L, 4) * victim->m_unit->m_unitFieldMaxhealth);
        info.m_hitInfo = 0x2 | (lua_toboolean(L, 5) ? 0x200 : 0);
    }

    if (attacker->m_sheatheState != 1) {
        attacker->SetSheatheState(1, 1, 0);
    }

    attacker->ClearAttackRound();
    attacker->m_lastAttackRound = info;
    attacker->PlayAttackerRound(info);
    return 0;
}
#endif

}

void UnitCrunch::RegisterCVars() {
    if (!s_crunch) {
        s_crunch = CVar::Register("crunch", "Claude CRUNCH: how heavy big hits feel (a tiny freeze, a kick of the camera, sparks): 0 = off, 1 = the most", 1, "0.4", nullptr, CATEGORY_COMBAT, false, nullptr, false);
    }
}

void UnitCrunch::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQACrunch", &Script_QaCrunch);
    FrameScript_RegisterFunction("MadosQACrunchPose", &Script_QaCrunchPose);
    FrameScript_RegisterFunction("MadosQACrunchRound", &Script_QaCrunchRound);
#endif
}

void UnitCrunch::OnRound(CGUnit_C* victim, const ATTACKROUNDINFO& info) {
    if (info.m_attacker == ClntObjMgrGetActivePlayer()) {
        s_tally.rounds++;
        s_tally.contactAt = FrameTime::s_curTimeMs;
    }

    Blow blow{};
    blow.attacker = info.m_attacker;
    blow.victim = victim->m_obj->m_guid;
    blow.damage = static_cast<uint32_t>(std::max(info.m_damage, 0));
    blow.melee = true;
    blow.crit = (info.m_hitInfo & 0x200) != 0;
    blow.offhand = (info.m_hitInfo & 0x4) != 0;
    blow.parried = info.m_victimState == 3;
    blow.blocked = info.m_blocked != 0;
    Land(blow);
}

void UnitCrunch::OnSpellDamage(const WOWGUID& victim, const WOWGUID& attacker, uint32_t spellId, uint32_t damage, uint32_t blocked, bool crit, bool periodic) {
    SpellRec spell;

    if (periodic || (!damage && !blocked) || !g_spellDB.GetRecord(spellId, &spell)) {
        return;
    }

    Blow blow{};
    blow.attacker = attacker;
    blow.victim = victim;
    blow.damage = damage;
    blow.melee = spell.m_defenseType == static_cast<int32_t>(kMeleeAbility);
    blow.crit = crit;
    blow.blocked = blocked != 0;
    LandLater(blow);
}

void UnitCrunch::OnSpellMiss(CGUnit_C* victim, const WOWGUID& attacker, uint32_t reason) {
    if (reason != 4 && reason != 5) {
        return;
    }

    Blow blow{};
    blow.attacker = attacker;
    blow.victim = victim->m_obj->m_guid;
    blow.melee = true;
    blow.parried = reason == 4;
    blow.blocked = reason == 5;
    LandLater(blow);
}

void UnitCrunch::OnContact(CGUnit_C* attacker) {
    s_tally.contacts++;

    for (size_t i = 0; i < s_waiting.size();) {
        if (s_waiting[i].blow.attacker == attacker->m_obj->m_guid) {
            const Blow blow = s_waiting[i].blow;
            s_waiting.erase(s_waiting.begin() + i);
            Land(blow);
        } else {
            i++;
        }
    }
}

// Abilities whose animation gave way to another before it landed.
void UnitCrunch::Update() {
    for (size_t i = 0; i < s_waiting.size();) {
        if (static_cast<int32_t>(FrameTime::s_curTimeMs - s_waiting[i].until) >= 0) {
            const Blow blow = s_waiting[i].blow;
            s_waiting.erase(s_waiting.begin() + i);
            Land(blow);
        } else {
            i++;
        }
    }
}

uint32_t UnitCrunch::UntilContact(const CGUnit_C* unit) {
    return LandsIn(unit);
}
