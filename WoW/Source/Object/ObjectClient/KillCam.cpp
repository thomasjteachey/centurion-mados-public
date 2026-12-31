#include "WoW/Source/Object/ObjectClient/KillCam.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Os/TimeManager.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/Magic/MagicClient/Spell_C.h"
#include "WoW/Source/Object/CMovementStatus.h"
#include "WoW/Source/Object/CPlayerMoveEvent.h"
#include "WoW/Source/Object/ObjectClient/Corpse_C.h"
#include "WoW/Source/Object/ObjectClient/Missile_C.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Camera.h"
#include "WoW/Source/UIUtil/InputControl.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/Map.h"
#include "WoW/Source/WorldClient/World.h"

// Claude KILLCAM: see KillCam.h.

namespace {

constexpr uint32_t kBeforeMs = 4000;        // shown before the death
constexpr uint32_t kAfterMs = 1000;         // and after it: the body falls
constexpr uint32_t kWaitMs = kAfterMs + 80; // from the death to the first recorded picture
constexpr uint32_t kLiveMs = 500;           // from the death to the killer's side, live until then
constexpr uint32_t kStepMs = 40;            // between two samples; the poses in between are blended
constexpr uint32_t kKeepMs = kBeforeMs + kWaitMs + 200;
constexpr uint32_t kBlowMs = 1500;          // a blow this long before the death can be the one that killed
constexpr float kReach = 45.0f;             // yd around the player
constexpr float kPlayersFirst = 20.0f;      // yd a player counts as nearer than a creature
constexpr size_t kMaxUnits = 24;
constexpr size_t kMaxBones = 6000;          // per sample, all units together (about 40 MB over the whole time)
constexpr size_t kFloats = 12;              // per bone: the fourth column is always 0, 0, 0, 1

// Waiting: just dead, still the player's own view. Live: from the killer's side already, but what happens now, while the last
// second of the picture is taken. Playing: the picture.
enum class State { Idle, Waiting, Live, Playing, Done };

struct Body {
    const CM2Shared* shared = nullptr;      // the mesh the pose belongs to
    uint32_t first = 0;                     // into Sample::bones, in bones
    uint32_t count = 0;                     // 0: no pose, the place alone
};

struct UnitSample {
    WOWGUID guid;
    C44Matrix root;                         // the model that stands on the ground: the mount's, or the unit's own
    Body body;
    Body mount;
    float alpha;
    float height;
};

struct MissileSample {
    uint64_t key;
    uint32_t name;                          // into s_names
    C44Matrix root;
    float alpha;
};

struct Sample {
    uint32_t time = 0;
    C44Matrix viewInv;                      // the poses are kept as the renderer left them: seen from that camera
    std::vector<UnitSample> units;
    std::vector<MissileSample> missiles;
    std::vector<float> bones;
};

struct KitEvent {
    uint32_t time;
    WOWGUID guid;
    int32_t spellId;
    const SpellVisualKitRec* kit;
    uint32_t type;
    bool placed;
    C3Vector position;
    WOWGUID transport;
    uint32_t harmful;
    WOWGUID someGuid;
    uint32_t fadeTime;
};

struct Posed {
    WOWGUID guid;
    C44Matrix root;
    float alpha;
    float height;
    const CM2Shared* bodyShared;
    const CM2Shared* mountShared;
    std::vector<C44Matrix> body;            // bind pose -> world
    std::vector<C44Matrix> mount;
    bool here;                              // in this frame's picture
};

struct Shot {                               // a missile of the picture
    uint64_t key;
    CM2Model* model;
    CMapEntity* entity;
    bool here;
};

struct Blow {
    WOWGUID attacker;
    bool killing;
    uint32_t time;
};

// The way of a released spirit to the graveyard. The realm hears at once that it is there (or the next resurrection
// there would go without it); this client goes when the picture is over, with one loading screen instead of one in the
// middle of the picture, and the land and the light around the picture stay until then.
struct Journey {
    bool held = false;                      // the realm has the player there already
    bool leaving = false;                   // on the way now: the next movement update goes there
    uint32_t since = 0;                     // when that began
    C3Vector position = C3Vector(0.0f, 0.0f, 0.0f);
    float facing = 0.0f;
    float pitch = 0.0f;
    uint32_t flags = 0;
    uint16_t extraFlags = 0;
};

CVar* s_killCam;
State s_state = State::Idle;
Journey s_journey;
bool s_asked;                               // the player pressed Release Spirit for this death
bool s_sentAway;                            // the realm's answer is here
std::vector<WOWGUID> s_locked;              // who the realm may take away, but not before the picture is over
bool s_lookKept;                            // the player's own unit still looks as it did in life
bool s_lookForced;
std::deque<KitEvent> s_lookKits;            // what it would wear by now
int32_t s_map = -1;

std::vector<Sample> s_ring;                 // a circle: its vectors keep their memory
size_t s_first = 0;
size_t s_count = 0;
std::vector<std::string> s_names;           // model files of missiles
std::deque<KitEvent> s_kits;
std::vector<Blow> s_blows;

uint32_t s_death;                           // when the player died
uint32_t s_start;                           // when the picture began
size_t s_nextKit;
bool s_replaying;
WOWGUID s_killer;
char s_killerName[160];
std::deque<Posed> s_posed;                  // a deque: models point into its elements
std::vector<Shot> s_shots;
uint32_t s_epoch;                           // never 0 once a picture was shown

C3Vector s_camPosition;                     // the real camera's, put back before it moves on
C33Matrix s_camFacing;
bool s_camTaken;
C3Vector s_aim;                             // killer -> victim, level, softened
bool s_aimed;
C3Vector s_killerAt, s_victimAt;
float s_killerHeight, s_victimHeight;

#ifdef MADOS_DEV_CLIENT_AUTOMATION
const char* s_why = "";                     // self-test harness: why the last one ended or never began
uint32_t s_sampleUs, s_sampleMax;
#endif

void Why(const char* text) {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    s_why = text;
#else
    (void)text;
#endif
}

bool Enabled() {
    return s_killCam && s_killCam->m_intValue != 0;
}

bool Showing() {
    return s_state == State::Waiting || s_state == State::Live || s_state == State::Playing;
}

bool Spirit(const CGPlayer_C* player) {
    return (player->m_player->m_playerFlags & 0x10) != 0;
}

bool Released(const CGPlayer_C* player) {
    return s_sentAway || s_journey.held || (player->m_unit->m_unitFieldHealth > 0 && Spirit(player));
}

// A step, turn or autorun that is still held down.
bool Moving() {
    const CGInputControl* input = CGInputControl::GetActive();
    return input && ((input->m_flags & 0x73F0) || (input->m_flags & 0x3) == 0x3);
}

CGUnit_C* Unit(const WOWGUID& guid) {
    return static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__));
}

