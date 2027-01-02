#include "WoW/Source/Object/ObjectClient/UndrawnObjects.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Model2/M2Cache.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Services/AsyncFile.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/CenturionGraphicsPacks.h"
#include "WoW/Source/Object/GameObject.h"
#include "WoW/Source/Object/ObjectClient/GameObject_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Camera.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/MapEntity.h"
#include "WoW/Source/WorldClient/World.h"

// Claude UNDRAWN: see UndrawnObjects.h.

namespace {

constexpr uint32_t kLookMs = 500;           // between two looks
constexpr uint32_t kPatienceMs = 4000;      // a model may take this long to load
constexpr uint32_t kAgainMs = 8000;         // from one reload to the next
constexpr int32_t kMostReloads = 3;         // of one object, until it has been drawn again
constexpr float kReach = 60.0f;             // yd from the camera
constexpr float kInView = 40.0f;            // yd: nearer than this, in front and with nothing between, it has to be drawn
constexpr float kAhead = 0.94f;             // cosine of the angle that counts as in front: 20 degrees
constexpr uint32_t kWalls = 0x100111;       // as CharacterFightMap's GROUND_FLAGS
constexpr long kMostLog = 1024 * 1024;      // then the log begins anew

const char* const kLog = "Logs\\UndrawnObjects.log";

// Object_C's flags: taken away, just back, set up, and to be taken away when its animation is over.
constexpr uint32_t kDisabled = 0x10000;
constexpr uint32_t kReenabled = 0x20000;
constexpr uint32_t kSetUp = 0x40000;
constexpr uint32_t kDisablePending = 0x100000;

struct Seen {
    uint32_t entry = 0;
    bool here = false;          // at this look
    uint32_t since = 0;         // not drawn since then, 0 = drawn
    uint32_t reloaded = 0;      // when last
    int32_t reloads = 0;
};

std::map<uint64_t, Seen> s_seen;
std::vector<uint64_t> s_guids;
uint32_t s_last;
uint32_t s_mapID = 0xFFFFFFFF;
HSLOG s_log;
int32_t s_reloads;              // since the client was started, for the test harness

void Log(const char* format, ...) {
    if (!s_log) {
        bool append = true;

        if (FILE* file = std::fopen(kLog, "rb")) {
            std::fseek(file, 0, SEEK_END);
            append = std::ftell(file) < kMostLog;
            std::fclose(file);
        }

        if (!SLogCreate(kLog, append ? 4 : 0, &s_log)) {
            return;
        }
    }

    char text[1400];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);
    SLogWrite(s_log, "%s", text);
    SLogFlush(s_log);
}

// Flags on their stand and on the ground; of the traps only what a battleground gives away.
bool Watched(const CGGameObject_C* object) {
    const int32_t type = object->m_gameObject->m_typeID;

    if (type == 24 || type == 26) {
        return object->m_gameObject->m_displayID != 0;
    }

    const char* file = nullptr;
    return type == 6 && object->GetModelFileName(&file) && file && SStrStrI(file, "\\PVP\\");
}

int32_t Collect(WOWGUID guid, void*) {
    s_guids.push_back(guid.m_guid);
    return 1;
}

CGGameObject_C* Find(uint64_t guid) {
    return static_cast<CGGameObject_C*>(ClntObjMgrObjectPtr(WOWGUID{ guid }, TYPEMASK_GAMEOBJECT, __FILE__, __LINE__));
}

