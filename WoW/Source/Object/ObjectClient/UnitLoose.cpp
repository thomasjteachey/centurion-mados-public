#include "WoW/Source/Object/ObjectClient/UnitLoose.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2LooseItem.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Ragdoll.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Storm/H/storm.h"
#include "WoW/Common/ComponentCore/Types.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/SpellRadiusRec.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/Magic/MagicClient/PendingSpellCastData.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/UnitRagdoll.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/World.h"

// Claude LOOSE: see UnitLoose.h.

namespace {

// On the move at once at full physics (UnitRagdoll::Share). What would be more stays in the hand, or where it lies.
constexpr uint32_t kMaxActive = 16;         // items
constexpr uint32_t kMaxBodies = 10;         // bodies: UnitRagdoll's own limit
constexpr float kSlipSpeed = 0.5f;          // yd/s along with a toppling body, however hard the blow was
constexpr float kShoveSpeed = 6.5f;         // yd/s at the middle of an explosion, half of it at its edge
constexpr float kMinRadius = 2.0f;          // yd
constexpr float kMaxRadius = 15.0f;
constexpr uint32_t kTickMs = 2600;          // the same triggered spell from the same source again so soon: a rain, a totem
constexpr size_t kMaxLandings = 32;
constexpr int32_t kStaleMs = 250;           // an explosion nobody lay near in time is over
constexpr float kFreshAge = 0.3f;           // s: what is just falling has the push of the blow that felled it

struct Landing {
    C3Vector center;
    float radius;
    uint32_t time;
};

struct Cast {
    WOWGUID source;
    int32_t spell;
    uint32_t time;
};

std::vector<Landing> s_landings;            // explosions on their way
std::vector<Landing> s_now;                 // those of this frame
std::vector<Cast> s_casts;                  // the triggered ones of the last moment
uint32_t s_frame = 0;

float Random(float low, float high) {
    static uint32_t s_seed = 2654435761u;
    s_seed = s_seed * 1664525u + 1013904223u;
    return low + (high - low) * static_cast<float>(s_seed >> 8) / 16777216.0f;
}

C3Vector RandomSpin(float speed) {
    // More about level axes than about the upright one: it turns over.
    return C3Vector(Random(-1.0f, 1.0f), Random(-1.0f, 1.0f), Random(-0.6f, 0.6f)) * speed;
}

// In a hand or on the shield arm, and an item: spell effects hang there too, and arrows on the string.
bool Held(const CM2Model* item) {
    if (item->m_attachmentId != ATTACH_SHIELD && item->m_attachmentId != ATTACH_HANDRIGHT && item->m_attachmentId != ATTACH_HANDLEFT) {
        return false;
    }

    const char* name = item->m_shared ? item->m_shared->m_fileName : nullptr;
    return name && (SStrStrI(name, "ObjectComponents\\Weapon\\") || SStrStrI(name, "ObjectComponents\\Shield\\"));
}

bool Wall(const C3Vector& from, const C3Vector& to) {
    C3Vector hit;
    float fraction = 1.0f;
    return World::Intersect(from, to, &hit, &fraction, 0x100111, nullptr) != 0;
}

// Moves the explosions whose time has come over to s_now, once a frame.
void Land() {
    const uint32_t now = FrameTime::s_curTimeMs;

    if (now == s_frame) {
        return;
    }

    s_frame = now;
    s_now.clear();

    for (size_t i = s_landings.size(); i-- > 0;) {
        const int32_t past = static_cast<int32_t>(now - s_landings[i].time);

        if (past >= 0) {
            if (past <= kStaleMs) {
                s_now.push_back(s_landings[i]);
            }

            s_landings[i] = s_landings.back();
            s_landings.pop_back();
        }
    }
}

// How hard this explosion is at `at`: yd/s, 0 out of its reach.
float Strength(const Landing& landing, const C3Vector& at) {
    const C3Vector off = at - landing.center;
    const float distance = sqrtf(off.x * off.x + off.y * off.y + off.z * off.z);
    return distance < landing.radius ? kShoveSpeed * (1.0f - 0.5f * distance / landing.radius) : 0.0f;
}

bool IsArea(int32_t target) {
    // Everybody, or every enemy, around the source (7, 15) or around the spot it was cast at (8, 16).
    return target == 7 || target == 8 || target == 15 || target == 16;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
CGUnit_C* UnitFromLua(lua_State* L) {
    const char* token = lua_tolstring(L, 1, nullptr);
    WOWGUID guid;

    if (token && token[0] == '0' && token[1] == 'x') {
        guid.m_guid = strtoull(token, nullptr, 16);
    } else if (!token || !Script_GetGUIDFromToken(token, guid, false)) {
        return nullptr;
    }

    return static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__));
}

