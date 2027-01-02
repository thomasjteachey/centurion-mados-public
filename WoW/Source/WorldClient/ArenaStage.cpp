#include "WoW/Source/WorldClient/ArenaStage.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <thread>
#include <vector>
#include "Engine/Source/Base/Handle.h"
#include "Engine/Source/Base/Status.h"
#include "Engine/Source/Gx/CGxBuf.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/CGxTexFlags.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Gxu/Gxu.h"
#include "Engine/Source/Model2/M2Cache.h"
#include "Engine/Source/Model2/M2Light.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Services/GfxSingletonManager.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/ShaderEffect/ShaderEffect.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/Tempest/CAaSphere.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/CreatureDisplayInfoExtraRec.h"
#include "WoW/Source/DB/Rec/CreatureDisplayInfoRec.h"
#include "WoW/Source/DB/Rec/CreatureModelDataRec.h"
#include "WoW/Source/DB/Rec/ItemDisplayInfoRec.h"
#include "WoW/Source/DB/Rec/ItemRec.h"
#include "WoW/Source/DB/Rec/LightRec.h"
#include "WoW/Source/DB/Rec/MapRec.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/DB/Rec/SpellVisualKitRec.h"
#include "WoW/Source/Glue/CharacterFightBots.h"
#include "WoW/Source/Glue/CharacterFightLooks.h"
#include "WoW/Source/Glue/CharacterFightScene.h"
#include "WoW/Source/Object/ObjectClient/Types.h"
#include "WoW/Source/WorldClient/ArenaGround.h"
#include "WoW/Source/WorldClient/DayNight.h"
#include "WoW/Source/WorldClient/DayNight__DNInfo.h"
#include "WoW/Source/WowServices/RealmConnection.h"

namespace ArenaStage {
namespace {
using namespace CharacterFightLooks;

constexpr uint32_t kBase = 85;                  // of the realm's digits
constexpr uint32_t kTick = 200;                 // ms between two lines of who stands where
constexpr uint32_t kMean = 500;                 // the camera is where it was on average for so long
constexpr uint32_t kBehind = 500;               // what happens is shown so much later: then the next place of everybody is known
constexpr float kBlink = 60.0f;                 // yards a second: he did not run that, he is there at once
constexpr float kStep = 0.02f;
constexpr float kLeap = 45.0f;                  // yards between two lines: he did not walk that
constexpr uint32_t kFrameEvery = 32;            // ms between two pictures
constexpr uint32_t kFrameOften = 15;            // where that costs next to nothing
constexpr size_t kMostActors = 400;
constexpr size_t kMostBodies = 48;              // kept; those out of the picture go first
constexpr float kReach = 155.0f;                // yards of scenery
constexpr float kFurther = 55.0f;               // from its middle: then a new piece
constexpr size_t kMostDoodads = 220;
constexpr float kFogFrom = 70.0f;
constexpr float kFogTo = 150.0f;
constexpr float kNear = 0.3f;
constexpr float kFar = 400.0f;
constexpr float kFov = 0.82f;                   // from top to bottom
constexpr float kAspect = 16.0f / 9.0f;
constexpr float kRun = 7.0f;
constexpr uint32_t kTorso = 4;                  // the bone the upper body hangs on
constexpr int32_t kArrow = 2512;
constexpr int32_t kBullet = 2516;
constexpr float kDraw = 0.5f;                   // seconds until the arrow leaves the bow
constexpr float kForever = 1.0e6f;

enum Doing : uint8_t {
    Nothing,
    Sits,
    Stunned,
    Swims,
    Falls,
};

struct Sample {
    uint32_t time;
    C3Vector at;
    float facing;
    uint8_t how;                                // health 0 to 20, 21 more with a flag, 42 more in combat
    uint8_t doing;
};

struct Shot {
    uint32_t time;
    uint32_t number;
    C3Vector eye;
    C3Vector focus;
};

struct Aura {
    int32_t spell;
    uint32_t until;                             // 0: endless
};

struct Actor {
    bool told = false;                          // the realm has said what he looks like
    std::string looks;
    CHARACTER_INFO info;
    bool person = false;                        // with a body of his own; else `own` is all of him
    Body body = {};
    Body next = {};                             // other clothes, until they are on
    bool dress = false;
    Shape own = {};
    bool equipped = false;
    Shape turned = {};
    Shape mount = {};
    int32_t display = 0;
    int32_t mountDisplay = 0;
    float size = 1.0f;
    float displayScale = 0.0f;                  // of a creature with a person's body; 0: the race's