float Distance(const C3Vector& a, const C3Vector& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

// The first step of its way to the screen that it did not take, empty if it took them all or nobody would see it anyway.
void WhyNot(CGGameObject_C* object, const CGCamera* camera, char* why, size_t size) {
    why[0] = '\0';
    const C3Vector place = object->GetPosition();
    const C3Vector eye = camera->m_position;
    const float away = Distance(place, eye);

    // The realm has taken it away, only its last animation is still to be seen.
    if (away > kReach || (object->m_modelFlags & kDisablePending)) {
        return;
    }

    CM2Model* model = object->m_worldModel;
    CMapEntity* entity = object->m_worldObject;

    if (object->m_modelFlags & kDisabled) {
        std::snprintf(why, size, "it is switched off");
        return;
    }

    if (!(object->m_modelFlags & kSetUp)) {
        std::snprintf(why, size, "it was never set up");
        return;
    }

    if (!model) {
        const char* file = nullptr;
        object->GetModelFileName(&file);
        std::snprintf(why, size, "it has no model (%s)", file ? file : "no file for its display");
        return;
    }

    if (!entity) {
        std::snprintf(why, size, "it is not in the map");
        return;
    }

    if (!model->IsLoaded(0, 0)) {
        const CM2Shared* shared = model->m_shared;
        const CAsyncObject* reading = shared->m_asyncObject;
        std::snprintf(why, size, "its model is not loaded: %s, model flags %X, file flags %X, %s", shared->m_fileName, model->m_fFlags, shared->m_flags & 0x7F,
            !reading ? "nothing is being read" : reading->m_isCurrent ? "it is being read" : reading->m_isRead ? "it has been read" : "it waits to be read");
        return;
    }

    for (uint32_t i = 0; i < model->m_shared->m_data->m_textures.m_count; i++) {
        if (model->m_textures[i] && !TextureGetGxTex(model->m_textures[i], 0, nullptr)) {
            char state[420];
            TextureDescribe(model->m_textures[i], state, sizeof(state));
            std::snprintf(why, size, "picture %u of its model is not loaded: %s", i, state);
            return;
        }
    }

    if (entity->m_staticFlags & 0x4) {
        std::snprintf(why, size, "it is hidden in the map");
        return;
    }

    if (entity->m_staticFlags & 0x4000) {
        std::snprintf(why, size, "the map takes its model for an invisible one");
        return;
    }

    if (object->GetBaseAlpha() > 0.0f && !object->m_alpha && !object->m_fadeEndAlpha) {
        std::snprintf(why, size, "it is transparent");
        return;
    }

    if (object->m_scale < 0.01f) {
        std::snprintf(why, size, "its size is %f", object->m_scale);
        return;
    }

    if (Distance(entity->m_sphere.c, place) > 20.0f) {
        std::snprintf(why, size, "the map has it at %.1f %.1f %.1f", entity->m_sphere.c.x, entity->m_sphere.c.y, entity->m_sphere.c.z);
        return;
    }

    // Spawn and Despawn are played once. Their ends may show nothing at all. Out of view an animation stands still.
    if (const auto* animated = dynamic_cast<const CGGameObject_C_TypeAnimated*>(object->m_typeData)) {
        if (!entity->m_culled && (animated->m_animState == 0 || animated->m_animState == 12) && static_cast<int32_t>(FrameTime::s_curTimeMs - animated->m_nextAnimTime) > 0) {
            std::snprintf(why, size, "it stays at the end of its animation %s", CGGameObject_C_TypeAnimated::s_animStateNames[animated->m_animState]);
            return;
        }
    }

    // Everything is there. The last question is whether the map passes it on when one looks straight at it.
    if (!entity->m_culled || away > kInView || away < 2.0f) {
        return;
    }

    const C3Vector middle(place.x, place.y, place.z + 1.5f);
    const C3Vector to = middle - eye;
    const float length = std::sqrt(to.SquaredMag());
    const C3Vector ahead = camera->Forward();

    if ((to.x * ahead.x + to.y * ahead.y + to.z * ahead.z) / length < kAhead) {
        return;
    }

    C3Vector hit;
    float part = 1.0f;

    if (World::Intersect(eye, middle, &hit, &part, kWalls, nullptr)) {
        return;
    }

    std::snprintf(why, size, "the map leaves it out (%s, in %s, sphere %.1f)", entity->m_culled == 2 ? "never looked at" : "out of view",
        entity->QueryInterior() ? "a building" : "the open", entity->m_sphere.r);
}

// The pictures that its model waits for, at once. False if it waits for none.
bool LoadPictures(CGGameObject_C* object) {
    CM2Model* model = object->m_worldModel;
    bool waits = false;

    if (!model || !model->IsLoaded(0, 0)) {
        return false;
    }

    for (uint32_t i = 0; i < model->m_shared->m_data->m_textures.m_count; i++) {
        if (model->m_textures[i] && !TextureGetGxTex(model->m_textures[i], 0, nullptr)) {
            TextureLoadNow(model->m_textures[i]);
            waits = true;
        }
    }

    return waits;
}

// Everything between the object and the screen once more: model file, model, place in the map, animation.
void Reload(CGGameObject_C* object) {
    const WOWGUID guid = object->m_obj->m_guid;
    CM2Model* old = object->m_worldModel;

    if (old) {
        // The next one to ask for this file gets it from the disk.
        old->m_shared->Forget();
        old->SetSequenceCallback(nullptr, 0);
        old->SetEventCallback(nullptr, 0);
    }

    const char* file = nullptr;
    CM2Model* model = object->GetModelFileName(&file) ? World::s_m2Scene->CreateModel(file, 0) : nullptr;

    if (!model) {
        Log("  no new model: %s", file ? file : "no file for its display");
        return;
    }

    if (object->m_worldObject) {
        World::ObjectDestroy(object->m_worldObject);
        object->m_worldObject = nullptr;
    }

    // The old model's animation does not end any more, and what it kept locked would stay for ever.
    while (object->IsObjectLocked()) {
        object->SetObjectLocked(0);
    }

    object->m_pendingOneShotAnim = 0;
    object->m_modelFlags = (object->m_modelFlags & ~(kDisabled | kReenabled)) | kSetUp;
    object->m_scale = object->GetScale();
    object->m_scaleChangeTime = 0;
    object->SetModel(model);
    model->Release();
    model->SetEventCallback(reinterpret_cast<void*>(&CGGameObject_C::AnimEventCallback), guid.m_guid);
    model->SetSequenceCallback(reinterpret_cast<void*>(&CGGameObject_C::SequenceCallback), guid.m_guid);
    object->AddWorldObject();
    object->DoFade(object->GetBaseAlpha(), 0);

    if (auto* animated = dynamic_cast<CGGameObject_C_TypeAnimated*>(object->m_typeData)) {
        animated->ResetAnimState();
    }
}

void Look(uint64_t guid, const CGCamera* camera, uint32_t now) {
    CGGameObject_C* object = Find(guid);

    if (!object || !Watched(object)) {
        return;
    }

    auto [at, isNew] = s_seen.try_emplace(guid);
    Seen& seen = at->second;
    seen.here = true;
    seen.entry = object->m_obj->m_entryID;
    const C3Vector place = object->GetPosition();

    if (isNew) {
        Log("came: %u %llX at %.1f %.1f %.1f", seen.entry, static_cast<unsigned long long>(guid), place.x, place.y, place.z);
    }

    char why[700];
    WhyNot(object, camera, why, sizeof(why));

    if (!why[0]) {
        // Only what has been looked at says that it is well: out of reach nothing was asked.
        if (seen.reloads && object->m_worldObject && !object->m_worldObject->m_culled) {
            Log("  drawn: %u %llX, %.1f s after the reload", seen.entry, static_cast<unsigned long long>(guid), (now - seen.reloaded) * 0.001f);
            seen.reloads = 0;
        }

        seen.since = 0;
        return;
    }

    if (!seen.since) {
        seen.since = now ? now : 1;
        return;
    }

    if (now - seen.since < kPatienceMs || seen.reloads > kMostReloads || (seen.reloads && now - seen.reloaded < kAgainMs)) {
        return;
    }

    const auto* animated = dynamic_cast<const CGGameObject_C_TypeAnimated*>(object->m_typeData);
    Log("NOT DRAWN: %u %llX at %.1f %.1f %.1f, %.0f yd away, for %.1f s: %s", seen.entry, static_cast<unsigned long long>(guid), place.x, place.y, place.z,
        Distance(place, camera->m_position), (now - seen.since) * 0.001f, why);
    Log("  object flags %X, alpha %u to %u, map flags %X, culled %d, animation %d, packs %X", object->m_modelFlags, object->m_alpha, object->m_fadeEndAlpha,
        object->m_worldObject ? object->m_worldObject->m_staticFlags : 0, object->m_worldObject ? object->m_worldObject->m_culled : -1,
        animated ? animated->m_animState : -1, CenturionGraphicsPacks::Active());

    char queue[200];
    TextureDescribeQueue(queue, sizeof(queue));
    Log("  %s", queue);
    seen.reloaded = now;

    if (++seen.reloads > kMostReloads) {
        Log("  given up after %d reloads", kMostReloads);
        return;
    }

    s_reloads++;

    // A new model lets go of the old one's pictures: those that only wait for their turn are read for the model that is there.
    if ((seen.reloads & 1) && LoadPictures(object)) {
        Log("  its pictures are read at once");
        return;
    }

    Reload(object);
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness. MadosQAUndrawn(entry, "how") breaks the nearest such object in one of the ways WhyNot knows; without
// "how" it only answers: whether it is there, why it is not drawn, and how many reloads there have been.
int32_t Script_QaUndrawn(lua_State* L) {
    const uint32_t entry = static_cast<uint32_t>(lua_tonumber(L, 1));
    const char* how = lua_isstring(L, 2) ? lua_tostring(L, 2) : "";

    // How much may be read at a time: with 1 byte no new picture gets its turn.
    if (!std::strcmp(how, "starve") || !std::strcmp(how, "feed")) {
        TextureSetReadAhead(how[0] == 's' ? 1 : 0);
        return 0;
    }

    CGCamera* camera = CGWorldFrame::GetActiveCamera();
    CGGameObject_C* object = nullptr;
    float nearest = kReach;
    s_guids.clear();
    ClntObjMgrEnumVisibleObjects(&Collect, nullptr);

    for (uint64_t guid : s_guids) {
        CGGameObject_C* one = Find(guid);

        if (one && camera && one->m_obj->m_entryID == entry && Distance(one->GetPosition(), camera->m_position) < nearest) {
            nearest = Distance(one->GetPosition(), camera->m_position);
            object = one;
        }
    }

    if (!object) {
        lua_pushboolean(L, 0);
        return 1;
    }

    auto* animated = dynamic_cast<CGGameObject_C_TypeAnimated*>(object->m_typeData);

    if (!std::strcmp(how, "off")) {
        object->m_modelFlags |= kDisabled;
    } else if (!std::strcmp(how, "hidden") && object->m_worldObject) {
        World::ObjectSetHidden(object->m_worldObject, 1);
    } else if (!std::strcmp(how, "transparent")) {
        object->DoFade(0.0f, 0);
    } else if (!std::strcmp(how, "unplaced") && object->m_worldObject) {
        World::ObjectDestroy(object->m_worldObject);
        object->m_worldObject = nullptr;
    } else if (!std::strcmp(how, "despawned") && animated) {
        animated->ActivateOneShotAnim(12);
    } else if (!std::strcmp(how, "unread") && object->m_worldModel) {
        // A model whose file never comes.
        const char* file = nullptr;
        object->GetModelFileName(&file);
        object->m_worldModel->m_shared->Forget();
        CM2Model* model = World::s_m2Scene->CreateModel(file, 0);
        CM2Shared* shared = model->m_shared;

        if (shared->m_asyncObject && shared->m_asyncObject->IsPending() && AsyncFile::Cancel(shared->m_asyncObject, nullptr)) {
            shared->m_asyncObject = nullptr;
        }

        object->SetModel(model);
        model->Release();
    }

    char why[700] = "no camera";

    if (camera) {
        WhyNot(object, camera, why, sizeof(why));
    }

    lua_pushboolean(L, 1);
    lua_pushstring(L, why);
    lua_pushnumber(L, s_reloads);
    lua_pushboolean(L, object->m_worldObject && !object->m_worldObject->m_culled);
    return 4;
}
#endif

}

void UndrawnObjects::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQAUndrawn", &Script_QaUndrawn);
#endif
}

