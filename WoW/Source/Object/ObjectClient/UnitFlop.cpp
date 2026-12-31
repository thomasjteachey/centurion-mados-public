#include "WoW/Source/Object/ObjectClient/UnitFlop.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/MapRec.h"
#include "WoW/Source/Net/Types.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/Movement_C.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/ObjectClient/UnitRagdoll.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/InputControl.h"
#include "WoW/Source/Ui/CGWorldStateInfo.h"
#include "WoW/Source/Ui/GameUI.h"
#include "WoW/Source/WorldClient/World.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

namespace {

constexpr int32_t kWorldState = 45125;      // 1 = the realm has it
constexpr uint32_t kAsk = 0xF1;             // CMSG_STAND_STATE_CHANGE with this asks for it
constexpr uint32_t kSleep = 3;              // the stand state of somebody down
constexpr uint8_t kMark = 0xF0;             // and the high half of the byte beside it

constexpr uint32_t kAnswerMs = 3000;        // an answer later than this belongs to something else
constexpr uint32_t kCollapseMs = 350;       // somebody who stood still falls over before they roll
constexpr uint32_t kQueuedMs = 250;         // a launch is under way at the latest after this

constexpr float kReach = 1.2f;              // yd: how far around the ground is looked at
constexpr float kSteep = 0.35f;             // yd down for each yard along: what a body rolls down by itself (19 degrees)
constexpr float kPull = 6.5f;               // yd/s for each yard down a yard along
constexpr float kFastest = 13.0f;           // yd/s
constexpr float kSlowest = 2.0f;            // slower than this it lies still
constexpr float kDeepest = 12.0f;           // yd: further down is just as far

struct Tumble {
    bool down = false;
    bool flying = false;
    bool resting = false;
    uint32_t asked = 0;                     // ms, 0 = not
    uint32_t next = 0;                      // ms: not launched before this
    uint32_t stuck = 0;                     // launches in a row that led nowhere
    C2Vector speed;                         // yd/s: the last launch's, along the ground
    C3Vector from;
} s;

CGPlayer_C* Me() {
    return static_cast<CGPlayer_C*>(ClntObjMgrObjectPtr(ClntObjMgrGetActivePlayer(), TYPEMASK_PLAYER, __FILE__, __LINE__));
}

float Length(const C2Vector& v) {
    return sqrtf(v.x * v.x + v.y * v.y);
}

void Launch(CGPlayer_C* player, const C2Vector& speed, float up) {
    const float along = Length(speed);
    uint32_t now = OsGetAsyncTimeMs();
    uint32_t last;

    if (MovementGetLastUpdateTime(&last) && static_cast<int32_t>(now - last) < 0) {
        now = last;
    }

    s.speed = speed;
    s.from = player->GetPosition();
    s.flying = false;
    s.next = now + kQueuedMs;
    const C2Vector direction = {speed.x / along, speed.y / along};
    player->m_movementData.OnLaunchLocal(now, 0, direction, along, -up);
}

// How steeply and where the ground falls away most around `from`; 0 when it does not.
float Downhill(const C3Vector& from, C2Vector* way) {
    float steepest = 0.0f;

    for (int32_t i = 0; i < 12; i++) {
        const float angle = static_cast<float>(i) * 0.52359878f;
        const C2Vector aside = {cosf(angle), sinf(angle)};
        const C3Vector there(from.x + aside.x * kReach, from.y + aside.y * kReach, from.z);
        const C3Vector eye(from.x, from.y, from.z + 0.9f);
        const C3Vector end(there.x, there.y, there.z + 0.9f);
        C3Vector hit;
        float fraction = 1.0f;

        if (World::Intersect(eye, end, &hit, &fraction, 0x100111, nullptr)) {
            continue;       // a wall: what is lower behind it is out of reach
        }

        float height;
        const float drop = UnitRagdoll::Ground(there, 0.9f, kDeepest, &height) ? from.z - height : kDeepest;

        if (drop / kReach > steepest) {
            steepest = drop / kReach;
            *way = aside;
        }
    }

    return steepest;
}

// On the ground: on it goes, slower than it came, or faster where it is steep. False: it lies still.
bool Roll(CGPlayer_C* player) {
    const C3Vector here = player->GetPosition();

    if (s.speed.x != 0.0f || s.speed.y != 0.0f) {
        const float moved = hypotf(here.x - s.from.x, here.y - s.from.y);
        s.stuck = moved < 0.3f ? s.stuck + 1 : 0;
    }

    if (s.stuck >= 2) {
        return false;
    }

    C2Vector way = {0.0f, 0.0f};
    const float steepness = Downhill(here, &way);
    const float kept = steepness > kSteep ? 0.55f : 0.4f;
    C2Vector speed = {s.speed.x * kept, s.speed.y * kept};

    if (steepness > kSteep) {
        // A little to one side each time: nothing rolls down stairs in a straight line.
        const float turn = (static_cast<float>(rand()) / static_cast<float>(RAND_MAX) - 0.5f) * 0.5f;
        const float pull = std::min(steepness, 1.6f) * kPull;
        speed.x += (way.x * cosf(turn) - way.y * sinf(turn)) * pull;
        speed.y += (way.x * sinf(turn) + way.y * cosf(turn)) * pull;
    }

    const float along = Length(speed);

    if (along < kSlowest) {
        return false;
    }

    if (along > kFastest) {
        speed.x *= kFastest / along;
        speed.y *= kFastest / along;
    }

    Launch(player, speed, std::min(1.0f + 0.2f * along, 3.4f));
    return true;
}

// Why it cannot be now, or nullptr. The realm has the last word (Flop.cpp there).
const char* Refused(CGPlayer_C* player) {
    if (GetWorldState(kWorldState) <= 0) {
        return "realm";
    }

    const CGUnitData* unit = player->m_unit;

    if (unit->m_unitFieldHealth <= 0 || player->IsDeadOrGhost()) {
        return "dead";
    }

    const MapRec* map = g_mapDB.GetRecord(CGGameUI::m_iCurrentMapID);

    if (map && (map->m_instanceType == 3 || map->m_instanceType == 4)) {
        return "match";
    }

    if (unit->m_unitFieldFlags & 0x80000) {
        return "combat";
    }

    if (player->m_mountDisplayId > 0 || player->IsInVehicle() || player->GetTransportGUID() || (unit->m_unitFieldFlags & 0x100000)) {
        return "riding";
    }

    if (player->m_movement->m_flags & (MOVEMENTFLAG_SWIMMING | MOVEMENTFLAG_FLYING)) {
        return "ground";
    }

    if (player->m_castSpellId || unit->m_unitChannelSpell || player->m_obj->m_guid != CGUnit_C::s_activeMover) {
        return "busy";
    }

    return nullptr;
}

// CenturionFlop(): goes limp, or gets up again. Returns why it cannot, or nil.
int32_t Script_Flop(lua_State* L) {
    CGPlayer_C* player = Me();

    if (!player || UnitFlop::GetUp()) {
        return 0;
    }

    if (const char* why = Refused(player)) {
        lua_pushstring(L, why);
        return 1;
    }

    // Nothing happens here before the realm agrees, so the player runs on until then and falls where the realm has them.
    s.asked = std::max(OsGetAsyncTimeMs(), 1u);
    CDataStore msg;
    msg.Put(static_cast<uint32_t>(CMSG_STAND_STATE_CHANGE));
    msg.Put(kAsk);
    msg.Finalize();
    ClientServices::Send2(&msg);
    return 0;
}

// CenturionFlop_IsDown(): whether the player lies there now, and whether they still roll.
int32_t Script_IsDown(lua_State* L) {
    const CGPlayer_C* player = Me();
    const bool down = player && UnitFlop::Down(player);
    lua_pushboolean(L, down);
    lua_pushboolean(L, down && !s.resting);
    return 2;
}

}