Sample& At(size_t index) {
    return s_ring[(s_first + index) % s_ring.size()];
}

void Forget() {
    s_first = 0;
    s_count = 0;
    s_kits.clear();
    s_names.clear();
}

// The memory goes too: off, or another world.
void Free() {
    Forget();
    std::vector<Sample>().swap(s_ring);
    s_blows.clear();
}

void GiveCameraBack() {
    CGCamera* camera = s_camTaken ? CGWorldFrame::GetActiveCamera() : nullptr;
    s_camTaken = false;

    if (camera) {
        camera->m_position = s_camPosition;
        camera->m_facing = s_camFacing;
    }
}

// ------------------------------------------------------------------ taking the poses

struct Near {
    WOWGUID guid;
    float order;
};

struct Looking {
    C3Vector at;
    WOWGUID self;
    std::vector<Near> found;
};

int32_t Look(WOWGUID guid, void* param) {
    Looking* looking = static_cast<Looking*>(param);
    CGUnit_C* unit = Unit(guid);

    if (!unit || !unit->m_worldObject || !unit->m_worldModel || (unit->m_modelFlags & 0x10000)) {
        return 1;
    }

    const C3Vector at = unit->GetPosition();
    const float dx = at.x - looking->at.x, dy = at.y - looking->at.y, dz = at.z - looking->at.z;
    const float distance = sqrtf(dx * dx + dy * dy + dz * dz);

    if (distance <= kReach) {
        const bool player = (unit->m_obj->m_type & TYPEMASK_PLAYER) != 0;
        looking->found.push_back(Near{guid, guid == looking->self ? -100.0f : player ? distance - kPlayersFirst : distance});
    }

    return 1;
}

Body Take(Sample& sample, const CM2Model* model, const CM2Scene* scene) {
    Body body;

    // 0x1000: a model the scene moves without its bones.
    if (!model || !(model->m_fFlags & 1) || !model->m_shared || !model->m_shared->m_data || !model->m_boneMatrices
        || model->m_frameStamp != scene->m_frameStamp || (model->m_fFlags & 0x1000)) {
        return body;
    }

    body.shared = model->m_shared;
    const uint32_t count = model->m_shared->m_data->m_bones.m_count;
    const size_t first = sample.bones.size() / kFloats;

    if (!count || first + count > kMaxBones) {
        return body;
    }

    body.first = static_cast<uint32_t>(first);
    body.count = count;
    sample.bones.resize((first + count) * kFloats);
    float* out = sample.bones.data() + first * kFloats;

    for (uint32_t i = 0; i < count; i++, out += kFloats) {
        const C44Matrix& m = model->m_boneMatrices[i];
        out[0] = m.a0; out[1] = m.a1; out[2] = m.a2;
        out[3] = m.b0; out[4] = m.b1; out[5] = m.b2;
        out[6] = m.c0; out[7] = m.c1; out[8] = m.c2;
        out[9] = m.d0; out[10] = m.d1; out[11] = m.d2;
    }

    return body;
}

uint32_t Name(const char* file) {
    for (size_t i = 0; i < s_names.size(); i++) {
        if (!strcmp(s_names[i].c_str(), file)) {
            return static_cast<uint32_t>(i);
        }
    }

    s_names.emplace_back(file);
    return static_cast<uint32_t>(s_names.size() - 1);
}

void TakeSample(CGPlayer_C* player, uint32_t now) {
    CM2Scene* scene = World::s_m2Scene;

    if (!scene || (s_count && now - At(s_count - 1).time < kStepMs)) {
        return;
    }

    if (s_ring.empty()) {
        s_ring.resize(kKeepMs / kStepMs + 2);
    }

    while (s_count && (s_count == s_ring.size() || now - At(0).time > kKeepMs)) {
        s_first = (s_first + 1) % s_ring.size();
        s_count--;
    }

    while (!s_kits.empty() && now - s_kits.front().time > kKeepMs) {
        s_kits.pop_front();
    }

    Sample& sample = At(s_count);
    sample.time = now;
    sample.viewInv = scene->m_viewInv;
    sample.units.clear();
    sample.missiles.clear();
    sample.bones.clear();

    static Looking looking;
    looking.at = player->GetPosition();
    looking.self = player->m_obj->m_guid;
    looking.found.clear();
    ClntObjMgrEnumVisibleObjects(&Look, &looking);

    if (looking.found.size() > kMaxUnits) {
        std::nth_element(looking.found.begin(), looking.found.begin() + kMaxUnits, looking.found.end(),
            [](const Near& a, const Near& b) { return a.order < b.order; });
        looking.found.resize(kMaxUnits);
    }

    for (const Near& nearby : looking.found) {
        CGUnit_C* unit = Unit(nearby.guid);
        CM2Model* root = unit ? unit->GetObjectModel() : nullptr;

        if (!root || !root->IsLoaded(0, 0) || !unit->m_worldModel->IsLoaded(0, 0)) {
            continue;
        }

        // Whoever was out of the picture, behind the player's back, has no pose of this frame yet.
        if (unit->m_worldModel->m_frameStamp != scene->m_frameStamp || root->m_frameStamp != scene->m_frameStamp) {
            if (!unit->m_vehiclePassenger) {
                unit->Animate(0.0f);
            }

            unit->m_worldModel->Animate();
        }

        UnitSample taken;
        taken.guid = nearby.guid;
        taken.root = root->m_worldTransform;
        taken.alpha = unit->m_alpha * (1.0f / 255.0f);      // without m_alphaScale: that one is the camera's nearness
        taken.height = unit->m_movementData.m_collisionHeight;
        taken.body = Take(sample, unit->m_worldModel, scene);

        if (root != unit->m_worldModel) {
            taken.mount = Take(sample, root, scene);
        }

        sample.units.push_back(taken);
    }

    for (CMissile* missile = CMissile::s_inFlightMissileList; missile; missile = missile->m_next) {
        const CM2Model* model = missile->m_model;

        if (!model || !model->m_shared || model->m_attachParent || !(model->m_fFlags & 0x8000)) {
            continue;
        }

        const uint64_t key = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(missile)) ^ (static_cast<uint64_t>(missile->m_castTime) << 24)
            ^ (static_cast<uint64_t>(missile->m_spellID) << 8) ^ static_cast<uint32_t>(missile->m_missileIndex);
        sample.missiles.push_back(MissileSample{key, Name(model->m_shared->m_fileName), model->m_worldTransform, model->m_fadeAlpha});
    }

    s_count++;
}