    std::vector<Sample> samples;
    uint32_t gone = 0;                          // since when he is not in the picture; 0: he is
    bool shown = false;
    CM2Model* model = nullptr;                  // the one he was drawn with last
    C3Vector at;
    C3Vector mountAt;                           // when its bones were reckoned
    float facing = 0.0f;
    float speed = 0.0f;
    float health = 1.0f;
    bool alive = true;
    bool flag = false;
    bool combat = false;
    uint8_t doing = Nothing;
    float alpha = 0.0f;
    uint32_t animation = ~0u;
    float animationSpeed = 1.0f;
    bool runs = false;
    bool walks = false;                         // slowly
    bool falls = false;
    float turning = 0.0f;                       // radians a second, on average
    uint32_t mountAnimation = ~0u;
    float busy = 0.0f;                          // seconds the blow or the gesture still takes
    float torso = 0.0f;
    int32_t spell = 0;                          // he is casting
    float castLeft = 0.0f;
    uint32_t castPose = ANIM_READY_SPELL_DIRECTED;
    bool lies = false;
    std::vector<Aura> auras;
    float veil = 1.0f;                          // how much of him is to be seen: less of who sneaks or is invisible
    bool sneaks = false;
    Tag tag = {};
};

struct Deed {
    uint32_t due;
    char what;
    uint32_t n;
    int32_t a;
    int32_t b;
    int32_t c;
};

struct Missile {
    CharacterFightScene::Thing thing;
    uint32_t from;
    int32_t target;
    int32_t impactKit;
    float scale;
    float speed;                                // yards a second
    float draw;                                 // seconds until it leaves the weapon
    float left;                                 // and then at most
    C3Vector at;
    bool sent;
};

struct Mesh {
    CTexture* texture;
    uint8_t blend;
    bool atlas;
    bool bothSides;
    bool foggy;
    uint8_t order;
    CGxPool* vertexPool;
    CGxPool* indexPool;
    CGxBuf* vertices;
    CGxBuf* indices;
    uint32_t vertexCount;
    uint32_t indexCount;
    C3Vector middle;                            // of what is in it, from the place's middle
    float radius;
};

struct Doodad {
    std::string file;
    C44Matrix at;
    CM2Model* model;
    float scale;
};

// A piece of scenery on the graphics card.
struct Scenery {
    C3Vector middle;
    std::vector<Mesh> meshes;
    std::vector<Doodad> doodads;
    std::vector<uint32_t> atlasPixels;
    uint32_t atlasHigh = 0;
    CTexture* atlas = nullptr;
};

struct Work {
    std::thread thread;
    std::atomic<bool> stop{false};
    std::atomic<bool> done{false};
    bool good = false;
    int32_t map = -1;
    ArenaGround::Place place;
    size_t uploaded = 0;
    std::unique_ptr<Scenery> scenery;
};

struct Target {
    CTexture* texture = nullptr;
    bool drawn = false;
};

CM2Scene* s_scene;
int32_t s_map = -1;
std::unique_ptr<Actor> s_actors[kMostActors];
std::vector<Shot> s_shots;
std::vector<Deed> s_deeds;
std::vector<Missile> s_missiles;
uint32_t s_told;                                // the time given to the last line
uint32_t s_drawn;                               // when the last picture was made
std::unique_ptr<Scenery> s_scenery;
std::unique_ptr<Work> s_work;
int32_t s_sceneryMap = -1;
uint32_t s_sceneryAsked;                        // since when nothing has been there to be seen
Target s_targets[3];                            // from small to large
int32_t s_target = -1;
int32_t s_size = 1;
CTexture* s_white;
CTexture* s_shadow;

C3Vector s_eye;
float s_room = 0.08f;                            // of the picture's height, over the names
float s_lift = 0.0f;                             // how far the camera looks up so that the names are in the picture
uint32_t s_lifted = ~0u;                         // the shot that is for
C3Vector s_ahead;
C3Vector s_right;
C3Vector s_up;
C3Vector s_sunColor;
C3Vector s_ambient;
C3Vector s_from;                                // where the sun stands
C3Vector s_sky[5];                              // from the top to the horizon
C3Vector s_fog;

// What Begin keeps for End.
CGxTex* s_savedTarget;
C44Matrix s_savedView;
C44Matrix s_savedProjection;
float s_savedPort[6];
int32_t s_savedFog;
LARGE_INTEGER s_began;

float s_cost;                                   // ms, on average
float s_worst;
uint32_t s_models;
uint32_t s_meshes;
uint32_t s_people;
uint32_t s_running;
uint32_t s_veiled;
uint32_t s_laid;                                // sparks laid on the ground so far
uint32_t s_begun;                               // how often an animation of the whole body was begun
bool s_often;
char s_lacks[160];
char s_report[256];

template <typename List, typename Test>
void EraseIf(List& list, Test test) {
    list.erase(std::remove_if(list.begin(), list.end(), test), list.end());
}

float Random() {
    return rand() / (RAND_MAX + 1.0f);
}

float Towards(float value, float target, float step) {
    return value < target ? std::min(value + step, target) : std::max(value - step, target);
}

float Wrapped(float angle) {
    angle = fmodf(angle + 3.14159265f, 6.2831853f);
    return (angle < 0.0f ? angle + 6.2831853f : angle) - 3.14159265f;
}

float Length(const C3Vector& v) {
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

C3Vector Cross(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

void Free(CTexture*& texture) {
    if (texture) {
        HandleClose(reinterpret_cast<HOBJECT>(texture));
        texture = nullptr;
    }
}

// Sparks that lie on the ground, like the frost around a Frost Nova, ask how high it is. The world would answer for the place
// in its own map; here it is where the nearest fighter stands.
int32_t Floor(const C3Vector& at, float& height, void*) {
    const Actor* best = nullptr;
    float nearest = 30.0f;
    for (const auto& one : s_actors) {
        if (one && one->shown && one->doing != Falls && fabsf(one->at.z - at.z) < 15.0f) {
            const float away = hypotf(one->at.x - at.x, one->at.y - at.y);
            if (away < nearest) {
                best = one.get();
                nearest = away;
            }
        }
    }
    if (!best) {
        return 0;
    }
    height = best->at.z;
    s_laid++;
    return 1;
}

// The stage is there only for this thread and only while one of these is.
struct OnStage {
    decltype(ParticleSystemManager::sm_projectCallback) floor = ParticleSystemManager::sm_projectCallback;
    OnStage() {
        CharacterFightScene::Into(s_scene);
        ParticleSystemManager::sm_projectCallback = &Floor;
    }
    ~OnStage() {
        CharacterFightScene::Into(nullptr);
        ParticleSystemManager::sm_projectCallback = floor;
    }
};

// ---------------------------------------------------------------- light

C3Vector Color(const CImVector& c) {
    return C3Vector(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f);
}

CImVector Packed(const C3Vector& c, float alpha = 1.0f) {
    const auto byte = [](float v) { return static_cast<uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return CImVector(byte(c.z), byte(c.y), byte(c.x), byte(alpha));
}

// The light of noon at that place, as its own table has it. A fight at night would be a dark screen.
void FindLight(int32_t map, const C3Vector& at) {
    const LightRec* best = nullptr;
    const LightRec* whole = nullptr;
    float nearest = 0.0f;
    for (int32_t i = 0; i < g_lightDB.m_numRecords; i++) {
        const LightRec* light = &g_lightDB.m_records[i];
        if (light->m_continentID != map) {
            continue;
        }
        const C3Vector middle(light->m_gameCoords[0], light->m_gameCoords[1], light->m_gameCoords[2]);
        if (middle.x == 0.0f && middle.y == 0.0f && middle.z == 0.0f) {
            whole = light;
            continue;
        }
        const float away = Length(middle - at);
        if (away < light->m_gameFalloffStart && (!best || away < nearest)) {
            best = light;
            nearest = away;
        }
    }
    best = best ? best : whole ? whole : g_lightDB.GetRecord(1);
    const LightParamsRec* params = best ? DayNight::GetLightParams(best, 0) : nullptr;
    const auto band = [&](int32_t n) { return Color(DayNight::LoadLightIntBand(1440.0f, params, n)); };
    s_from = C3Vector(0.4f, 0.35f, 0.85f);
    s_from = s_from * (1.0f / Length(s_from));
    s_sunColor = band(0);
    s_ambient = band(1);
    for (int32_t i = 0; i < 5; i++) {
        s_sky[i] = band(2 + i);
    }
    s_fog = band(7);
    // Never so dark that nobody is to be seen.
    const float bright = Dot(s_ambient, C3Vector(0.3f, 0.59f, 0.11f)) + 0.6f * Dot(s_sunColor, C3Vector(0.3f, 0.59f, 0.11f));
    if (bright < 0.55f) {
        s_ambient += C3Vector(0.55f - bright, 0.55f - bright, 0.55f - bright);
    }
}

void Light(CM2Model*, CM2Lighting* lighting, void*) {
    lighting->AddAmbient(s_ambient);
    lighting->AddDiffuse(s_sunColor, -s_from);
    lighting->SetFog(s_fog, kFogFrom, kFogTo);
}

// Above the horizon from 0 to 1.57.
C3Vector SkyAt(float high) {
    static const float s_steps[6] = { 1.5f, 0.8f, 0.4f, 0.17f, 0.05f, -0.02f };
    C3Vector above = s_sky[0];
    for (int32_t i = 1; i < 6; i++) {
        const C3Vector below = i < 5 ? s_sky[i] : s_fog;
        if (high >= s_steps[i]) {
            const float part = std::clamp((high - s_steps[i]) / (s_steps[i - 1] - s_steps[i]), 0.0f, 1.0f);
            return below * (1.0f - part) + above * part;
        }
        above = below;
    }
    return s_fog;
}

// ---------------------------------------------------------------- scenery

void AtlasTexels(EGxTexCommand command, uint32_t, uint32_t, uint32_t, uint32_t level, void* userArg, uint32_t& stride, const void*& texels) {
    if (command == GxTex_Latch) {
        const auto& pixels = *static_cast<std::vector<uint32_t>*>(userArg);
        stride = ArenaGround::ATLAS * sizeof(uint32_t);
        texels = level || pixels.empty() ? nullptr : pixels.data();
    }
}

void SmallTexels(EGxTexCommand command, uint32_t w, uint32_t, uint32_t, uint32_t level, void* userArg, uint32_t& stride, const void*& texels) {
    if (command == GxTex_Latch) {
        stride = w * sizeof(uint32_t);
        texels = level ? nullptr : userArg;
    }
}

CGxTex* White() {
    static uint32_t s_pixels[64];
    if (!s_white) {
        std::fill(std::begin(s_pixels), std::end(s_pixels), ~0u);
        s_white = TextureCreate(8, 8, GxTex_Argb8888, GxTex_Argb8888, CGxTexFlags(GxTex_Linear), s_pixels, &SmallTexels, "ArenaWhite", 0);
    }
    return s_white ? TextureGetGxTex(s_white, 1, nullptr) : nullptr;
}

CGxTex* Shadow() {
    static uint32_t s_pixels[64 * 64];
    if (!s_shadow) {
        for (int32_t y = 0; y < 64; y++) {
            for (int32_t x = 0; x < 64; x++) {
                const float away = hypotf(x - 31.5f, y - 31.5f) / 31.0f;
                const float part = std::clamp((1.0f - away) / 0.7f, 0.0f, 1.0f);
                s_pixels[y * 64 + x] = static_cast<uint32_t>(part * part * (3.0f - 2.0f * part) * 255.0f) << 24 | 0xFFFFFF;
            }
        }
        s_shadow = TextureCreate(64, 64, GxTex_Argb8888, GxTex_Argb8888, CGxTexFlags(GxTex_Linear), s_pixels, &SmallTexels, "ArenaShadow", 0);
    }
    return s_shadow ? TextureGetGxTex(s_shadow, 1, nullptr) : nullptr;
}

void Drop(Mesh& mesh) {
    for (CGxBuf** buf : { &mesh.vertices, &mesh.indices }) {
        if (*buf) {
            g_theGxDevicePtr->BufDestroy(*buf);
            *buf = nullptr;
        }
    }
    for (CGxPool** pool : { &mesh.vertexPool, &mesh.indexPool }) {
        if (*pool) {
            g_theGxDevicePtr->PoolDestroy(*pool);
            *pool = nullptr;
        }
    }
    Free(mesh.texture);
}

void Drop(std::unique_ptr<Scenery>& scenery) {
    if (scenery) {
        for (Mesh& mesh : scenery->meshes) {
            Drop(mesh);
        }
        for (Doodad& doodad : scenery->doodads) {
            if (doodad.model) {
                doodad.model->Release();
            }
        }
        Free(scenery->atlas);
        scenery.reset();
    }
}

void DropWork() {
    if (s_work) {
        s_work->stop = true;
        if (s_work->thread.joinable()) {
            s_work->thread.join();
        }
        Drop(s_work->scenery);
        s_work.reset();
    }
}

CGxBuf* Filled(CGxPool*& pool, EGxPoolTarget target, uint32_t itemSize, uint32_t count, const void* from) {
    pool = g_theGxDevicePtr->PoolCreate(target, GxPoolUsage_Static, itemSize * count, GxPoolHintBit_Unk0, "ArenaStage");
    CGxBuf* buf = pool ? g_theGxDevicePtr->BufCreate(pool, itemSize, count, 0) : nullptr;
    char* to = buf ? g_theGxDevicePtr->BufLock(buf) : nullptr;
    if (!to) {
        return buf;
    }
    memcpy(to, from, static_cast<size_t>(itemSize) * count);
    g_theGxDevicePtr->BufUnlock(buf, 0);
    buf->m_hasData = 1;
    return buf;
}

Mesh Uploaded(ArenaGround::Mesh& from) {
    Mesh mesh = {};
    mesh.blend = from.blend;
    mesh.atlas = from.atlas;
    mesh.bothSides = from.bothSides;
    mesh.foggy = from.foggy;
    mesh.order = from.order;
    if (from.vertices.empty() || from.indices.empty()) {
        return mesh;
    }
    C3Vector low(1e9f, 1e9f, 1e9f);
    C3Vector high(-1e9f, -1e9f, -1e9f);
    for (ArenaGround::Vertex& vertex : from.vertices) {
        low = C3Vector(std::min(low.x, vertex.p.x), std::min(low.y, vertex.p.y), std::min(low.z, vertex.p.z));
        high = C3Vector(std::max(high.x, vertex.p.x), std::max(high.y, vertex.p.y), std::max(high.z, vertex.p.z));
        CImVector color;
        memcpy(&color, &vertex.color, 4);
        GxFormatColor(color);
        memcpy(&vertex.color, &color, 4);
    }
    mesh.middle = (low + high) * 0.5f;
    mesh.radius = Length(high - low) * 0.5f;
    if (!from.texture.empty()) {
        CStatus status;
        mesh.texture = TextureCreate(from.texture.c_str(), CGxTexFlags(GxTex_LinearMipLinear, 1, 1), &status, 0);
    }
    mesh.vertexCount = static_cast<uint32_t>(from.vertices.size());
    mesh.indexCount = static_cast<uint32_t>(from.indices.size());
    mesh.vertices = Filled(mesh.vertexPool, GxPoolTarget_Vertex, sizeof(ArenaGround::Vertex), mesh.vertexCount, from.vertices.data());
    mesh.indices = Filled(mesh.indexPool, GxPoolTarget_Index, sizeof(uint16_t), mesh.indexCount, from.indices.data());
    return mesh;
}

// Reads the piece of the map around the camera and brings it to the graphics card, a little with every picture.
void Scene(const C3Vector& focus) {
    const bool have = s_scenery && s_sceneryMap == s_map;
    if (!s_work && (!have || Length(s_scenery->middle - focus) > kFurther)) {
        const MapRec* rec = g_mapDB.GetRecord(s_map);
        if (!rec || !rec->m_directory) {
            return;
        }
        FindLight(s_map, focus);
        s_work = std::make_unique<Work>();
        s_work->map = s_map;
        ArenaGround::Sun sun;
        sun.from = s_from;
        sun.color = s_sunColor;
        sun.ambient = s_ambient;
        s_work->thread = std::thread([work = s_work.get(), directory = std::string(rec->m_directory), focus, sun] {
            work->good = ArenaGround::Build(directory, focus, kReach, sun, work->stop, work->place);
            work->done = true;
        });
    }
    if (s_work && s_work->done) {
        if (s_work->thread.joinable()) {
            s_work->thread.join();
        }
        if (s_work->map != s_map) {
            DropWork();
            return;
        }
        if (!s_work->scenery) {
            s_work->scenery = std::make_unique<Scenery>();
            s_work->scenery->middle = s_work->good ? s_work->place.middle : focus;
            s_work->scenery->atlasPixels = std::move(s_work->place.atlas);
            s_work->scenery->atlasHigh = s_work->place.atlasHigh;
        }
        Scenery& scenery = *s_work->scenery;
        size_t vertices = 0;
        for (; s_work->uploaded < s_work->place.meshes.size() && vertices < 16000; s_work->uploaded++) {
            vertices += s_work->place.meshes[s_work->uploaded].vertices.size();
            scenery.meshes.push_back(Uploaded(s_work->place.meshes[s_work->uploaded]));
        }
        if (s_work->uploaded < s_work->place.meshes.size()) {
            return;
        }
        std::stable_sort(scenery.meshes.begin(), scenery.meshes.end(), [](const Mesh& a, const Mesh& b) { return a.order < b.order; });
        const size_t count = std::min(s_work->place.doodads.size(), kMostDoodads);
        for (size_t i = 0; i < count; i++) {
            const ArenaGround::Doodad& from = s_work->place.doodads[i];
            scenery.doodads.push_back({ from.file, from.at, nullptr, Length(C3Vector(from.at.a0, from.at.a1, from.at.a2)) });
        }
        // What stands in both pieces need not be made again.
        if (s_scenery && s_sceneryMap == s_map) {
            for (Doodad& old : s_scenery->doodads) {
                for (Doodad& doodad : scenery.doodads) {
                    if (old.model && !doodad.model && doodad.file == old.file && fabsf(doodad.at.d0 - old.at.d0) + fabsf(doodad.at.d1 - old.at.d1) < 0.01f) {
                        doodad.model = old.model;
                        old.model = nullptr;
                        break;
                    }
                }
            }
        }
        Drop(s_scenery);
        s_scenery = std::move(s_work->scenery);
        s_sceneryMap = s_map;
        s_work.reset();
    }
    // A few at a time: each may have files to be read.
    if (s_scenery) {
        int32_t made = 0;
        for (Doodad& doodad : s_scenery->doodads) {
            if (!doodad.model) {
                doodad.model = s_scene->CreateModel(doodad.file.c_str(), 0);
                if (!doodad.model) {
                    doodad.file.clear();
                    continue;
                }
                doodad.model->SetWorldTransform(doodad.at);
                doodad.model->m_fFlags |= 0x8 | 0x10000;
                doodad.model->m_lightingCallback = &Light;
                doodad.model->SetBoneSequence(0xFFFFFFFF, 0, 0xFFFFFFFF, 0, 1.0f, 1, 1);
                if (++made >= 6) {
                    break;
                }
            }
        }
        EraseIf(s_scenery->doodads, [](const Doodad& one) { return one.file.empty(); });
    }
}

// Is a ball in the picture?
bool InView(const C3Vector& at, float radius) {
    const C3Vector way = at - s_eye;
    const float deep = Dot(way, s_ahead);
    if (deep < -radius || deep > kFogTo + radius) {
        return false;
    }
    const float high = tanf(kFov * 0.5f);
    const float wide = high * kAspect;
    return fabsf(Dot(way, s_up)) < deep * high + radius * sqrtf(1.0f + high * high) && fabsf(Dot(way, s_right)) < deep * wide + radius * sqrtf(1.0f + wide * wide);
}

// Plain vertices for what is made anew with every picture.
struct Sheet {
    std::vector<C3Vector> positions;
    std::vector<C2Vector> coords;
    std::vector<CImVector> colors;
    std::vector<uint16_t> indices;

    void Corner(const C3Vector& at, float u, float v, const CImVector& color) {
        positions.push_back(at);
        coords.push_back(C2Vector(u, v));
        colors.push_back(color);
    }

    void Close() {
        const uint16_t first = static_cast<uint16_t>(positions.size() - 4);
        for (const uint16_t i : { 0, 1, 2, 2, 1, 3 }) {
            indices.push_back(first + i);
        }
    }

    void Draw(CGxTex* texture) {
        if (texture && !indices.empty()) {
            const C3Vector normal(0.0f, 0.0f, 1.0f);
            g_theGxDevicePtr->RsSet(GxRs_Texture0, texture);
            GxPrimLockVertexPtrs(static_cast<uint32_t>(positions.size()), positions.data(), sizeof(C3Vector), &normal, 0, colors.data(), sizeof(CImVector),
                nullptr, 0, coords.data(), sizeof(C2Vector), nullptr, 0);
            GxDrawLockedElements(GxPrim_Triangles, static_cast<uint32_t>(indices.size()), indices.data());
            GxPrimUnlockVertexPtrs();
        }
    }
};

void Plain() {
    GxRsSet(GxRs_VertexShader, 0);
    GxRsSet(GxRs_PixelShader, 0);
    GxRsSet(GxRs_Culling, 0);
    GxRsSet(GxRs_Fog, 0);
    GxRsSet(GxRs_Lighting, 0);
    GxRsSet(GxRs_ColorOp0, 0);
    GxRsSet(GxRs_AlphaOp0, 0);
    GxRsSet(GxRs_TextureShader0, 1);
    GxRsSet(GxRs_ColorWrite, 15);
    GxRsSet(GxRs_AlphaRef, 0);
    g_theGxDevicePtr->RsSet(GxRs_Texture1, static_cast<CGxTex*>(nullptr));
}

void DrawSky() {
    Plain();
    GxRsSet(GxRs_DepthTest, 0);
    GxRsSet(GxRs_DepthWrite, 0);
    GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(GxBlend_Opaque));
    // A wall of colour around the camera, fine enough for the steps of the sky.
    Sheet sky;
    constexpr int32_t kRows = 14;
    constexpr int32_t kColumns = 6;
    const float high = tanf(kFov * 0.5f) * 1.02f;
    const float wide = high * kAspect;
    const auto corner = [&](int32_t column, int32_t row) {
        C3Vector way = s_ahead + s_right * (wide * (column * 2.0f / kColumns - 1.0f)) + s_up * (high * (1.0f - row * 2.0f / kRows));
        way = way * (1.0f / Length(way));
        sky.Corner(way * 50.0f, 0.5f, 0.5f, Packed(SkyAt(asinf(std::clamp(way.z, -1.0f, 1.0f)))));
    };
    for (int32_t row = 0; row < kRows; row++) {
        for (int32_t column = 0; column < kColumns; column++) {
            corner(column, row);
            corner(column + 1, row);
            corner(column, row + 1);
            corner(column + 1, row + 1);
            sky.Close();
        }
    }
    sky.Draw(White());
}

void DrawMeshes(bool solid) {
    if (!s_scenery) {
        return;
    }
    Scenery& scenery = *s_scenery;
    if (!scenery.atlas && scenery.atlasHigh) {
        scenery.atlas = TextureCreate(ArenaGround::ATLAS, scenery.atlasHigh, GxTex_Argb8888, GxTex_Argb8888, CGxTexFlags(GxTex_Linear), &scenery.atlasPixels, &AtlasTexels, "ArenaAtlas", 0);
    }
    CGxTex* atlas = scenery.atlas ? TextureGetGxTex(scenery.atlas, 1, nullptr) : nullptr;
    CGxTex* white = White();
    Plain();
    GxRsSet(GxRs_DepthTest, 1);
    GxRsSet(GxRs_FogStart, kFogFrom);
    GxRsSet(GxRs_FogEnd, kFogTo);
    const CImVector fog = Packed(s_fog);
    int32_t fogColor;
    memcpy(&fogColor, &fog, 4);
    GxRsSet(GxRs_FogColor, fogColor);
    C44Matrix world;
    world.Translate(scenery.middle - s_eye);
    g_theGxDevicePtr->XformPushAndSet(GxXform_World, world);
    for (const Mesh& mesh : scenery.meshes) {
        // The ground's layers lie on each other and belong to what is solid.
        const bool early = mesh.atlas || mesh.blend <= ArenaGround::KEY;
        if (early != solid || !mesh.vertices || !mesh.indices || !InView(scenery.middle + mesh.middle, mesh.radius)) {
            continue;
        }
        CGxTex* texture = white;
        if (mesh.texture) {
            if (!TextureIsLoaded(mesh.texture)) {
                TextureGetGxTex(mesh.texture, 0, nullptr);
                if (mesh.atlas || mesh.blend != ArenaGround::OPAQUE_) {
                    continue;
                }
            } else {
                texture = TextureGetGxTex(mesh.texture, 0, nullptr);
            }
        }
        if (!texture || (mesh.atlas && !atlas)) {
            continue;
        }
        GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(mesh.blend));
        GxRsSet(GxRs_AlphaRef, mesh.blend == ArenaGround::KEY ? 128 : 0);
        GxRsSet(GxRs_DepthWrite, mesh.blend <= ArenaGround::KEY ? 1 : 0);
        GxRsSet(GxRs_Culling, mesh.bothSides ? 0 : 1);
        GxRsSet(GxRs_Fog, mesh.foggy && mesh.blend != ArenaGround::ADD ? 1 : 0);
        g_theGxDevicePtr->RsSet(GxRs_Texture0, texture);
        GxRsSet(GxRs_AlphaOp0, mesh.atlas ? 3 : 0);
        g_theGxDevicePtr->RsSet(GxRs_Texture1, mesh.atlas ? atlas : static_cast<CGxTex*>(nullptr));
        if (mesh.atlas) {
            GxRsSet(GxRs_TextureShader1, 1);
            GxRsSet(GxRs_ColorOp1, 3);
            GxRsSet(GxRs_AlphaOp1, 0);
        }
        GxPrimVertexPtr(mesh.vertices, GxVBF_PCT2);
        g_theGxDevicePtr->PrimIndexPtr(mesh.indices);
        CGxBatch batch;
        batch.m_primType = GxPrim_Triangles;
        batch.m_start = 0;
        batch.m_count = mesh.indexCount;
        batch.m_minIndex = 0;
        batch.m_maxIndex = static_cast<uint16_t>(mesh.vertexCount - 1);
        g_theGxDevicePtr->Draw(&batch, 1);
        s_meshes++;
    }
    GxXformPop(GxXform_World);
}

// Enough of it is there to be shown.
bool SceneryReady(uint32_t now) {
    if (!s_sceneryAsked) {
        s_sceneryAsked = std::max(now, 1u);
    }
    if (now - s_sceneryAsked > 4000) {
        return true;
    }
    if (!s_scenery || s_sceneryMap != s_map) {
        return false;
    }
    size_t missing = 0;
    for (const Mesh& mesh : s_scenery->meshes) {
        if (mesh.texture && !TextureIsLoaded(mesh.texture)) {
            TextureGetGxTex(mesh.texture, 0, nullptr);
            missing++;
        }
    }
    return missing * 10 <= s_scenery->meshes.size();
}

// ---------------------------------------------------------------- fighters

Actor* Find(int32_t n) {
    return n >= 0 && n < static_cast<int32_t>(kMostActors) ? s_actors[n].get() : nullptr;
}

Shape* ShapeOf(Actor& actor) {
    return actor.display && Seen(actor.turned) ? &actor.turned : actor.person ? nullptr : &actor.own;
}

CM2Model* ModelOf(Actor& actor) {
    const Shape* shape = ShapeOf(actor);
    return shape ? (Seen(*shape) ? shape->thing.model : nullptr) : actor.body.component && actor.body.complete ? actor.body.thing.model : nullptr;
}

float ScaleOf(Actor& actor) {
    const Shape* shape = ShapeOf(actor);
    return (shape ? shape->scale : actor.displayScale > 0.0f ? actor.displayScale : actor.body.scale) * actor.size;
}

float HeightOf(Actor& actor) {
    if (!ShapeOf(actor)) {
        return actor.body.height * actor.size;
    }
    const float high = actor.model && actor.model->IsLoaded(0, 0) ? actor.model->GetBoundingBox().t.z : 2.0f;
    return std::clamp(high * ScaleOf(actor), 0.8f, 12.0f);
}

Hold HoldOf(Actor& actor) {
    return ShapeOf(actor) ? HOLD_FISTS : actor.body.hold;
}

C3Vector Chest(Actor& actor) {
    return C3Vector(actor.at.x, actor.at.y, actor.at.z + std::min(HeightOf(actor), 5.0f) * 0.6f);
}

void Play(Actor& actor, uint32_t animation, float speed, bool again) {
    if (!actor.model) {
        return;
    }
    // Another speed must not begin it anew, or the legs never get beyond the first step.
    if (!again && actor.animation == animation) {
        if (fabsf(actor.animationSpeed - speed) > 0.03f) {
            actor.animationSpeed = speed;
            actor.model->SetBoneSequenceSpeed(0xFFFFFFFF, speed);
        }
        return;
    }
    actor.animation = animation;
    actor.animationSpeed = speed;
    s_begun++;
    actor.model->SetBoneSequence(0xFFFFFFFF, animation, 0xFFFFFFFF, 0, speed, 1, 1);
}

float LengthOf(CM2Model* model, uint32_t animation) {
    M2SequenceInfo info;
    info.Clear();
    model->GetSequenceInfo(animation, 0, info);
    return info.m_duration ? info.m_duration * 0.001f : 1.0f;
}

void FreeTorso(Actor& actor) {
    if (actor.torso > 0.0f && actor.model && actor.model->BoneHasParent(kTorso)) {
        actor.model->UnsetBoneSequence(kTorso, 1, 1);
    }
    actor.torso = 0.0f;
}

bool Runs(const Actor& actor) {
    return actor.runs;
}

// A blow or a gesture. Whoever runs does it with the upper body alone.
void Act(Actor& actor, uint32_t animation, float most) {
    if (!actor.model || !actor.alive || actor.doing == Stunned || !actor.model->HasSequence(animation)) {
        return;
    }
    const float length = std::min(most, LengthOf(actor.model, animation));
    if (!Runs(actor) && !actor.mountDisplay && actor.doing == Nothing) {
        FreeTorso(actor);
        Play(actor, animation, 1.0f, true);
        actor.busy = length;
    } else if (actor.model->BoneHasParent(kTorso)) {
        actor.model->SetBoneSequence(kTorso, animation, 0xFFFFFFFF, 0, 1.0f, 1, 1);
        actor.torso = length;
    }
}

uint32_t ReadyAnimation(Actor& actor) {
    if (!actor.combat) {
        return ANIM_STAND;
    }
    switch (HoldOf(actor)) {
        case HOLD_FISTS: return ANIM_READY_UNARMED;
        case HOLD_TWO: return ANIM_READY_2H;
        case HOLD_LONG: return ANIM_READY_2HL;
        case HOLD_BOW: return ANIM_READY_BOW;
        case HOLD_GUN: return ANIM_READY_RIFLE;
        default: return ANIM_READY_1H;
    }
}

uint32_t BlowAnimation(Actor& actor, bool left) {
    switch (HoldOf(actor)) {
        case HOLD_PAIR: return left ? ANIM_ATTACK_OFF : ANIM_ATTACK_1H;
        case HOLD_TWO: return ANIM_ATTACK_2H;
        case HOLD_LONG: return ANIM_ATTACK_2HL;
        case HOLD_ONE: return ANIM_ATTACK_1H;
        default: return left && !ShapeOf(actor) ? ANIM_ATTACK_UNARMED_OFF : ANIM_ATTACK_UNARMED;
    }
}

void StopCast(Actor& actor) {
    if (actor.spell) {
        if (actor.model) {
            CharacterFightScene::Hide(actor.model, actor.spell);
        }
        actor.spell = 0;
        actor.castLeft = 0.0f;
    }
}

void ShowAura(Actor& actor, const Aura& aura, uint32_t now) {
    if (actor.model && actor.alive) {
        CharacterFightScene::Show(actor.model, CharacterFightScene::Find(aura.spell).stateKit, aura.until ? static_cast<int32_t>(aura.until - now) * 0.001f : kForever, -aura.spell);
    }
}

// Sneaking and invisibility: the realm tells of them only where they may be seen, in a saved match.
void Veil(Actor& actor) {
    constexpr int32_t kModStealth = 16;
    constexpr int32_t kFade = 14;               // what a kit does with the body, as in CGUnit_C
    constexpr float kLeast = 0.35f;             // less is nothing at all from the stands
    actor.veil = 1.0f;
    actor.sneaks = false;
    for (const Aura& aura : actor.auras) {
        SpellRec spell;
        if (g_spellDB.GetRecord(aura.spell, &spell)) {
            actor.sneaks |= std::find(std::begin(spell.m_effectAura), std::end(spell.m_effectAura), kModStealth) != std::end(spell.m_effectAura);
        }
        const int32_t id = CharacterFightScene::Find(aura.spell).stateKit;
        const SpellVisualKitRec* kit = id > 0 ? g_spellVisualKitDB.GetRecord(id) : nullptr;
        for (int32_t i = 0; kit && i < 4; i++) {
            if (kit->m_charProc[i] == kFade && kit->m_charParamZero[i] >= 0.0f && kit->m_charParamZero[i] <= 1.0f) {
                actor.veil = std::min(actor.veil, std::max(kit->m_charParamZero[i], kLeast));
            }
        }
    }
}

// Another body: what shines on the old one goes over to it.
void Become(Actor& actor, CM2Model* model, uint32_t now) {
    if (actor.model == model) {
        return;
    }
    if (actor.model) {
        FreeTorso(actor);
        CharacterFightScene::Hide(actor.model);
    }
    actor.model = model;
    actor.animation = ~0u;
    actor.busy = 0.0f;
    actor.torso = 0.0f;
    actor.lies = false;
    actor.falls = false;
    if (model) {
        model->m_lightingCallback = &Light;
        for (const Aura& aura : actor.auras) {
            ShowAura(actor, aura, now);
        }
    }
}

// Another shape, which frees the old one: if that is what he is drawn with, he has to let go of it first.
void Change(Actor& actor, Shape& shape, int32_t display, uint32_t now) {
    if (shape.display != display && actor.model && actor.model == shape.thing.model) {
        Become(actor, nullptr, now);
    }
    Turn(shape, display);
}

void Undress(Actor& actor) {
    actor.model = nullptr;
    CharacterFightLooks::Free(actor.body);
    CharacterFightLooks::Free(actor.next);
    Turn(actor.own, 0);
    Turn(actor.turned, 0);
    Turn(actor.mount, 0);
    actor.dress = actor.told;
    actor.equipped = false;
    actor.alpha = 0.0f;
}

// What a creature of the realm looks like: some have a person's body.
void Creature(Actor& actor, int32_t display) {
    const CreatureDisplayInfoRec* looks = g_creatureDisplayInfoDB.GetRecord(display);
    const CreatureDisplayInfoExtraRec* extra = looks && looks->m_extendedDisplayInfoID ? g_creatureDisplayInfoExtraDB.GetRecord(looks->m_extendedDisplayInfoID) : nullptr;
    if (!extra) {
        actor.info.m_petDisplayInfoID = display;
        return;
    }
    static const int32_t s_slots[11] = { 0, 2, 3, 4, 5, 6, 7, 8, 9, 18, 14 };
    actor.person = true;
    actor.info.m_raceID = static_cast<uint8_t>(extra->m_displayRaceID);
    actor.info.m_sexID = static_cast<uint8_t>(extra->m_displaySexID);
    actor.info.m_skinColorID = static_cast<uint8_t>(extra->m_skinID);
    actor.info.m_faceID = static_cast<uint8_t>(extra->m_faceID);
    actor.info.m_hairStyleID = static_cast<uint8_t>(extra->m_hairStyleID);
    actor.info.m_hairColorID = static_cast<uint8_t>(extra->m_hairColorID);
    actor.info.m_facialHairStyleID = static_cast<uint8_t>(extra->m_facialHairID);
    for (int32_t i = 0; i < 11; i++) {
        actor.info.m_inventoryItemDisplayID[s_slots[i]] = extra->m_npcitemDisplay[i];
    }
    const CreatureModelDataRec* data = g_creatureModelDataDB.GetRecord(looks->m_modelID);
    actor.displayScale = looks->m_creatureModelScale * (data ? data->m_modelScale : 1.0f);
}

// He gets his body, one with every picture: that takes a few milliseconds. True: one was made.
bool Dress(Actor& actor, uint32_t now) {
    if (!actor.dress) {
        return false;
    }
    actor.dress = false;
    if (!actor.person) {
        Change(actor, actor.own, static_cast<int32_t>(actor.info.m_petDisplayInfoID), now);
        return true;
    }
    CharacterFightLooks::Free(actor.next);
    Build(actor.next, actor.info, false, true);
    return true;
}

// The clothes are on, the shape's files are there.
void Settle(Actor& actor, uint32_t now) {
    if (actor.next.component) {
        Refresh(actor.next, actor.info);
        if (Complete(actor.next)) {
            if (actor.model && actor.model == actor.body.thing.model) {
                Become(actor, nullptr, now);
            }
            CharacterFightLooks::Free(actor.body);
            actor.body = actor.next;
            actor.next = {};
        }
    }
    if (actor.body.component) {
        Refresh(actor.body, actor.info);
    }
    if (!actor.person && !actor.equipped && Seen(actor.own)) {
        actor.equipped = true;
        Equip(actor.own.thing.model, actor.info);
    }
    Change(actor, actor.turned, actor.display, now);
    Turn(actor.mount, actor.mountDisplay);
    Become(actor, ModelOf(actor), now);
}

// Did he get from one to the other without running?
bool Blinks(const Sample& a, const Sample& b) {
    const float away = Length(b.at - a.at);
    return away > 9.0f && away > kBlink * 0.001f * static_cast<float>(b.time - a.time);
}

// Where he was at that time: a smooth way through the places that were told, which never goes beyond one of them. `cut`: he
// blinks there.
C3Vector Along(const Actor& actor, uint32_t time, bool* cut = nullptr) {
    const std::vector<Sample>& samples = actor.samples;
    size_t after = samples.size();
    while (after && static_cast<int32_t>(samples[after - 1].time - time) > 0) {
        after--;
    }
    if (!after) {
        return samples.front().at;
    }
    if (after == samples.size()) {
        return samples.back().at;
    }
    const Sample& a = samples[after - 1];
    const Sample& b = samples[after];
    if (Blinks(a, b)) {
        if (cut) {
            *cut = true;
        }
        return a.at;
    }
    const float length = static_cast<float>(std::max(b.time - a.time, 1u));
    const C3Vector slope = (b.at - a.at) * (1.0f / length);
    const auto beside = [&](size_t i, size_t j) {
        return Blinks(samples[i], samples[j]) ? slope : (samples[j].at - samples[i].at) * (1.0f / static_cast<float>(std::max(samples[j].time - samples[i].time, 1u)));
    };
    const C3Vector before = after >= 2 ? beside(after - 2, after - 1) : slope;
    const C3Vector behind = after + 1 < samples.size() ? beside(after, after + 1) : slope;
    const auto tangent = [](float one, float two) { return one * two > 0.0f ? 2.0f * one * two / (one + two) : 0.0f; };
    const float t = std::clamp(static_cast<float>(time - a.time) / length, 0.0f, 1.0f);
    const auto way = [&](float from, float to, float into, float out) {
        const float t2 = t * t;
        const float t3 = t2 * t;
        return (2.0f * t3 - 3.0f * t2 + 1.0f) * from + (t3 - 2.0f * t2 + t) * length * into + (3.0f * t2 - 2.0f * t3) * to + (t3 - t2) * length * out;
    };
    return C3Vector(way(a.at.x, b.at.x, tangent(before.x, slope.x), tangent(slope.x, behind.x)),
        way(a.at.y, b.at.y, tangent(before.y, slope.y), tangent(slope.y, behind.y)),
        way(a.at.z, b.at.z, tangent(before.z, slope.z), tangent(slope.z, behind.z)));
}

const Sample& Latest(const Actor& actor, uint32_t time) {
    size_t i = actor.samples.size();
    while (i > 1 && static_cast<int32_t>(actor.samples[i - 1].time - time) > 0) {
        i--;
    }
    return actor.samples[i - 1];
}

void Lit(CM2Model* model, float alpha) {
    model->m_lightingCallback = &Light;
    model->m_fadeAlpha = alpha;
}

C44Matrix Standing(const C3Vector& at, float facing, float scale) {
    C44Matrix matrix = C44Matrix::RotationAroundZ(facing);
    matrix.Scale(scale);
    matrix.d0 = at.x;
    matrix.d1 = at.y;
    matrix.d2 = at.z;
    return matrix;
}

float Stride(CM2Model* model, uint32_t animation, float speed) {
    M2SequenceInfo info;
    info.Clear();
    model->GetSequenceInfo(animation, 0, info);
    const float stride = fabsf(info.m_moveSpeed);
    return stride > 0.5f ? std::clamp(speed / stride, 0.5f, 2.0f) : 1.0f;
}

// The legs: one step must not be a walk and the next one a run.
void Gait(Actor& actor) {
    actor.runs = actor.speed > (actor.runs ? 0.7f : 1.3f);
    actor.walks = actor.speed < (actor.walks ? 0.52f : 0.42f) * kRun;
}

void Pose(Actor& actor, bool back) {
    if (!actor.alive) {
        FreeTorso(actor);
        if (!actor.lies) {
            actor.lies = true;
            StopCast(actor);
            CharacterFightScene::Hide(actor.model);
            // Who comes into the picture dead has fallen before.
            if (actor.animation != ~0u && actor.model->HasSequence(ANIM_DEATH)) {
                Play(actor, ANIM_DEATH, 1.0f, true);
                actor.busy = LengthOf(actor.model, ANIM_DEATH) - 0.05f;
            }
        }
        if (actor.busy <= 0.0f) {
            Play(actor, ANIM_DEAD, 1.0f, false);
        }
        return;
    }
    if (actor.lies) {
        actor.lies = false;
        actor.busy = 0.0f;
    }
    if (actor.mountDisplay && Seen(actor.mount)) {
        Play(actor, ANIM_MOUNT, 1.0f, false);
        return;
    }
    const bool runs = Runs(actor);
    const bool falls = actor.doing == Falls;
    if (falls != actor.falls) {
        actor.falls = falls;
        FreeTorso(actor);
        const uint32_t animation = falls ? ANIM_JUMP_START : runs ? ANIM_JUMP_LAND_RUN : ANIM_JUMP_END;
        actor.busy = 0.0f;
        if (actor.animation != ~0u && actor.doing != Stunned && actor.doing != Swims && actor.model->HasSequence(animation)) {
            Play(actor, animation, 1.0f, true);
            actor.busy = std::min(LengthOf(actor.model, animation), falls ? 0.5f : 0.4f);
        }
    }
    const bool lands = actor.busy > 0.0f && (actor.animation == ANIM_JUMP_LAND_RUN || (actor.animation == ANIM_JUMP_END && !runs));
    if (falls) {
        if (actor.busy <= 0.0f) {
            Play(actor, ANIM_JUMP, 1.0f, false);
        }
    } else if (lands && (actor.doing == Nothing)) {
        // On his feet again in a moment.
    } else if (actor.doing == Swims) {
        actor.busy = 0.0f;
        Play(actor, runs ? ANIM_SWIM : ANIM_SWIM_IDLE, 1.0f, false);
    } else if (actor.doing == Stunned) {
        actor.busy = 0.0f;
        FreeTorso(actor);
        Play(actor, ANIM_STUN, 1.0f, false);
    } else if (runs) {
        actor.busy = 0.0f;
        const bool creeps = actor.sneaks && !back && actor.model->HasSequence(ANIM_STEALTH_WALK);
        const uint32_t animation = creeps ? ANIM_STEALTH_WALK : back ? ANIM_WALKBACKWARDS : actor.walks ? ANIM_WALK : ANIM_RUN;
        Play(actor, animation, creeps ? 1.0f : Stride(actor.model, animation, actor.speed / std::max(ScaleOf(actor), 0.1f)), false);
    } else if (actor.doing == Sits) {
        actor.busy = 0.0f;
        Play(actor, ANIM_SIT_GROUND, 1.0f, false);
    } else if (actor.busy <= 0.0f) {
        const uint32_t turn = actor.turning > 0.0f ? ANIM_SHUFFLE_LEFT : ANIM_SHUFFLE_RIGHT;
        const bool turns = fabsf(actor.turning) > (actor.animation == turn ? 0.5f : 1.2f) && actor.castLeft <= 0.0f && actor.model->HasSequence(turn);
        const uint32_t stands = actor.sneaks && actor.model->HasSequence(ANIM_STEALTH_STAND) ? ANIM_STEALTH_STAND : ReadyAnimation(actor);
        Play(actor, actor.castLeft > 0.0f ? actor.castPose : turns && !actor.sneaks ? turn : stands, 1.0f, false);
    }
}

void Live(Actor& actor, uint32_t now, float elapsed) {
    const uint32_t when = now - kBehind;
    actor.shown = !actor.samples.empty() && (!actor.gone || static_cast<int32_t>(actor.gone + kBehind - now) > 0)
        && static_cast<int32_t>(now - kBehind - actor.samples.front().time) >= 0;
    actor.busy = std::max(0.0f, actor.busy - elapsed);
    actor.castLeft = std::max(0.0f, actor.castLeft - elapsed);
    if (actor.torso > 0.0f && actor.torso <= elapsed) {
        FreeTorso(actor);
    }
    actor.torso = std::max(0.0f, actor.torso - elapsed);
    if (!actor.shown) {
        actor.alpha = 0.0f;
        return;
    }
    const Sample& latest = Latest(actor, now - kBehind);
    bool cut = false;
    const C3Vector at = Along(actor, when);
    const C3Vector way = Along(actor, when + 60, &cut) - Along(actor, when - 60, &cut);
    const bool first = actor.alpha <= 0.0f;
    const float speed = cut ? actor.speed : hypotf(way.x, way.y) / 0.12f;
    actor.speed = first ? speed : actor.speed + (speed - actor.speed) * std::min(1.0f, elapsed * 15.0f);
    Gait(actor);
    actor.at = at;
    actor.health = latest.how % 21 / 20.0f;
    actor.alive = latest.how % 21 != 0;
    actor.flag = latest.how % 42 >= 21;
    actor.combat = latest.how >= 42;
    actor.doing = latest.doing;
    if (!actor.model) {
        return;
    }

    // Who runs sideways turns his legs there, and who goes back does not turn around.
    float wanted = latest.facing;
    bool back = false;
    if (actor.alive && Runs(actor) && !cut && speed > 1.0f && actor.doing != Falls) {
        const float aside = Wrapped(atan2f(way.y, way.x) - latest.facing);
        back = fabsf(aside) > 2.0f;
        wanted += back ? Wrapped(aside + 3.14159265f) : aside;
    }
    const float turned = first ? 0.0f : Wrapped(wanted - actor.facing) * std::min(1.0f, elapsed * 12.0f);
    actor.facing = first ? wanted : actor.facing + turned;
    actor.turning += (std::clamp(turned / std::max(elapsed, 0.001f), -8.0f, 8.0f) - actor.turning) * std::min(1.0f, elapsed * 10.0f);

    Pose(actor, back);
    actor.alpha = Towards(actor.alpha, actor.veil, elapsed / 0.25f);

    C3Vector seat = actor.at;
    if (actor.mountDisplay && actor.alive && Seen(actor.mount)) {
        CM2Model* mount = actor.mount.thing.model;
        const bool runs = Runs(actor);
        const uint32_t animation = runs ? ANIM_RUN : ANIM_STAND;
        if (actor.mountAnimation != animation) {
            actor.mountAnimation = animation;
            mount->SetBoneSequence(0xFFFFFFFF, animation, 0xFFFFFFFF, 0, 1.0f, 1, 1);
        }
        if (runs) {
            mount->SetBoneSequenceSpeed(0xFFFFFFFF, Stride(mount, animation, actor.speed / std::max(actor.mount.scale, 0.1f)));
        }
        // Its back was there in the last picture.
        if (actor.mountAt.x != 0.0f && mount->HasAttachment(0)) {
            const C44Matrix saddle = mount->GetAttachmentWorldTransform(0);
            const C3Vector off = C3Vector(saddle.d0, saddle.d1, saddle.d2) - actor.mountAt;
            seat += Length(off) < 6.0f ? off : C3Vector(0.0f, 0.0f, 1.5f);
        } else {
            seat.z += 1.5f;
        }
        Lit(mount, actor.alpha);
        CharacterFightScene::Move(actor.mount.thing, Standing(actor.at, actor.facing, actor.mount.scale), CharacterFightScene::KIND_FIGHTER);
        actor.mountAt = actor.at;
        s_models++;
    } else {
        actor.mountAt = C3Vector(0.0f, 0.0f, 0.0f);
        actor.mountAnimation = ~0u;
    }

    // A Frost Nova reaches into the picture from whoever stands beside it.
    const float reach = CharacterFightScene::Shines(actor.model) ? 15.0f : 3.0f;
    if (!InView(C3Vector(seat.x, seat.y, seat.z + 1.0f), reach + HeightOf(actor))) {
        return;
    }
    Lit(actor.model, actor.alpha);
    CharacterFightScene::Thing thing = { actor.model, nullptr };
    CharacterFightScene::Move(thing, Standing(seat, actor.facing, ScaleOf(actor)), CharacterFightScene::KIND_FIGHTER);
    s_models++;
    s_people++;
    s_running += actor.runs;
    s_veiled += actor.veil < 1.0f;
}

// ---------------------------------------------------------------- what happens

CM2Model* Ammunition(Actor& actor) {
    const ItemRec* item = g_itemDB.GetRecord(actor.body.bullets ? kBullet : kArrow);
    ItemDisplayInfoRec display;
    return item && !ShapeOf(actor) && actor.model && g_itemDisplayInfoDB.GetRecord(item->m_displayInfoID, &display)
        ? CCharacterComponent::MakeAmmoModel(actor.model, &display, INVTYPE_AMMO) : nullptr;
}

void Hit(int32_t target, int32_t kit) {
    Actor* actor = Find(target);
    if (actor && actor->shown && actor->model) {
        CharacterFightScene::Show(actor->model, kit, 1.5f);
    }
}

void GoesOff(Actor& actor, uint32_t n, int32_t spellID, int32_t target) {
    StopCast(actor);
    if (!actor.shown || !actor.model || !actor.alive) {
        return;
    }
    const CharacterFightScene::Spell spell = CharacterFightScene::Find(spellID);
    const bool blow = CharacterFightBots::IsBlow(spellID);
    const bool shot = CharacterFightBots::IsShot(spellID);
    const Hold hold = HoldOf(actor);
    uint32_t otherwise = target >= 0 && target != static_cast<int32_t>(n) ? ANIM_SPELL_CAST_DIRECTED : ANIM_SPELL_CAST_OMNI;
    if (blow) {
        otherwise = ShapeOf(actor) ? ANIM_ATTACK_UNARMED : hold == HOLD_TWO || hold == HOLD_LONG ? ANIM_SPECIAL_2H : hold == HOLD_FISTS ? ANIM_SPECIAL_UNARMED : ANIM_SPECIAL_1H;
    } else if (shot) {
        otherwise = hold == HOLD_BOW ? ANIM_ATTACK_BOW : hold == HOLD_GUN ? ANIM_ATTACK_RIFLE : ANIM_SPELL_CAST_DIRECTED;
    }
    if (blow || shot || spell.castKit) {
        const uint32_t animation = CharacterFightScene::AnimationOf(spell.castKit, otherwise);
        Act(actor, actor.model->HasSequence(animation) ? animation : otherwise, 1.5f);
    }
    CharacterFightScene::Show(actor.model, spell.castKit, 1.5f);

    Actor* other = Find(target);
    if (!other || !other->shown || other == &actor) {
        Hit(target, spell.impactKit);
        return;
    }
    SpellRec rec;
    const float speed = g_spellDB.GetRecord(spellID, &rec) ? rec.m_speed : 0.0f;
    const bool arrow = shot && !spell.missile && (hold == HOLD_BOW || hold == HOLD_GUN);
    Missile missile = {};
    if (speed > 0.0f || arrow) {
        missile.thing = spell.missile ? CharacterFightScene::Add(spell.missile) : arrow ? CharacterFightScene::Thing{ Ammunition(actor), nullptr } : CharacterFightScene::Thing{};
    }
    if (!missile.thing.model || s_missiles.size() > 40) {
        CharacterFightScene::Remove(missile.thing);
        Hit(target, spell.impactKit);
        return;
    }
    missile.from = n;
    missile.target = target;
    missile.impactKit = spell.impactKit;
    missile.scale = spell.missile ? spell.missileScale : 1.2f;
    missile.speed = speed > 1.0f ? speed : 35.0f;
    missile.draw = shot ? kDraw : 0.12f;
    missile.left = 4.0f;
    s_missiles.push_back(missile);
}

// Where it leaves the hands or the weapon.
C3Vector Muzzle(Actor& actor) {
    C3Vector at = Chest(actor);
    at.x += cosf(actor.facing) * 0.8f;
    at.y += sinf(actor.facing) * 0.8f;
    return at;
}

void Fly(float elapsed) {
    for (size_t i = s_missiles.size(); i-- > 0;) {
        Missile& missile = s_missiles[i];
        Actor* from = Find(static_cast<int32_t>(missile.from));
        Actor* to = Find(missile.target);
        if (!missile.sent && (missile.draw > 0.0f || !missile.thing.model->IsLoaded(0, 0)) && missile.draw > -0.5f) {
            missile.draw -= elapsed;
            continue;
        }
        if (!missile.sent) {
            missile.sent = true;
            if (!from) {
                missile.left = 0.0f;
            } else {
                missile.at = Muzzle(*from);
            }
            missile.thing.model->SetBoneSequence(0xFFFFFFFF, ANIM_IN_FLIGHT, 0, 0, 1.0f, 1, 1);
        }
        missile.left -= elapsed;
        const bool lost = !to || !to->shown || missile.left <= 0.0f;
        C3Vector way = lost ? C3Vector(0.0f, 0.0f, 0.0f) : Chest(*to) - missile.at;
        const float length = Length(way);
        if (lost || length < std::max(0.4f, missile.speed * elapsed)) {
            if (!lost) {
                Hit(missile.target, missile.impactKit);
            }
            CharacterFightScene::Remove(missile.thing);
            s_missiles.erase(s_missiles.begin() + i);
            continue;
        }
        way = way * (1.0f / length);
        missile.at += way * (missile.speed * elapsed);
        const float flat = std::max(0.001f, hypotf(way.x, way.y));
        const C3Vector left(-way.y / flat, way.x / flat, 0.0f);
        const C3Vector up(-way.x * way.z / flat, -way.y * way.z / flat, flat);
        const float s = missile.scale;
        C44Matrix matrix;
        matrix.a0 = way.x * s;
        matrix.a1 = way.y * s;
        matrix.a2 = way.z * s;
        matrix.b0 = left.x * s;
        matrix.b1 = left.y * s;
        matrix.b2 = left.z * s;
        matrix.c0 = up.x * s;
        matrix.c1 = up.y * s;
        matrix.c2 = up.z * s;
        matrix.d0 = missile.at.x;
        matrix.d1 = missile.at.y;
        matrix.d2 = missile.at.z;
        missile.thing.model->m_lightingCallback = &Light;
        CharacterFightScene::Move(missile.thing, matrix, CharacterFightScene::KIND_MISSILE);
        s_models++;
    }
}

void Happen(const Deed& deed, uint32_t now) {
    Actor* actor = Find(static_cast<int32_t>(deed.n));
    if (!actor) {
        return;
    }
    const bool late = now - deed.due > 1500;        // nobody was looking: only what lasts still counts
    switch (deed.what) {
        case 'c':
        case 'h': {
            StopCast(*actor);
            if (!actor->model || late || !actor->alive) {
                break;
            }
            const CharacterFightScene::Spell spell = CharacterFightScene::Find(deed.a);
            const bool channel = deed.what == 'h';
            const int32_t kit = channel && spell.channelKit ? spell.channelKit : spell.precastKit;
            const bool at = deed.c >= 0 && deed.c != static_cast<int32_t>(deed.n);
            actor->spell = deed.a;
            actor->castLeft = std::clamp(deed.b * 0.001f, 0.1f, 60.0f);
            const uint32_t otherwise = channel ? (at ? ANIM_CHANNEL_CAST_DIRECTED : ANIM_CHANNEL_CAST_OMNI) : at ? ANIM_READY_SPELL_DIRECTED : ANIM_READY_SPELL_OMNI;
            actor->castPose = CharacterFightScene::AnimationOf(kit, otherwise);
            if (!actor->model->HasSequence(actor->castPose)) {
                actor->castPose = actor->model->HasSequence(otherwise) ? otherwise : ANIM_READY_SPELL_DIRECTED;
            }
            actor->busy = 0.0f;
            CharacterFightScene::Show(actor->model, kit, actor->castLeft + 0.3f, deed.a);
            break;
        }
        case 'x':
            StopCast(*actor);
            break;
        case 'g':
            if (!late) {
                GoesOff(*actor, deed.n, deed.a, deed.b);
            }
            break;
        case 's':
            if (!late && actor->shown && actor->alive && actor->castLeft <= 0.0f) {
                Act(*actor, BlowAnimation(*actor, deed.b != 0), 1.2f);
                Actor* other = Find(deed.a);
                if (other && other->shown && other->alive && other->busy <= 0.0f && other->castLeft <= 0.0f && !Runs(*other) && Random() < 0.5f) {
                    Act(*other, ANIM_COMBAT_WOUND, 0.6f);
                }
            }
            break;
        case 't':
            actor->display = deed.a;
            actor->mountDisplay = deed.b;
            actor->size = std::clamp(deed.c * 0.01f, 0.1f, 10.0f);
            break;
        case 'a': {
            EraseIf(actor->auras, [&](const Aura& one) { return one.spell == deed.a; });
            actor->auras.push_back({ deed.a, deed.b > 0 ? std::max(deed.due + deed.b, 1u) : 0u });
            ShowAura(*actor, actor->auras.back(), now);
            Veil(*actor);
            break;
        }
        case 'z':
            EraseIf(actor->auras, [&](const Aura& one) { return one.spell == deed.a; });
            if (actor->model) {
                CharacterFightScene::Hide(actor->model, -deed.a);
            }
            Veil(*actor);
            break;
        case '-':                                   // he left the picture: what is told of him begins anew
            StopCast(*actor);
            for (const Aura& aura : actor->auras) {
                if (actor->model) {
                    CharacterFightScene::Hide(actor->model, -aura.spell);
                }
            }
            actor->auras.clear();
            Veil(*actor);
            actor->display = 0;
            actor->mountDisplay = 0;
            actor->size = 1.0f;
            break;
        default:
            break;
    }
}

// ---------------------------------------------------------------- the camera and the picture

// The realm points the camera at the fighters; how tall they are only the client knows. It looks up until their names are
// in the picture, as long as their feet stay over the title.
void Lift(uint32_t shot, const C3Vector& focus) {
    const float high = tanf(kFov * 0.5f);
    float top = 1e9f;
    float bottom = -1e9f;
    for (const auto& one : s_actors) {
        if (!one || !one->shown || !one->model || !one->alive || Length(one->at - focus) > 14.0f) {
            continue;
        }
        const C3Vector feet = one->at - s_eye;
        const C3Vector head(feet.x, feet.y, feet.z + HeightOf(*one) + (one->mountDisplay ? 1.6f : 0.0f) + 0.35f);
        const float deep = Dot(head, s_ahead);
        const float deepFeet = Dot(feet, s_ahead);
        if (deep < 2.0f || deepFeet < 2.0f || fabsf(Dot(head, s_right)) > deep * high * kAspect) {
            continue;
        }
        // From 0 to 1, as the tags have it; the name with its bar takes more the nearer he is.
        top = std::min(top, 0.5f - Dot(head, s_up) / (deep * high) * 0.5f - 0.07f * std::clamp(14.0f / deep, 0.45f, 1.1f));
        bottom = std::max(bottom, 0.5f - Dot(feet, s_up) / (deepFeet * high) * 0.5f);
    }
    float wanted = 0.0f;
    if (bottom > top) {
        wanted = std::clamp(std::min(s_room - top, 0.88f - bottom), 0.0f, 0.35f);
    }
    if (s_lifted != shot) {
        // Nobody stands there yet: the right way from the first picture with somebody in it.
        s_lift = wanted;
        if (bottom > top) {
            s_lifted = shot;
        }
    } else {
        s_lift += (wanted - s_lift) * 0.04f;
    }
    const float angle = atanf(s_lift * 2.0f * high);
    const C3Vector ahead = s_ahead;
    s_ahead = ahead * cosf(angle) + s_up * sinf(angle);
    s_up = s_up * cosf(angle) - ahead * sinf(angle);
}

// Where the camera stands now. Another shot begins where it is.
bool Aim(uint32_t now) {
    const uint32_t when = now - kBehind;
    size_t last = s_shots.size();
    while (last && static_cast<int32_t>(s_shots[last - 1].time - when) > 0) {
        last--;
    }
    if (!last) {
        return false;
    }
    const uint32_t shot = s_shots[last - 1].number;
    C3Vector eye(0.0f, 0.0f, 0.0f);
    C3Vector focus(0.0f, 0.0f, 0.0f);
    constexpr int32_t kParts = 10;
    for (int32_t i = 0; i < kParts; i++) {
        const uint32_t time = when + kMean / 2 - static_cast<uint32_t>((i * 2 + 1) * kMean / (kParts * 2));
        // Within this shot only.
        size_t a = 0;
        while (s_shots[a].number != shot) {
            a++;
        }
        size_t b = a;
        while (b + 1 < s_shots.size() && s_shots[b + 1].number == shot && static_cast<int32_t>(time - s_shots[b].time) > 0) {
            a = b++;
        }
        const Shot& one = s_shots[a];
        const Shot& two = s_shots[b];
        const float part = a == b ? 0.0f : std::clamp(static_cast<float>(static_cast<int32_t>(time - one.time)) / std::max(two.time - one.time, 1u), 0.0f, 1.0f);
        eye += one.eye + (two.eye - one.eye) * part;
        focus += one.focus + (two.focus - one.focus) * part;
    }
    eye = eye * (1.0f / kParts);
    focus = focus * (1.0f / kParts);
    C3Vector ahead = focus - eye;
    const float away = Length(ahead);
    if (away < 0.1f) {
        return false;
    }
    s_eye = eye;
    s_ahead = ahead * (1.0f / away);
    s_right = Cross(s_ahead, C3Vector(0.0f, 0.0f, 1.0f));
    s_right = s_right * (1.0f / std::max(Length(s_right), 0.001f));
    s_up = Cross(s_right, s_ahead);
    Lift(shot, focus);
    return true;
}

Tag TagOf(Actor& actor) {
    Tag tag = {};
    tag.health = actor.health;
    tag.alive = actor.alive;
    tag.flag = actor.flag;
    C3Vector head = actor.at;
    head.z += (actor.alive ? HeightOf(actor) : 0.5f) + (actor.mountDisplay ? 1.6f : 0.0f) + 0.35f;
    const C3Vector way = head - s_eye;
    const float deep = Dot(way, s_ahead);
    tag.away = deep;
    if (!actor.shown || !actor.model || deep < 1.0f) {
        return tag;
    }
    const float high = tanf(kFov * 0.5f) * deep;
    tag.above = C2Vector(0.5f + Dot(way, s_right) / (high * kAspect) * 0.5f, 0.5f - Dot(way, s_up) / high * 0.5f);
    tag.seen = tag.above.x > -0.1f && tag.above.x < 1.1f && tag.above.y > -0.1f && tag.above.y < 1.1f;
    return tag;
}

void DrawShadows() {
    Sheet sheet;
    for (const auto& one : s_actors) {
        if (one && one->shown && one->model && InView(one->at, 2.0f)) {
            const float half = std::clamp((ShapeOf(*one) ? HeightOf(*one) * 0.45f : 0.62f) * (one->mountDisplay ? 1.9f : 1.0f), 0.5f, 5.0f);
            const C3Vector at = one->at - s_eye;
            const CImVector color(0, 0, 0, static_cast<uint8_t>(110.0f * one->alpha));
            for (int32_t i = 0; i < 4; i++) {
                sheet.Corner(C3Vector(at.x + (i % 2 ? half : -half), at.y + (i / 2 ? half : -half), at.z + 0.07f), static_cast<float>(i % 2), static_cast<float>(i / 2), color);
            }
            sheet.Close();
        }
    }
    if (!sheet.indices.empty()) {
        Plain();
        GxRsSet(GxRs_DepthTest, 1);
        GxRsSet(GxRs_DepthWrite, 0);
        GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(GxBlend_Alpha));
        sheet.Draw(Shadow());
    }
}

// Bodies cost memory: who has been out of the picture longest gives his back.
void TidyUp(uint32_t now) {
    size_t bodies = 0;
    Actor* oldest = nullptr;
    for (const auto& one : s_actors) {
        if (one && (one->body.component || one->next.component || one->own.display)) {
            bodies++;
            if (one->gone && now - one->gone > 3000 && (!oldest || static_cast<int32_t>(oldest->gone - one->gone) > 0)) {
                oldest = one.get();
            }
        }
    }
    if (bodies > kMostBodies && oldest) {
        Undress(*oldest);
    }
}

void Empty() {
    OnStage on;
    for (Missile& missile : s_missiles) {
        CharacterFightScene::Remove(missile.thing);
    }
    s_missiles.clear();
    CharacterFightScene::Forget();
    for (auto& one : s_actors) {
        if (one) {
            Undress(*one);
            one.reset();
        }
    }
    s_shots.clear();
    s_deeds.clear();
    s_told = 0;
    s_sceneryAsked = 0;
}
}

void Open(int32_t map, float room) {
    Close();
    s_map = map;
    s_room = room;
    s_lifted = ~0u;
    if (!s_scene) {
        s_scene = M2CreateScene();
    }
}

void Close() {
    if (s_scene) {
        Empty();
    }
    s_map = -1;
    s_target = -1;
    for (Target& target : s_targets) {
        target.drawn = false;
    }
}

void Leave() {
    Close();
    DropWork();
    Drop(s_scenery);
    s_sceneryMap = -1;
    Free(s_white);
    Free(s_shadow);
    for (Target& target : s_targets) {
        Free(target.texture);
    }
    if (s_scene) {
        s_scene->Release();
        s_scene = nullptr;
    }
}

void Look(uint32_t n, const std::string& looks) {
    if (n >= kMostActors || !s_scene) {
        return;
    }
    if (!s_actors[n]) {
        s_actors[n] = std::make_unique<Actor>();
    }
    Actor& actor = *s_actors[n];
    if (actor.told && actor.looks == looks) {
        return;
    }
    unsigned v[13] = {};
    int read = 0;
    // class, race, gender, skin, face, hair, its color, facial, shape, eyes, flags, guild, display
    if (sscanf(looks.c_str(), "%u:%u:%u:%u:%u:%u:%u:%u:%u:%u:%u:%u:%u:%n", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10], &v[11], &v[12], &read) != 13 || !read) {
        return;
    }
    actor.told = true;
    actor.looks = looks;
    actor.dress = true;
    actor.equipped = false;
    actor.info = CHARACTER_INFO();
    CHARACTER_INFO& info = actor.info;
    actor.person = v[1] != 0;
    actor.displayScale = 0.0f;
    info.m_classID = static_cast<uint8_t>(v[0]);
    if (actor.person) {
        info.m_raceID = static_cast<uint8_t>(v[1]);
        info.m_sexID = static_cast<uint8_t>(v[2]);
        info.m_skinColorID = static_cast<uint8_t>(v[3]);
        info.m_faceID = static_cast<uint8_t>(v[4]);
        info.m_hairStyleID = static_cast<uint8_t>(v[5]);
        info.m_hairColorID = static_cast<uint8_t>(v[6]);
        info.m_facialHairStyleID = static_cast<uint8_t>(v[7]);
        info.SetBodyShape(v[8]);
        info.SetEyeColor(v[9]);
        info.m_flags = (v[10] & 1 ? 0x400 : 0) | (v[10] & 2 ? 0x800 : 0);
        info.m_guildID = v[11];
    } else {
        Creature(actor, static_cast<int32_t>(v[12]));
    }
    for (const char* text = looks.c_str() + read; *text;) {
        unsigned slot = 0, type = 0, display = 0, visual = 0;
        int length = 0;
        if (sscanf(text, "%u.%u.%u.%u%n", &slot, &type, &display, &visual, &length) != 4 || !length) {
            break;
        }
        if (slot < 23) {
            info.m_inventoryItemDisplayID[slot] = display;
            info.m_inventoryItemType[slot] = type;
            info.m_inventoryItemVisualID[slot] = visual;
        }
        text += length;
        text += *text == ',';
    }
}

