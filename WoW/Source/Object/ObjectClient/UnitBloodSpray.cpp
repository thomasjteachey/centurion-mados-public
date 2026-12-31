#include "WoW/Source/Object/ObjectClient/UnitBloodSpray.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <iterator>
#include <vector>
#include "Engine/Source/BLPFile/Types.h"
#include "Engine/Source/Base/Handle.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Gx/CGxBuf.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/CGxTexFlags.h"
#include "Engine/Source/Gx/CGxVertexPCT.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Model2/M2Light.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Services/ParticleSystem2.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/ShaderEffect/ShaderEffect.h"
#include "Engine/Source/ShaderEffect/ShaderEffectManager.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/Tempest/CImVector.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/Rec/CreatureModelDataRec.h"
#include "WoW/Source/DB/Rec/UnitBloodRec.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/KillCam.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/ObjectClient/UnitBattleWear.h"
#include "WoW/Source/Object/ObjectClient/UnitCombat_C.h"
#include "WoW/Source/Object/ObjectClient/UnitCrunch.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/World.h"

#ifdef MADOS_DEV_CLIENT_AUTOMATION
#include <chrono>
#include "WoW/Source/Game/GameTime.h"
#endif

// Claude SPRAY: see UnitBloodSpray.h.

namespace {

constexpr uint32_t kMostDrops = 512;            // in the air at once,
constexpr uint32_t kMostOfOthers = 384;         // and of other people's fights
constexpr uint32_t kCrowd = 12, kCrowdMs = 600; // sprays from those: this many in so long
constexpr float kReach = 35.0f;                 // yd from the camera; farther off it is the game's own spurt
constexpr float kFewer = 18.0f;                 // other people's throw half as many from here on
constexpr float kClose = 8.0f;                  // an ability, between the two
constexpr float kAim = 4.5f;                    // as far as drops are sent right at the attacker
constexpr float kGravity = 14.0f;               // yd/s2
constexpr uint32_t kInDeepWater = 0x200000;     // CGUnit_C::m_clientFlags (UpdateSwimmingStatus)
constexpr uint32_t kSide = 128;                 // the texture: two by two pictures of a drop
constexpr uint32_t kWarmFrames = 3;

enum Kind : uint8_t {
    FLYING,         // until it meets a body or the ground
    RUNNING,        // down the victim, whom it reaches at the end of its life
    MIST,           // a puff at the wound
    SPLAT           // what is seen for an instant where one has landed
};

struct Drop {
    C3Vector at;
    C3Vector speed;                             // yd/s
    WOWGUID victim;
    float ground, groundX, groundY;             // the ground under it: height = ground + groundX * x + groundY * y
    float size;                                 // yd across
    float age, life;                            // s
    float stain;                                // what it leaves on a character
    float turn;                                 // of its picture
    CImVector color;
    Kind kind;
    uint8_t picture;
    uint8_t blood;                              // UnitBlood.dbc
    bool own;                                   // from a fight the player is in
    bool out;                                   // has left the victim's body, and could come back to it
};

struct Waiting {
    WOWGUID victim, attacker;
    int32_t damage;
    bool crit;
    uint32_t until;                             // the animation should have landed by now
};

struct Body {
    CGUnit_C* unit;
    WOWGUID guid;
    C3Vector at;
    float radius, height;
};

CVar* s_bloodSpray;
Drop s_drops[kMostDrops];
uint32_t s_count;
std::vector<Waiting> s_waiting;
std::vector<Body> s_bodies;
C3Vector s_low, s_high;                         // round the drops that fly
uint32_t s_lastUpdate;
uint32_t s_crowdTimes[kCrowd];
uint32_t s_crowdNext;
uint32_t s_warm;                                // frames drawn since it was switched on or the world was entered
CTexture* s_texture;
std::vector<C4Pixel> s_texels[8];               // the texture's levels

struct Tally {
    uint32_t sprays, own, crits, refused, thrown, most;
    uint32_t onAttacker, onVictim, onOthers, onGround;
    uint32_t last;                              // drops in the last spray
    uint32_t blood;                             // and their kind
} s_tally;

#ifdef MADOS_DEV_CLIENT_AUTOMATION
struct Cost {
    double sum = 0.0, most = 0.0;               // us a frame, all of this file
    uint32_t frames = 0;
    double frame = 0.0;
} s_cost;

struct Clock {
    std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
    ~Clock() {
        s_cost.frame += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - this->from).count();
    }
};

void QaMelee();
#endif

// Its own numbers: the game's are left as they are.
uint32_t s_seed = 0x2545F491;

float Random() {
    s_seed ^= s_seed << 13;
    s_seed ^= s_seed >> 17;
    s_seed ^= s_seed << 5;
    return static_cast<float>(s_seed >> 8) * (1.0f / 16777216.0f);
}

float Between(float low, float high) {
    return low + (high - low) * Random();
}

CGUnit_C* Unit(const WOWGUID& guid) {
    return guid.m_guid ? static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__)) : nullptr;
}

bool Drawn(const CGUnit_C* unit) {
    const CM2Model* model = unit->m_worldModel;
    return model && (model->m_fFlags & 1) && (model->m_fFlags & 8);
}

bool TakeCrowdPlace() {
    const uint32_t now = FrameTime::s_curTimeMs;
    uint32_t& oldest = s_crowdTimes[s_crowdNext];

    if (oldest && now - oldest < kCrowdMs) {
        return false;
    }

    oldest = now ? now : 1;
    s_crowdNext = (s_crowdNext + 1) % kCrowd;
    return true;
}

// ------------------------------------------------------------------ the drops

// Room for one more. The player's own fights push out other people's drops when it is full.
Drop* Place(bool own) {
    if (s_count < (own ? kMostDrops : kMostOfOthers)) {
        return &s_drops[s_count++];
    }

    if (own) {
        for (Drop& drop : s_drops) {
            if (!drop.own) {
                return &drop;
            }
        }
    }

    return nullptr;
}