// ------------------------------------------------------------------ drawing them again

C44Matrix Unpack(const float* in) {
    C44Matrix m;
    m.a0 = in[0]; m.a1 = in[1]; m.a2 = in[2]; m.a3 = 0.0f;
    m.b0 = in[3]; m.b1 = in[4]; m.b2 = in[5]; m.b3 = 0.0f;
    m.c0 = in[6]; m.c1 = in[7]; m.c2 = in[8]; m.c3 = 0.0f;
    m.d0 = in[9]; m.d1 = in[10]; m.d2 = in[11]; m.d3 = 1.0f;
    return m;
}

C44Matrix Blend(const C44Matrix& a, const C44Matrix& b, float t) {
    C44Matrix m;
    const float* from = &a.a0;
    const float* to = &b.a0;
    float* out = &m.a0;

    for (int32_t i = 0; i < 16; i++) {
        out[i] = from[i] + (to[i] - from[i]) * t;
    }

    return m;
}

void Unfold(const Sample& from, const Body& a, const Sample* to, const Body* b, float t, std::vector<C44Matrix>& out) {
    out.resize(a.count);
    const float* first = from.bones.data() + a.first * kFloats;

    if (!to || !b || b->shared != a.shared || b->count != a.count) {
        for (uint32_t i = 0; i < a.count; i++) {
            out[i] = Unpack(first + i * kFloats) * from.viewInv;
        }

        return;
    }

    const float* second = to->bones.data() + b->first * kFloats;

    for (uint32_t i = 0; i < a.count; i++) {
        out[i] = Blend(Unpack(first + i * kFloats) * from.viewInv, Unpack(second + i * kFloats) * to->viewInv, t);
    }
}

Posed* FindPosed(const WOWGUID& guid) {
    for (Posed& posed : s_posed) {
        if (posed.guid == guid) {
            return &posed;
        }
    }

    return nullptr;
}

const UnitSample* FindUnit(const Sample& sample, const WOWGUID& guid) {
    for (const UnitSample& unit : sample.units) {
        if (unit.guid == guid) {
            return &unit;
        }
    }

    return nullptr;
}

int32_t ShotEnumProc(void*, uint32_t flags, uint64_t, uintptr_t) {
    return flags != 5;      // 5: a mouse ray; nothing to click on
}

void PlaceShots(const Sample& from, const Sample* to, float t) {
    for (Shot& shot : s_shots) {
        shot.here = false;
    }

    for (const MissileSample& missile : from.missiles) {
        C44Matrix place = missile.root;

        if (to) {
            for (const MissileSample& next : to->missiles) {
                if (next.key == missile.key) {
                    place = Blend(missile.root, next.root, t);
                    break;
                }
            }
        }

        Shot* shot = nullptr;

        for (Shot& known : s_shots) {
            if (known.key == missile.key) {
                shot = &known;
                break;
            }
        }

        if (!shot) {
            CM2Model* model = World::s_m2Scene->CreateModel(s_names[missile.name].c_str(), 0);

            if (!model) {
                continue;
            }

            s_shots.push_back(Shot{missile.key, model, nullptr, true});
            shot = &s_shots.back();
        }

        shot->here = true;
        CM2Model* model = shot->model;
        model->m_fFlags |= 0x8000;
        model->m_worldTransform = place;
        model->m_fadeAlpha = missile.alpha;

        if (!shot->entity) {
            shot->entity = CMap::ObjectCreate(model, &ShotEnumProc, nullptr, 0, 0, 6);
        }

        CAaBox box;
        CAaSphere sphere;

        if (model->IsLoaded(0, 0)) {
            box = model->GetBoundingBox();
            sphere = model->GetBoundingSphere();
        } else {
            box = CAaBox(C3Vector(0.0f, 0.0f, 0.0f), C3Vector(0.0f, 0.0f, 0.0f));
            sphere.c = C3Vector(0.0f, 0.0f, 0.0f);
            sphere.r = 0.0f;
        }

        C3Vector zero(0.0f, 0.0f, 0.0f);
        CMap::ObjectUpdate(shot->entity, place, box, sphere, zero, false, 0xFFFFFFFF);
        model->SetAnimating(1);
    }

    for (Shot& shot : s_shots) {
        if (!shot.here) {
            shot.model->m_fadeAlpha = 0.0f;
        }
    }
}

void DropShots() {
    for (Shot& shot : s_shots) {
        shot.model->Release();

        if (shot.entity) {
            World::ObjectDestroy(shot.entity);
        }
    }

    s_shots.clear();
}

void PlayKits(uint32_t time) {
    for (; s_nextKit < s_kits.size() && static_cast<int32_t>(time - s_kits[s_nextKit].time) >= 0; s_nextKit++) {
        KitEvent event = s_kits[s_nextKit];
        CGObject_C* object = ClntObjMgrObjectPtr(event.guid, TYPEMASK_OBJECT, __FILE__, __LINE__);
        SpellRec spell;
        const bool known = event.spellId && g_spellDB.GetRecord(event.spellId, &spell);

        if (!object || (event.spellId && !known)) {
            continue;
        }

        PlaySpellVisuaKitData data(known ? &spell : nullptr, event.kit, event.type);
        data.m_position = event.placed ? &event.position : nullptr;
        data.m_transportGUID = event.transport;
        data.m_harmful = event.harmful;
        data.m_someGUID = event.someGuid;
        data.m_effectFadeTime = event.fadeTime;
        s_replaying = true;
        object->PlaySpellVisualKit(data);
        s_replaying = false;
    }
}