void Move(const char* text, uint32_t now) {
    Shot shot = {};
    int read = 0;
    if (!s_scene || sscanf(text, "%u:%f %f %f:%f %f %f:%n", &shot.number, &shot.eye.x, &shot.eye.y, &shot.eye.z, &shot.focus.x, &shot.focus.y, &shot.focus.z, &read) != 7 || !read) {
        return;
    }
    // The realm's clock beats more evenly than its lines come in.
    const uint32_t beat = s_told + kTick;
    const int32_t off = static_cast<int32_t>(now - beat);
    shot.time = s_told && abs(off) < 150 ? beat + off / 8 : now;
    if (s_told && static_cast<int32_t>(shot.time - s_told) <= 0) {
        shot.time = s_told + 1;
    }
    s_told = shot.time;
    s_shots.push_back(shot);
    while (s_shots.size() > 2 && now - s_shots[1].time > 2000) {
        s_shots.erase(s_shots.begin());
    }

    const auto digit = [](char c) { return std::clamp<int32_t>(c - '#', 0, kBase - 1); };
    const auto pair = [&](const char* at) { return digit(at[0]) * static_cast<int32_t>(kBase) + digit(at[1]); };
    const float low = -kStep * kBase * kBase / 2;
    bool here[kMostActors] = {};
    for (text += read; strlen(text) >= 11; text += 11) {
        const int32_t n = pair(text);
        Actor* actor = Find(n);
        if (!actor) {
            continue;
        }
        here[n] = true;
        Sample sample;
        sample.time = shot.time;
        sample.at = C3Vector(shot.focus.x + low + pair(text + 2) * kStep, shot.focus.y + low + pair(text + 4) * kStep, shot.focus.z + low + pair(text + 6) * kStep);
        sample.facing = digit(text[8]) * 6.2831853f / kBase;
        sample.how = static_cast<uint8_t>(digit(text[9]));
        sample.doing = static_cast<uint8_t>(digit(text[10]));
        if (actor->gone || (!actor->samples.empty() && Length(actor->samples.back().at - sample.at) > kLeap)) {
            actor->samples.clear();
            actor->alpha = 0.0f;
            actor->gone = 0;
        }
        actor->samples.push_back(sample);
        while (actor->samples.size() > 2 && now - actor->samples[1].time > 1500) {
            actor->samples.erase(actor->samples.begin());
        }
    }
    for (uint32_t n = 0; n < kMostActors; n++) {
        if (s_actors[n] && !here[n] && !s_actors[n]->gone && !s_actors[n]->samples.empty()) {
            s_actors[n]->gone = std::max(shot.time, 1u);
            s_deeds.push_back({ shot.time + kBehind, '-', n, 0, 0, 0 });
        }
    }
}