void UndrawnObjects::Frame() {
    const uint32_t now = FrameTime::s_curTimeMs;

    if (now - s_last < kLookMs) {
        return;
    }

    s_last = now;
    const CGCamera* camera = CGWorldFrame::GetActiveCamera();

    if (!camera || !ClntObjMgrGetCurrent()) {
        return;
    }

    if (ClntObjMgrGetMapID() != s_mapID) {
        s_seen.clear();
        s_mapID = ClntObjMgrGetMapID();
    }

    for (auto& [guid, seen] : s_seen) {
        seen.here = false;
    }

    // A reload changes the list that is gone through.
    s_guids.clear();
    ClntObjMgrEnumVisibleObjects(&Collect, nullptr);
    const bool first = s_seen.empty();
    const std::vector<uint64_t> guids = s_guids;

    if (first) {
        for (uint64_t guid : guids) {
            CGGameObject_C* object = Find(guid);

            if (object && Watched(object)) {
                Log("---- map %u, packs %X", s_mapID, CenturionGraphicsPacks::Active());
                break;
            }
        }
    }

    for (uint64_t guid : guids) {
        Look(guid, camera, now);
    }

    for (auto at = s_seen.begin(); at != s_seen.end();) {
        if (at->second.here) {
            ++at;
        } else {
            Log("went: %u %llX", at->second.entry, static_cast<unsigned long long>(at->first));
            at = s_seen.erase(at);
        }
    }
}

void UndrawnObjects::Leave() {
    s_seen.clear();
    s_mapID = 0xFFFFFFFF;
}