// MadosQALoose(unit or "0x..." GUID): for each item in a hand or dropped from it: its attachment, model file, whether
// it lies loose, asleep, its age, how far it is from the unit, how high its lowest point is over the ground, and its x, y, z.
int32_t Script_QaLoose(lua_State* L) {
    const CGUnit_C* unit = UnitFromLua(L);
    int32_t count = 0;

    if (!unit || !unit->m_worldModel) {
        return 0;
    }

    for (const CM2Model* item = unit->m_worldModel->m_attachList; item && count < 40; item = item->m_attachNext) {
        const char* name = item->m_shared ? item->m_shared->m_fileName : "";

        if (!SStrStrI(name, "ObjectComponents\\")) {
            continue;
        }

        const char* file = strrchr(name, '\\');
        float age = 0.0f, away = 0.0f, gap = 0.0f;
        C3Vector at(0.0f, 0.0f, 0.0f);

        if (item->m_loose) {
            item->m_loose->Describe(age, away, gap);
            at = item->m_loose->Center();
        }

        lua_pushnumber(L, item->m_attachmentId);
        lua_pushstring(L, file ? file + 1 : name);
        lua_pushboolean(L, item->m_loose != nullptr);
        lua_pushboolean(L, item->m_loose && item->m_loose->Asleep());
        lua_pushnumber(L, age);
        lua_pushnumber(L, away);
        lua_pushnumber(L, gap);
        lua_pushnumber(L, at.x);
        lua_pushnumber(L, at.y);
        lua_pushnumber(L, at.z);
        count += 10;
    }

    return count;
}

// MadosQALooseGround(unit or "0x..." GUID): the unit's height and the ground 1 yd and 0.35 yd above it down; then for each
// dropped item its attachment, the floor it goes by, its own lowest and highest point, the lowest and highest ground found
// under it, and its lowest and highest point as it is drawn.
int32_t Script_QaLooseGround(lua_State* L) {
    const CGUnit_C* unit = UnitFromLua(L);

    if (!unit || !unit->m_worldModel) {
        return 0;
    }

    const C3Vector at = unit->GetPosition();
    lua_pushnumber(L, at.z);

    for (float up : {1.0f, 0.35f}) {
        float height = 0.0f;
        UnitRagdoll::Ground(at, up, 14.0f, &height);
        lua_pushnumber(L, height);
    }

    int32_t count = 3;

    for (const CM2Model* item = unit->m_worldModel->m_attachList; item && count < 40; item = item->m_attachNext) {
        if (!item->m_loose || !item->m_boneMatrices || !item->m_scene) {
            continue;
        }

        float floor, low, high, groundLow, groundHigh;
        item->m_loose->DescribeGround(floor, low, high, groundLow, groundHigh);
        const C44Matrix drawn = item->m_boneMatrices[0] * item->m_scene->m_viewInv;
        const M2Data* data = item->m_shared->m_data;
        float drawnLow = 1.0e9f, drawnHigh = -1.0e9f;

        for (uint32_t i = 0; i < data->m_vertices.m_count; i++) {
            const float z = (data->m_vertices[i].m_position * drawn).z;
            drawnLow = std::min(drawnLow, z);
            drawnHigh = std::max(drawnHigh, z);
        }

        lua_pushnumber(L, item->m_attachmentId);

        for (float value : {floor, low, high, groundLow, groundHigh, drawnLow, drawnHigh}) {
            lua_pushnumber(L, value);
        }

        count += 8;
    }

    return count;
}