CImVector Lit(uint32_t blood, const C3Vector& light, float shade) {
    static const float colors[5][3] = {{}, {0.62f, 0.020f, 0.015f}, {0.24f, 0.50f, 0.05f}, {0.125f, 0.055f, 0.045f}, {0.07f, 0.19f, 0.62f}};
    const float* color = colors[blood];
    const auto byte = [shade](float value) {
        return static_cast<uint8_t>(std::min(std::max(value * shade, 0.0f), 1.0f) * 255.0f + 0.5f);
    };
    CImVector lit;
    lit.r = byte(color[0] * light.x);
    lit.g = byte(color[1] * light.y);
    lit.b = byte(color[2] * light.z);
    lit.a = 255;
    return lit;
}

// The light at the wound: the victim's sun and sky, or its room's, and the lamps close by.
C3Vector LightAt(const CGUnit_C* victim, const C3Vector& at) {
    const CM2Lighting& body = victim->m_worldModel->m_lighting;
    C3Vector light(body.m_sunAmbient.x + 0.55f * body.m_sunDiffuse.x, body.m_sunAmbient.y + 0.55f * body.m_sunDiffuse.y,
        body.m_sunAmbient.z + 0.55f * body.m_sunDiffuse.z);

    if (World::s_m2Scene) {
        CM2Lighting lamps(at);
        World::s_m2Scene->SelectLights(&lamps);

        for (uint32_t i = 0; i < lamps.m_lightCount; i++) {
            const CM2Light* lamp = lamps.m_lights[i];
            const float x = lamp->m_pos.x - at.x, y = lamp->m_pos.y - at.y, z = lamp->m_pos.z - at.z;
            const float square = x * x + y * y + z * z;
            const float falls = lamp->m_constantAttenuation + lamp->m_linearAttenuation * sqrtf(square) + lamp->m_quadraticAttenuation * square;

            if (falls > 0.01f) {
                light.x += lamp->m_dirColor.x / falls;
                light.y += lamp->m_dirColor.y / falls;
                light.z += lamp->m_dirColor.z / falls;
            }
        }
    }

    const auto within = [](float value) {
        return value > 0.10f ? std::min(value, 1.25f) : 0.10f;     // not a number: dark
    };
    return C3Vector(within(light.x), within(light.y), within(light.z));
}

