#include "WoW/Source/Ui/VictoryPodium.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Services/AsyncFile.h"
#include "Engine/Source/SoundEngine/SoundEngine.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/ChrClassesRec.h"
#include "WoW/Source/Net/NetClient/NetClient.h"
#include "WoW/Source/Net/Types.h"
#include "WoW/Source/Object/ObjectClient/KillCam.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/WGUID.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Camera.h"
#include "WoW/Source/Ui/BattlefieldInfo.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/World.h"
#include "WoW/Source/WowServices/WDataStore.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

namespace VictoryPodium {
namespace {

constexpr uint32_t MAGIC = 0x4D444F50;              // "PODM"
constexpr uint32_t HARD_CONTROL_MAGIC = 0x54434348; // "HCCT"
constexpr uint8_t VERSION = 2;                      // 1 was a panel beside the scoreboard
constexpr uint8_t HARD_CONTROL_VERSION = 1;
constexpr uint32_t MAX_PLACES = 3;

struct Place {
    WOWGUID guid;       // the stand-in's
    std::string name;
    uint8_t classId;
    uint8_t reason;
    uint32_t value;
    uint8_t title;      // 0: none, or a server that knows of none
    float head;         // above their feet, the highest it has been: a bow does not take what is written there along
};

struct Packet {
    uint16_t opcode;
    std::vector<uint8_t> body;
};

struct Scene {
    C3Vector spot;      // the middle of the podium, on the ground
    float facing;       // to the camera
    std::vector<Place> places;
    std::vector<Packet> packets;
    std::vector<WOWGUID> objects;
};

uint32_t s_extraColumns;
CVar* s_victoryPodium;

Scene s_scene;
bool s_wanted;          // the interface wants to see it
bool s_up;              // the stand-ins are there, everybody else is hidden
bool s_ready;
uint32_t s_putUp;
uint32_t s_since;       // when it went up, then when it was ready

float s_viewMiddle;     // of the part of the screen it is seen in, -1 to 1 ...
float s_viewHalf = 1.0f; // ... and half its width, 1 = the whole screen
float s_middle;         // the same, as they are now on the way there
float s_half = 1.0f;

bool s_cameraTaken;
C3Vector s_cameraPosition;
C33Matrix s_cameraFacing;

constexpr uint32_t SETTLE_MS = 300;     // the first files are not asked for at once
constexpr uint32_t LOAD_MS = 3000;      // the land and the models may take this long

// The seconds go behind the row's own stats, where the scoreboard finds the last column.
bool ReadHardControl(CDataStore* msg) {
    uint32_t count;
    msg->Get(count);

    if (count != CGBattlefieldInfo::m_numScoreEntries || msg->m_size < msg->m_read + count * 4) {
        return false;
    }

    uint32_t column = CGBattlefieldInfo::m_numWorldStateStats;
    bool room = column < std::size(CGBattlefieldInfo::m_scores[0]->m_stats);

    for (uint32_t i = 0; i < count; i++) {
        uint32_t seconds;
        msg->Get(seconds);

        if (room) {
            CGBattlefieldInfo::m_scores[i]->m_stats[column] = seconds;
        }
    }

    s_extraColumns = room ? 1 : 0;
    return true;
}

// Reads what BattlegroundPodium.cpp writes. False when it is not all there.
bool ReadScene(CDataStore* msg, Scene& scene) {
    uint8_t count = 0;
    msg->Get(scene.spot.x);
    msg->Get(scene.spot.y);
    msg->Get(scene.spot.z);
    msg->Get(scene.facing);
    msg->Get(count);

    for (uint32_t i = 0; i < count && msg->m_read < msg->m_size; i++) {
        Place place = {};
        char name[256] = {};
        msg->Get(place.guid.m_guid);
        msg->GetString(name, sizeof(name));
        msg->Get(place.classId);
        msg->Get(place.reason);
        msg->Get(place.value);
        place.name = name;
        scene.places.push_back(std::move(place));
    }

    uint8_t packets = 0;
    msg->Get(packets);

    for (uint32_t i = 0; i < packets && msg->m_size >= msg->m_read + 6; i++) {
        Packet packet;
        uint32_t size;
        msg->Get(packet.opcode);
        msg->Get(size);

        if (msg->m_read > msg->m_size || size > msg->m_size - msg->m_read) {
            return false;
        }

        packet.body.resize(size);
        msg->GetData(packet.body.data(), size);
        scene.packets.push_back(std::move(packet));
    }

    for (Place& place : scene.places) {
        if (msg->m_read < msg->m_size) {
            msg->Get(place.title);
        }
    }

    return msg->m_read <= msg->m_size && !scene.places.empty() && scene.places.size() <= MAX_PLACES && scene.places.size() == count && scene.packets.size() == packets;
}

bool Enabled() {
    return s_victoryPodium && s_victoryPodium->m_intValue != 0;
}

void Handle(uint16_t opcode, const uint8_t* data, uint32_t size) {
    WDataStore msg;
    msg.Put(opcode);
    msg.PutData(data, size);
    msg.m_read = 0;
    ClientServices::Connection()->ProcessMessage(FrameTime::s_curTimeMs, &msg, 0);
}

CGUnit_C* Winner(uint32_t index) {
    return s_up && index < s_scene.places.size() ? static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(s_scene.places[index].guid, TYPEMASK_UNIT, __FILE__, __LINE__)) : nullptr;
}

void PutUp() {
    KillCam::Stop();      // one other picture at a time
    s_up = true;
    s_ready = false;
    s_since = s_putUp = FrameTime::s_curTimeMs;
    s_middle = s_viewMiddle;
    s_half = s_viewHalf;

    for (const Packet& packet : s_scene.packets) {
        // A block that creates an object: how many (one), that it does, and whom.
        if (packet.opcode == SMSG_UPDATE_OBJECT) {
            CDataStore block;
            block.PutData(packet.body.data(), static_cast<uint32_t>(packet.body.size()));
            block.Finalize();
            uint32_t count;
            uint8_t type;
            SmartGUID guid;
            block.Get(count);
            block.Get(type);
            block >> guid;
            s_scene.objects.push_back(guid);
        }

        Handle(packet.opcode, packet.body.data(), static_cast<uint32_t>(packet.body.size()));
    }
}

void TakeDown() {
    if (!s_up) {
        return;
    }

    for (const WOWGUID& guid : s_scene.objects) {
        if (ClntObjMgrObjectPtr(guid, TYPEMASK_OBJECT, __FILE__, __LINE__)) {
            uint8_t body[9] = {};
            std::memcpy(body, &guid.m_guid, sizeof(guid.m_guid));
            Handle(SMSG_DESTROY_OBJECT, body, sizeof(body));
        }
    }

    // Their last cheers do not go on where the ears are back again.
    SE2::StopRecentSounds("SFX", FrameTime::s_curTimeMs - s_putUp, 0.3f);
    s_scene.objects.clear();
    s_up = false;
    s_ready = false;
}

void GiveCameraBack() {
    CGCamera* camera = s_cameraTaken ? CGWorldFrame::GetActiveCamera() : nullptr;
    s_cameraTaken = false;

    if (camera) {
        camera->m_position = s_cameraPosition;
        camera->m_facing = s_cameraFacing;
    }
}

int32_t PlaceArgument(lua_State* L) {
    return lua_isnumber(L, 1) ? static_cast<int32_t>(lua_tonumber(L, 1)) - 1 : -1;
}

int32_t Script_GetNumPlaces(lua_State* L) {
    lua_pushnumber(L, static_cast<double>(s_scene.places.size()));
    return 1;
}

int32_t Script_GetPlace(lua_State* L) {
    size_t index = PlaceArgument(L);

    if (index >= s_scene.places.size()) {
        return 0;
    }

    const Place& place = s_scene.places[index];
    ChrClassesRec* chrClass = g_chrClassesDB.GetRecord(place.classId);
    lua_pushstring(L, place.name.c_str());
    lua_pushstring(L, chrClass ? chrClass->m_filename : "");
    lua_pushnumber(L, place.reason);
    lua_pushnumber(L, place.value);
    lua_pushnumber(L, place.title);
    return 5;
}

int32_t Script_Show(lua_State* L) {
    s_wanted = lua_toboolean(L, 1) != 0;
    return 0;
}

int32_t Script_IsReady(lua_State* L) {
    lua_pushboolean(L, s_ready);
    return 1;
}

int32_t Script_SetView(lua_State* L) {
    float left = std::clamp(static_cast<float>(lua_tonumber(L, 1)), 0.0f, 1.0f);
    float right = std::clamp(static_cast<float>(lua_tonumber(L, 2)), 0.0f, 1.0f);
    s_viewMiddle = left + right - 1.0f;
    s_viewHalf = std::max(right - left, 0.2f);
    return 0;
}

// Where that is on the screen, 0 to 1. Nothing when it is not there.
int32_t PushOnScreen(lua_State* L, const C3Vector& position) {
    CGWorldFrame* frame = CGWorldFrame::s_currentWorldFrame;
    CRect rect = {};
    C3Vector screen;

    if (!frame || !frame->GetRect(&rect) || rect.maxX <= rect.minX || rect.maxY <= rect.minY || !frame->GetScreenCoordinates(position, &screen, nullptr, true)) {
        return 0;
    }

    lua_pushnumber(L, screen.x / (rect.maxX - rect.minX));
    lua_pushnumber(L, screen.y / (rect.maxY - rect.minY));
    return 2;
}

int32_t Script_GetAnchor(lua_State* L) {
    CGUnit_C* winner = Winner(PlaceArgument(L));

    if (!winner) {
        return 0;
    }

    // The front of what they stand on.
    constexpr float FRONT = 1.55f;
    C3Vector edge = winner->GetPosition();
    edge.x += FRONT * cosf(s_scene.facing);
    edge.y += FRONT * sinf(s_scene.facing);
    return PushOnScreen(L, edge);
}

int32_t Script_GetHead(lua_State* L) {
    int32_t index = PlaceArgument(L);
    CGUnit_C* winner = Winner(index);

    if (!winner) {
        return 0;
    }

    constexpr float ABOVE = 0.25f;
    C3Vector head = winner->GetPosition();

    if (winner->m_worldModel && winner->m_worldModel->IsLoaded(0, 0)) {
        s_scene.places[index].head = std::max(s_scene.places[index].head, winner->GetNamePosition().z - head.z);
    }

    if (s_scene.places[index].head <= 0.0f) {
        return 0;
    }

    head.z += s_scene.places[index].head + ABOVE;
    return PushOnScreen(L, head);
}

int32_t Script_Emote(lua_State* L) {
    if (CGUnit_C* winner = Winner(PlaceArgument(L))) {
        uint8_t body[12];
        uint32_t emote = static_cast<uint32_t>(lua_tonumber(L, 2));
        std::memcpy(body, &emote, sizeof(emote));
        std::memcpy(body + sizeof(emote), &winner->m_obj->m_guid.m_guid, sizeof(uint64_t));
        Handle(SMSG_EMOTE, body, sizeof(body));
    }

    return 0;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness. MadosQAVictoryPodium(x, y, z, facing): a podium without anything on it there, on the map the player
// is on, to look at a spot; without arguments: it goes again.
int32_t Script_QaVictoryPodium(lua_State* L) {
    TakeDown();
    s_scene = Scene();
    s_wanted = lua_isnumber(L, 4) != 0;

    if (s_wanted) {
        s_scene.spot = C3Vector(static_cast<float>(lua_tonumber(L, 1)), static_cast<float>(lua_tonumber(L, 2)), static_cast<float>(lua_tonumber(L, 3)));
        s_scene.facing = static_cast<float>(lua_tonumber(L, 4));
        s_scene.places.resize(1);
    }

    return 0;
}

// MadosQAPodiumAnimation(place): the animation that winner plays now (Object/ObjectClient/Types.h: 0 stands, 193 hovers).
int32_t Script_QaPodiumAnimation(lua_State* L) {
    CGUnit_C* winner = Winner(PlaceArgument(L));

    if (!winner || !winner->m_worldModel || !winner->m_worldModel->IsLoaded(0, 0)) {
        return 0;
    }

    lua_pushnumber(L, winner->m_worldModel->GetBoneSequenceId(0xFFFFFFFF));
    return 1;
}
#endif

}

void Read(CDataStore* msg, bool matchOver) {
    s_extraColumns = 0;

    while (msg->m_size >= msg->m_read + 6) {
        uint32_t magic;
        uint8_t version;
        msg->Get(magic);
        msg->Get(version);

        if (magic == HARD_CONTROL_MAGIC && version == HARD_CONTROL_VERSION) {
            if (msg->m_size < msg->m_read + 4 || !ReadHardControl(msg)) {
                return;
            }

            continue;
        }

        Scene scene;

        // The same one comes with every look at the final scores.
        if (magic == MAGIC && version == VERSION && matchOver && ReadScene(msg, scene) && (s_scene.places.empty() || s_scene.places[0].guid != scene.places[0].guid)) {
            TakeDown();
            s_scene = std::move(scene);
        }

        return;
    }
}

uint32_t ExtraColumns() {
    return CGBattlefieldInfo::m_activeIndex >= 0 ? s_extraColumns : 0;
}

int32_t PushColumnInfo(lua_State* L) {
    lua_pushstring(L, "Hard CC");
    lua_pushstring(L, "");
    lua_pushstring(L, "Seconds you kept enemies stunned, feared, polymorphed or otherwise out of control.");
    return 3;
}

void Frame() {
    GiveCameraBack();
    bool wanted = s_wanted && Enabled() && !s_scene.places.empty() && ClntObjMgrGetActivePlayerObj();

    if (wanted && !s_up) {
        PutUp();
    } else if (!wanted) {
        TakeDown();
    }

    if (s_up && !s_ready) {
        uint32_t loading = FrameTime::s_curTimeMs - s_since;

        if ((loading >= SETTLE_MS && !AsyncFileReadIsReading()) || loading >= LOAD_MS) {
            s_ready = true;
            s_since = FrameTime::s_curTimeMs;
        }
    }
}

bool IsUp() {
    return s_up;
}

bool IsStandIn(const WOWGUID& guid) {
    return s_up && std::find(s_scene.objects.begin(), s_scene.objects.end(), guid) != s_scene.objects.end();
}

// Units are players, pets and guards alike. The place itself, its trees, houses and flags, stays.
int32_t Pose(CGObject_C* object, int32_t visible) {
    if (!s_up || !(object->m_obj->m_type & (TYPEMASK_UNIT | TYPEMASK_CORPSE | TYPEMASK_DYNAMICOBJECT))) {
        return visible;
    }

    return IsStandIn(object->m_obj->m_guid) ? visible : 0;
}

void PlaceWorld(C3Vector* position) {
    if (s_up) {
        *position = s_scene.spot;
    }
}

// From the front and a little above, far enough back for all three to fit into the part of the screen that is free, from
// the ground to what is written above the tallest of them. It arrives there from further away and from one side. Nothing
// is asked what may be in the way: the realm only takes places with a clear view, and the pedestals themselves would be,
// their collision is a cone of seven yards.
void PlaceCamera(CGCamera* camera) {
    CGWorldFrame* frame = CGWorldFrame::s_currentWorldFrame;

    if (!s_up || !camera || !frame) {
        return;
    }

    if (CGUnit_C* winner = Winner(0); winner && winner->m_worldObject) {
        CWorldScene::SetCameraTarget(winner->m_worldObject, WOWGUID{ winner->GetTransportGUID() });
    }

    constexpr float NEAREST = 11.0f;        // yards
    constexpr float FARTHEST = 14.0f;
    constexpr float CLEAR = 19.0f;          // SpotOf in the realm's BattlegroundPodium.cpp
    constexpr float HALF_WIDTH = 5.4f;      // what has to be seen of it
    constexpr float HALF_HEIGHT = 3.9f;
    constexpr float EYE = 3.1f;             // above the ground
    constexpr float AIM = 2.6f;
    constexpr float ARRIVAL_MS = 6000.0f;

    float part = 1.0f - expf(-4.0f * std::clamp(frame->m_elapsedSec, 0.0f, 0.25f));
    s_middle += (s_viewMiddle - s_middle) * part;
    s_half += (s_viewHalf - s_half) * part;

    const CRect& view = frame->m_viewportDDC;
    float aspect = view.maxY > view.minY ? (view.maxX - view.minX) / (view.maxY - view.minY) : 1.0f;
    float up = tanf(0.5f * camera->FOV() / sqrtf(1.0f + aspect * aspect));      // the angle is the diagonal's
    float across = up * aspect;
    float left = 1.0f - std::min((s_ready ? FrameTime::s_curTimeMs - s_since : 0) / ARRIVAL_MS, 1.0f);
    float ahead = left * left * left;
    float distance = std::clamp(std::max(HALF_WIDTH / (s_half * across), HALF_HEIGHT / up), NEAREST, FARTHEST);
    distance += (CLEAR - distance) * ahead;
    float from = s_scene.facing + 0.5f * ahead;
    const C3Vector& spot = s_scene.spot;
    C3Vector eye(spot.x + distance * cosf(from), spot.y + distance * sinf(from), spot.z + EYE + 1.5f * ahead);
    C3Vector middle(spot.x, spot.y, spot.z + AIM);

    // To see it further right the camera turns left.
    float turn = atanf(s_middle * across);
    C3Vector look(middle.x - eye.x, middle.y - eye.y, middle.z - eye.z);
    C3Vector target(eye.x + look.x * cosf(turn) - look.y * sinf(turn), eye.y + look.x * sinf(turn) + look.y * cosf(turn), middle.z);

    s_cameraPosition = camera->m_position;
    s_cameraFacing = camera->m_facing;
    s_cameraTaken = true;
    camera->SetPositionAndTargetWithRoll(eye, target, 0.0f);
    camera->CheckUnderwater();
}

void Leave() {
    GiveCameraBack();
    TakeDown();
    s_scene = Scene();
    s_wanted = false;
}

void RegisterCVars() {
    s_victoryPodium = CVar::Register("victoryPodium", "When a battleground or arena ends, see the best players of the winning side on a podium.", 0x10, "1", nullptr, CATEGORY_GAME, false, nullptr, false);
}

void RegisterScriptFunctions() {
    FrameScript_RegisterFunction("CenturionPodium_GetNumPlaces", &Script_GetNumPlaces);
    FrameScript_RegisterFunction("CenturionPodium_GetPlace", &Script_GetPlace);
    FrameScript_RegisterFunction("CenturionPodium_Show", &Script_Show);
    FrameScript_RegisterFunction("CenturionPodium_IsReady", &Script_IsReady);
    FrameScript_RegisterFunction("CenturionPodium_SetView", &Script_SetView);
    FrameScript_RegisterFunction("CenturionPodium_GetAnchor", &Script_GetAnchor);
    FrameScript_RegisterFunction("CenturionPodium_GetHead", &Script_GetHead);
    FrameScript_RegisterFunction("CenturionPodium_Emote", &Script_Emote);
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQAVictoryPodium", &Script_QaVictoryPodium);
    FrameScript_RegisterFunction("MadosQAPodiumAnimation", &Script_QaPodiumAnimation);
#endif
}

void UnregisterScriptFunctions() {
    FrameScript_UnregisterFunction("CenturionPodium_GetNumPlaces");
    FrameScript_UnregisterFunction("CenturionPodium_GetPlace");
    FrameScript_UnregisterFunction("CenturionPodium_Show");
    FrameScript_UnregisterFunction("CenturionPodium_IsReady");
    FrameScript_UnregisterFunction("CenturionPodium_SetView");
    FrameScript_UnregisterFunction("CenturionPodium_GetAnchor");
    FrameScript_UnregisterFunction("CenturionPodium_GetHead");
    FrameScript_UnregisterFunction("CenturionPodium_Emote");
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_UnregisterFunction("MadosQAVictoryPodium");
    FrameScript_UnregisterFunction("MadosQAPodiumAnimation");
#endif
}
}