void Do(const char* text) {
    if (!s_scene) {
        return;
    }
    OnStage on;
    for (; *text; text += *text == ';') {
        Deed deed = { s_told + kBehind, *text, 0, 0, 0, 0 };
        if (text[1] == ',') {
            const int read = sscanf(text + 2, "%u,%d,%d,%d", &deed.n, &deed.a, &deed.b, &deed.c);
            if (read > 0 && s_deeds.size() < 4000) {
                s_deeds.push_back(deed);
                if (strchr("chga", deed.what)) {
                    CharacterFightScene::Ready(deed.a);     // it is shown only in half a second
                }
            }
        }
        text += strcspn(text, ";");
    }
}

bool Begin(uint32_t now, float pixels) {
    if (!s_scene || s_map < 0 || s_shots.empty() || now - s_drawn < (s_often ? kFrameOften : kFrameEvery)) {
        return false;
    }
    QueryPerformanceCounter(&s_began);
    const uint32_t passed = std::min(now - s_drawn, 250u);
    const float elapsed = passed * 0.001f;
    s_drawn = now;
    OnStage on;
    Scene(s_shots.back().focus);

    s_models = s_meshes = s_people = s_running = s_veiled = 0;
    size_t done = 0;
    for (; done < s_deeds.size() && static_cast<int32_t>(now - s_deeds[done].due) >= 0; done++) {
        Happen(s_deeds[done], now);
    }
    s_deeds.erase(s_deeds.begin(), s_deeds.begin() + done);
    const bool aimed = Aim(now);

    // Who is nearest to the middle is dressed first.
    Actor* naked = nullptr;
    float nearest = 1e9f;
    for (const auto& one : s_actors) {
        if (one && one->dress && !one->gone && !one->samples.empty()) {
            const float away = Length(one->samples.back().at - s_shots.back().focus);
            if (away < nearest) {
                nearest = away;
                naked = one.get();
            }
        }
    }
    if (naked) {
        Dress(*naked, now);
    }
    TidyUp(now);
    for (const auto& one : s_actors) {
        if (one && (!one->gone || one->shown)) {
            Settle(*one, now);
            Live(*one, now, elapsed);
        }
    }
    Fly(elapsed);
    // Only now: what is over, like a flash that has played, is told to those who are on the stage.
    s_scene->AdvanceTime(passed);
    CharacterFightScene::Idle(elapsed);
    if (!aimed || !SceneryReady(now)) {
        // Nothing is drawn of what was made ready to be.
        while (s_scene->m_animateList) {
            s_scene->m_animateList->SetAnimating(0);
        }
        return false;
    }

    // Up to twice as fine as it is seen, which smooths the edges; not back and forth between two of them.
    static const uint32_t s_wide[3] = { 512, 1024, 2048 };
    while (s_size < 2 && pixels > s_wide[s_size] * 0.65f) {
        s_size++;
    }
    while (s_size > 0 && pixels < s_wide[s_size - 1] * 0.55f) {
        s_size--;
    }
    Target& target = s_targets[s_size];
    if (!target.texture) {
        target.texture = TextureCreate(s_wide[s_size], s_wide[s_size] / 2, GxTex_Argb8888, GxTex_Argb8888, CGxTexFlags(GxTex_Linear, 0, 0, 0, 0, 1), nullptr, GxTexNullUserFunc, "ArenaStage", 0);
    }
    CGxTex* texture = target.texture ? TextureGetGxTex(target.texture, 1, nullptr) : nullptr;
    if (!texture) {
        while (s_scene->m_animateList) {
            s_scene->m_animateList->SetAnimating(0);
        }
        return false;
    }

    s_savedTarget = nullptr;
    g_theGxDevicePtr->DeviceGetRenderTarget(GxBuffers_Color, s_savedTarget);
    GxXformViewport(s_savedPort[0], s_savedPort[1], s_savedPort[2], s_savedPort[3], s_savedPort[4], s_savedPort[5]);
    GxXformProjection(s_savedProjection);
    GxXformView(s_savedView);
    s_savedFog = GxMasterEnable(GxMasterEnable_Fog);
    GxRenderTargetSet(GxBuffers_Color, texture, 0);
    GxXformSetViewport(0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f);
    GxMasterEnableSet(GxMasterEnable_Fog, 1);
    GxSceneClear(3, Packed(s_fog));
    g_theGxDevicePtr->RsPush();

    C44Matrix projection;
    GxuXformCreateProjection_Exact(kFov, kAspect, kNear, kFar, projection);
    C44Matrix view;
    GxuXformCreateLookAtSgCompat(C3Vector(0.0f, 0.0f, 0.0f), s_ahead, C3Vector(0.0f, 0.0f, 1.0f), view);
    GxXformSetProjection(projection);
    GxXformSetView(view);
    CShaderEffect::UpdateProjMatrix();
    GxXformPush(GxXform_World, C44Matrix());

    if (s_scenery) {
        for (const Doodad& doodad : s_scenery->doodads) {
            if (!doodad.model || !doodad.model->IsLoaded(0, 0)) {
                continue;
            }
            const CAaSphere sphere = doodad.model->GetBoundingSphere();
            const C3Vector middle = sphere.c * doodad.at;
            const float radius = sphere.r * doodad.scale;
            // What is too small to be told apart is left out.
            if (radius > Length(middle - s_eye) * 0.012f && InView(middle, radius)) {
                doodad.model->SetAnimating(1);
                s_models++;
            }
        }
    }
    s_scene->Animate(s_eye);
    DrawSky();
    DrawMeshes(true);
    DrawShadows();
    s_scene->Draw(M2PASS_0);
    DrawMeshes(false);
    s_scene->Draw(M2PASS_1);

    for (const auto& one : s_actors) {
        if (one) {
            one->tag = TagOf(*one);
        }
    }

    // For the letters: the picture from 0 0 at the upper left to 16 9.
    GxMasterEnableSet(GxMasterEnable_Fog, 0);
    C44Matrix flat;
    GxuXformCreateOrtho(0.0f, 16.0f, 0.0f, 9.0f, 0.0f, 500.0f, flat);
    GxXformSetProjection(flat);
    GxXformSetView(C44Matrix());
    CShaderEffect::UpdateProjMatrix();
    Plain();
    GxRsSet(GxRs_DepthTest, 0);
    GxRsSet(GxRs_DepthWrite, 0);
    GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(GxBlend_Alpha));
    target.drawn = true;
    s_target = s_size;
    return true;
}