// False: no spray for this one, the game's own spurt is as good.
bool Throw(CGUnit_C* attacker, CGUnit_C* victim, int32_t damage, bool crit, bool offhand) {
    if (!victim || !Drawn(victim) || victim->m_alpha < 0x80 || (victim->m_clientFlags & kInDeepWater) || KillCam::Holds(victim)) {
        return false;
    }

    const uint32_t blood = UnitBloodSpray::KindOf(victim);

    if (!blood) {
        return false;
    }

    const C3Vector to = victim->GetPosition();
    const C3Vector* camera = World::GetCamPos();
    float distance = 0.0f;

    if (camera) {
        const float x = to.x - camera->x, y = to.y - camera->y, z = to.z - camera->z;
        distance = sqrtf(x * x + y * y + z * z);
    }

    const WOWGUID self = ClntObjMgrGetActivePlayer();
    const bool own = victim->m_obj->m_guid == self || (attacker && attacker->m_obj->m_guid == self);

    if (!(distance <= kReach) || (!own && !TakeCrowdPlace())) {
        s_tally.refused++;
        return false;
    }

    // The way of the blow: from the attacker on through the victim, and across from the hand that strikes.
    const float facing = victim->GetSmoothFacing();
    const C3Vector from = attacker ? attacker->GetPosition() : C3Vector(to.x + 2.0f * cosf(facing), to.y + 2.0f * sinf(facing), to.z);
    float fx = to.x - from.x, fy = to.y - from.y;
    const float apart = sqrtf(fx * fx + fy * fy);

    if (apart > 0.05f) {
        fx /= apart;
        fy /= apart;
    } else {
        fx = -cosf(facing);
        fy = -sinf(facing);
    }

    const float hand = (offhand ? -1.0f : 1.0f) * (Random() < 0.25f ? -1.0f : 1.0f);
    const float sx = -fy * hand, sy = fx * hand;

    // Where it strikes: the chest or the back, as for the game's own spurt, not always at the same height.
    const float scale = victim->GetTrueScale();
    const int32_t attachment = fx * cosf(facing) + fy * sinf(facing) > 0.0f ? 16 : 15;
    C3Vector wound = victim->m_worldModel->HasAttachment(attachment)
        ? victim->m_worldModel->GetAttachmentPosition(attachment) : C3Vector(to.x, to.y, to.z + 1.2f * scale);
    const float clear = std::min(0.15f * scale, 0.5f * apart);
    wound.x -= fx * clear;
    wound.y -= fy * clear;
    wound.z += Between(-0.18f, 0.10f) * scale;

    float health = std::max(static_cast<float>(victim->m_unit->m_unitFieldMaxhealth), 1.0f);

    if (attacker) {     // a training dummy has 1 health and a rabbit not much more: a tap on one is no big hit
        health = std::max(health, 0.5f * static_cast<float>(attacker->m_unit->m_unitFieldMaxhealth));
    }

    const float part = std::min(static_cast<float>(damage) / health, 0.3f);
    const float big = std::min(0.15f + 2.2f * part + (crit ? 0.45f : 0.0f), 1.0f);
    float many = (12.0f + 60.0f * part) * (crit ? 1.8f : 1.0f);

    if (!own) {
        many *= distance > kFewer ? 0.35f : 0.6f;
    }

    const uint32_t drops = static_cast<uint32_t>(many);
    const bool within = attacker && attacker != victim && apart < kAim;
    const uint32_t aimed = within ? std::max(static_cast<uint32_t>(0.15f * many), 1u) : 0;
    const uint32_t running = std::max(static_cast<uint32_t>(0.2f * many), 1u);
    const uint32_t mist = own ? (crit ? 4 : 2) : 1;

    // What it leaves behind, in all about as much as battle wear gives a blow by itself. In one place, not all over: twice.
    const bool shows = UnitBattleWear::Shows();
    const float much = shows ? 2.0f * (crit ? 1.4f : 1.0f) : 0.0f;
    const float onVictim = much * (0.025f + 0.9f * part), onOthers = much * (0.012f + 0.5f * part) / std::max(aimed, 1u);

    const C3Vector light = LightAt(victim, wound);
    // The ground goes through the feet of both. Of somebody in the air it is somewhere below: there the world hides them.
    const auto stands = [](const CGUnit_C* unit) {
        return unit && !(unit->m_movement && (unit->m_movement->m_flags & (MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR | MOVEMENTFLAG_FLYING)));
    };
    const bool grounded = stands(victim);
    const float slope = grounded && stands(attacker) && apart > 0.5f ? std::min(std::max((to.z - from.z) / apart, -1.0f), 1.0f) : 0.0f;
    const float size = (0.9f + 0.8f * big) * sqrtf(std::min(std::max(scale, 0.7f), 3.0f));
    uint32_t thrown = 0;

    for (uint32_t i = 0; i < drops + mist; i++) {
        Drop* drop = Place(own);

        if (!drop) {
            break;
        }

        const float r = Random();
        drop->at = C3Vector(wound.x + Between(-0.06f, 0.06f) * scale, wound.y + Between(-0.06f, 0.06f) * scale, wound.z + Between(-0.08f, 0.08f) * scale);
        drop->victim = victim->m_obj->m_guid;
        drop->groundX = fx * slope;
        drop->groundY = fy * slope;
        drop->ground = to.z - (grounded ? 0.0f : 5.0f) - drop->groundX * to.x - drop->groundY * to.y;
        drop->size = (0.034f + 0.062f * r * r) * size;
        drop->age = 0.0f;
        drop->life = 1.6f;
        drop->stain = onOthers;
        drop->turn = Between(0.0f, 6.2832f);
        drop->color = Lit(blood, light, Between(0.78f, 1.15f));
        drop->kind = FLYING;
        drop->picture = static_cast<uint8_t>(r * 3.0f);
        drop->blood = static_cast<uint8_t>(blood);
        drop->own = own;
        drop->out = false;
        thrown++;

        if (i >= drops) {
            const float along = Between(-0.7f, 0.5f), aside = Between(0.0f, 1.1f);
            drop->speed = C3Vector(fx * along + sx * aside, fy * along + sy * aside, Between(0.1f, 0.7f));
            drop->size = Between(0.16f, 0.26f) * size;
            drop->life = Between(0.20f, 0.32f);
            drop->kind = MIST;
            drop->picture = 3;
        } else if (i < aimed) {
            // At the attacker, in as straight a way as the distance lets it.
            const float tall = std::max(attacker->m_movementData.m_collisionHeight, 0.6f);
            const float aside = Between(-0.28f, 0.28f) * attacker->GetTrueScale();
            const C3Vector goal(from.x + sx * aside, from.y + sy * aside, from.z + tall * Between(0.30f, 0.85f));
            const float x = goal.x - drop->at.x, y = goal.y - drop->at.y;
            const float time = std::min(std::max(sqrtf(x * x + y * y) / 7.5f, 0.17f), 0.55f) * Between(0.92f, 1.15f);
            drop->speed = C3Vector(x / time, y / time, (goal.z - drop->at.z) / time + 0.5f * kGravity * time);
        } else if (i < aimed + running) {
            const float along = Between(-0.55f, -0.15f), aside = Between(-0.5f, 0.5f);
            drop->speed = C3Vector(fx * along + sx * aside, fy * along + sy * aside, Between(-0.2f, 0.6f));
            drop->life = Between(0.17f, 0.38f);
            drop->stain = 0.55f * onVictim / running;
            drop->kind = RUNNING;
        } else {
            // Along the swing, back past the attacker, or over the victim and on.
            const float which = Random();
            const float fast = (which < 0.55f ? Between(1.8f, 3.6f) : Between(1.6f, 3.2f)) * (0.85f + 0.95f * big);
            float along, aside, up;

            if (which < 0.55f) {
                along = Between(-0.40f, 0.35f);
                aside = Between(0.70f, 1.0f);
                up = Between(0.15f, 0.80f);
            } else if (which < 0.78f) {
                along = Between(-1.0f, -0.6f);
                aside = Between(-0.55f, 0.75f);
                up = Between(0.15f, 0.75f);
            } else {
                along = Between(0.45f, 0.9f);
                aside = Between(-0.2f, 0.6f);
                up = Between(0.7f, 1.15f);
            }

            drop->speed = C3Vector((fx * along + sx * aside) * fast, (fy * along + sy * aside) * fast, up * fast);
        }
    }

    // The wound itself.
    if (shows && attacker != victim) {
        UnitBattleWear::OnDrop(victim, wound, 0.45f * onVictim, blood);
    }

    s_tally.sprays++;
    s_tally.own += own;
    s_tally.crits += crit;
    s_tally.thrown += thrown;
    s_tally.last = thrown;
    s_tally.blood = blood;
    s_tally.most = std::max(s_tally.most, s_count);
    return true;
}

// For an instant there is a splash where it lands.
void Splash(Drop& drop, float life, float size) {
    drop.kind = SPLAT;
    drop.age = 0.0f;
    drop.life = life;
    drop.size *= size;
    drop.picture = 2;
    drop.speed = C3Vector(0.0f, 0.0f, 0.0f);
}

void LandOn(Drop& drop, CGUnit_C* unit) {
    if (drop.stain > 0.0f) {
        UnitBattleWear::OnDrop(unit, drop.at, drop.stain, drop.blood);
    }

    Splash(drop, 0.12f, 1.7f);
}