// MadosQABodyPlace(unit or "0x..." GUID): the unit's x, y, z, its model's x, y, z, and whether it has a limp body.
int32_t Script_QaBodyPlace(lua_State* L) {
    const CGUnit_C* unit = UnitFromLua(L);

    if (!unit || !unit->m_worldModel) {
        return 0;
    }

    const C3Vector at = unit->GetPosition();
    const C44Matrix& model = unit->m_worldModel->m_worldTransform;

    for (float value : {at.x, at.y, at.z, model.d0, model.d1, model.d2}) {
        lua_pushnumber(L, value);
    }

    lua_pushboolean(L, unit->m_worldModel->m_ragdoll != nullptr);
    return 7;
}

// MadosQARayCost(): microseconds for one look at the ground, on average and at most, 256 of them around the player.
int32_t Script_QaRayCost(lua_State* L) {
    const CGUnit_C* player = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(ClntObjMgrGetActivePlayer(), TYPEMASK_UNIT, __FILE__, __LINE__));

    if (!player) {
        return 0;
    }

    double total = 0.0, most = 0.0;

    for (uint32_t i = 0; i < 256; i++) {
        C3Vector at = player->GetPosition();
        at.x += 0.2f * static_cast<float>(i % 16) - 1.5f;
        at.y += 0.2f * static_cast<float>(i / 16) - 1.5f;
        float height;
        const auto start = std::chrono::steady_clock::now();
        UnitRagdoll::Ground(at, 1.0f, 14.0f, &height);
        const double passed = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
        total += passed;
        most = std::max(most, passed);
    }

    lua_pushnumber(L, total / 256.0);
    lua_pushnumber(L, most);
    return 2;
}

// MadosQAShove(unit or "0x..." GUID, x, y, radius): an explosion x, y yards from the unit, now.
int32_t Script_QaShove(lua_State* L) {
    const CGUnit_C* unit = UnitFromLua(L);

    if (unit) {
        C3Vector center = unit->GetPosition();
        center.x += static_cast<float>(lua_tonumber(L, 2));
        center.y += static_cast<float>(lua_tonumber(L, 3));
        s_landings.push_back(Landing{center, static_cast<float>(lua_tonumber(L, 4)), FrameTime::s_curTimeMs});
    }

    return 0;
}

// MadosQALooseCounts(): items and bodies on the move, explosions on their way, and all loose items there are.
int32_t Script_QaLooseCounts(lua_State* L) {
    lua_pushnumber(L, CM2LooseItem::ActiveCount());
    lua_pushnumber(L, CM2Ragdoll::ActiveCount());
    lua_pushnumber(L, static_cast<double>(s_landings.size()));
    lua_pushnumber(L, CM2LooseItem::Count());
    return 4;
}
#endif

}

void UnitLoose::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQALoose", &Script_QaLoose);
    FrameScript_RegisterFunction("MadosQALooseGround", &Script_QaLooseGround);
    FrameScript_RegisterFunction("MadosQABodyPlace", &Script_QaBodyPlace);
    FrameScript_RegisterFunction("MadosQARayCost", &Script_QaRayCost);
    FrameScript_RegisterFunction("MadosQAShove", &Script_QaShove);
    FrameScript_RegisterFunction("MadosQALooseCounts", &Script_QaLooseCounts);
#endif
}

