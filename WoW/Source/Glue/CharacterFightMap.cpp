#include "WoW/Source/Glue/CharacterFightMap.h"
#include <algorithm>
#include <cmath>
#include "Engine/Source/Base/Coordinate.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FFX/FFX.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/ShaderEffect/ShaderEffect.h"
#include "Engine/Source/Os/OsFile.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Services/AsyncFile.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/Tempest/C4Vector.h"
#include "Engine/Source/Tempest/CRect.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/MapRec.h"
#include "WoW/Source/Glue/CGlueMgr.h"
#include "WoW/Source/Glue/CSimpleModelFFX.h"
#include "WoW/Source/Glue/CharacterSelection.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Camera.h"
#include "WoW/Source/Ui/CenturionGraphicsProfile.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/DayNight.h"
#include "WoW/Source/WorldClient/DayNight__DNInfo.h"
#include "WoW/Source/WorldClient/Map.h"
#include "WoW/Source/WorldClient/MapWeather.h"
#include "WoW/Source/WorldClient/World.h"
#include "WoW/Source/WorldClient/WorldParam.h"

extern CVar* g_cvAutoInteract;

namespace {

// The fog hides what is farther, and it bounds what is read and drawn.
constexpr float FAR_CLIP = 450.0f;
constexpr float NEAR_CLIP = 0.2f;
// Late morning, whatever the hour on the realm: the character screen is never dark.
constexpr float TIME_OF_DAY = 0.44f;
// Files come in waves (a building names its groups, they name their pictures), and only what is looked at is asked for: it is
// all there when the camera has turned round once (CharacterFight's LOOK_STEP) without anything being read.
constexpr int32_t QUIET = 7;
// A busy disk can take very long, and then the picture of the place is not to stand still for it: after SETTLES only what one
// walks on is waited for, and after ENOUGH nothing any more. Logs\\CharacterFight.log says what was missing.
constexpr uint32_t SETTLES = 3000;
constexpr uint32_t ENOUGH = 12000;
constexpr uint32_t PATIENCE = 20000;
constexpr uint32_t HURRY = 24;              // milliseconds of every frame
constexpr uint32_t READ_AHEAD = 0x2000000;  // pictures on their way, in bytes
constexpr uint32_t GROUND_FLAGS = 0x100111;

CGWorldFrame* s_frame;
bool s_streams;
bool s_looking;
bool s_ready;
bool s_behind;
bool s_turn;
uint32_t s_waited;           // milliseconds spent reading, without the time nothing was drawn (a minimized window)
int32_t s_quiet;            // frames since something was being read
int32_t s_solid;            // frames since anything else than pictures was
int32_t s_mapID;
int32_t s_pretends;
bool s_noted;
HSLOG s_log;
int32_t s_frames;           // drawn since the map was opened
uint32_t s_drawn;           // when the last frame was drawn
C44Matrix s_viewProjection;
C3Vector s_eye;

// The camera reads its options when it is made; the game registers them only on the way into the world, every time anew.
// So does this: logging out and connecting delete them, and the pointers kept from before lead to freed memory.
void RegisterCameraOptions() {
    CameraRegisterCVars();
    g_cvAutoInteract = CVar::Register("autoInteract", "Toggles auto-move to interact target", 0x10, "0", nullptr, CATEGORY_GAME, false, nullptr, false);
}

void FarClip() {
    // Both, or the world would think the player has just raised it and show a loading screen.
    World::s_farClip = std::min(World::s_farClip, FAR_CLIP);
    World::s_prevFarClip = World::s_farClip;
}

void Note(const char* what, const char* names) {
    if (!s_log) {
        OsCreateDirectory("Logs", 0);
        SLogCreate("Logs\\CharacterFight.log", 0, &s_log);
    }

    const MapRec* map = g_mapDB.GetRecord(s_mapID);
    char text[1400];
    SStrPrintf(text, sizeof(text), "%s %s after %.1f s and %d frames, still to be read: %s", map && map->m_directory ? map->m_directory : "?", what, s_waited * 0.001f, s_frames, names);
    SLogWrite(s_log, "%s", text);
    SLogFlush(s_log);
}

void SeeWhetherReady() {
    s_quiet = CharacterFightMap::Reads() ? 0 : s_quiet + 1;
    s_ready = s_quiet > QUIET;

    if (s_ready || s_waited < SETTLES) {
        return;
    }

    char names[1200];
    const bool needed = AsyncFileReadNames(names, sizeof(names)) || s_pretends == 2;
    s_solid = needed ? 0 : s_solid + 1;
    s_ready = s_solid > QUIET || s_waited > ENOUGH;

    if (s_ready || !s_noted) {
        Note(s_ready ? "shown" : "waits", names);
        s_noted = true;
    }
}

void Draw() {
    CImVector black;
    black.b = 0x00;
    black.g = 0x00;
    black.r = 0x00;
    black.a = 0xFF;
    GxSceneClear(3, black);

    if (!s_looking) {
        return;
    }

    const uint32_t now = OsGetAsyncTimeMs();
    const float elapsed = std::min(0.25f, (now - s_drawn) * 0.001f);
    s_waited += std::min(now - s_drawn, 1000u);
    s_drawn = now;

    // Other screens (a new character's) put their own effect back when they open.
    if (FFX::s_effect != CGWorldFrame::ffxEffectGlow) {
        FFX::SetEffect(CGWorldFrame::ffxEffectGlow);
    }

    FarClip();
    s_frame->m_viewportDDC = {0.0f, 0.0f, NDCToDDCHeight(1.0f), NDCToDDCWidth(1.0f)};
    s_frame->m_viewportNDC = {0.0f, 0.0f, 1.0f, 1.0f};
    s_frame->m_elapsedSec = elapsed;

    C44Matrix projection;
    C44Matrix view;
    GxXformProjection(projection);
    GxXformView(view);

    // What CGWorldFrame::RenderWorld does for a player, without one.
    CGCamera* camera = s_frame->m_camera;
    camera->m_nearZ = NEAR_CLIP;
    camera->m_farZ = World::s_farClip;
    C3Vector eye = camera->m_position;
    C3Vector target = eye + camera->Forward();
    camera->SetupWorldProjection(s_frame->m_viewportDDC);
    GxXformViewProj(s_viewProjection);
    s_frame->UpdateDayNight(elapsed);
    DayNight::DNInfo* light = DayNight::GetInfo();
    light->m_dayProgression = TIME_OF_DAY;
    light->m_timeOfDay = static_cast<uint32_t>(TIME_OF_DAY * 1440.0f);
    CWorld::Update(&eye, &target, &eye);
    s_frame->OnWorldRender();

    GxXformSetProjection(projection);
    GxXformSetView(view);
    CShaderEffect::UpdateProjMatrix();

    s_frames++;

    if (!s_ready) {
        SeeWhetherReady();
    }
}

}