int32_t BodyProc(WOWGUID guid, void*) {
    CGUnit_C* unit = Unit(guid);

    if (!unit || !Drawn(unit) || unit->m_unit->m_unitFieldHealth <= 0 || s_bodies.size() >= 128) {
        return 1;
    }

    const C3Vector at = unit->GetPosition();
    const float scale = unit->GetTrueScale();
    const bool player = (unit->m_obj->m_type & TYPEMASK_PLAYER) != 0;
    const float radius = std::min(std::max(0.36f * scale, player ? 0.0f : 0.8f * unit->m_unit->m_unitFieldBoundingradius), 3.0f);
    const float height = std::min(std::max(unit->m_movementData.m_collisionHeight, 0.6f), 8.0f);

    if (at.x + radius > s_low.x && at.x - radius < s_high.x && at.y + radius > s_low.y && at.y - radius < s_high.y
        && at.z + height > s_low.z && at.z < s_high.z) {
        s_bodies.push_back(Body{unit, guid, at, radius, height});
    }

    return 1;
}

void Fly(float seconds) {
    bool flying = false;
    s_low = C3Vector(FLT_MAX, FLT_MAX, FLT_MAX);
    s_high = C3Vector(-FLT_MAX, -FLT_MAX, -FLT_MAX);

    for (uint32_t i = 0; i < s_count; i++) {
        Drop& drop = s_drops[i];
        drop.age += seconds;

        if (drop.kind != SPLAT) {
            if (drop.kind != MIST) {
                drop.speed.z -= kGravity * seconds;
            }

            drop.at.x += drop.speed.x * seconds;
            drop.at.y += drop.speed.y * seconds;
            drop.at.z += drop.speed.z * seconds;
        }

        if (drop.kind == FLYING) {
            flying = true;
            s_low.Minimize(drop.at);
            s_high.Maximize(drop.at);
        }
    }

    s_bodies.clear();

    if (flying) {
        ClntObjMgrEnumVisibleObjects(BodyProc, nullptr);
    }

    for (uint32_t i = 0; i < s_count;) {
        Drop& drop = s_drops[i];

        if (drop.kind == FLYING) {
            bool inVictim = false;

            for (const Body& body : s_bodies) {
                const float x = drop.at.x - body.at.x, y = drop.at.y - body.at.y, z = drop.at.z - body.at.z;

                if (x * x + y * y > body.radius * body.radius || z < 0.0f || z > body.height) {
                    continue;
                }

                if (!drop.out && body.guid == drop.victim) {
                    inVictim = true;
                    continue;
                }

                (body.guid == drop.victim ? s_tally.onVictim : body.guid == ClntObjMgrGetActivePlayer() ? s_tally.onAttacker : s_tally.onOthers)++;
                LandOn(drop, body.unit);
                break;
            }

            drop.out = drop.out || !inVictim;
        }

        if ((drop.kind == FLYING || drop.kind == RUNNING) && drop.at.z < drop.ground + drop.groundX * drop.at.x + drop.groundY * drop.at.y + 0.02f) {
            s_tally.onGround++;
            Splash(drop, 0.05f, 1.0f);
        }

        if (drop.kind == RUNNING && drop.age >= drop.life) {
            CGUnit_C* victim = Unit(drop.victim);

            if (victim) {
                s_tally.onVictim++;
                LandOn(drop, victim);
            }
        }

        if (drop.age >= drop.life) {
            drop = s_drops[--s_count];
        } else {
            i++;
        }
    }
}

// ------------------------------------------------------------------ the picture

float Grain(int32_t x, int32_t y) {
    uint32_t n = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return static_cast<float>((n ^ (n >> 16)) & 0xFFFF) / 65535.0f;
}

float Noise(float x, float y) {
    const float fx = floorf(x), fy = floorf(y);
    const int32_t ix = static_cast<int32_t>(fx), iy = static_cast<int32_t>(fy);
    float u = x - fx, v = y - fy;
    u = u * u * (3.0f - 2.0f * u);
    v = v * v * (3.0f - 2.0f * v);
    const float top = Grain(ix, iy) + (Grain(ix + 1, iy) - Grain(ix, iy)) * u;
    const float bottom = Grain(ix, iy + 1) + (Grain(ix + 1, iy + 1) - Grain(ix, iy + 1)) * u;
    return top + (bottom - top) * v;
}

