#include "WoW/Source/Glue/CharacterRoster.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "Engine/Source/Base/Coordinate.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/Frame/CSimpleTop.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Services/Camera.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/CRect.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/CreatureDisplayInfoRec.h"
#include "WoW/Source/DB/Rec/CreatureModelDataRec.h"
#include "WoW/Source/Glue/CSimpleModelFFX.h"
#include "WoW/Source/Glue/CharacterFight.h"
#include "WoW/Source/Glue/CharacterFightLooks.h"
#include "WoW/Source/Glue/CharacterSelection.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"

namespace {

// The room's model space is the group's: the selected character stands at the origin, +x is towards the camera and +y
// the right of the screen. One unit is a yard.
struct Spot {
    float x;
    float y;
};

// Where the others stand: rows behind the front, y in spacings. With each place, the way from it to the front and from
// the front to it, as the two inner points of a curve in yards at SPACING. The two who change places keep a yard apart
// and pass between the others.
struct Place {
    int32_t row;
    float y;
    Spot comes[2];
    Spot goes[2];
};

constexpr float SPACING = 1.4f;
constexpr float ROW = 2.2f;

constexpr Place PLACES[] = {
    {1, 1.05f, {{-1.1f, 0.0f}, {-2.2f, 0.5f}}, {{-1.1f, 1.6f}, {-1.1f, 1.6f}}},
    {1, -1.05f, {{-1.1f, 0.0f}, {-2.2f, -0.5f}}, {{-1.1f, -1.6f}, {-1.1f, -1.6f}}},
    {1, 2.1f, {{0.0f, 1.6f}, {-2.2f, 0.5f}}, {{0.0f, 3.0f}, {-1.1f, 1.6f}}},
    {1, -2.1f, {{0.0f, -1.6f}, {-2.2f, -0.5f}}, {{0.0f, -3.0f}, {-1.1f, -1.6f}}},
    {2, 0.55f, {{0.0f, 0.0f}, {-1.1f, 0.5f}}, {{-2.2f, -0.5f}, {-2.2f, -0.5f}}},
    {2, -0.55f, {{0.0f, 0.0f}, {-1.1f, -0.5f}}, {{-2.2f, 0.5f}, {-2.2f, 0.5f}}},
    {2, 1.6f, {{-2.2f, 0.0f}, {-2.2f, 1.1f}}, {{-2.2f, 2.2f}, {0.6f, 2.2f}}},
    {2, -1.6f, {{-2.2f, 0.0f}, {-2.2f, -1.1f}}, {{-2.2f, -2.2f}, {0.6f, -2.2f}}},
    {2, -2.65f, {{-2.2f, 0.0f}, {-3.3f, -1.1f}}, {{-1.1f, -3.0f}, {-3.3f, -1.6f}}},
};

constexpr int32_t PLACE_COUNT = sizeof(PLACES) / sizeof(PLACES[0]);
constexpr int32_t GROUP_SIZE = PLACE_COUNT + 1;
constexpr int32_t FRONT = -1;
constexpr int32_t NOWHERE = -2;

constexpr float FOV = 0.95f;
constexpr float CAMERA_NEAREST = 4.5f;
constexpr float CAMERA_FARTHEST = 10.5f;    // the room is built to be seen from no farther
constexpr float CAMERA_SIDE = 1.0f;
constexpr float FEET = 0.17f;               // of the screen's height, from the bottom
constexpr float HEAD = 0.76f;
constexpr float LIST_WIDTH = 0.335f;        // of the character list on the right, in screen heights
constexpr float WALK_SPEED = 3.1f;
constexpr float WALK_STRIDE = 2.5f;         // yards a second a two yard tall character walks at speed 1
constexpr float FADE_IN = 0.45f;
constexpr float FADE_OUT = 0.25f;
constexpr uint32_t LOAD_PATIENCE = 5000;

constexpr uint32_t SEQUENCE_STAND = 0;
constexpr uint32_t SEQUENCE_WALK = 4;
constexpr uint32_t SEQUENCE_WALK_BACK = 13;

constexpr int32_t WALK_STEPS = 32;

struct Walk {
    Spot curve[4];
    float reached[WALK_STEPS + 1];          // yards at each step of the curve
    float duration;
    float time;
};

enum LoadState { LOAD_WAITING, LOAD_RUNNING, LOAD_READY };

struct Actor {
    // Of its race and sex, in yards.
    float scale;
    float radius;
    float height;