bool CharacterFightMap::Possible(int32_t mapID) {
    const MapRec* map = g_mapDB.GetRecord(mapID);

    if (!map || !map->m_directory || !World::s_m2Scene || !World::s_weather) {
        return false;
    }

    char path[260];
    SStrPrintf(path, sizeof(path), "World\\Maps\\%s\\%s.wdt", map->m_directory, map->m_directory);
    return SFile::FileExistsEx(path, 0) != 0;
}

bool CharacterFightMap::Start(int32_t mapID, const C3Vector& at) {
    if (s_frame) {
        return true;
    }

    if (!Possible(mapID) || CMap::bActive || CGWorldFrame::s_currentWorldFrame || ClntObjMgrGetCurrent()) {
        return false;
    }

    RegisterCameraOptions();

    // The world frame sets up the screen effects anew, as if there had been none.
    FFX::SetEffect(nullptr);
    FFX::Destroy();
    s_frame = static_cast<CGWorldFrame*>(CGWorldFrame::Create(nullptr));

    if (!s_frame) {
        FFX::Init();
        FFX::SetEffect(CGlueMgr::m_glowEffect);
        return false;
    }

    // It is drawn by us, in the character screen's own turn, and hears of no keys or clicks.
    s_frame->Hide();
    s_frame->m_camera->m_position = at;
    s_frame->m_camera->m_nearZ = NEAR_CLIP;
    s_frame->m_camera->m_farZ = FAR_CLIP;

    C3Vector position = at;
    CVar* farClip = CWorldParam::cvar_farClip;
    const float wanted = farClip->m_floatValue;
    farClip->m_floatValue = std::min(wanted, FAR_CLIP);
    s_streams = true;
    CWorld::LoadMap(g_mapDB.GetRecord(mapID)->m_directory, &position, mapID, 1);
    s_streams = false;
    farClip->m_floatValue = wanted;
    FarClip();

    s_waited = 0;
    s_quiet = 0;
    s_solid = 0;
    s_mapID = mapID;
    s_noted = false;
    s_frames = 0;
    s_drawn = OsGetAsyncTimeMs();
    s_ready = false;
    s_looking = false;
    return true;
}