int32_t PutBack(WOWGUID guid, void*) {
    CGUnit_C* unit = Unit(guid);

    if (unit && unit->m_worldObject) {
        unit->UpdateWorldObject(0);
    }

    return 1;
}

void FadeFlying(float alpha) {
    for (CMissile* missile = CMissile::s_inFlightMissileList; missile; missile = missile->m_next) {
        if (missile->m_model && !missile->m_fizzleTime) {
            missile->m_model->m_fadeAlpha = alpha;
        }
    }
}

// Everybody in the picture stays an object of this client until it is over, whatever leaves the realm's view meanwhile:
// after a release that is everybody.
void Lock() {
    const WOWGUID self = ClntObjMgrGetActivePlayer();

    for (size_t i = 0; i < s_count; i++) {
        for (const UnitSample& unit : At(i).units) {
            if (unit.guid != self && std::find(s_locked.begin(), s_locked.end(), unit.guid) == s_locked.end() && Unit(unit.guid)) {
                ClntObjMgrLockObject(unit.guid);
                s_locked.push_back(unit.guid);
            }
        }
    }
}

void Unlock() {
    for (const WOWGUID& guid : s_locked) {
        CGUnit_C* unit = Unit(guid);

        if (unit && unit->IsObjectLocked()) {
            ClntObjMgrUnlockObject(guid, __FILE__, __LINE__);
        }
    }

    s_locked.clear();
}

void GiveLookBack() {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    const std::deque<KitEvent> kits = std::move(s_lookKits);
    const bool forced = s_lookForced;
    s_lookKits.clear();
    s_lookKept = s_lookForced = false;

    if (!player) {
        return;
    }

    player->UpdateDisplayInfo(forced);

    for (const KitEvent& event : kits) {
        SpellRec spell;

        if (!event.spellId || !player->HasAuraBySpellId(event.spellId) || !g_spellDB.GetRecord(event.spellId, &spell)) {
            continue;
        }

        if (!player->m_worldModel || !player->m_worldModel->IsLoaded(0, 0)) {
            player->m_pendingModelAuraSpellId = event.spellId;      // the unit puts it on with its new model
            continue;
        }

        PlaySpellVisuaKitData data(&spell, event.kit, event.type);
        data.m_someGUID = event.someGuid;
        player->PlaySpellVisualKit(data);
    }

    CGWorldFrame::UpdateScreenEffect();
}

void Depart() {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();

    if (!s_journey.held || s_journey.leaving) {
        return;
    }

    if (!player) {
        s_journey = Journey{};
        return;
    }

    s_journey.leaving = true;
    s_journey.since = FrameTime::s_curTimeMs;
    CMovementStatus status;
    status.m_position = s_journey.position;
    status.m_facing = s_journey.facing;
    status.m_pitch = s_journey.pitch;
    status.m_moveFlags = s_journey.flags;
    status.m_moveExtraFlags = s_journey.extraFlags;
    // No answer to the realm this time: it had one.
    player->m_movementData.AddPlayerTeleportEvent(OsGetAsyncTimeMs(), false, 0, status);
}

void Finish(const char* why) {
    if (!Showing()) {
        return;
    }

    if (why) {
        Why(why);
    }

    s_asked = s_sentAway = false;

    if (s_state != State::Playing) {
        s_state = State::Done;
        return;
    }

    s_state = State::Done;          // first: PutBack's units are no longer held
    CM2Model::s_poseEpoch = 0;
    DropShots();
    s_posed.clear();
    FadeFlying(1.0f);
    ClntObjMgrEnumVisibleObjects(&PutBack, nullptr);
    Forget();
}

// Over. With a spirit still to go to the graveyard, the last picture stands until it is there (a frame).
void End(const char* why) {
    if (s_journey.held) {
        if (!s_journey.leaving) {
            Why(why);
            Depart();
        }

        if (s_state == State::Playing && s_journey.held) {
            return;
        }

        why = nullptr;
    }

    Finish(why);
}

const Blow* KillingBlow() {
    const Blow* best = nullptr;

    for (const Blow& blow : s_blows) {
        const int32_t before = static_cast<int32_t>(s_death - blow.time);

        if (before > static_cast<int32_t>(kBlowMs) || before < -500) {
            continue;
        }

        if (!best || blow.killing || !best->killing) {
            best = &blow;
        }
    }

    return best;
}

void NameKiller(CGUnit_C* killer) {
    const char* name = killer->GetUnitName(nullptr, 1);
    snprintf(s_killerName, sizeof(s_killerName), "%s", name ? name : "");

    if (killer->m_obj->m_type & TYPEMASK_PLAYER) {
        return;
    }

    // Somebody's pet or totem: whose.
    WOWGUID owner = killer->m_unit->m_unitFieldCharmedby;

    if (!owner) {
        owner = killer->m_unit->m_unitFieldSummonedby;
    }

    CGUnit_C* master = owner ? Unit(owner) : nullptr;

    if (master && (master->m_obj->m_type & TYPEMASK_PLAYER) && master->GetUnitName(nullptr, 1)) {
        snprintf(s_killerName, sizeof(s_killerName), "%s (%s)", name ? name : "", master->GetUnitName(nullptr, 1));
    }
}

// The killer has to be on record around the death itself, or there is no side to show it from.
bool OnRecord(const WOWGUID& killer) {
    const WOWGUID self = ClntObjMgrGetActivePlayer();

    for (size_t i = 0; i < s_count; i++) {
        const Sample& sample = At(i);
        const int32_t before = static_cast<int32_t>(s_death - sample.time);

        if (before >= 0 && before <= 600 && FindUnit(sample, killer) && FindUnit(sample, self)) {
            return true;
        }
    }

    return false;
}

bool CanPlay() {
    const Blow* blow = KillingBlow();
    return blow && blow->attacker != ClntObjMgrGetActivePlayer() && Unit(blow->attacker) && s_count >= 2 && OnRecord(blow->attacker);
}

// Half a second after the death. No killer yet: it asks again in the next frame, and Begin says why there is none.
void BeginLive() {
    const Blow* blow = KillingBlow();
    CGUnit_C* killer = blow ? Unit(blow->attacker) : nullptr;

    if (!killer || blow->attacker == ClntObjMgrGetActivePlayer() || !OnRecord(blow->attacker)) {
        return;
    }

    s_killer = blow->attacker;
    NameKiller(killer);
    s_aimed = false;
    s_state = State::Live;
}