// A round drop, a long one with its head to the right, a splash with arms, and a soft puff. White: the colour is each drop's own.
void PaintDrops() {
    constexpr uint32_t half = kSide / 2;
    s_texels[0].resize(kSide * kSide);

    for (uint32_t row = 0; row < kSide; row++) {
        for (uint32_t column = 0; column < kSide; column++) {
            const uint32_t picture = column / half + 2 * (row / half);
            const float x = (static_cast<float>(column % half) + 0.5f) / half * 2.0f - 1.0f;
            const float y = (static_cast<float>(row % half) + 0.5f) / half * 2.0f - 1.0f;
            const float away = sqrtf(x * x + y * y), angle = atan2f(y, x);
            float inside;       // over 0 in the drop, 1 in its middle

            if (picture == 0) {
                inside = 1.0f - away / (0.62f + 0.20f * Noise(2.0f + 1.6f * cosf(angle), 9.0f + 1.6f * sinf(angle)));
            } else if (picture == 1) {
                const float wide = 0.10f + 0.32f * std::max(0.0f, 1.0f - fabsf(x - 0.35f) * (x > 0.35f ? 2.0f : 0.80f));
                inside = 1.0f - fabsf(y + 0.10f * (Noise(4.0f * x, 3.0f) - 0.5f)) / wide;
                inside = std::min(inside, 1.0f - fabsf(x) / 0.86f);
            } else if (picture == 2) {
                const float arms = Noise(20.0f + 3.4f * cosf(angle), 30.0f + 3.4f * sinf(angle));
                inside = 1.0f - away / (0.30f + 0.62f * arms * arms + 0.12f * Noise(5.0f * x, 5.0f * y));
            } else {
                inside = (1.0f - away / 0.92f) * (0.45f + 0.9f * Noise(3.0f * x + 40.0f, 3.0f * y + 7.0f));
            }

            const float border = std::min((1.0f - std::max(fabsf(x), fabsf(y))) * 9.0f, 1.0f);
            float cover = std::min(std::max(inside * (picture == 3 ? 1.0f : 5.0f), 0.0f), 1.0f) * std::max(border, 0.0f);
            cover = cover * cover * (3.0f - 2.0f * cover);
            // Darker to the edge, and a wet light on the upper side.
            const float lightX = x + 0.18f, lightY = y + 0.26f;
            const float wet = picture == 3 ? 0.0f : std::max(0.0f, 1.0f - sqrtf(lightX * lightX + lightY * lightY) * 4.0f);
            const float shade = std::min(0.62f + 0.26f * std::min(std::max(inside * 1.6f, 0.0f), 1.0f) + 0.30f * wet, 1.0f);
            C4Pixel& texel = s_texels[0][row * kSide + column];
            texel.m_b = texel.m_g = texel.m_r = static_cast<uint8_t>(shade * 255.0f + 0.5f);
            texel.m_a = static_cast<uint8_t>(cover * 255.0f + 0.5f);
        }
    }

    for (uint32_t level = 1; level < std::size(s_texels); level++) {
        const uint32_t side = kSide >> level;
        const std::vector<C4Pixel>& big = s_texels[level - 1];
        s_texels[level].resize(side * side);

        for (uint32_t row = 0; row < side; row++) {
            for (uint32_t column = 0; column < side; column++) {
                const C4Pixel* four[4] = {&big[2 * row * 2 * side + 2 * column], &big[2 * row * 2 * side + 2 * column + 1],
                    &big[(2 * row + 1) * 2 * side + 2 * column], &big[(2 * row + 1) * 2 * side + 2 * column + 1]};
                uint32_t shade = 2, cover = 2;

                for (const C4Pixel* one : four) {
                    shade += one->m_r;
                    cover += one->m_a;
                }

                C4Pixel& texel = s_texels[level][row * side + column];
                texel.m_b = texel.m_g = texel.m_r = static_cast<uint8_t>(shade / 4);
                texel.m_a = static_cast<uint8_t>(cover / 4);
            }
        }
    }
}

void Texels(EGxTexCommand command, uint32_t, uint32_t, uint32_t, uint32_t level, void*, uint32_t& stride, const void*& texels) {
    if (command == GxTex_Latch) {
        level = std::min<uint32_t>(level, std::size(s_texels) - 1);
        stride = (kSide >> level) * sizeof(C4Pixel);
        texels = s_texels[level].data();
    }
}

CGxTex* Picture() {
    if (!s_texture) {
        PaintDrops();
        s_texture = TextureCreate(kSide, kSide, GxTex_Argb8888, GxTex_Argb8888, CGxTexFlags(GxTex_LinearMipLinear), nullptr, Texels, "BloodSpray", 0);
    }

    return s_texture ? TextureGetGxTex(s_texture, 0, nullptr) : nullptr;
}

void Clear() {
    s_count = 0;
    s_warm = 0;
    s_waiting.clear();
}