void End() {
    GxXformPop(GxXform_World);
    g_theGxDevicePtr->RsPop();
    GxRenderTargetSet(GxBuffers_Color, s_savedTarget, 0);
    GxXformSetViewport(s_savedPort[0], s_savedPort[1], s_savedPort[2], s_savedPort[3], s_savedPort[4], s_savedPort[5]);
    GxXformSetProjection(s_savedProjection);
    GxXformSetView(s_savedView);
    CShaderEffect::UpdateProjMatrix();
    GxMasterEnableSet(GxMasterEnable_Fog, s_savedFog);
    LARGE_INTEGER now;
    LARGE_INTEGER each;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&each);
    const float took = static_cast<float>(now.QuadPart - s_began.QuadPart) * 1000.0f / static_cast<float>(each.QuadPart);
    s_cost = s_cost > 0.0f ? s_cost + (took - s_cost) * 0.05f : took;
    s_worst = std::max(s_worst * 0.995f, took);
    s_often = s_cost < (s_often ? 1.1f : 0.8f);
}

CGxTex* Picture() {
    return s_target >= 0 && s_targets[s_target].drawn ? TextureGetGxTex(s_targets[s_target].texture, 1, nullptr) : nullptr;
}

Tag Where(uint32_t n) {
    const Actor* actor = Find(static_cast<int32_t>(n));
    return actor ? actor->tag : Tag{};
}