void Begin(uint32_t now) {
    const Blow* blow = KillingBlow();

    if (!blow) {
        End("nobody's blow");
        return;
    }

    s_killer = blow->attacker;
    CGUnit_C* killer = Unit(s_killer);
    const WOWGUID self = ClntObjMgrGetActivePlayer();

    if (s_killer == self || !killer || s_count < 2) {
        End("the killer is not here");
        return;
    }

    if (!OnRecord(s_killer)) {
        End("the killer was not seen");
        return;
    }

    NameKiller(killer);
    Lock();
    Why("playing");
    s_state = State::Playing;
    s_start = now;
    s_nextKit = 0;
    s_aimed = false;
    s_posed.clear();

    if (++s_epoch == 0) {
        s_epoch = 1;
    }

    // Effects older than the first picture are over.
    const uint32_t from = std::max(s_death - kBeforeMs, At(0).time);

    while (s_nextKit < s_kits.size() && static_cast<int32_t>(s_kits[s_nextKit].time - from) < 0) {
        s_nextKit++;
    }
}

// The moment the picture shows. False: it is over.
bool Moment(uint32_t* time) {
    const uint32_t from = std::max(s_death - kBeforeMs, At(0).time);
    const uint32_t newest = At(s_count - 1).time;
    const uint32_t end = static_cast<int32_t>(newest - (s_death + kAfterMs)) < 0 ? newest : s_death + kAfterMs;
    *time = from + ((s_journey.leaving ? s_journey.since : FrameTime::s_curTimeMs) - s_start);

    if (static_cast<int32_t>(*time - end) < 0) {
        return true;
    }

    *time = end - 1;
    return s_journey.leaving;
}

bool Bracket(uint32_t time, const Sample** from, const Sample** to, float* t) {
    size_t i = 0;

    while (i + 1 < s_count && static_cast<int32_t>(At(i + 1).time - time) <= 0) {
        i++;
    }

    *from = &At(i);
    *to = i + 1 < s_count ? &At(i + 1) : nullptr;
    const uint32_t span = *to ? (*to)->time - (*from)->time : 0;

    // A gap (a loading hitch): hold the picture, do not slide everybody across it.
    if (span > 500) {
        *to = nullptr;
    }

    *t = *to && span ? std::clamp(static_cast<float>(static_cast<int32_t>(time - (*from)->time)) / static_cast<float>(span), 0.0f, 1.0f) : 0.0f;
    return true;
}

void Track(const Sample& from, const Sample* to, float t, const WOWGUID& guid, C3Vector* at, float* height) {
    const UnitSample* a = FindUnit(from, guid);

    if (!a) {
        return;         // out of sight for a moment: the camera stays with where he last was
    }

    const UnitSample* b = to ? FindUnit(*to, guid) : nullptr;
    const C44Matrix root = b ? Blend(a->root, b->root, t) : a->root;
    *at = C3Vector(root.d0, root.d1, root.d2);
    *height = std::clamp(a->height, 1.0f, 7.0f);
}

void TrackLive(const WOWGUID& guid, C3Vector* at, float* height) {
    if (CGUnit_C* unit = Unit(guid)) {
        *at = unit->GetPosition();
        *height = std::clamp(unit->m_movementData.m_collisionHeight, 1.0f, 7.0f);
    }
}

void PushGuid(lua_State* L, const WOWGUID& guid) {
    char text[19];
    snprintf(text, sizeof(text), "0x%016llX", static_cast<unsigned long long>(guid.m_guid));
    lua_pushlstring(L, text, 18);
}

// CenturionKillCam("state"): "off", "idle", "waiting" (dead, about to begin), "playing" or "done"; while it plays, or shows
// the first second live, also the killer's name and GUID. CenturionKillCam("stop") ends it, or keeps it from beginning.
int32_t Script_KillCam(lua_State* L) {
    const char* command = lua_tolstring(L, 1, nullptr);

    if (command && !strcmp(command, "stop")) {
        End("stopped");
    }

    if (!Enabled()) {
        lua_pushstring(L, "off");
        return 1;
    }

    if (s_journey.leaving) {
        lua_pushstring(L, "done");
        return 1;
    }

    switch (s_state) {
        case State::Idle:
            lua_pushstring(L, "idle");
            return 1;

        case State::Waiting:
            lua_pushstring(L, "waiting");
            return 1;

        case State::Done:
            lua_pushstring(L, "done");
            return 1;

        case State::Live:
        case State::Playing:
            break;
    }

    lua_pushstring(L, "playing");
    lua_pushstring(L, s_killerName);
    PushGuid(L, s_killer);
    return 3;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness. MadosQAKillCam(): why it ended or did not begin, samples, the last sample's units and bones, all
// samples' size in MB, the last and the longest time a sample took (us), the picture's time from the death (ms), its
// units, its missiles, the camera's x, y, z, then the killer's and the victim's place in the picture.
int32_t Script_QaKillCam(lua_State* L) {
    size_t bytes = 0;

    for (const Sample& sample : s_ring) {
        bytes += sample.bones.capacity() * sizeof(float) + sample.units.capacity() * sizeof(UnitSample);
    }

    size_t here = 0, flying = 0;

    for (const Posed& posed : s_posed) {
        here += posed.here ? 1 : 0;
    }

    for (const Shot& shot : s_shots) {
        flying += shot.here ? 1 : 0;
    }

    uint32_t time = 0;

    if (s_state == State::Playing && s_count) {
        Moment(&time);
    }

    const CGCamera* camera = CGWorldFrame::GetActiveCamera();
    lua_pushstring(L, s_why);
    lua_pushnumber(L, static_cast<double>(s_count));
    lua_pushnumber(L, s_count ? static_cast<double>(At(s_count - 1).units.size()) : 0.0);
    lua_pushnumber(L, s_count ? static_cast<double>(At(s_count - 1).bones.size() / kFloats) : 0.0);
    lua_pushnumber(L, static_cast<double>(bytes) / 1048576.0);
    lua_pushnumber(L, s_sampleUs);
    lua_pushnumber(L, s_sampleMax);
    lua_pushnumber(L, time ? static_cast<double>(static_cast<int32_t>(time - s_death)) : 0.0);
    lua_pushnumber(L, static_cast<double>(here));
    lua_pushnumber(L, static_cast<double>(flying));

    for (const C3Vector& at : { camera ? camera->m_position : C3Vector(0.0f, 0.0f, 0.0f), s_killerAt, s_victimAt }) {
        lua_pushnumber(L, at.x);
        lua_pushnumber(L, at.y);
        lua_pushnumber(L, at.z);
    }

    return 19;
}
#endif

} // namespace