    int32_t place;
    LoadState load;
    uint32_t loadStarted;
    bool walking;
    Walk walk;
    Spot spot;
    float facing;
    float shownFacing;
    float alpha;
    float baseAlpha;                        // a ghost is see-through to begin with
    CM2Model* shadow;                       // on the floor under it; these screens draw no shadows
};

std::vector<Actor> s_actors;
int32_t s_front = -1;
int32_t s_hover = -1;
float s_spacing = SPACING;
float s_tallest = 2.0f;
float s_petAlpha = 1.0f;
float s_cameraDistance = 0.0f;
float s_cameraSide = 0.0f;                  // to the right of the front place
uint32_t s_lastTime;
CCamera* s_camera;

// What the character screen shows, and where the group stands. Both are options of the game itself (Interface Options);
// a change there is seen the next time the character screens open.
enum Screen { SCREEN_CLASSIC, SCREEN_GROUP, SCREEN_FIGHT, SCREEN_COUNT };

CVar* s_screenOption;
CVar* s_battlegroundOption;
int32_t s_screen = SCREEN_GROUP;
int32_t s_battleground = -1;                // in ROOMS

int32_t Count() {
    return static_cast<int32_t>(CCharacterSelection::s_characterList.Count());
}

CharacterSelectionDisplay& Display(int32_t index) {
    return CCharacterSelection::s_characterList[index];
}

CM2Model* ModelOf(int32_t index) {
    CCharacterComponent* component = Display(index).m_component;
    return component ? component->m_data.m_model : nullptr;
}

CM2Model* RoomModel() {
    return CCharacterSelection::m_modelFrame ? CCharacterSelection::m_modelFrame->m_model : nullptr;
}

bool Wanted() {
    return s_screen == SCREEN_GROUP;
}

struct RoomFile {
    const char* name;
    const char* path;
};

// The battlegrounds in the order of the option, each held by the Alliance and by the Horde.
constexpr RoomFile ROOMS[][2] = {
    {
        {"FlagRoomAlliance", "Interface\\Glues\\Models\\UI_FlagRoomAlliance\\UI_FlagRoomAlliance.m2"},
        {"FlagRoomHorde", "Interface\\Glues\\Models\\UI_FlagRoomHorde\\UI_FlagRoomHorde.m2"},
    },
    {
        {"GroupArathiAlliance", "Interface\\Glues\\Models\\UI_GroupArathiAlliance\\UI_GroupArathiAlliance.m2"},
        {"GroupArathiHorde", "Interface\\Glues\\Models\\UI_GroupArathiHorde\\UI_GroupArathiHorde.m2"},
    },
    {
        {"GroupGilneasAlliance", "Interface\\Glues\\Models\\UI_GroupGilneasAlliance\\UI_GroupGilneasAlliance.m2"},
        {"GroupGilneasHorde", "Interface\\Glues\\Models\\UI_GroupGilneasHorde\\UI_GroupGilneasHorde.m2"},
    },
    {
        {"GroupTwinPeaksAlliance", "Interface\\Glues\\Models\\UI_GroupTwinPeaksAlliance\\UI_GroupTwinPeaksAlliance.m2"},
        {"GroupTwinPeaksHorde", "Interface\\Glues\\Models\\UI_GroupTwinPeaksHorde\\UI_GroupTwinPeaksHorde.m2"},
    },
};

constexpr int32_t BATTLEGROUND_COUNT = sizeof(ROOMS) / sizeof(ROOMS[0]);

constexpr char SHADOW_PATH[] = "Interface\\Glues\\Models\\UI_FlagRoomShadow\\UI_FlagRoomShadow.m2";

// The side most of the characters are on, the first one's if it is a draw, so the room stays while they change places.
const RoomFile* FindRoom() {
    int32_t sides[2] = {0, 0};
    int32_t first = -1;

    for (int32_t i = 0; i < Count(); i++) {
        const int32_t side = CharacterFightLooks::IsHorde(Display(i).m_characterInfo.m_raceID);
        sides[side]++;
        first = first < 0 ? side : first;
    }

    if (first < 0) {
        return nullptr;
    }

    const int32_t side = sides[0] == sides[1] ? first : sides[1] > sides[0];

    // Warsong Gulch if the art of the chosen one is not installed.
    for (int32_t battleground : {std::max(0, s_battleground), 0}) {
        const RoomFile* room = &ROOMS[battleground][side];

        if (SFile::FileExistsEx(room->path, 0)) {
            return room;
        }
    }

    return nullptr;
}

Spot PlaceSpot(int32_t place) {
    if (place < 0) {
        return {0.0f, 0.0f};
    }

    return {-PLACES[place].row * ROW * std::max(1.0f, s_spacing / 1.6f), PLACES[place].y * s_spacing};
}

float Wrapped(float angle) {
    return std::remainder(angle, 6.2831853f);
}

float Towards(float value, float target, float step) {
    return value < target ? std::min(target, value + step) : std::max(target, value - step);
}

// Everybody in the rows looks at the camera, a little less than all the way.
float PlaceFacing(int32_t place) {
    const Spot spot = PlaceSpot(place);
    return std::atan2(s_cameraSide - spot.y, s_cameraDistance - spot.x) * 0.7f;
}

Spot OnCurve(const Spot (&p)[4], float t) {
    const float u = 1.0f - t;
    const float a = u * u * u;
    const float b = 3.0f * u * u * t;
    const float c = 3.0f * u * t * t;
    const float d = t * t * t;
    return {a * p[0].x + b * p[1].x + c * p[2].x + d * p[3].x, a * p[0].y + b * p[1].y + c * p[2].y + d * p[3].y};
}

float Distance(const Spot& a, const Spot& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

// Each keeps its own pace and its own moment, or they would all breathe as one.
float IdleSpeed(int32_t index) {
    return 0.93f + 0.14f * static_cast<float>((index * 37 + 11) % 16) / 15.0f;
}

void Stand(int32_t index, bool blend) {
    if (CM2Model* model = ModelOf(index)) {
        const uint32_t time = blend ? 0 : static_cast<uint32_t>((index * 547 + 90) % 1300);
        model->SetBoneSequence(0xFFFFFFFF, SEQUENCE_STAND, 0xFFFFFFFF, time, IdleSpeed(index), blend, 1);
    }
}

// Sends a character from where it is to the front, or from the front to a place.
void StartWalk(int32_t index, int32_t way, bool forward) {
    Actor& actor = s_actors[index];
    const Spot place = PlaceSpot(way);
    const Spot from = actor.spot;
    const Spot to = forward ? Spot{0.0f, 0.0f} : place;
    const Spot start = forward ? place : Spot{0.0f, 0.0f};
    const Spot (&bends)[2] = forward ? PLACES[way].comes : PLACES[way].goes;
    // Someone turned round halfway has less far to go, so its curve is that much smaller.
    const float part = Distance(from, to) / std::max(0.1f, Distance(start, to));

    Walk& walk = actor.walk;
    walk.curve[0] = from;
    walk.curve[3] = to;

    for (int32_t i = 0; i < 2; i++) {
        const Spot bend = {bends[i].x, bends[i].y * s_spacing / SPACING};
        const Spot& end = i ? to : from;
        const Spot& fullEnd = i ? to : start;
        walk.curve[i + 1] = {end.x + (bend.x - fullEnd.x) * part, end.y + (bend.y - fullEnd.y) * part};
    }

    walk.reached[0] = 0.0f;
    Spot last = from;

    for (int32_t i = 1; i <= WALK_STEPS; i++) {
        const Spot next = OnCurve(walk.curve, static_cast<float>(i) / WALK_STEPS);
        walk.reached[i] = walk.reached[i - 1] + Distance(last, next);
        last = next;
    }

    const float length = walk.reached[WALK_STEPS];

    if (length < 0.05f) {
        actor.walking = false;
        actor.spot = to;
        return;
    }

    walk.time = 0.0f;
    walk.duration = std::clamp(length / WALK_SPEED, 0.45f, 2.0f);
    actor.walking = true;

    if (CM2Model* model = ModelOf(index)) {
        const float stride = WALK_STRIDE * std::clamp(actor.height * 0.5f, 0.6f, 1.4f);
        model->SetBoneSequence(0xFFFFFFFF, forward ? SEQUENCE_WALK : SEQUENCE_WALK_BACK, 0xFFFFFFFF, 0, length / walk.duration / stride, 1, 1);
    }
}

void Step(int32_t index, float elapsed) {
    Actor& actor = s_actors[index];
    float wanted = PlaceFacing(actor.place);

    if (actor.walking) {
        Walk& walk = actor.walk;
        walk.time += elapsed;
        const float t = std::min(1.0f, walk.time / walk.duration);
        const float yards = (0.4f * t + 0.6f * t * t * (3.0f - 2.0f * t)) * walk.reached[WALK_STEPS];
        int32_t step = 1;

        while (step < WALK_STEPS && walk.reached[step] < yards) {
            step++;
        }

        const float span = walk.reached[step] - walk.reached[step - 1];
        const float at = (step - 1 + (span > 0.0f ? std::clamp((yards - walk.reached[step - 1]) / span, 0.0f, 1.0f) : 0.0f)) / WALK_STEPS;
        actor.spot = OnCurve(walk.curve, at);

        if (t >= 1.0f) {
            actor.walking = false;
            Stand(index, true);
        } else if (t < 0.75f) {
            const Spot ahead = OnCurve(walk.curve, std::min(1.0f, at + 0.03f));
            const Spot behind = OnCurve(walk.curve, std::max(0.0f, at - 0.03f));
            const float x = ahead.x - behind.x;
            const float y = ahead.y - behind.y;
            // Stepping back they keep facing us, as far as the feet allow.
            wanted = actor.place == FRONT ? std::atan2(y, x) : std::clamp(std::atan2(-y, -x), -0.9f, 0.9f);
        }
    }

    actor.facing += Towards(0.0f, Wrapped(wanted - actor.facing), elapsed * 6.0f);
}

void PutThere(int32_t index) {
    CM2Model* model = ModelOf(index);

    if (!model) {
        return;
    }

    Actor& actor = s_actors[index];
    actor.shownFacing = actor.facing + (index == s_front ? CCharacterSelection::s_charFacing : 0.0f);
    model->SetWorldTransform(C3Vector(actor.spot.x, actor.spot.y, 0.0f), actor.shownFacing, actor.scale);
    model->m_fadeAlpha = actor.baseAlpha * actor.alpha;

    const float glow = index == s_hover && index != s_front ? 0.1f : 0.0f;
    model->m_emissiveTintR = glow;
    model->m_emissiveTintG = glow;
    model->m_emissiveTintB = glow;

    if (actor.shadow) {
        actor.shadow->SetWorldTransform(C3Vector(actor.spot.x, actor.spot.y, 0.02f), 0.0f, actor.radius * 1.7f);
        actor.shadow->m_fadeAlpha = actor.alpha;
    }
}

void Measure(int32_t index, Actor& actor) {
    const CHARACTER_INFO& info = Display(index).m_characterInfo;
    actor.scale = 1.0f;
    actor.radius = 0.45f;
    actor.height = 2.0f;

    if (info.m_sexID >= 3) {
        return;
    }

    const CreatureDisplayInfoRec* display = g_creatureDisplayInfoDB.GetRecord(GetDisplayIdFromRaceAndGender(info.m_raceID, info.m_sexID));
    const CreatureModelDataRec* model = display ? g_creatureModelDataDB.GetRecord(display->m_modelID) : nullptr;

    if (!model) {
        return;
    }

    const float scale = display->m_creatureModelScale * model->m_modelScale;
    actor.scale = scale > 0.0f ? scale : 1.0f;
    // The box is drawn round every pose; standing still takes about three quarters of it.
    actor.radius = std::clamp(std::max(-model->m_geoBoxMinY, model->m_geoBoxMaxY) * actor.scale * 0.75f, 0.25f, 1.0f);
    actor.height = std::clamp(model->m_geoBoxMaxZ * actor.scale, 1.0f, 3.2f);
}

bool InGroup(const Actor& actor) {
    return actor.place != NOWHERE;
}

void Attach(int32_t index) {
    CM2Model* model = ModelOf(index);

    if (model && RoomModel() && model->m_attachParent != RoomModel()) {
        model->AttachToParent(RoomModel(), 0, nullptr, 0);
    }

    CM2Model*& shadow = s_actors[index].shadow;

    if (!shadow && RoomModel() && SFile::FileExistsEx(SHADOW_PATH, 0)) {
        shadow = CCharacterSelection::m_modelFrame->GetScene()->CreateModel(SHADOW_PATH, 0);
    }

    if (shadow && RoomModel() && shadow->m_attachParent != RoomModel()) {
        shadow->AttachToParent(RoomModel(), 0, nullptr, 0);
    }
}

void Detach(int32_t index) {
    for (CM2Model* model : {ModelOf(index), s_actors[index].shadow}) {
        if (model && model->m_attachParent) {
            model->DetachFromParent();
        }
    }
}

// Who is in the group of ten when there are more: the ones next to the selected character in the list. It changes only
// when the selection comes to its edge, so choosing among those on the screen sends nobody away.
void ChooseGroup(int32_t front, std::vector<bool>& group) {
    const int32_t count = Count();
    const int32_t size = std::min(count, GROUP_SIZE);
    int32_t first = -1;

    for (int32_t i = 0; i < count && first < 0; i++) {
        first = InGroup(s_actors[i]) ? i : -1;
    }

    const bool keep = first >= 0 && first + size <= count && front >= first && front < first + size && (front > first || !first) && (front < first + size - 1 || first + size == count);

    if (!keep) {
        first = std::clamp(front - size / 2, 0, count - size);
    }

    group.assign(count, false);
    std::fill_n(group.begin() + first, size, true);
}

float ScreenAspect() {
    CRect rect = {0.0f, 0.0f, 0.0f, 0.0f};

    if (!CCharacterSelection::m_modelFrame->GetRect(&rect) || rect.maxY <= rect.minY) {
        return 16.0f / 9.0f;
    }

    return (rect.maxX - rect.minX) / (rect.maxY - rect.minY);
}

float HalfHeight(float aspect) {
    return std::tan(0.5f * FOV / std::sqrt(1.0f + aspect * aspect));
}

// Near enough for the tallest to fill the screen, far enough for everybody to be left of the character list. A group too
// wide for that is seen from a step to the right, which moves it to the left of the picture.
void WantedCamera(float& distance, float& side) {
    const float aspect = ScreenAspect();
    const float halfHeight = HalfHeight(aspect);
    const float halfWidth = halfHeight * aspect;
    const float right = halfWidth * (1.0f - 2.0f * LIST_WIDTH / aspect);
    const float left = halfWidth * 0.95f;
    distance = s_tallest / (2.0f * halfHeight * (HEAD - FEET));

    for (const Actor& actor : s_actors) {
        if (actor.place >= 0) {
            const Spot spot = PlaceSpot(actor.place);
            distance = std::max(distance, (std::fabs(spot.y) + actor.radius) / (spot.y > 0.0f ? right : left) + spot.x);
        }
    }

    distance = std::clamp(distance, CAMERA_NEAREST, CAMERA_FARTHEST);
    side = 0.0f;
    float most = CAMERA_SIDE;

    for (const Actor& actor : s_actors) {
        if (actor.place >= 0) {
            const Spot spot = PlaceSpot(actor.place);
            const float depth = distance - spot.x;
            side = std::max(side, spot.y + actor.radius - right * depth);
            most = std::min(most, left * depth + spot.y - actor.radius);
        }
    }

    side = std::clamp(side, 0.0f, std::max(0.0f, most));
}

struct View {
    float eyeX;
    float eyeZ;
    float pitch;
};

View CurrentView() {
    const float height = 0.9f + (s_cameraDistance - 4.5f) / 6.0f * 1.7f;
    const float feet = std::atan((1.0f - 2.0f * FEET) * HalfHeight(ScreenAspect()));
    return {s_cameraDistance, height, feet - std::atan(height / s_cameraDistance)};
}

void AimCamera() {
    CSimpleModelFFX* frame = CCharacterSelection::m_modelFrame;

    if (!s_camera) {
        s_camera = CameraCreate();
    }

    if (!s_camera || !frame) {
        return;
    }

    // The size the frame draws the room at, and everything attached to it (CSimpleModel::UpdateModel).
    const float unit = frame->m_modelScale * frame->m_layoutScale * NDCToDDCHeight(1.0f) * 1.6666666f;
    const View view = CurrentView();
    CameraSetFloat(s_camera, 4, FOV);
    CameraSetFloat(s_camera, 3, 0.25f * unit);
    CameraSetFloat(s_camera, 2, 3000.0f * unit);     // the sky outdoors is that far away
    CameraSetCoord(s_camera, 7, C3Vector(view.eyeX * unit, s_cameraSide * unit, view.eyeZ * unit));
    CameraSetCoord(s_camera, 8, C3Vector((view.eyeX - 5.0f * std::cos(view.pitch)) * unit, s_cameraSide * unit, (view.eyeZ + 5.0f * std::sin(view.pitch)) * unit));

    if (frame->m_camera != s_camera) {
        frame->SetCamera(s_camera);
    }
}

// Where a point of the group is in the frame, 0 to 1 from its bottom left corner. Returns how deep in the picture.
float Project(float x, float y, float z, float& screenX, float& screenY) {
    const float aspect = ScreenAspect();
    const float halfHeight = HalfHeight(aspect);
    const View view = CurrentView();
    const float ahead = view.eyeX - x;
    const float up = z - view.eyeZ;
    const float depth = std::max(0.1f, ahead * std::cos(view.pitch) + up * std::sin(view.pitch));
    screenX = 0.5f + 0.5f * (y - s_cameraSide) / (depth * halfHeight * aspect);
    screenY = 0.5f + 0.5f * (up * std::cos(view.pitch) - ahead * std::sin(view.pitch)) / (depth * halfHeight);
    return depth;
}

void FirstLayout(int32_t front) {
    const int32_t count = Count();
    s_actors.assign(count, Actor{});
    float widest[2] = {0.0f, 0.0f};
    s_tallest = 0.0f;

    for (int32_t i = 0; i < count; i++) {
        Actor& actor = s_actors[i];
        Measure(i, actor);
        actor.place = NOWHERE;
        actor.baseAlpha = 1.0f;
        s_tallest = std::max(s_tallest, actor.height);

        if (actor.radius > widest[0]) {
            widest[1] = widest[0];
            widest[0] = actor.radius;
        } else {
            widest[1] = std::max(widest[1], actor.radius);
        }
    }

    // Room for the two broadest side by side, whoever ends up where.
    s_spacing = std::clamp(widest[0] + widest[1] + 0.05f, 1.25f, 1.8f);

    std::vector<bool> group;
    ChooseGroup(front, group);
    std::vector<int32_t> others;

    for (int32_t i = 0; i < count; i++) {
        if (group[i] && i != front) {
            others.push_back(i);
        }
    }

    // The short ones in the nearer row, or nobody would see them.
    std::stable_sort(others.begin(), others.end(), [](int32_t a, int32_t b) { return s_actors[a].height < s_actors[b].height; });
    s_actors[front].place = FRONT;

    for (size_t i = 0; i < others.size(); i++) {
        s_actors[others[i]].place = static_cast<int32_t>(i);
    }

    WantedCamera(s_cameraDistance, s_cameraSide);
    s_petAlpha = 1.0f;

    for (Actor& actor : s_actors) {
        actor.spot = PlaceSpot(actor.place);
        actor.facing = PlaceFacing(actor.place);
    }
}

void ChangePlaces(int32_t front) {
    const int32_t old = s_front;
    std::vector<bool> group;
    ChooseGroup(front, group);
    std::vector<bool> taken(PLACE_COUNT, false);

    for (int32_t i = 0; i < Count(); i++) {
        if (!group[i]) {
            s_actors[i].place = NOWHERE;
        } else if (i != front && i != old && s_actors[i].place >= 0) {
            taken[s_actors[i].place] = true;
        }
    }

    // The place the new one leaves is the old one's, or the nearest free one if it comes from outside the group.
    int32_t next = 0;
    const auto freePlace = [&]() {
        while (next < PLACE_COUNT - 1 && taken[next]) {
            next++;
        }
        taken[next] = true;
        return next;
    };

    int32_t from = s_actors[front].place;

    if (from < 0) {
        from = freePlace();
        s_actors[front].spot = PlaceSpot(from);
        s_actors[front].facing = PlaceFacing(from);
        s_actors[front].alpha = 0.0f;
    }

    s_actors[front].place = FRONT;
    StartWalk(front, from, true);

    if (old >= 0 && group[old]) {
        s_actors[old].place = from;
        s_actors[old].facing = Wrapped(s_actors[old].shownFacing);
        StartWalk(old, from, false);
    }

    taken[from] = true;

    for (int32_t i = 0; i < Count(); i++) {
        if (group[i] && s_actors[i].place == NOWHERE) {
            Actor& actor = s_actors[i];
            actor.place = freePlace();
            actor.spot = PlaceSpot(actor.place);
            actor.facing = PlaceFacing(actor.place);
            actor.alpha = 0.0f;
        }
    }

    s_petAlpha = 0.0f;
}

void Ready(int32_t index, float alpha) {
    Actor& actor = s_actors[index];
    actor.load = LOAD_READY;
    actor.alpha = alpha;
    Stand(index, false);
}

// The others are put together by the component thread, one at a time, and appear when nothing of them is missing.
void LoadNext(uint32_t now) {
    int32_t next = -1;

    for (int32_t i = 0; i < Count(); i++) {
        Actor& actor = s_actors[i];

        if (actor.load == LOAD_RUNNING) {
            CCharacterComponent* component = Display(i).m_component;
            const bool done = !(component->m_flags & 0x1) && !component->m_dirtySections && component->m_data.m_model->IsDrawable(0, 1);

            if (done || now - actor.loadStarted > LOAD_PATIENCE) {
                Ready(i, 0.0f);

                if (InGroup(actor)) {
                    Attach(i);
                }
            }

            return;
        }

        if (actor.load == LOAD_WAITING && InGroup(actor) && (next < 0 || actor.place < s_actors[next].place)) {
            next = i;
        }
    }

    if (next < 0) {
        return;
    }

    Actor& actor = s_actors[next];

    if (!Display(next).m_component) {
        if (!CCharacterSelection::BuildCharacter(next)) {
            actor.place = NOWHERE;
            return;
        }

        actor.baseAlpha = ModelOf(next)->m_fadeAlpha;
    }

    Display(next).m_component->RenderPrep(0);
    actor.load = LOAD_RUNNING;
    actor.loadStarted = now;
}

void ShowPet(float elapsed) {
    CM2Model* pet = s_front >= 0 && s_front < Count() ? Display(s_front).m_petModel : nullptr;

    if (!s_actors[s_front].walking) {
        s_petAlpha = Towards(s_petAlpha, 1.0f, elapsed / FADE_IN);
    }

    if (pet) {
        pet->m_fadeAlpha = Display(s_front).m_petAlpha * s_petAlpha;
    }
}

// CharacterGroupAt([x, y]): the character under the cursor (or at a point of the frame, 0 to 1 from the bottom left),
// and where its head is. It is lit until the next call.
int32_t Script_CharacterGroupAt(lua_State* L) {
    s_hover = -1;

    if (!CharacterRoster::Shown() || s_front < 0) {
        return 0;
    }

    float x;
    float y;

    if (lua_isnumber(L, 1) && lua_isnumber(L, 2)) {
        x = static_cast<float>(lua_tonumber(L, 1));
        y = static_cast<float>(lua_tonumber(L, 2));
    } else {
        CSimpleTop* top = CSimpleTop::s_instance;
        const char* over = top && top->m_mouseFocus ? top->m_mouseFocus->GetName() : nullptr;
        CRect rect = {0.0f, 0.0f, 0.0f, 0.0f};

        if (!over || std::strcmp(over, "CharacterSelectUI") || !CCharacterSelection::m_modelFrame->GetRect(&rect)) {
            return 0;
        }

        NDCToDDC(top->m_mousePosition.m_x, top->m_mousePosition.m_y, &x, &y);
        x = (x - rect.minX) / (rect.maxX - rect.minX);
        y = (y - rect.minY) / (rect.maxY - rect.minY);
    }

    float nearest = 1000.0f;
    float headX = 0.0f;
    float headY = 0.0f;

    for (int32_t i = 0; i < Count(); i++) {
        const Actor& actor = s_actors[i];

        if (!InGroup(actor) || actor.load != LOAD_READY) {
            continue;
        }

        float feetX;
        float feetY;
        float topX;
        float topY;
        float sideX;
        float sideY;
        const float depth = Project(actor.spot.x, actor.spot.y, 0.0f, feetX, feetY);
        Project(actor.spot.x, actor.spot.y, actor.height, topX, topY);
        Project(actor.spot.x, actor.spot.y + actor.radius, 0.0f, sideX, sideY);

        if (depth < nearest && x > 2.0f * feetX - sideX && x < sideX && y > feetY && y < topY) {
            nearest = depth;
            s_hover = i;
            headX = topX;
            headY = topY;
        }
    }

    if (s_hover < 0) {
        return 0;
    }

    lua_pushnumber(L, s_hover + 1);
    lua_pushnumber(L, headX);
    lua_pushnumber(L, headY);
    return 3;
}

}

void CharacterRoster::Register() {
    FrameScript_RegisterFunction("CharacterGroupAt", &Script_CharacterGroupAt);
    CharacterFight::Register();
    Choose();
}

void CharacterRoster::Unregister() {
    FrameScript_UnregisterFunction("CharacterGroupAt");
    CharacterFight::Unregister();
}

void CharacterRoster::Choose() {
    if (!s_screenOption) {
        s_screenOption = CVar::Register("characterGroup", "Claude ROSTER: the character screen shows 0 = the selected character, 1 = all of them at a battleground flag, 2 = a battleground fight between them", 1, "2", nullptr, 0, false, nullptr, false);
        s_battlegroundOption = CVar::Register("characterPlace", "Claude ROSTER: where the characters stand together: 0 = random, 1 = Warsong Gulch, 2 = Arathi Basin, 3 = Battle for Gilneas, 4 = Twin Peaks", 1, "0", nullptr, 0, false, nullptr, false);
    }

    const int32_t screen = s_screenOption ? s_screenOption->m_intValue : SCREEN_FIGHT;
    s_screen = screen >= 0 && screen < SCREEN_COUNT ? screen : SCREEN_FIGHT;

    if (!CharacterFight::Choose(s_screen == SCREEN_FIGHT) && s_screen == SCREEN_FIGHT) {
        s_screen = SCREEN_GROUP;
    }

    const int32_t chosen = s_battlegroundOption ? s_battlegroundOption->m_intValue : 0;

    if (chosen >= 1 && chosen <= BATTLEGROUND_COUNT) {
        s_battleground = chosen - 1;
    } else if (s_battleground < 0) {
        s_battleground = OsGetAsyncTimeMs() % BATTLEGROUND_COUNT;
    } else {
        // Another one than last time.
        s_battleground = (s_battleground + 1 + OsGetAsyncTimeMs() % (BATTLEGROUND_COUNT - 1)) % BATTLEGROUND_COUNT;
    }
}

int CharacterRoster::Standing() {
    if (s_screen == SCREEN_FIGHT) {
        return CharacterFight::Standing();
    }

    int32_t standing = 0;

    if (Shown()) {
        for (const Actor& actor : s_actors) {
            standing += InGroup(actor) && actor.load == LOAD_READY;
        }
    }

    return standing;
}

void CharacterRoster::Reset() {
    CharacterFight::Changed();

    // Leave everybody as they were built: the selected one goes on to the world, or stands here alone.
    if (static_cast<int32_t>(s_actors.size()) == Count()) {
        for (int32_t i = 0; i < Count(); i++) {
            CM2Model* model = s_actors[i].load == LOAD_READY ? ModelOf(i) : nullptr;

            if (!model) {
                continue;
            }

            model->m_fadeAlpha = s_actors[i].baseAlpha;
            model->m_emissiveTintR = 0.0f;
            model->m_emissiveTintG = 0.0f;
            model->m_emissiveTintB = 0.0f;

            if (s_actors[i].walking) {
                Stand(i, false);
            }

            if (Display(i).m_petModel) {
                Display(i).m_petModel->m_fadeAlpha = Display(i).m_petAlpha;
            }
        }
    }

    for (Actor& actor : s_actors) {
        if (actor.shadow) {
            if (actor.shadow->m_attachParent) {
                actor.shadow->DetachFromParent();
            }

            actor.shadow->Release();
        }
    }

    s_actors.clear();
    s_front = -1;
    s_hover = -1;
}

const char* CharacterRoster::Room() {
    // The fight hides the screen's own background: the same small one for everybody, and nothing to read when another
    // character is selected.
    if (s_screen == SCREEN_FIGHT) {
        return "Human";
    }

    const RoomFile* room = Wanted() ? FindRoom() : nullptr;
    return room ? room->name : nullptr;
}

bool CharacterRoster::Shown() {
    const CM2Model* model = RoomModel();

    if (!model || !model->m_shared || !Wanted()) {
        return false;
    }

    for (const auto& rooms : ROOMS) {
        for (const RoomFile& room : rooms) {
            if (!SStrCmpI(room.path, model->m_shared->m_fileName, STORM_MAX_STR)) {
                return true;
            }
        }
    }

    return false;
}

void CharacterRoster::OnShowCharacter(int index) {
    if (!Shown() || index < 0 || index >= Count() || !ModelOf(index)) {
        Reset();
        return;
    }

    if (static_cast<int32_t>(s_actors.size()) != Count()) {
        Reset();
    }

    // Its model is on the screen already, as without the group.
    const auto standsNow = [index]() {
        if (s_actors[index].load != LOAD_READY) {
            s_actors[index].baseAlpha = s_actors[index].load == LOAD_WAITING ? ModelOf(index)->m_fadeAlpha : s_actors[index].baseAlpha;
            Ready(index, s_front < 0 ? 1.0f : 0.0f);
        }
    };

    if (s_front < 0) {
        FirstLayout(index);
        standsNow();
    } else if (index != s_front) {
        standsNow();
        ChangePlaces(index);
    }

    s_front = index;

    for (int32_t i = 0; i < Count(); i++) {
        if (s_actors[i].load == LOAD_READY && (InGroup(s_actors[i]) || s_actors[i].alpha > 0.0f)) {
            Attach(i);
            PutThere(i);
        }
    }

    ShowPet(0.0f);
    AimCamera();
}

void CharacterRoster::Idle() {
    if (s_screen == SCREEN_FIGHT) {
        // A fight that cannot be shown, or takes too long to read: they stand together instead.
        if (!CharacterFight::Idle()) {
            Reset();
            Choose();
            FrameScript_Execute("local chosen = CharacterSelect.selectedIndex or 0 if chosen > 0 and chosen <= GetNumCharacters() then CharacterSelect_SelectCharacter(chosen, 1) end", "CharacterRoster", nullptr);
        }

        return;
    }

    const uint32_t now = OsGetAsyncTimeMs();
    const float elapsed = std::min(0.1f, (now - s_lastTime) * 0.001f);
    s_lastTime = now;

    if (s_front < 0 || static_cast<int32_t>(s_actors.size()) != Count() || !Shown()) {
        return;
    }

    LoadNext(now);

    for (int32_t i = 0; i < Count(); i++) {
        Actor& actor = s_actors[i];

        if (actor.load != LOAD_READY) {
            continue;
        }

        if (InGroup(actor)) {
            actor.alpha = Towards(actor.alpha, 1.0f, elapsed / FADE_IN);
            Step(i, elapsed);
        } else if (actor.alpha > 0.0f) {
            actor.alpha = Towards(actor.alpha, 0.0f, elapsed / FADE_OUT);

            if (actor.alpha <= 0.0f) {
                Detach(i);
                continue;
            }
        } else {
            continue;
        }

        PutThere(i);
    }

    ShowPet(elapsed);

    float distance;
    float side;
    WantedCamera(distance, side);
    const float part = 1.0f - std::exp(-4.0f * elapsed);
    s_cameraDistance += (distance - s_cameraDistance) * part;
    s_cameraSide += (side - s_cameraSide) * part;
    AimCamera();
}

CharacterSelectionDisplay* CharacterRoster::Owner(const CM2Model* model) {
    if (s_front < 0 || static_cast<int32_t>(s_actors.size()) != Count()) {
        return nullptr;
    }

    for (int32_t i = 0; i < Count(); i++) {
        if (ModelOf(i) == model || Display(i).m_petModel == model) {
            return &Display(i);
        }
    }

    return nullptr;
}