// What is still to come before everything stands there; empty when nothing is. Who is patient no longer makes do without a bush whose
// model or texture never comes.
const char* Lacks(bool patient) {
    if (!s_scenery || s_sceneryMap != s_map || s_work) {
        return "the place";
    }
    size_t textures = 0;
    for (const Mesh& mesh : s_scenery->meshes) {
        if (mesh.texture && !TextureIsLoaded(mesh.texture)) {
            TextureGetGxTex(mesh.texture, 0, nullptr);
            textures++;
        }
    }
    size_t models = 0;
    for (const Doodad& doodad : s_scenery->doodads) {
        models += !doodad.model || !doodad.model->IsLoaded(0, 0);
    }
    if (patient && (textures || models)) {
        snprintf(s_lacks, sizeof(s_lacks), "%zu of %zu textures and %zu of %zu models of the place", textures, s_scenery->meshes.size(), models, s_scenery->doodads.size());
        return s_lacks;
    }
    bool anybody = false;
    for (const auto& one : s_actors) {
        if (one && one->told && !one->gone) {
            if (!one->shown || one->dress || one->next.component || !one->model || one->alpha < one->veil * 0.98f) {
                snprintf(s_lacks, sizeof(s_lacks), "somebody (shown %d, to dress %d, dressing %d, model %d, %.2f of %.2f)", one->shown ? 1 : 0, one->dress ? 1 : 0,
                    one->next.component ? 1 : 0, one->model ? 1 : 0, one->alpha, one->veil);
                return s_lacks;
            }
            anybody = true;
        }
    }
    return anybody ? "" : "everybody";
}

bool Stands(uint32_t n, C3Vector& at, float& tall) {
    Actor* actor = Find(static_cast<int32_t>(n));
    if (!actor || !actor->shown || !actor->model) {
        return false;
    }
    at = actor->at;
    tall = actor->alive ? HeightOf(*actor) + (actor->mountDisplay ? 1.6f : 0.0f) : 1.0f;
    return true;
}

const char* Report() {
    uint32_t over = 0;
    const uint32_t lights = CharacterFightScene::Lights(&over);
    snprintf(s_report, sizeof(s_report), "%.2f ms a picture, lately at most %.1f, %u fighters, %u models, %u meshes, %u wide, every %u ms, %u run, %u animations begun, %u veiled, %u lights, %u of them burn out, %u sparks on the ground",
        s_cost, s_worst, s_people, s_models, s_meshes, 512u << s_size, s_often ? kFrameOften : kFrameEvery, s_running, s_begun, s_veiled, lights, over, s_laid);
    return s_report;
}
}