void KillCam::RegisterCVars() {
    if (!s_killCam) {
        s_killCam = CVar::Register("killCam", "Claude KILLCAM: after you die, show the last seconds from your killer's side (1 = on, 0 = off, the default)", 0, "0", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }
}

void KillCam::RegisterScripts() {
    FrameScript_RegisterFunction("CenturionKillCam", &Script_KillCam);
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQAKillCam", &Script_QaKillCam);
#endif
}

void KillCam::OnBlow(const WOWGUID& victim, const WOWGUID& attacker, int32_t overkill) {
    if (!Enabled() || !attacker || victim != ClntObjMgrGetActivePlayer()) {
        return;
    }

    const uint32_t now = FrameTime::s_curTimeMs;
    s_blows.erase(std::remove_if(s_blows.begin(), s_blows.end(), [now](const Blow& blow) {
        return now - blow.time > kBlowMs + 1000;
    }), s_blows.end());

    if (s_blows.size() < 64) {
        s_blows.push_back(Blow{attacker, overkill > 0, now});
    }
}

void KillCam::OnDeath(CGUnit_C* unit) {
    if (!Enabled() || unit->m_obj->m_guid != ClntObjMgrGetActivePlayer()) {
        return;
    }

    Depart();
    Finish("died again");
    s_asked = s_sentAway = false;
    s_state = State::Waiting;
    s_death = FrameTime::s_curTimeMs;
    Why("waiting");
}

void KillCam::Leave() {
    GiveCameraBack();
    s_journey = Journey{};
    Finish("left the world");
    Unlock();
    s_lookKits.clear();
    s_lookKept = s_lookForced = false;
    s_state = State::Idle;
    s_map = -1;
    Free();
}

void KillCam::Idle() {
    // A lost step would leave the spirit in the wrong place: ask again.
    if (s_journey.leaving && FrameTime::s_curTimeMs - s_journey.since > 3000) {
        s_journey.leaving = false;
        Depart();
    }

    if (Showing()) {
        return;
    }

    Depart();

    if (!s_locked.empty()) {
        Unlock();
    }

    if (s_lookKept) {
        GiveLookBack();
    }
}

void KillCam::Frame() {
    GiveCameraBack();
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    const int32_t map = World::QueryMapId();

    if (!player || map != s_map) {
        s_journey = Journey{};
        Finish("another world");
        s_state = State::Idle;
        s_map = map;
        Free();
        return;
    }

    if (!Enabled()) {
        End("off");

        if (s_state != State::Playing) {
            s_state = State::Idle;
            Free();
        }

        return;
    }

    const uint32_t now = FrameTime::s_curTimeMs;
    const bool raised = player->m_unit->m_unitFieldHealth > 0 && !Spirit(player);

    if (s_state == State::Playing) {
        uint32_t time;

        if (s_journey.leaving) {
            return;
        }

        if (raised) {
            End("raised");
        } else if (Released(player) && Moving()) {
            End("moved");
        } else if (!Moment(&time)) {
            End("over");
        }

        return;
    }

    if (Showing()) {
        if (raised) {
            End("raised");
        } else if (Released(player)) {
            // Released within the first second: what comes from now on is no longer the death. The picture has what
            // was taken until here.
            if (Moving()) {
                End("moved");
            } else if (now - s_death >= kLiveMs) {
                Begin(now);
            }

            return;
        }
    }

    if (player->m_unit->m_unitFieldHealth > 0) {
        s_state = State::Idle;
    }

    if (s_state == State::Done || !World::s_m2Scene) {
        return;
    }

#ifdef MADOS_DEV_CLIENT_AUTOMATION
    const uint32_t before = s_count ? At(s_count - 1).time : 0;
    const auto began = std::chrono::steady_clock::now();
#endif

    TakeSample(player, now);

#ifdef MADOS_DEV_CLIENT_AUTOMATION
    if (s_count && At(s_count - 1).time != before) {
        s_sampleUs = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count());
        s_sampleMax = std::max(s_sampleMax, s_sampleUs);
    }
#endif

    if (s_state == State::Waiting && now - s_death >= kLiveMs) {
        BeginLive();
    }

    if ((s_state == State::Waiting || s_state == State::Live) && now - s_death >= kWaitMs) {
        Begin(now);
    }
}