bool UnitFlop::Down(const CGUnit_C* unit) {
    if (!(unit->m_obj->m_type & TYPEMASK_PLAYER) || unit->m_unit->m_unitFieldHealth <= 0) {
        return false;
    }

    if (unit->m_obj->m_guid == ClntObjMgrGetActivePlayer()) {
        return s.down && unit->GetClientStandState() == kSleep;
    }

    const uint8_t* bytes = unit->m_unit->m_unitFieldBytes1;
    return bytes[0] == kSleep && (bytes[1] & 0xF0) == kMark;
}

bool UnitFlop::GetUp() {
    CGPlayer_C* player = Me();

    if (!player || !Down(player)) {
        return false;
    }

    player->ChangeStandState(0);
    return true;
}

void UnitFlop::OnStandState(uint32_t standState) {
    const uint32_t now = OsGetAsyncTimeMs();
    const bool answered = s.asked && now - s.asked < kAnswerMs;
    CGPlayer_C* player = Me();

    if (standState != kSleep || !answered || !player) {
        if (standState != kSleep) {
            s.down = false;
        }

        return;
    }

    const CMovement_C& movement = player->m_movementData;
    const bool flying = movement.IsFalling() != 0;
    const bool moving = (movement.m_flags & (MOVEMENTFLAG_FORWARD | MOVEMENTFLAG_BACKWARD | MOVEMENTFLAG_STRAFE_LEFT | MOVEMENTFLAG_STRAFE_RIGHT)) != 0;
    const float along = movement.m_currentSpeed;
    C2Vector speed = movement.m_moveDir2D;
    const float length = Length(speed);

    s = Tumble{};
    s.down = true;
    s.flying = flying;
    s.next = now + kCollapseMs;

    // The keys that are held let go: Down() is true from here on.
    CGInputControl::GetActive()->UpdatePlayer(now, 1);

    if ((moving || flying) && length > 0.01f && along > 0.5f) {
        speed.x *= std::min(along, kFastest) / length;
        speed.y *= std::min(along, kFastest) / length;

        if (flying) {
            s.speed = speed;        // it falls as it fell, and rolls on from there
            s.from = player->GetPosition();
        } else if (Length(speed) >= kSlowest) {
            Launch(player, speed, 2.0f + 0.14f * Length(speed));
        }
    }
}

void UnitFlop::Update() {
    if (!s.down) {
        return;
    }

    CGPlayer_C* player = Me();

    if (!player || !Down(player)) {
        s = Tumble{};
        return;
    }

    if (player->m_movement->m_flags & MOVEMENTFLAG_SWIMMING) {
        GetUp();
        return;
    }

    if (player->m_movementData.IsFalling()) {
        s.flying = true;
        s.resting = false;
        return;
    }

    if (s.resting || (!s.flying && static_cast<int32_t>(OsGetAsyncTimeMs() - s.next) < 0)) {
        return;
    }

    s.flying = false;
    s.resting = !Roll(player);
}

void UnitFlop::RegisterScripts() {
    FrameScript_RegisterFunction("CenturionFlop", &Script_Flop);
    FrameScript_RegisterFunction("CenturionFlop_IsDown", &Script_IsDown);
}