// Four corners for each, as the game's own particles have them: in front of the camera, which is where the view is.
uint32_t Corners(CGxVertexPCT* vertex) {
    const C44Matrix& view = World::s_m2Scene->m_view;
    const C44Matrix& eye = World::s_m2Scene->m_viewInv;
    const CGxVertexPCT* first = vertex;

    for (uint32_t i = 0; i < s_count; i++) {
        const Drop& drop = s_drops[i];
        const float x = drop.at.x - eye.d0, y = drop.at.y - eye.d1, z = drop.at.z - eye.d2;
        const C3Vector at(x * view.a0 + y * view.b0 + z * view.c0, x * view.a1 + y * view.b1 + z * view.c1, x * view.a2 + y * view.b2 + z * view.c2);
        const float t = drop.age / drop.life;
        float half = 0.5f * drop.size, along = half, alpha = 1.0f;
        float dx = cosf(drop.turn), dy = sinf(drop.turn);

        if (drop.kind == MIST) {
            along = half = half * (1.0f + 2.0f * t);
            alpha = 0.34f * (1.0f - t);
        } else if (drop.kind == SPLAT) {
            along = half = half * (0.8f + 0.4f * t);
            alpha = 1.0f - t * t;
        } else {
            // Drawn out along its way, as far as it goes in a fiftieth of a second.
            const C3Vector& v = drop.speed;
            const float vx = v.x * view.a0 + v.y * view.b0 + v.z * view.c0, vy = v.x * view.a1 + v.y * view.b1 + v.z * view.c1;
            const float fast = sqrtf(vx * vx + vy * vy);

            if (fast > 0.3f) {
                dx = vx / fast;
                dy = vy / fast;
                along = half + std::min(0.02f * fast, 2.4f * half);
            }

            // Not thinner than about two points of the screen.
            const float least = 0.001f * sqrtf(x * x + y * y + z * z);
            half = std::max(half, least);
            along = std::max(along, least);
        }

        CImVector color = drop.color;
        color.a = static_cast<uint8_t>(std::min(std::max(alpha, 0.0f), 1.0f) * 255.0f + 0.5f);
        const float u = 0.5f * (drop.picture & 1), v = 0.5f * (drop.picture >> 1);
        const float ax = dx * along, ay = dy * along, bx = -dy * half, by = dx * half;

        for (uint32_t corner = 0; corner < 4; corner++) {
            const float a = corner & 2 ? 1.0f : -1.0f, b = corner & 1 ? 1.0f : -1.0f;
            vertex->p = C3Vector(at.x + a * ax + b * bx, at.y + a * ay + b * by, at.z);
            vertex->c = color;
            vertex->tc = C2Vector(u + (corner & 2 ? 0.5f : 0.0f), v + (corner & 1 ? 0.5f : 0.0f));
            vertex++;
        }
    }

    if (first == vertex) {
        // Nothing to see. The first frames of a world draw this instead, so that all it takes is there before the first blow.
        for (uint32_t corner = 0; corner < 4; corner++) {
            vertex->p = C3Vector(0.0f, 0.0f, 0.0f);
            vertex->c = CImVector();
            vertex->tc = C2Vector(0.0f, 0.0f);
            vertex++;
        }
    }

    return static_cast<uint32_t>(vertex - first);
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
CGUnit_C* UnitArgument(lua_State* L, int32_t index) {
    const char* token = lua_tolstring(L, index, nullptr);
    WOWGUID guid;
    return token && Script_GetGUIDFromToken(token, guid, false) ? Unit(guid) : nullptr;
}

// Self-test harness only. MadosQABloodSpray(reset): 1 when on, sprays so far, of them the player's own, critical ones,
// how many were left to the game's spurt, drops thrown, in the air now, the most at once; drops that landed on the
// player, on victims, on others, on the ground; drops of the last spray and the kind of its blood; what all of it cost a
// frame, on average and at most (us).
int32_t Script_QaBloodSpray(lua_State* L) {
    const double values[] = {UnitBloodSpray::On() ? 1.0 : 0.0, double(s_tally.sprays), double(s_tally.own), double(s_tally.crits), double(s_tally.refused),
        double(s_tally.thrown), double(s_count), double(s_tally.most), double(s_tally.onAttacker), double(s_tally.onVictim), double(s_tally.onOthers),
        double(s_tally.onGround), double(s_tally.last), double(s_tally.blood), s_cost.frames ? s_cost.sum / s_cost.frames : 0.0, s_cost.most};

    for (const double value : values) {
        lua_pushnumber(L, value);
    }

    if (lua_toboolean(L, 1)) {
        s_tally = Tally{};
        s_cost = Cost{};
    }

    return static_cast<int32_t>(std::size(values));
}

// MadosQABloodMelee(units, ms, reach): this many units about the camera, two by two, hit each other with rounds no server
// sent, each of them every so many ms. 0 ends it. Returns how many take part: a fight that is the same every time.
struct Melee {
    std::vector<WOWGUID> units;
    uint32_t every = 0, next = 0;
    size_t turn = 0;
} s_melee;

struct Nearby {
    WOWGUID guid;
    float distance;
};

int32_t NearProc(WOWGUID guid, void* param) {
    CGUnit_C* unit = Unit(guid);
    const C3Vector* camera = World::GetCamPos();

    if (unit && camera && Drawn(unit) && unit->m_unit->m_unitFieldHealth > 0 && UnitBloodSpray::KindOf(unit)) {
        const C3Vector at = unit->GetPosition();
        const float x = at.x - camera->x, y = at.y - camera->y, z = at.z - camera->z;
        static_cast<std::vector<Nearby>*>(param)->push_back(Nearby{guid, sqrtf(x * x + y * y + z * z)});
    }

    return 1;
}

void QaRound(CGUnit_C* attacker, CGUnit_C* victim, float part, bool crit) {
    ATTACKROUNDINFO info;
    memset(&info, 0, sizeof(info));
    info.m_attacker = attacker->m_obj->m_guid;
    info.m_target = victim->m_obj->m_guid;
    info.m_overkill = -1;
    info.m_victimState = 1;
    info.m_damage = part > 0.0f ? std::max(static_cast<int32_t>(part * victim->m_unit->m_unitFieldMaxhealth), 1) : 0;
    info.m_hitInfo = 0x2 | (crit ? 0x200 : 0) | (part > 0.0f ? 0 : 0x20);       // 0: all of it absorbed

    if (attacker->m_sheatheState != 1) {
        attacker->SetSheatheState(1, 1, 0);
    }

    UnitBloodSpray::OnSwing(info);
    attacker->ClearAttackRound();
    attacker->m_lastAttackRound = info;
    attacker->PlayAttackerRound(info);
}

int32_t Script_QaBloodMelee(lua_State* L) {
    const size_t count = static_cast<size_t>(std::max(lua_tonumber(L, 1), 0.0));
    const float reach = lua_tonumber(L, 3) > 0.0 ? static_cast<float>(lua_tonumber(L, 3)) : 30.0f;
    s_melee = Melee{};

    if (count) {
        std::vector<Nearby> nearby;
        ClntObjMgrEnumVisibleObjects(NearProc, &nearby);
        std::sort(nearby.begin(), nearby.end(), [](const Nearby& a, const Nearby& b) { return a.distance < b.distance; });

        for (const Nearby& one : nearby) {
            if (s_melee.units.size() < count && one.distance < reach) {
                s_melee.units.push_back(one.guid);
            }
        }

        s_melee.every = std::max(static_cast<uint32_t>(lua_tonumber(L, 2)), 100u);
    }

    lua_pushnumber(L, static_cast<double>(s_melee.units.size()));
    return 1;
}

void QaMelee() {
    const size_t count = s_melee.units.size();
    const uint32_t now = FrameTime::s_curTimeMs;

    if (count < 2 || !s_melee.every) {
        return;
    }

    if (!s_melee.next || now - s_melee.next > 1000 && static_cast<int32_t>(now - s_melee.next) > 0) {
        s_melee.next = now;
    }

    while (static_cast<int32_t>(now - s_melee.next) >= 0) {
        const size_t turn = s_melee.turn++ % count;
        CGUnit_C* attacker = Unit(s_melee.units[turn]);
        CGUnit_C* victim = nullptr;
        float closest = FLT_MAX;

        // The closest of the others.
        for (size_t i = 0; attacker && i < count; i++) {
            CGUnit_C* other = i == turn ? nullptr : Unit(s_melee.units[i]);

            if (other) {
                const C3Vector a = attacker->GetPosition(), b = other->GetPosition();
                const float x = a.x - b.x, y = a.y - b.y;

                if (x * x + y * y < closest) {
                    closest = x * x + y * y;
                    victim = other;
                }
            }
        }

        if (attacker && victim) {
            const uint32_t round = static_cast<uint32_t>(s_melee.turn);
            QaRound(attacker, victim, 0.03f + 0.02f * (round % 5), round % 5 == 0);
        }

        s_melee.next += std::max<uint32_t>(s_melee.every / static_cast<uint32_t>(count), 1);
    }
}

// MadosQABloodRound(attacker, victim, part, crit): one such round, for that part of the victim's health. 0: all absorbed.
int32_t Script_QaBloodRound(lua_State* L) {
    CGUnit_C* attacker = UnitArgument(L, 1);
    CGUnit_C* victim = UnitArgument(L, 2);

    if (attacker && victim) {
        QaRound(attacker, victim, static_cast<float>(lua_tonumber(L, 3)), lua_toboolean(L, 4) != 0);
    }

    lua_pushboolean(L, attacker && victim);
    return 1;
}

// MadosQABloodClock(hour, minute): the time of day this client shows, until the server tells it again. Films want light.
int32_t Script_QaBloodClock(lua_State* L) {
    WowTime time = g_clientGameTime;
    time.m_hour = static_cast<int32_t>(lua_tonumber(L, 1));
    time.m_minute = static_cast<int32_t>(lua_tonumber(L, 2));
    g_clientGameTime.GameTimeSetTime(time, true);
    return 0;
}

// MadosQABloodKind(unit): UnitBlood.dbc as the spray has it, 0 for none; and as the game has it.
int32_t Script_QaBloodKind(lua_State* L) {
    CGUnit_C* unit = UnitArgument(L, 1);
    const UnitBloodRec* record = unit ? unit->GetBloodRecord() : nullptr;
    lua_pushnumber(L, unit ? UnitBloodSpray::KindOf(unit) : -1.0);
    lua_pushnumber(L, record ? record->m_id : 0.0);
    return 2;
}
#endif

}