void KillCam::PlaceCamera(CGCamera* camera) {
    uint32_t time;
    const Sample* from = nullptr;

    if (!camera) {
        return;
    }

    if (s_state == State::Live) {
        TrackLive(s_killer, &s_killerAt, &s_killerHeight);
        TrackLive(ClntObjMgrGetActivePlayer(), &s_victimAt, &s_victimHeight);
    } else if (s_state == State::Playing && Moment(&time)) {
        const Sample* to;
        float t;
        Bracket(time, &from, &to, &t);
        Track(*from, to, t, s_killer, &s_killerAt, &s_killerHeight);
        Track(*from, to, t, ClntObjMgrGetActivePlayer(), &s_victimAt, &s_victimHeight);
    } else {
        return;
    }

    if (from && !s_aimed) {
        // The first picture may come before the killer does: start from where he first is.
        for (size_t i = 0; i < s_count; i++) {
            if (const UnitSample* first = FindUnit(At(i), s_killer)) {
                if (!FindUnit(*from, s_killer)) {
                    s_killerAt = C3Vector(first->root.d0, first->root.d1, first->root.d2);
                    s_killerHeight = std::clamp(first->height, 1.0f, 7.0f);
                }

                break;
            }
        }
    }

    C3Vector aim(s_victimAt.x - s_killerAt.x, s_victimAt.y - s_killerAt.y, 0.0f);
    const float length = sqrtf(aim.x * aim.x + aim.y * aim.y);

    // Standing in each other: keep looking the way it did.
    if (length > 0.4f) {
        aim.x /= length;
        aim.y /= length;
    } else {
        aim = s_aimed ? s_aim : C3Vector(1.0f, 0.0f, 0.0f);
    }

    if (s_aimed) {
        const float elapsed = CGWorldFrame::s_currentWorldFrame ? CGWorldFrame::s_currentWorldFrame->m_elapsedSec : 0.0f;
        const float part = 1.0f - expf(-7.0f * std::clamp(elapsed, 0.0f, 0.25f));
        const float x = s_aim.x + (aim.x - s_aim.x) * part;
        const float y = s_aim.y + (aim.y - s_aim.y) * part;
        const float size = sqrtf(x * x + y * y);

        if (size > 0.05f) {
            aim = C3Vector(x / size, y / size, 0.0f);
        }
    }

    s_aim = aim;
    s_aimed = true;

    // Over the killer's right shoulder, far enough back to have both in the picture.
    // On a slope it goes round him with the view (lower when the victim stands above him), or he would sink out of
    // the picture's lower edge.
    const float slope = std::clamp(atan2f(s_victimAt.z - s_killerAt.z, std::max(length, 6.0f)), -0.52f, 0.52f);
    const float reach = 2.6f + s_killerHeight * 0.9f;
    const float back = reach * cosf(slope);
    const float side = 0.5f + s_killerHeight * 0.35f;
    const C3Vector head(s_killerAt.x, s_killerAt.y, s_killerAt.z + s_killerHeight * 0.95f);
    C3Vector eye(head.x - aim.x * back + aim.y * side, head.y - aim.y * back - aim.x * side,
        head.z + 0.35f * s_killerHeight - reach * sinf(slope));
    const C3Vector chest(s_victimAt.x, s_victimAt.y, s_victimAt.z + s_victimHeight * 0.55f);
    const C3Vector focus(head.x + (chest.x - head.x) * 0.7f, head.y + (chest.y - head.y) * 0.7f, head.z + (chest.z - head.z) * 0.7f);

    C3Vector hit;
    float fraction = 1.0f;

    if (World::Intersect(head, eye, &hit, &fraction, 0x100171, nullptr)) {
        const float part = std::max(fraction - 0.12f, 0.08f);
        eye = C3Vector(head.x + (eye.x - head.x) * part, head.y + (eye.y - head.y) * part, head.z + (eye.z - head.z) * part);
    }

    s_camPosition = camera->m_position;
    s_camFacing = camera->m_facing;
    s_camTaken = true;
    camera->SetPositionAndTargetWithRoll(eye, focus, 0.0f);
    camera->CheckUnderwater();
}

void KillCam::PlaceWorld() {
    uint32_t time;

    if (s_state != State::Playing || !Moment(&time)) {
        return;
    }

    const Sample* from;
    const Sample* to;
    float t;
    Bracket(time, &from, &to, &t);
    CM2Model::s_poseEpoch = s_epoch;

    for (Posed& posed : s_posed) {
        posed.here = false;
    }

    for (const UnitSample& taken : from->units) {
        const UnitSample* next = to ? FindUnit(*to, taken.guid) : nullptr;
        Posed* posed = FindPosed(taken.guid);

        if (!posed) {
            s_posed.emplace_back();
            posed = &s_posed.back();
            posed->guid = taken.guid;
        }

        posed->here = true;
        posed->root = next ? Blend(taken.root, next->root, t) : taken.root;
        posed->alpha = next ? taken.alpha + (next->alpha - taken.alpha) * t : taken.alpha;
        posed->height = taken.height;
        posed->bodyShared = taken.body.shared;
        posed->mountShared = taken.mount.shared;
        Unfold(*from, taken.body, to, next ? &next->body : nullptr, t, posed->body);
        Unfold(*from, taken.mount, to, next ? &next->mount : nullptr, t, posed->mount);

        CGUnit_C* unit = Unit(taken.guid);
        CM2Model* model = unit ? unit->GetObjectModel() : nullptr;

        if (!model || !unit->m_worldObject || !model->IsLoaded(0, 0)) {
            continue;
        }

        // The map draws what it has in view: tell it the place in the picture.
        CAaBox box = model->IsLoaded(0, 1) ? model->GetMaxBoundingBoxPlusAttachments() : model->GetBoundingBox();
        CAaSphere sphere = model->IsLoaded(0, 1) ? model->GetMaxBoundingSpherePlusAttachments() : model->GetBoundingSphere();
        C3Vector middle(0.0f, 0.0f, unit->m_movementData.m_collisionHeight * 0.5f);
        CMap::ObjectUpdate(unit->m_worldObject, posed->root, box, sphere, middle, false, unit->m_torsoKeyBone);
    }

    PlaceShots(*from, to, t);
    FadeFlying(0.0f);
    PlayKits(time);
}

int32_t KillCam::Pose(CGObject_C* object, int32_t visible) {
    if (!Showing()) {
        return visible;
    }

    // What a released spirit leaves behind lies where the picture has its body still falling.
    if (object->m_obj->m_type & TYPEMASK_CORPSE) {
        const CGCorpse_C* corpse = static_cast<CGCorpse_C*>(object);
        return s_state != State::Waiting && corpse->m_corpse->m_corpseFieldOwner == ClntObjMgrGetActivePlayer() ? 0 : visible;
    }

    if (!(object->m_obj->m_type & TYPEMASK_UNIT)) {
        return visible;
    }

    CGUnit_C* unit = static_cast<CGUnit_C*>(object);

    if (s_state == State::Waiting) {
        // The spirit has got up already, and is not to be seen beside its corpse.
        return unit->m_unit->m_unitFieldHealth > 0 && unit->m_obj->m_guid == ClntObjMgrGetActivePlayer() ? 0 : visible;
    }

    if (s_state == State::Live) {
        // The player's own camera may be inside their head, where their body is not drawn: from over there it is.
        CM2Model* own = unit->m_obj->m_guid == ClntObjMgrGetActivePlayer() ? unit->GetObjectModel() : nullptr;

        if (!own) {
            return visible;
        }

        own->m_fadeAlpha = unit->m_alpha * (1.0f / 255.0f);
        return 1;
    }

    const Posed* posed = FindPosed(unit->m_obj->m_guid);
    CGWorldFrame* frame = CGWorldFrame::s_currentWorldFrame;

    // The ring under the target lies where the target really is.
    if (frame && frame->m_trackedEffectGuidA == unit->m_obj->m_guid) {
        frame->m_trackedEffectGuidA = WOWGUID{};
    }

    if (frame && frame->m_trackedEffectGuidB == unit->m_obj->m_guid) {
        frame->m_trackedEffectGuidB = WOWGUID{};
    }

    if (!posed || !posed->here) {
        return 0;
    }

    CM2Model* root = unit->GetObjectModel();
    CM2Model* body = unit->m_worldModel;

    if (!root->m_attachParent) {
        root->m_fFlags |= 0x8000;
        root->m_worldTransform = posed->root;
    }

    root->m_fadeAlpha = posed->alpha;

    // Another shape or mount since then: that model has no such bones, and moves by itself at the old place. It must
    // not keep the pose of an earlier frame either: those matrices may have moved in memory.
    const auto pose = [](CM2Model* model, const CM2Shared* shared, const std::vector<C44Matrix>& matrices) {
        const bool fits = model->m_shared == shared && !matrices.empty();
        model->SetPose(fits ? matrices.data() : nullptr, fits ? static_cast<uint32_t>(matrices.size()) : 0);
    };

    if (body) {
        pose(body, posed->bodyShared, posed->body);
    }

    if (root != body) {
        pose(root, posed->mountShared, posed->mount);
    }

    return visible;
}