void UnitLoose::Drop(CGUnit_C* unit, CM2Model* model, const C3Vector& push) {
    if (!model->m_ragdoll || !model->m_scene) {
        return;
    }

    // On a ship or in a vehicle the ground moves away from under it.
    if (unit->m_vehiclePassenger || (unit->m_movement && unit->m_movement->m_transportGuid)) {
        return;
    }

    uint32_t bodies, particles;
    float size, age, away;
    model->m_ragdoll->Describe(bodies, particles, size, age, away);
    const C3Vector anchor(model->m_worldTransform.d0, model->m_worldTransform.d1, model->m_worldTransform.d2);

    for (CM2Model* item = model->m_attachList; item; item = item->m_attachNext) {
        if (item->m_loose || !Held(item) || !item->IsLoaded(0, 0) || CM2LooseItem::ActiveCount() >= UnitRagdoll::Share(kMaxActive)) {
            continue;
        }

        const C44Matrix hand = model->GetAttachmentWorldTransform(item->m_attachmentId);
        C3Vector out(hand.d0 - anchor.x, hand.d1 - anchor.y, 0.0f);
        const float length = sqrtf(out.x * out.x + out.y * out.y);
        out = length > 0.05f ? out * (1.0f / length) : C3Vector(0.0f, 0.0f, 0.0f);

        // It slips from the hand as the body topples, and falls beside it. All the force it flies off with is the
        // body's own: where the server throws the unit, the item goes along, the wilder the harder that throw is
        // (18.7 yd/s for 20 yards). A body that drops where it stood leaves its weapon lying there too.
        M2LooseItemParams params;
        params.ground = &UnitRagdoll::Ground;
        params.wall = &Wall;
        params.reach = std::clamp(1.0f + 0.9f * size, 1.2f, 6.0f);
        const float topple = sqrtf(push.x * push.x + push.y * push.y);
        params.velocity = C3Vector(push.x, push.y, 0.0f) * (topple > 0.01f ? kSlipSpeed / std::max(topple, kSlipSpeed) : 0.0f) + out * Random(0.1f, 0.3f);
        params.spin = RandomSpin(1.0f);
        params.scatter = (out * Random(0.5f, 1.0f) + C3Vector(0.0f, 0.0f, Random(0.3f, 1.0f))) * 0.09f;
        params.tumble = RandomSpin(0.7f);
        item->SetLoose(CM2LooseItem::Create(item, hand, anchor, params));
    }
}

void UnitLoose::Shove(CM2Model* model) {
    Land();

    if (s_now.empty()) {
        return;
    }

    uint32_t bodies, particles;
    float size, age, away;
    model->m_ragdoll->Describe(bodies, particles, size, age, away);

    if (age < kFreshAge) {
        return;
    }

    for (const Landing& landing : s_now) {
        const C3Vector at(model->m_worldTransform.d0, model->m_worldTransform.d1, model->m_worldTransform.d2);
        const float body = Strength(landing, at);

        if (body > 0.0f && (!model->m_ragdoll->Asleep() || CM2Ragdoll::ActiveCount() < UnitRagdoll::Share(kMaxBodies))) {
            model->m_ragdoll->Shove(landing.center, body);
        }

        for (CM2Model* item = model->m_attachList; item; item = item->m_attachNext) {
            if (!item->m_loose || (item->m_loose->Asleep() && CM2LooseItem::ActiveCount() >= UnitRagdoll::Share(kMaxActive))) {
                continue;
            }

            const C3Vector center = item->m_loose->Center();
            const float speed = Strength(landing, center);

            if (speed > 0.0f) {
                C3Vector out(center.x - landing.center.x, center.y - landing.center.y, 0.0f);
                const float length = sqrtf(out.x * out.x + out.y * out.y);
                out = length > 0.05f ? out * (1.0f / length) : C3Vector(0.0f, 0.0f, 0.0f);
                item->m_loose->Shove(out * (speed * 0.5f) + C3Vector(0.0f, 0.0f, speed * 0.8f), RandomSpin(speed * 1.3f));
            }
        }
    }
}

void UnitLoose::Step(CM2Model* model, float elapsed, const C3Vector& anchor) {
    for (CM2Model* item = model->m_attachList; item; item = item->m_attachNext) {
        if (item->m_loose) {
            item->m_loose->Step(elapsed, anchor);
        }
    }
}