void UnitBloodSpray::RegisterCVars() {
    if (!s_bloodSpray) {
        s_bloodSpray = CVar::Register("bloodSpray", "Claude SPRAY: blood flies out of whoever is hit and lands on who stands in its way: 1 = on, 0 = off", 1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }
}

void UnitBloodSpray::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQABloodSpray", &Script_QaBloodSpray);
    FrameScript_RegisterFunction("MadosQABloodMelee", &Script_QaBloodMelee);
    FrameScript_RegisterFunction("MadosQABloodRound", &Script_QaBloodRound);
    FrameScript_RegisterFunction("MadosQABloodClock", &Script_QaBloodClock);
    FrameScript_RegisterFunction("MadosQABloodKind", &Script_QaBloodKind);
#endif
}

bool UnitBloodSpray::On() {
    return s_bloodSpray && s_bloodSpray->m_intValue != 0;
}

uint32_t UnitBloodSpray::KindOf(CGUnit_C* unit) {
    const UnitBloodRec* record = unit->GetBloodRecord();

    if (!record || record->m_id < 1 || record->m_id > 4) {
        return 0;
    }

    if (unit->m_obj->m_type & TYPEMASK_PLAYER) {
        return record->m_id;
    }

    const int32_t type = unit->GetCreatureType();

    if (type == 4 || type == 9 || type == 11 || type == 13) {   // elementals, machines, totems, gas clouds
        return 0;
    }

    const char* model = unit->m_modelData ? unit->m_modelData->m_modelName : nullptr;

    if (model) {
        for (const char* dry : {"skelet", "bone", "ghost", "wraith", "banshee", "\\lich.", "babylich.", "\\shade.", "\\wisp."}) {
            if (SStrStrI(model, dry)) {
                return 0;
            }
        }
    }

    return record->m_id;
}

void UnitBloodSpray::OnSwing(const ATTACKROUNDINFO& info) {
    if (!On()) {
        UnitBattleWear::OnBlow(info.m_target, info.m_attacker, info.m_damage, (info.m_hitInfo & 0x200) != 0, true);
    }
}

bool UnitBloodSpray::OnRound(CGUnit_C* victim, const ATTACKROUNDINFO& info) {
    if (!On()) {
        return false;
    }

    if (info.m_damage <= 0) {
        return true;        // all of it absorbed
    }

    const bool crit = (info.m_hitInfo & 0x200) != 0;

    if (Throw(Unit(info.m_attacker), victim, info.m_damage, crit, (info.m_hitInfo & 0x4) != 0)) {
        return true;
    }

    UnitBattleWear::OnBlow(info.m_target, info.m_attacker, info.m_damage, crit, true);
    return false;
}

void UnitBloodSpray::OnAbility(const WOWGUID& victim, const WOWGUID& attacker, int32_t damage, bool crit) {
    if (!On()) {
        UnitBattleWear::OnBlow(victim, attacker, damage, crit, false);
        return;
    }

    if (damage <= 0 || victim == attacker) {
        return;
    }

    const uint32_t left = UnitCrunch::UntilContact(Unit(attacker));
    s_waiting.push_back(Waiting{victim, attacker, damage, crit, FrameTime::s_curTimeMs + (left ? left + 60 : 0)});
}

namespace {

void Land(const Waiting& blow) {
    CGUnit_C* victim = Unit(blow.victim);
    CGUnit_C* attacker = Unit(blow.attacker);

    if (!victim || !attacker) {
        return;
    }

    const C3Vector a = victim->GetPosition(), b = attacker->GetPosition();
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;

    if (x * x + y * y + z * z <= kClose * kClose && !Throw(attacker, victim, blow.damage, blow.crit, false)) {
        UnitBattleWear::OnBlow(blow.victim, blow.attacker, blow.damage, blow.crit, false);
    }
}

}