bool KillCam::Holds(const CGObject_C* object) {
    if (s_state != State::Playing) {
        return false;
    }

    const Posed* posed = FindPosed(object->m_obj->m_guid);
    return posed && posed->here;
}

bool KillCam::Replaying() {
    return s_replaying;
}

bool KillCam::OnVisualKit(CGObject_C* object, const PlaySpellVisuaKitData& data) {
    if (s_replaying || !data.m_impactVisualKit) {
        return false;
    }

    // The spirit's glow: not on the body in the picture.
    if (data.m_kitType == 2 && data.m_spellRec && KeepsLook(object, false)) {
        KitEvent glow{};
        glow.spellId = static_cast<int32_t>(data.m_spellRec->m_id);
        glow.kit = data.m_impactVisualKit;
        glow.type = data.m_kitType;
        glow.someGuid = data.m_someGUID;
        s_lookKits.push_back(glow);
        return true;
    }

    // Casts, impacts and what lands on the ground. What stays until it is taken away again (auras, 2; hands that glow
    // through a cast, 4; loops, 7) is neither held back nor started a second time.
    const bool once = data.m_kitType != 2 && data.m_kitType != 4 && data.m_kitType != 7;

    if (s_state == State::Playing) {
        return once;
    }

    if (!once || !Enabled() || s_state == State::Done || !object || !object->m_obj) {
        return false;
    }

    if (data.m_spellRec) {
        const SpellVisualRec* visual = GetSpellVisual(data.m_spellRec);

        // Chains go by targets the caster remembers only for the moment.
        if (visual && Spell_C_SpellVisualHasChainEffect(visual)) {
            return false;
        }
    }

    if (s_kits.size() >= 512) {
        s_kits.pop_front();
    }

    KitEvent event;
    event.time = FrameTime::s_curTimeMs;
    event.guid = object->m_obj->m_guid;
    event.spellId = data.m_spellRec ? static_cast<int32_t>(data.m_spellRec->m_id) : 0;
    event.kit = data.m_impactVisualKit;
    event.type = data.m_kitType;
    event.placed = data.m_position != nullptr;
    event.position = data.m_position ? *data.m_position : C3Vector(0.0f, 0.0f, 0.0f);
    event.transport = data.m_transportGUID;
    event.harmful = data.m_harmful;
    event.someGuid = data.m_someGUID;
    event.fadeTime = data.m_effectFadeTime;
    s_kits.push_back(event);
    return false;
}

bool KillCam::KeepsLook(const CGObject_C* object, bool forced) {
    if (!Showing() || object->m_obj->m_guid != ClntObjMgrGetActivePlayer() || !Released(static_cast<const CGPlayer_C*>(object))) {
        return false;
    }

    s_lookKept = true;
    s_lookForced = s_lookForced || forced;
    return true;
}

void KillCam::Stop() {
    Depart();
    Finish("something else is shown");
}

void KillCam::OnRelease() {
    s_asked = Showing();
}

void KillCam::OnMove() {
    const CGPlayer_C* player = Showing() ? ClntObjMgrGetActivePlayerObj() : nullptr;

    // The dead cannot move: only a spirit's step is an answer to the picture.
    if (player && (s_asked || Released(player))) {
        End("moved");
    }
}

void KillCam::OnSentAway(const CGUnit_C* unit) {
    if (Showing() && unit->m_obj->m_guid == ClntObjMgrGetActivePlayer()) {
        s_sentAway = true;
    }
}

bool KillCam::HoldTeleport(const CGUnit_C* unit, const CPlayerMoveEvent& event) {
    if (unit->m_obj->m_guid != ClntObjMgrGetActivePlayer()) {
        return false;
    }

    if (s_journey.held) {
        // Its own, or the realm has sent the player elsewhere in the meantime. Off they go.
        const bool own = s_journey.leaving;
        s_journey = Journey{};

        if (!own || s_state == State::Playing) {
            Finish(own ? nullptr : "sent elsewhere");
        }

        return false;
    }

    if (!Showing()) {
        return false;
    }

    const CGPlayer_C* player = static_cast<const CGPlayer_C*>(unit);
    const bool raised = player->m_unit->m_unitFieldHealth > 0 && !Spirit(player);

    if (raised || event.m_transportGuid || Moving() || (s_state != State::Playing && !CanPlay())) {
        Finish(raised ? "raised" : Moving() ? "moved" : "nothing to show");
        return false;
    }

    s_journey.held = true;
    s_journey.position = event.m_position;
    s_journey.facing = event.m_facing;
    s_journey.pitch = event.m_pitch;
    s_journey.flags = event.m_moveFlags;
    s_journey.extraFlags = event.m_moveExtraFlags;
    Lock();
    return true;
}

bool KillCam::Away(const WOWGUID& guid, C3Vector* position) {
    if (!s_journey.held || guid != ClntObjMgrGetActivePlayer()) {
        return false;
    }

    *position = s_journey.position;
    return true;
}