void CharacterFightMap::Stop() {
    if (!s_frame) {
        return;
    }

    Hasten(false);

    // As when a character leaves the world.
    CGWorldFrame::SetScreenEffect(0);
    World::UnloadMap();
    World::s_weather->Reset();
    FFX::SetEffect(nullptr);
    delete s_frame;
    s_frame = nullptr;
    s_ready = false;
    s_looking = false;
    s_behind = false;
    CenturionGraphicsProfile::OnLeaveWorld();

    // The world frame took the screen effects with it.
    if (CGlueMgr::m_glowEffect) {
        FFX::Init();
        FFX::SetEffect(CGlueMgr::m_glowEffect);
    }
}

void CharacterFightMap::OptionsDeleted() {
    if (s_frame) {
        RegisterCameraOptions();
    }
}

bool CharacterFightMap::Running() {
    return s_frame != nullptr;
}

bool CharacterFightMap::Streams() {
    return s_streams;
}

bool CharacterFightMap::Ready() {
    return s_ready;
}

int32_t CharacterFightMap::Frames() {
    return s_frames;
}

bool CharacterFightMap::TooLong() {
    return s_waited > PATIENCE;
}

bool CharacterFightMap::Reads() {
    return s_pretends || AsyncFileReadIsReading();
}

void CharacterFightMap::Pretend(int32_t what) {
    s_pretends = what;
}

void CharacterFightMap::Look(const C3Vector& from, const C3Vector& at, float fov) {
    if (!s_frame) {
        return;
    }

    C3Vector forward = at - from;
    const float length = std::sqrt(forward.SquaredMag());

    if (length < 0.01f) {
        return;
    }

    CGCamera* camera = s_frame->m_camera;
    camera->m_position = from;
    camera->SetFacing(forward * (1.0f / length));
    camera->m_fov = fov;
    s_eye = from;
    s_looking = true;
}

bool CharacterFightMap::Project(const C3Vector& point, float& x, float& y) {
    if (!s_frame || !s_looking) {
        return false;
    }

    // The view has no place in it: the world is drawn round the camera.
    C4Vector at;
    at.x = point.x - s_eye.x;
    at.y = point.y - s_eye.y;
    at.z = point.z - s_eye.z;
    at.w = 1.0f;
    at = at * s_viewProjection;

    if (at.w < 0.1f) {
        return false;
    }

    x = 0.5f + 0.5f * at.x / at.w;
    y = 0.5f + 0.5f * at.y / at.w;
    return true;
}

bool CharacterFightMap::Ground(float x, float y, float top, float bottom, float& z) {
    C3Vector hit;
    float distance = 1.0f;

    if (!World::Intersect(C3Vector(x, y, top), C3Vector(x, y, bottom), &hit, &distance, GROUND_FLAGS, nullptr)) {
        return false;
    }

    z = hit.z;
    return true;
}

float CharacterFightMap::Reach(const C3Vector& from, const C3Vector& to, uint32_t flags) {
    C3Vector hit;
    float distance = 1.0f;
    return World::Intersect(from, to, &hit, &distance, flags, nullptr) ? std::clamp(distance, 0.0f, 1.0f) : 1.0f;
}

void CharacterFightMap::Hasten(bool wanted) {
    TextureSetReadAhead(wanted ? READ_AHEAD : 0);
}

void CharacterFightMap::Hurry() {
    const uint32_t started = OsGetAsyncTimeMs();

    while (AsyncFileReadIsReading() && OsGetAsyncTimeMs() - started < HURRY) {
        AsyncFileReadPollHandler(nullptr, nullptr);
        OsSleep(1);
    }
}

void CharacterFightMap::WorkBehind(bool wanted) {
    s_behind = wanted;
}

bool CharacterFightMap::Render(CSimpleModelFFX* frame) {
    if (!s_frame) {
        return false;
    }

    if (frame == CCharacterSelection::m_modelFrame) {
        Draw();
        return true;
    }

    // Every other frame has to do: that screen should not become slow.
    s_turn = !s_turn;

    if (s_behind && s_turn) {
        float viewport[6];
        GxXformViewport(viewport[0], viewport[1], viewport[2], viewport[3], viewport[4], viewport[5]);
        Draw();
        GxXformSetViewport(viewport[0], viewport[1], viewport[2], viewport[3], viewport[4], viewport[5]);
    }

    // The map's screen effect is not that screen's.
    if (CGlueMgr::m_glowEffect && FFX::s_effect != CGlueMgr::m_glowEffect) {
        FFX::SetEffect(CGlueMgr::m_glowEffect);
    }

    return false;
}