void UnitBloodSpray::OnContact(CGUnit_C* attacker) {
    for (size_t i = 0; i < s_waiting.size();) {
        if (s_waiting[i].attacker == attacker->m_obj->m_guid) {
            const Waiting blow = s_waiting[i];
            s_waiting.erase(s_waiting.begin() + i);
            Land(blow);
        } else {
            i++;
        }
    }
}

void UnitBloodSpray::Update() {
    if (!On()) {
        if (s_count || s_warm || !s_waiting.empty()) {
            Clear();
        }

        return;
    }

    const uint32_t now = FrameTime::s_curTimeMs;
    const float seconds = std::min(now - s_lastUpdate, 100u) * 0.001f;
    s_lastUpdate = now;

#ifdef MADOS_DEV_CLIENT_AUTOMATION
    s_cost.sum += s_cost.frame;
    s_cost.most = std::max(s_cost.most, s_cost.frame);
    s_cost.frames++;
    s_cost.frame = 0.0;
    QaMelee();
    const Clock clock;
#endif

    // Abilities whose animation gave way to another before it landed, and those that had none.
    for (size_t i = 0; i < s_waiting.size();) {
        if (static_cast<int32_t>(now - s_waiting[i].until) >= 0) {
            const Waiting blow = s_waiting[i];
            s_waiting.erase(s_waiting.begin() + i);
            Land(blow);
        } else {
            i++;
        }
    }

    if (s_count) {
        Fly(seconds);
    }
}

void UnitBloodSpray::Render() {
    if (!On()) {
        if (s_texture) {
            HandleClose(reinterpret_cast<HOBJECT>(s_texture));
            s_texture = nullptr;
        }

        return;
    }

    if ((!s_count && s_warm >= kWarmFrames) || !CShaderEffect::s_enableShaders || !World::s_m2Scene || !CParticleEmitter2::s_indexBuf) {
        return;
    }

#ifdef MADOS_DEV_CLIENT_AUTOMATION
    const Clock clock;
#endif

    CShaderEffect* effect = CShaderEffectManager::GetEffect("Particle_Unlit");
    CGxTex* picture = Picture();
    s_warm = std::min(s_warm + 1, kWarmFrames);

    if (!effect || !picture) {
        return;
    }

    const uint32_t most = 4 * std::max(s_count, 1u);
    CGxBuf* buffer = g_theGxDevicePtr->BufStream(GxPoolTarget_Vertex, sizeof(CGxVertexPCT), most);
    auto* vertices = reinterpret_cast<CGxVertexPCT*>(g_theGxDevicePtr->BufLock(buffer));

    if (!vertices) {
        return;
    }

    const uint32_t count = Corners(vertices);
    g_theGxDevicePtr->BufUnlock(buffer, 0);
    buffer->m_hasData = 1;

    // The state and the shaders of the game's own unlit particles (CM2SceneRender::DrawParticle), so no pipeline of its own.
    CGxMatrixStack& views = g_theGxDevicePtr->m_xforms[GxXform_View];
    const C44Matrix view = views.m_mtx[views.m_level];
    const uint32_t shadow = CShaderEffect::s_shadowValue;
    g_theGxDevicePtr->RsPush();
    g_theGxDevicePtr->XformPush(GxXform_World);
    CGxMatrixStack& worlds = g_theGxDevicePtr->m_xforms[GxXform_World];
    worlds.m_dirty = 1;
    worlds.m_flags[worlds.m_level] &= ~CGxMatrixStack::F_Identity;
    worlds.m_mtx[worlds.m_level] = C44Matrix();

    GxRsSet(GxRs_DepthFunc, 0);
    GxRsSet(GxRs_PolygonOffset, 0);
    GxRsSet(GxRs_Lighting, 0);
    GxRsSet(GxRs_Fog, 0);
    GxRsSet(GxRs_ColorWrite, 15);
    GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(GxBlend_Alpha));
    GxRsSet(GxRs_Culling, 0);
    GxRsSet(GxRs_DepthTest, 1);
    GxRsSet(GxRs_DepthWrite, 0);
    g_theGxDevicePtr->RsSet(GxRs_Texture0, picture);
    g_theGxDevicePtr->RsSet(GxRs_Texture1, static_cast<CGxTex*>(nullptr));
    CShaderEffect::UpdateProjMatrix();
    effect->SetCurrent();
    CShaderEffect::SetLocalLighting(nullptr, 0, nullptr);
    CShaderEffect::SetLightingEnabled(0);
    CShaderEffect::s_shadowValue = 0;
    CShaderEffect::SetAlphaRef(0.0039215689f);

    // The fog the player stands in: none of this is far from there.
    const CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    const CM2Lighting* lighting = player && player->m_worldModel ? &player->m_worldModel->m_lighting : nullptr;

    if (lighting && lighting->m_fogScale > 0.0f) {
        const auto byte = [](float value) {
            return static_cast<uint8_t>(std::min(std::max(value, 0.0f), 1.0f) * 255.0f + 0.5f);
        };
        CImVector fog;
        fog.r = byte(lighting->m_fogColor.x);
        fog.g = byte(lighting->m_fogColor.y);
        fog.b = byte(lighting->m_fogColor.z);
        fog.a = 255;
        CShaderEffect::SetFogParams(lighting->m_fogStart, lighting->m_fogEnd, lighting->m_fogDensity, fog);
        CShaderEffect::SetFogEnabled(1);
    } else {
        CShaderEffect::SetFogEnabled(0);
    }

    CParticleEmitter2::RenderParticleVertices(buffer, GxVBF_PCT, count, count / 4 * 6);

    CShaderEffect::s_shadowValue = shadow;
    GxXformPop(GxXform_World);
    g_theGxDevicePtr->XformSetView(view);
    g_theGxDevicePtr->RsPop();
}

void UnitBloodSpray::Leave() {
    Clear();
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    s_melee = Melee{};
#endif
}