void UnitLoose::Return(CM2Model* model) {
    for (CM2Model* item = model->m_attachList; item; item = item->m_attachNext) {
        item->SetLoose(nullptr);
    }
}

void UnitLoose::Suspend(CM2Model* model) {
    for (CM2Model* item = model->m_attachList; item; item = item->m_attachNext) {
        if (item->m_loose) {
            item->m_loose->Suspend();
        }
    }
}

bool UnitLoose::Suspended(const CM2Model* model) {
    for (const CM2Model* item = model->m_attachList; item; item = item->m_attachNext) {
        if (item->m_loose && item->m_loose->Suspended()) {
            return true;
        }
    }

    return false;
}

bool UnitLoose::Dropped(const CGUnit_C* unit) {
    if (!unit->m_worldModel || !unit->m_worldModel->m_ragdoll || !unit->m_unit || unit->m_unit->m_unitFieldHealth > 0) {
        return false;
    }

    for (const CM2Model* item = unit->m_worldModel->m_attachList; item; item = item->m_attachNext) {
        if (item->m_loose) {
            return true;
        }
    }

    return false;
}

void UnitLoose::OnSpellGo(const SpellRec* spell, const PendingSpellCastData& data, const WOWGUID& source, uint32_t delay) {
    // An explosion: damage (2) or a knock-back (98, 144) to everybody within some yards.
    float radius = 0.0f;
    bool atSource = false;

    for (uint32_t i = 0; i < 3; i++) {
        const int32_t effect = spell->m_effect[i];
        const int32_t a = spell->m_implicitTargetA[i];
        const int32_t b = spell->m_implicitTargetB[i];

        if ((effect != 2 && effect != 98 && effect != 144) || (!IsArea(a) && !IsArea(b))) {
            continue;
        }

        const SpellRadiusRec* rec = g_spellRadiusDB.GetRecord(spell->m_effectRadiusIndex[i]);

        if (rec && rec->m_radius > radius) {
            radius = rec->m_radius;
            atSource = a == 7 || a == 15 || b == 7 || b == 15;
        }
    }

    if (radius < kMinRadius || delay > 10000) {
        return;
    }

    const uint32_t now = FrameTime::s_curTimeMs;

    // Without a body in view nobody takes them away (Land).
    for (size_t i = s_landings.size(); i-- > 0;) {
        if (static_cast<int32_t>(now - s_landings[i].time) > kStaleMs) {
            s_landings[i] = s_landings.back();
            s_landings.pop_back();
        }
    }

    if (s_landings.size() >= kMaxLandings) {
        return;
    }

    if (data.m_castFlags & 0x1) {
        // Blizzard, Rain of Fire, Magma Totem: a spell cast by another one, every second or two. The first one shoves, or the dead would
        // hop for as long as it rains.
        bool tick = false;

        for (size_t i = s_casts.size(); i-- > 0;) {
            if (now - s_casts[i].time > kTickMs) {
                s_casts[i] = s_casts.back();
                s_casts.pop_back();
            } else if (s_casts[i].source == source && s_casts[i].spell == spell->m_id) {
                s_casts[i].time = now;
                tick = true;
            }
        }

        if (tick) {
            return;
        }

        s_casts.push_back(Cast{source, spell->m_id, now});
    }

    Landing landing{C3Vector(0.0f, 0.0f, 0.0f), std::min(radius, kMaxRadius), now + delay};

    if (!atSource && (data.m_targetFlags & 0x40)) {
        landing.center = data.GetDestLocation();
    } else {
        const CGObject_C* object = ClntObjMgrObjectPtr(atSource || !data.m_objectTarget.m_guid ? source : data.m_objectTarget, TYPEMASK_OBJECT, __FILE__, __LINE__);

        if (!object) {
            return;
        }

        landing.center = object->GetPosition();
    }

    s_landings.push_back(landing);
}
