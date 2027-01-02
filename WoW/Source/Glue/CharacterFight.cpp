#include "WoW/Source/Glue/CharacterFight.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "Engine/Source/Base/Coordinate.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/Event/Event.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Services/AsyncFile.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/Tempest/CRect.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Source/Client.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/ItemDisplayInfoRec.h"
#include "WoW/Source/DB/Rec/ItemRec.h"
#include "WoW/Source/DB/Rec/LoadingScreensRec.h"
#include "WoW/Source/DB/Rec/MapRec.h"
#include "WoW/Source/Glue/CGlueMgr.h"
#include "WoW/Source/Glue/CSimpleModelFFX.h"
#include "WoW/Source/Glue/CharacterFightBots.h"
#include "WoW/Source/Glue/CharacterFightFields.h"
#include "WoW/Source/Glue/CharacterFightGround.h"
#include "WoW/Source/Glue/CharacterFightLooks.h"
#include "WoW/Source/Glue/CharacterFightMap.h"
#include "WoW/Source/Glue/CharacterFightMemory.h"
#include "WoW/Source/Glue/CharacterFightObjects.h"
#include "WoW/Source/Glue/CharacterFightScene.h"
#include "WoW/Source/Glue/CharacterFightTalents.h"
#include "WoW/Source/Glue/CharacterSelection.h"
#include "WoW/Source/Object/ObjectClient/Types.h"
#include "WoW/Source/Playerbot/PlayerbotFight.h"
#include "WoW/Source/WorldClient/MapEntity.h"
#include "WoW/Source/WorldClient/World.h"

namespace {

using namespace CharacterFightFields;
using namespace CharacterFightLooks;

constexpr float FLAG_FACING = -2.600541f;

// Where to look for ground instead when the very middle of a field is a pillar or a hole.
constexpr float ELSEWHERE[][2] = {{0.0f, 0.0f}, {10.0f, 0.0f}, {-10.0f, 0.0f}, {0.0f, 10.0f}, {0.0f, -10.0f}, {17.0f, 0.0f}, {-17.0f, 0.0f}};
constexpr int32_t ATTEMPTS = sizeof(ELSEWHERE) / sizeof(ELSEWHERE[0]);
constexpr float ABOVE = 7.0f;               // of the height in the table, and below it
constexpr float BELOW = 16.0f;

constexpr const char* BANNERS[3] = {
    "World\\Generic\\PVP\\BattlefieldBanners\\BattlefieldBannerNeutralFlagOnly.mdx",
    "World\\Generic\\PVP\\BattlefieldBanners\\BattlefieldBannerAllianceFlagOnly.mdx",
    "World\\Generic\\PVP\\BattlefieldBanners\\BattlefieldBannerHordeFlagOnly.mdx",
};

// Most and fewest in a team. The most is what a weak computer still draws quickly.
constexpr int32_t TEAM_MOST = 8;
constexpr int32_t TEAM_FEWEST = 6;
constexpr int32_t FIGHTERS = 2 * TEAM_MOST;

constexpr float RUN = 7.0f;
constexpr float LIES = 5.0f;                // the dead, before they fade
constexpr float COMES_BACK = 7.0f;
constexpr float FADE = 0.6f;
constexpr float CAPTURE = 4.0f;
constexpr float CAPTURE_REACH = 3.2f;
constexpr float JUMP_SPEED = 7.96f;
constexpr float GRAVITY = 19.29f;
constexpr uint32_t WALLS = 0x100171;
constexpr uint32_t LOOK_BUDGET = 30;        // milliseconds a frame to find the ground, and behind the login screen
constexpr uint32_t LOOK_BUDGET_AHEAD = 4;
constexpr float LOOK_STEP = 1.05f;          // radians the camera turns with every frame: a little less than it sees
constexpr int32_t DRESS_AT_ONCE = 6;        // fighters behind the loading picture, and the milliseconds a frame to begin with them
constexpr uint32_t DRESS_BUDGET = 25;
constexpr float START_SOON = 0.2f;          // seconds for everybody to be dressed, and at most for the first ones
constexpr float START_PATIENCE = 6.0f;
constexpr float UNCOVER = 0.35f;            // seconds until the loading picture is gone
constexpr float LIST_PATIENCE = 3.0f;       // for the character list, then the others begin alone
constexpr int32_t START_FIGHTERS = 5;
constexpr uint32_t LOGIN_FIRST = 600;       // milliseconds the login screen has to itself, and at most until it is read
constexpr uint32_t LOGIN_PATIENCE = 4000;
constexpr int32_t ARROW = 2512;
constexpr int32_t BULLET = 2516;
constexpr uint32_t RELEASE = 0x52574224;    // $BWR, in the animations of a shot: the moment it leaves the weapon
constexpr float DRAW = 0.7f;                // seconds: when that moment does not come, and for who shoots on the run
constexpr float DRAW_RUNNING = 0.05f;
constexpr float TURN_RUNNING = 12.0f;       // radians a second: along its way, in a jump to cast at somebody behind, to take aim, to look on
constexpr float TURN_JUMPING = 24.0f;
constexpr float TURN_AIMING = 16.0f;
constexpr float TURN_STANDING = 9.0f;
constexpr float JUMPED_CAST = 0.4f;         // seconds of a cast to be seen in such a jump, and until when it looks there: a
constexpr float JUMPED_LOOK = 0.62f;        // weapon still raised must not point ahead, and it lands after 0.825
constexpr float ROOM_MOST = 12.0f;          // of a way straight on
constexpr float STRAIGHT = 0.25f;           // radians
constexpr uint32_t TORSO = 4;               // the bone the upper body hangs on

constexpr float FOV = 1.35f;
constexpr float CAMERA_DISTANCE = 8.0f;
constexpr float CAMERA_PITCH = 0.3f;
constexpr float LIST_WIDTH = 0.335f;        // of the character list on the right, in screen heights
constexpr float PAN = 1.3f;

enum Place { PLACE_NONE, PLACE_COMING, PLACE_FIELD, PLACE_DOWN };

struct Fighter {
    bool used;
    bool own;
    int32_t entry;                          // in the character list, -1 if it is on it no longer
    CHARACTER_INFO info;
    Body body;
    Shape shape;                            // what it has turned into
    bool turned;                            // and is seen as
    bool tried;                             // to build it
    bool daggers[2];                        // in the right and the left hand
    int32_t stabs;                          // for the self-test: its Backstabs, and the animation of the last one
    uint32_t stab;

    Place place;
    float clock;                            // since it came to that place
    C2Vector at;
    float z;
    float facing;
    float alpha;

    PlayerbotFight::State state;            // how the bot is
    PlayerbotFight::Order order;            // where it was told to go last
    float steer;                            // until it looks again where to go
    std::vector<C2Vector> way;
    bool running;
    float careful;                          // seconds: it ran against something, and keeps to the safe way now
    float jump;                             // since it left the ground, below 0 = on it
    int32_t behind;                         // at whom it casts in that jump, -1 = nobody
    C2Vector leap;                          // where a charge ends
    float leapLeft;                         // seconds
    float capture;                          // since it took hold of the flag, below 0 = it does not

    int32_t spell;                          // it is casting, 0 = none
    float castLeft;
    uint32_t castPose;
    int32_t castAt;

    uint32_t animation;
    float animationSpeed;
    float busy;                             // the animation is not to be changed for another one yet
    float torso;                            // the upper body does something of its own while the legs run
};

struct Missile {
    CharacterFightScene::Thing thing;
    C3Vector at;
    float scale;
    int32_t target;
    float left;                             // seconds until it is there
    float patience;                         // how long it waits for its model
    int32_t from;
    float draw;                             // at most until the weapon lets it go, 0 = it has
    bool sent;                              // it plays its flight
};

Fighter s_fighters[FIGHTERS];
std::vector<Missile> s_missiles;

void Released(CM2Model*, uint32_t, uint32_t event, uint32_t, const C3Vector*, uint32_t, uint64_t slot);
CM2Model* s_quiver[2];                      // an arrow and a bullet that stay loaded: a shot is over sooner than one is read
CharacterFightScene::Thing s_banner;
CVar* s_fieldOption;                        // 0 = any, 1 to 3 = one kind, from 10 on a certain field (for the self-test)
C3Vector s_overlook;                         // for the self-test: how far, from where (off the first team's side) and how high
int32_t s_field = -1;                       // in FIELDS
int32_t s_attempt;                          // in ELSEWHERE
C3Vector s_middle;                          // of the fight: the flag, where there is one
int32_t s_owner = -1;                       // the team that has the flag
bool s_chosen;                              // it is what the character screen shows
bool s_running;                             // the map is there or on its way
bool s_broken;                              // tried in vain
bool s_grounded;                            // the ground has been looked at
bool s_looking;
bool s_begun;
bool s_synced;
bool s_ahead;                               // behind the login screen
bool s_quick;                               // it was all there when the character screen opened
bool s_noAhead;                             // that went wrong, or did last time
uint32_t s_login;                           // when the login screen was first seen
std::vector<CHARACTER_INFO> s_recalled;     // last time's list, until this time's is there
float s_waited;
float s_cover = 1.0f;                       // of the loading picture over the field
float s_progress;                           // of loading, 0 to 1
CTexture* s_picture;                        // the loading picture, held while it shows
int32_t s_pictured = -1;                    // the field it is of
uint32_t s_last;
uint32_t s_seed;
float s_milliseconds;                       // the bots have not been given yet

// For the self-test: what has happened since the fight began.
struct Tally {
    int32_t falls;
    int32_t captures;
    int32_t blows;
    int32_t spells;
    int32_t heals;
    int32_t leaps;
    int32_t thrown;         // spells that fly
    int32_t shots;          // of bows, crossbows and guns, with what the quiver holds
    int32_t bare;           // of these, those without anything to be seen
    int32_t late;           // whose model never came
    int32_t backwards;      // cast, shot or struck at somebody it had its back to
    int32_t jumps;          // to cast at somebody behind it
    float time;
};

Tally s_tally;
bool s_checksWalls;                         // for the self-test: whether anybody ever runs through something
int32_t s_crossed;
int32_t s_blocked;                          // how often a wall has held somebody

// Also for the self-test: how long everything took, in milliseconds. The last is what the player has waited for.
struct Times {
    uint32_t began;
    uint32_t opened;
    uint32_t map;
    uint32_t read;
    uint32_t ground;
    uint32_t dressed;
    uint32_t shown;
    uint32_t building;          // of all that, the time the fighters took this thread
    uint32_t shownAt;
    int32_t first;              // how many were there from the beginning
};

Times s_times;
uint32_t s_leaving;                         // when the last character began to leave the world, and when that was gone
uint32_t s_gone;

// The camera.
int32_t s_watched = -1;
C3Vector s_focus;
C3Vector s_panFrom;
float s_pan = 1.0f;
float s_yaw;
float s_zoom = 1.0f;

float Random() {
    s_seed = s_seed * 1664525u + 1013904223u;
    return (s_seed >> 8) * (1.0f / 16777216.0f);
}

float Random(float from, float to) {
    return from + (to - from) * Random();
}

float Towards(float value, float target, float step) {
    return value < target ? std::min(target, value + step) : std::max(target, value - step);
}

float Wrapped(float angle) {
    return std::remainder(angle, 6.2831853f);
}

float Distance(const C2Vector& a, const C2Vector& b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

const Field& Here() {
    return FIELDS[s_field];
}

float FromFlag(const Fighter& fighter) {
    return std::hypot(fighter.at.x - s_middle.x, fighter.at.y - s_middle.y);
}

int32_t TeamOf(int32_t slot) {
    return slot / TEAM_MOST;
}

bool Stands(int32_t slot) {
    return slot >= 0 && slot < FIGHTERS && s_fighters[slot].used && s_fighters[slot].place == PLACE_FIELD;
}

bool InField(int32_t slot) {
    return slot >= 0 && slot < FIGHTERS && s_fighters[slot].used && (s_fighters[slot].place == PLACE_FIELD || s_fighters[slot].place == PLACE_DOWN);
}

float Angle(const C2Vector& from, const C2Vector& to) {
    return std::atan2(to.y - from.y, to.x - from.x);
}

C3Vector Chest(const Fighter& fighter) {
    return C3Vector(fighter.at.x, fighter.at.y, fighter.z + fighter.body.height * 0.6f);
}

bool Shoots(const Fighter& fighter) {
    return fighter.body.shoots != HOLD_FISTS;
}

CM2Model* Model(const Fighter& fighter) {
    return fighter.turned ? fighter.shape.thing.model : fighter.body.thing.model;
}

void Play(Fighter& fighter, uint32_t animation, float speed, bool again) {
    if (!again && fighter.animation == animation && std::fabs(fighter.animationSpeed - speed) < 0.1f) {
        return;
    }

    fighter.animation = animation;
    fighter.animationSpeed = speed;
    Model(fighter)->SetBoneSequence(0xFFFFFFFF, animation, 0xFFFFFFFF, 0, speed, 1, 1);
}

float LengthOf(const Fighter& fighter, uint32_t animation) {
    M2SequenceInfo info;
    info.Clear();
    Model(fighter)->GetSequenceInfo(animation, 0, info);
    return info.m_duration ? info.m_duration * 0.001f : 1.0f;
}

void FreeTorso(Fighter& fighter) {
    if (fighter.torso > 0.0f && Model(fighter)->BoneHasParent(TORSO)) {
        Model(fighter)->UnsetBoneSequence(TORSO, 1, 1);
    }

    fighter.torso = 0.0f;
}

// A blow or a gesture. Whoever runs does it with the upper body alone.
void Act(Fighter& fighter, uint32_t animation, float most) {
    const float length = std::min(most, LengthOf(fighter, animation));

    if (!fighter.running && fighter.leapLeft <= 0.0f && fighter.jump < 0.0f) {
        FreeTorso(fighter);
        Play(fighter, animation, 1.0f, true);
        fighter.busy = length;
    } else if (Model(fighter)->BoneHasParent(TORSO)) {
        Model(fighter)->SetBoneSequence(TORSO, animation, 0xFFFFFFFF, 0, 1.0f, 1, 1);
        fighter.torso = length;
    }
}

void PlayRun(Fighter& fighter, float speed) {
    CM2Model* model = Model(fighter);
    const uint32_t animation = speed < 0.4f * RUN ? ANIM_WALK : fighter.state.hidden && !fighter.turned && model->HasSequence(ANIM_STEALTH_WALK) ? ANIM_STEALTH_WALK : ANIM_RUN;
    M2SequenceInfo info;
    info.Clear();
    model->GetSequenceInfo(animation, 0, info);
    // With a place in the world of its own the model has reckoned with its size already.
    const float scale = model->m_fFlags & 0x8000 ? 1.0f : fighter.turned ? fighter.shape.scale : fighter.body.scale;
    const float stride = std::fabs(info.m_moveSpeed) * scale;
    Play(fighter, animation, stride > 0.5f ? std::clamp(speed / stride, 0.5f, 2.0f) : 1.0f, false);
}

uint32_t ReadyAnimation(const Fighter& fighter) {
    if (fighter.turned) {
        return fighter.state.fights && !fighter.state.changed ? ANIM_READY_UNARMED : ANIM_STAND;
    }

    switch (fighter.body.hold) {
        case HOLD_FISTS: return ANIM_READY_UNARMED;
        case HOLD_TWO: return ANIM_READY_2H;
        case HOLD_LONG: return ANIM_READY_2HL;
        case HOLD_BOW: return ANIM_READY_BOW;
        case HOLD_GUN: return ANIM_READY_RIFLE;
        default: return ANIM_READY_1H;
    }
}

// With a bow in the hand one can only hit out with the other.
uint32_t BlowAnimation(const Fighter& fighter, bool left) {
    if (fighter.turned) {
        return ANIM_ATTACK_UNARMED;
    }

    switch (fighter.body.hold) {
        case HOLD_FISTS: return left ? ANIM_ATTACK_UNARMED_OFF : ANIM_ATTACK_UNARMED;
        case HOLD_ONE:
        case HOLD_PAIR: {
            // Who has a dagger stabs.
            const uint32_t stab = left ? ANIM_ATTACK_OFF_PIERCE : ANIM_ATTACK_1H_PIERCE;
            return fighter.daggers[left] && Model(fighter)->HasSequence(stab) ? stab : left ? ANIM_ATTACK_OFF : ANIM_ATTACK_1H;
        }
        case HOLD_TWO: return ANIM_ATTACK_2H;
        case HOLD_LONG: return ANIM_ATTACK_2HL;
        case HOLD_BOW:
        case HOLD_GUN: return ANIM_ATTACK_UNARMED;
        default: return ANIM_ATTACK_1H;
    }
}

uint32_t ShotAnimation(const Fighter& fighter) {
    return fighter.body.hold == HOLD_BOW ? ANIM_ATTACK_BOW : fighter.body.hold == HOLD_GUN ? ANIM_ATTACK_RIFLE : ANIM_SPELL_CAST_DIRECTED;
}

uint32_t ParryAnimation(const Fighter& fighter) {
    switch (fighter.body.hold) {
        case HOLD_ONE:
        case HOLD_PAIR: return ANIM_PARRY_1H;
        case HOLD_TWO: return ANIM_PARRY_2H;
        case HOLD_LONG: return ANIM_PARRY_2HL;
        default: return ANIM_DODGE;
    }
}

void ShowBanner() {
    CharacterFightScene::Remove(s_banner);

    if (Here().flag) {
        s_banner = CharacterFightScene::Add(BANNERS[s_owner + 1]);
    }
}

void EndCast(Fighter& fighter) {
    if (fighter.spell) {
        CharacterFightScene::Hide(Model(fighter), fighter.spell);
        fighter.spell = 0;
        fighter.castLeft = 0.0f;
    }
}

// Lets go of the flag.
void LetGo(int32_t slot) {
    if (s_fighters[slot].capture >= 0.0f) {
        s_fighters[slot].capture = -1.0f;
        PlayerbotFight::Occupy(slot, false);
    }
}

// Shows it as the creature it has turned into, or as itself again. Until the creature's files are there it stays as it is.
void Turn(Fighter& fighter, int32_t display) {
    const bool turned = display && fighter.shape.display == display && Seen(fighter.shape);

    if (display && fighter.shape.display != display) {
        FreeTorso(fighter);
        EndCast(fighter);
        fighter.turned = false;
        CharacterFightLooks::Turn(fighter.shape, display);
        fighter.animation = 0xFFFFFFFF;
        return;
    }

    if (turned == fighter.turned) {
        return;
    }

    FreeTorso(fighter);
    CharacterFightScene::Hide(Model(fighter));
    CharacterFightScene::TakeOut(fighter.turned ? fighter.shape.thing : fighter.body.thing);
    fighter.turned = turned;
    fighter.animation = 0xFFFFFFFF;
    fighter.busy = 0.0f;
}

void Dismiss(int32_t slot) {
    for (Missile& missile : s_missiles) {
        missile.target = missile.target == slot ? -1 : missile.target;
    }

    PlayerbotFight::Leave(slot);
    CharacterFightLooks::Turn(s_fighters[slot].shape, 0);
    CharacterFightLooks::Free(s_fighters[slot].body);
    s_fighters[slot] = Fighter{};
    s_fighters[slot].entry = -1;
    s_fighters[slot].state.enemy = -1;
    s_fighters[slot].capture = -1.0f;
}

void Enlist(int32_t slot, const CHARACTER_INFO& info, bool own) {
    Dismiss(slot);
    Fighter& fighter = s_fighters[slot];
    fighter.used = true;
    fighter.own = own;
    fighter.info = info;
    fighter.jump = -1.0f;
    fighter.behind = -1;
    fighter.careful = 0.0f;
}

// --- who fights ---

bool SameLooks(const CHARACTER_INFO& a, const CHARACTER_INFO& b) {
    return a.m_guid == b.m_guid && a.m_raceID == b.m_raceID && a.m_classID == b.m_classID && a.m_sexID == b.m_sexID
        && a.m_skinColorID == b.m_skinColorID && a.m_faceID == b.m_faceID && a.m_hairStyleID == b.m_hairStyleID
        && a.m_hairColorID == b.m_hairColorID && a.m_facialHairStyleID == b.m_facialHairStyleID
        && a.m_customizeFlags == b.m_customizeFlags && a.m_flags == b.m_flags && a.m_guildID == b.m_guildID
        && !std::memcmp(a.m_inventoryItemDisplayID, b.m_inventoryItemDisplayID, sizeof(a.m_inventoryItemDisplayID))
        && !std::memcmp(a.m_inventoryItemVisualID, b.m_inventoryItemVisualID, sizeof(a.m_inventoryItemVisualID));
}

int32_t Listed() {
    return static_cast<int32_t>(CCharacterSelection::s_characterList.Count());
}

// Those who can fight: the ones in the list, or before it is there the ones of last time.
int32_t Known() {
    return Listed() ? Listed() : static_cast<int32_t>(s_recalled.size());
}

const CHARACTER_INFO& Entry(int32_t index) {
    return Listed() ? CCharacterSelection::s_characterList[index].m_characterInfo : s_recalled[index];
}

int32_t Selected() {
    if (Listed() || s_recalled.empty()) {
        return CCharacterSelection::s_selectionIndex;
    }

    const int32_t last = g_lastCharacterIndexVar ? g_lastCharacterIndexVar->m_intValue : 0;
    return last >= 0 && last < Known() ? last : 0;
}

int32_t FindSlot(int32_t entry) {
    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        if (s_fighters[slot].used && s_fighters[slot].own && s_fighters[slot].entry == entry) {
            return slot;
        }
    }

    return -1;
}

int32_t CountOf(int32_t team, bool own) {
    int32_t count = 0;

    for (int32_t slot = team * TEAM_MOST; slot < (team + 1) * TEAM_MOST; slot++) {
        count += s_fighters[slot].used && s_fighters[slot].own == own;
    }

    return count;
}

int32_t SlotFor(int32_t team) {
    int32_t bot = -1;

    for (int32_t slot = team * TEAM_MOST; slot < (team + 1) * TEAM_MOST; slot++) {
        if (!s_fighters[slot].used) {
            return slot;
        }

        bot = s_fighters[slot].own ? bot : slot;
    }

    return bot;
}

// An own character joins the side of its race, as long as the account's characters stay evenly split.
void Join(int32_t entry, int32_t most) {
    int32_t team = IsHorde(Entry(entry).m_raceID);
    team = CountOf(team, true) < most ? team : 1 - team;
    const int32_t slot = SlotFor(team);

    if (slot >= 0) {
        Enlist(slot, Entry(entry), true);
        s_fighters[slot].entry = entry;
    }
}

int32_t MissingClass(int32_t team) {
    // The order they are called in: somebody in front, somebody who heals, and so on.
    const int32_t wanted[TEAM_MOST] = {1, 5, 8, 4, team ? 7 : 2, 3, 9, 11};

    for (int32_t classID : wanted) {
        bool there = false;

        for (int32_t slot = team * TEAM_MOST; slot < (team + 1) * TEAM_MOST; slot++) {
            there = there || (s_fighters[slot].used && s_fighters[slot].info.m_classID == classID);
        }

        if (!there) {
            return classID;
        }
    }

    return wanted[static_cast<int32_t>(Random() * TEAM_MOST) % TEAM_MOST];
}

// Brings the teams in line with the list. Whoever is still on it goes on fighting. An empty list leaves the others.
void Muster() {
    if (Listed()) {
        CharacterFightMemory::Keep();
        s_recalled.clear();
    }

    const int32_t count = Known();
    const int32_t selected = std::clamp(Selected(), 0, std::max(0, count - 1));

    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        Fighter& fighter = s_fighters[slot];

        if (!fighter.used || !fighter.own) {
            continue;
        }

        fighter.entry = -1;

        for (int32_t i = 0; i < count && fighter.entry < 0; i++) {
            fighter.entry = SameLooks(Entry(i), fighter.info) ? i : -1;
        }

        if (fighter.entry < 0) {
            Dismiss(slot);
        }
    }

    // More characters than places: the selected one always has one, and who is there already keeps his.
    const int32_t size = std::min(count, FIGHTERS);
    const int32_t most = (size + 1) / 2;

    if (count && FindSlot(selected) < 0) {
        if (CountOf(0, true) + CountOf(1, true) >= size) {
            int32_t farthest = -1;

            for (int32_t slot = 0; slot < FIGHTERS; slot++) {
                const Fighter& fighter = s_fighters[slot];

                if (fighter.used && fighter.own && (farthest < 0 || std::abs(fighter.entry - selected) > std::abs(s_fighters[farthest].entry - selected))) {
                    farthest = slot;
                }
            }

            Dismiss(farthest);
        }

        Join(selected, most);
    }

    // The others by how near they are to the selected one in the list.
    for (int32_t away = 1; away < count; away++) {
        for (int32_t entry : {selected - away, selected + away}) {
            if (entry >= 0 && entry < count && FindSlot(entry) < 0 && CountOf(0, true) + CountOf(1, true) < size) {
                Join(entry, most);
            }
        }
    }

    const int32_t strength = std::max(TEAM_FEWEST, most);

    for (int32_t team = 0; team < 2; team++) {
        for (int32_t slot = team * TEAM_MOST; slot < (team + 1) * TEAM_MOST; slot++) {
            const int32_t all = CountOf(team, true) + CountOf(team, false);
            Fighter& fighter = s_fighters[slot];

            if (fighter.used && !fighter.own && all > strength) {
                Dismiss(slot);
            } else if (!fighter.used && all < strength) {
                CHARACTER_INFO info;
                CharacterFightLooks::Invent(info, team != 0, MissingClass(team), static_cast<uint32_t>(Random() * 1.0e6f));
                Enlist(slot, info, false);
            }
        }
    }
}

// The selected one is needed at once, then the account's own, then the others, by turns from both teams.
int32_t NextToBuild() {
    int32_t best = -1;
    int32_t bestRank = 1000;

    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        const Fighter& fighter = s_fighters[slot];

        if (!fighter.used || fighter.tried) {
            continue;
        }

        const bool selected = fighter.own && fighter.entry == Selected();
        const int32_t rank = selected ? 0 : (fighter.own ? 10 : 100) + 2 * (slot % TEAM_MOST) + TeamOf(slot);

        if (rank < bestRank) {
            bestRank = rank;
            best = slot;
        }
    }

    return best;
}

// What it holds, for the bots.
PlayerbotFight::Arms ArmsOf(const Fighter& fighter) {
    switch (fighter.body.hold) {
        case HOLD_FISTS: return PlayerbotFight::ARMS_NONE;
        case HOLD_PAIR: return PlayerbotFight::ARMS_PAIR;
        case HOLD_LONG: return PlayerbotFight::ARMS_STAFF;
        case HOLD_ONE: return fighter.info.m_inventoryItemDisplayID[INVSLOT_OFFHAND] && fighter.info.m_inventoryItemType[INVSLOT_OFFHAND] == INVTYPE_SHIELD ? PlayerbotFight::ARMS_SHIELD : PlayerbotFight::ARMS_ONE;
        default: return PlayerbotFight::ARMS_TWO;
    }
}

// For somebody whose talents nobody knows (CharacterFightTalents): they are guessed from the weapons, and where these do not
// tell, a character still has the same ones every time.
int32_t TreeFor(int32_t slot, PlayerbotFight::Arms arms) {
    const Fighter& fighter = s_fighters[slot];
    const int32_t luck = fighter.own ? static_cast<int32_t>(fighter.info.m_guid.m_guid % 6) : static_cast<int32_t>(Random() * 6.0f) % 6;
    const bool shield = arms == PlayerbotFight::ARMS_SHIELD;
    const bool pair = arms == PlayerbotFight::ARMS_PAIR;
    bool healed = false;

    for (int32_t i = TeamOf(slot) * TEAM_MOST; i < (TeamOf(slot) + 1) * TEAM_MOST; i++) {
        healed = healed || (i != slot && PlayerbotFight::There(i) && PlayerbotFight::Look(i).healer);
    }

    switch (fighter.info.m_classID) {
        case 1: return pair ? 1 : shield ? 2 : 0;
        case 2: return shield ? luck % 2 : arms == PlayerbotFight::ARMS_ONE ? 0 : 2;
        case 4: return fighter.daggers[0] ? luck % 2 * 2 : 1;
        case 5: return !fighter.own && !healed ? luck % 2 : luck % 3;
        case 7: return pair || arms == PlayerbotFight::ARMS_TWO ? 1 : luck % 2 * 2;
        default: return luck % 3;
    }
}

bool StaysBehind(int32_t slot) {
    switch (s_fighters[slot].info.m_classID) {
        case 3:
        case 5:
        case 8:
        case 9: return true;
        default: return PlayerbotFight::Look(slot).healer;
    }
}

CM2Model* Ammunition(const Fighter& fighter);

void ComeIn(int32_t slot, bool first) {
    Fighter& fighter = s_fighters[slot];

    if (Shoots(fighter) && !s_quiver[fighter.body.bullets]) {
        s_quiver[fighter.body.bullets] = Ammunition(fighter);
    }

    if (Shoots(fighter)) {
        fighter.body.thing.model->SetEventCallback(reinterpret_cast<void*>(&Released), static_cast<uint64_t>(slot));
    }

    const int32_t team = TeamOf(slot);
    const int32_t number = slot % TEAM_MOST;
    const int32_t classID = fighter.info.m_classID;
    const PlayerbotFight::Arms arms = ArmsOf(fighter);
    fighter.daggers[0] = HoldsDagger(fighter.info, INVSLOT_MAINHAND);
    fighter.daggers[1] = HoldsDagger(fighter.info, INVSLOT_OFFHAND);
    const PlayerbotFight::Shot shot = classID == 3 ? PlayerbotFight::SHOT_BOW : classID == 5 || classID == 8 || classID == 9 ? PlayerbotFight::SHOT_WAND : PlayerbotFight::SHOT_NONE;
    PlayerbotFight::Join(slot, team, classID, fighter.info.m_raceID, TreeFor(slot, arms), arms, shot, fighter.body.radius + 0.5f,
        fighter.own ? CharacterFightTalents::Of(fighter.info.m_guid) : std::vector<int32_t>(), fighter.daggers[0] ? PlayerbotFight::BLADE_DAGGER : PlayerbotFight::BLADE_OTHER);
    // To begin with they stand in two rows in front of each other, later they come from their own side.
    const float side = first ? (number % 4 - 1.5f) * 3.2f + Random(-0.6f, 0.6f) : Random(-6.0f, 6.0f);
    const float back = first ? 13.0f + (StaysBehind(slot) ? 5.0f : 0.0f) + Random(-0.8f, 0.8f) : Here().base + Random(-2.0f, 2.0f);
    const float x = std::cos(Here().sides[team]);
    const float y = std::sin(Here().sides[team]);
    fighter.at = CharacterFightGround::Reachable(C2Vector(s_middle.x + x * back - y * side, s_middle.y + y * back + x * side));
    fighter.z = CharacterFightGround::Height(fighter.at, s_middle.z);
    fighter.facing = Angle(fighter.at, C2Vector(s_middle.x, s_middle.y));
    fighter.place = PLACE_FIELD;
    fighter.clock = 0.0f;
    fighter.alpha = first ? 1.0f : 0.0f;
    fighter.order = {PlayerbotFight::WISH_NONE, -1, 0.0f};
    fighter.steer = Random(0.0f, 0.2f);
    fighter.way.clear();
    fighter.running = false;
    fighter.jump = -1.0f;
    fighter.behind = -1;
    fighter.careful = 0.0f;
    fighter.leapLeft = 0.0f;
    fighter.capture = -1.0f;
    fighter.spell = 0;
    fighter.castLeft = 0.0f;
    fighter.busy = 0.0f;
    fighter.torso = 0.0f;
    fighter.animation = 0xFFFFFFFF;
    PlayerbotFight::Place(slot, fighter.at.x, fighter.at.y, fighter.z, fighter.facing, false);
    fighter.state = PlayerbotFight::Look(slot);
    Play(fighter, ReadyAnimation(fighter), 1.0f, true);

    if (!first) {
        PlayerbotFight::Prepare();
    }
}

// One after the other, so that nothing stutters; behind the loading picture nobody sees that, and it goes faster together.
void BuildNext() {
    const bool together = !s_ahead && !s_begun;
    const uint32_t started = OsGetAsyncTimeMs();
    int32_t busy = 0;

    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        Fighter& fighter = s_fighters[slot];

        if (fighter.used && fighter.body.component && !fighter.body.complete) {
            if (CharacterFightLooks::Complete(fighter.body)) {
                fighter.place = PLACE_COMING;
            }

            busy++;
        }
    }

    while (busy < (together ? DRESS_AT_ONCE : 1)) {
        const int32_t slot = NextToBuild();

        if (slot < 0) {
            break;
        }

        Fighter& fighter = s_fighters[slot];
        fighter.tried = true;
        CharacterFightLooks::Build(fighter.body, fighter.info, !fighter.own, !s_ahead);
        busy++;

        if (OsGetAsyncTimeMs() - started >= DRESS_BUDGET) {
            break;
        }
    }

    s_times.building += OsGetAsyncTimeMs() - started;
}

// --- the fight ---

void Fall(int32_t slot) {
    Fighter& fighter = s_fighters[slot];
    LetGo(slot);
    FreeTorso(fighter);
    Turn(fighter, 0);
    fighter.spell = 0;
    fighter.castLeft = 0.0f;
    CharacterFightScene::Hide(fighter.body.thing.model);
    s_tally.falls++;
    fighter.place = PLACE_DOWN;
    fighter.clock = 0.0f;
    fighter.running = false;
    fighter.jump = -1.0f;
    fighter.leapLeft = 0.0f;
    fighter.alpha = 1.0f;
    fighter.way.clear();
    Play(fighter, ANIM_DEATH, 1.0f, true);
    fighter.busy = LengthOf(fighter, ANIM_DEATH);
}

// An arrow for a bow and a crossbow, a bullet for a gun; both are made of what the quiver holds.
CM2Model* Ammunition(const Fighter& fighter) {
    const ItemRec* item = g_itemDB.GetRecord(fighter.body.bullets ? BULLET : ARROW);
    ItemDisplayInfoRec display;

    if (!item || !Shoots(fighter) || !g_itemDisplayInfoDB.GetRecord(item->m_displayInfoID, &display)) {
        return nullptr;
    }

    return CCharacterComponent::MakeAmmoModel(fighter.body.thing.model, &display, INVTYPE_AMMO);
}

// Where a shot leaves the weapon. Not the chest: from behind, the body would hide it.
C3Vector Muzzle(const Fighter& fighter) {
    C3Vector chest = Chest(fighter);
    CM2Model* model = Model(fighter);

    if (Shoots(fighter) && !fighter.turned && model->IsLoaded(0, 0)) {
        const bool bow = fighter.body.shoots == HOLD_BOW;

        for (const uint32_t place : {bow ? 35u : 36u, bow ? 2u : 1u}) {
            if (model->HasAttachment(place)) {
                const C44Matrix held = model->GetAttachmentWorldTransform(place);
                const C3Vector at(held.d0, held.d1, held.d2);

                if ((at - chest).SquaredMag() < 9.0f) {
                    return C3Vector(at.x + std::cos(fighter.facing) * 1.1f, at.y + std::sin(fighter.facing) * 1.1f, at.z);     // its trail begins at its tail
                }
            }
        }
    }

    chest.x += std::cos(fighter.facing) * 0.8f;
    chest.y += std::sin(fighter.facing) * 0.8f;
    return chest;
}

// The bow is drawn first, and only then the arrow flies.
void Released(CM2Model*, uint32_t, uint32_t event, uint32_t, const C3Vector*, uint32_t, uint64_t slot) {
    for (Missile& missile : s_missiles) {
        if (event == RELEASE && missile.draw > 0.0f && missile.from == static_cast<int32_t>(slot)) {
            missile.draw = 0.0001f;
        }
    }
}

// As CMissile_C does it: an arrow's trail and much of a spell's are to be seen only in this animation.
void Send(Missile& missile) {
    CM2Model* model = missile.thing.model;
    M2SequenceInfo info;
    float speed = 1.0f;
    missile.sent = true;

    if (model->IsLoaded(0, 0) && model->HasSequence(ANIM_IN_FLIGHT) && (info.Clear(), model->GetSequenceInfo(ANIM_IN_FLIGHT, 0, info), info.m_flags & 1)) {
        speed = info.m_duration * 0.001f / std::max(0.05f, missile.left);
    }

    model->SetBoneSequence(0xFFFFFFFF, ANIM_IN_FLIGHT, 0, 0, speed, 1, 1);
}

// Something flies to somebody and is there in some seconds.
void Loose(int32_t from, int32_t target, int32_t spellID, float seconds) {
    const Fighter& fighter = s_fighters[from];
    CharacterFightScene::Spell spell = CharacterFightScene::Find(spellID);

    // What a wand sends out stands in the wand's own tables: here it is a small one of the class's spells.
    if (!spell.missile && !Shoots(fighter) && fighter.info.m_classID != 3) {
        if (!CharacterFightBots::IsShot(spellID)) {
            return;
        }

        spell = CharacterFightScene::Find(fighter.info.m_classID == 8 ? 116 : 686);
        spell.missileScale *= 0.5f;
    }

    Missile missile = {};
    missile.thing = spell.missile ? CharacterFightScene::Add(spell.missile) : CharacterFightScene::Thing{Ammunition(fighter), nullptr};
    missile.scale = spell.missile ? spell.missileScale : 1.4f;      // the camera is further away than a player's
    missile.at = Muzzle(fighter);
    missile.from = from;
    missile.draw = !Shoots(fighter) || !CharacterFightBots::IsShot(spellID) ? 0.0f : fighter.running || fighter.jump >= 0.0f ? DRAW_RUNNING : DRAW;
    missile.target = target;
    missile.left = seconds;
    missile.patience = 0.6f;

    s_tally.thrown += spell.missile != nullptr;
    s_tally.shots += !spell.missile;
    s_tally.bare += !missile.thing.model;

    if (missile.thing.model) {
        s_missiles.push_back(missile);
    }
}

void Fly(float elapsed) {
    for (size_t i = s_missiles.size(); i-- > 0;) {
        Missile& missile = s_missiles[i];

        // It sets out when its model is there; else it would have arrived before it could be seen.
        if (missile.patience > 0.0f && !missile.thing.model->IsLoaded(0, 0)) {
            missile.patience -= elapsed;
            s_tally.late += missile.patience <= 0.0f;
            continue;
        }

        if (missile.draw > 0.0f) {
            missile.draw = std::max(0.0f, missile.draw - elapsed);

            if (missile.draw > 0.0f && InField(missile.target)) {
                continue;
            }

            missile.at = InField(missile.from) ? Muzzle(s_fighters[missile.from]) : missile.at;
        }

        if (!missile.sent) {
            Send(missile);
        }

        const float part = elapsed / std::max(0.001f, missile.left);
        missile.left -= elapsed;
        const bool lost = missile.target < 0 || missile.left <= 0.0f || !InField(missile.target);
        C3Vector way = lost ? C3Vector(0.0f, 0.0f, 0.0f) : Chest(s_fighters[missile.target]) - missile.at;
        const float length = std::sqrt(way.SquaredMag());

        if (lost || length < 0.3f) {
            CharacterFightScene::Remove(missile.thing);
            s_missiles.erase(s_missiles.begin() + i);
            continue;
        }

        missile.at += way * std::min(1.0f, part);
        way = way * (1.0f / length);
        const float flat = std::max(0.001f, std::hypot(way.x, way.y));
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
        CharacterFightScene::Move(missile.thing, matrix, CharacterFightScene::KIND_MISSILE);
    }
}

// How it looks when a spell leaves the hands: as the game's tables say, or else as a blow, a shot or a gesture.
void Gesture(Fighter& fighter, const PlayerbotFight::Event& event) {
    const CharacterFightScene::Spell spell = CharacterFightScene::Find(event.spell);
    const bool blow = CharacterFightBots::IsBlow(event.spell);
    const bool shot = CharacterFightBots::IsShot(event.spell);
    uint32_t otherwise = event.other >= 0 ? ANIM_SPELL_CAST_DIRECTED : ANIM_SPELL_CAST_OMNI;

    if (blow) {
        otherwise = fighter.turned ? ANIM_ATTACK_UNARMED : fighter.body.hold == HOLD_TWO || fighter.body.hold == HOLD_LONG ? ANIM_SPECIAL_2H : fighter.body.hold == HOLD_FISTS ? ANIM_SPECIAL_UNARMED : ANIM_SPECIAL_1H;
    } else if (shot) {
        otherwise = ShotAnimation(fighter);
    }

    const uint32_t animation = CharacterFightScene::AnimationOf(spell.castKit, otherwise);

    fighter.stab = CharacterFightBots::IsBackstab(event.spell) ? animation : fighter.stab;

    // What has no looks at all happens unseen.
    if (blow || shot || spell.castKit) {
        Act(fighter, Model(fighter)->HasSequence(animation) ? animation : otherwise, fighter.state.turns ? JUMPED_CAST : 1.5f);
    }

    CharacterFightScene::Show(Model(fighter), spell.castKit, 1.2f);
}

// For the self-test: whether it does that to an enemy it has its back to.
bool Backwards(const PlayerbotFight::Event& event) {
    const bool aimed = event.kind == PlayerbotFight::KIND_SWING || event.kind == PlayerbotFight::KIND_SHOOT
        || ((event.kind == PlayerbotFight::KIND_CAST || event.kind == PlayerbotFight::KIND_GO) && CharacterFightBots::IsForward(event.spell));

    if (!aimed || !InField(event.other) || TeamOf(event.other) == TeamOf(event.who)) {
        return false;
    }

    const Fighter& fighter = s_fighters[event.who];
    const Fighter& other = s_fighters[event.other];
    return Distance(fighter.at, other.at) > 0.5f && std::fabs(Wrapped(Angle(fighter.at, other.at) - fighter.facing)) > 1.75f;
}

// Something has happened in the fight; here is what is to be seen of it.
void Happen(const PlayerbotFight::Event& event) {
    if (!Stands(event.who)) {
        return;
    }

    Fighter& fighter = s_fighters[event.who];
    const int32_t other = event.other != event.who && InField(event.other) ? event.other : -1;
    s_tally.backwards += Backwards(event);

    if (Shoots(fighter) && !fighter.turned) {
        if (event.kind == PlayerbotFight::KIND_SWING || (event.kind == PlayerbotFight::KIND_GO && CharacterFightBots::IsBlow(event.spell))) {
            CharacterFightLooks::Draw(fighter.body, fighter.info, true);
        } else if (event.kind == PlayerbotFight::KIND_SHOOT || ((event.kind == PlayerbotFight::KIND_CAST || event.kind == PlayerbotFight::KIND_GO) && CharacterFightBots::IsShot(event.spell))) {
            CharacterFightLooks::Draw(fighter.body, fighter.info, false);
        }
    }

    switch (event.kind) {
        case PlayerbotFight::KIND_CAST: {
            const bool channel = event.amount > 0.0f;
            const CharacterFightScene::Spell spell = CharacterFightScene::Find(event.spell);
            const int32_t kit = channel ? spell.channelKit : spell.precastKit;
            EndCast(fighter);
            const uint32_t otherwise = channel ? ANIM_CHANNEL_CAST_DIRECTED : CharacterFightBots::IsShot(event.spell) ? ReadyAnimation(fighter) : ANIM_READY_SPELL_DIRECTED;
            const uint32_t animation = CharacterFightScene::AnimationOf(kit, otherwise);
            fighter.spell = event.spell;
            fighter.castLeft = event.seconds;
            fighter.castPose = Model(fighter)->HasSequence(animation) ? animation : otherwise;
            fighter.castAt = other;
            fighter.busy = channel ? fighter.busy : 0.0f;
            CharacterFightScene::Show(Model(fighter), kit, event.seconds, event.spell);
            break;
        }
        case PlayerbotFight::KIND_STOP:
            if (fighter.spell == event.spell) {
                EndCast(fighter);
            }
            break;
        case PlayerbotFight::KIND_GO:
            s_tally.spells++;
            fighter.stabs += CharacterFightBots::IsBackstab(event.spell);
            EndCast(fighter);
            Gesture(fighter, event);
            break;
        case PlayerbotFight::KIND_THROW:
            if (other >= 0) {
                Loose(event.who, other, event.spell, event.seconds);
            }
            break;
        case PlayerbotFight::KIND_LAND:
            CharacterFightScene::Show(Model(fighter), CharacterFightScene::Find(event.spell).impactKit, 1.2f);
            break;
        case PlayerbotFight::KIND_SWING:
            s_tally.blows++;
            Act(fighter, BlowAnimation(fighter, event.amount > 0.0f), 1.5f);
            break;
        case PlayerbotFight::KIND_MISS:
            if (fighter.busy <= 0.0f && fighter.castLeft <= 0.0f && !fighter.state.helpless && !event.spell) {
                Act(fighter, !fighter.turned && Random() < 0.5f ? ParryAnimation(fighter) : ANIM_DODGE, 0.8f);
            }
            break;
        case PlayerbotFight::KIND_SHOOT:
            s_tally.blows++;
            Act(fighter, ShotAnimation(fighter), 1.5f);

            if (other >= 0) {
                Loose(event.who, other, event.spell, event.seconds);
            }
            break;
        case PlayerbotFight::KIND_HURT:
            LetGo(event.who);

            if (!fighter.running && fighter.busy <= 0.0f && fighter.castLeft <= 0.0f && fighter.leapLeft <= 0.0f && !fighter.state.helpless && Random() < 0.35f) {
                Act(fighter, ANIM_COMBAT_WOUND, 0.6f);
            }
            break;
        case PlayerbotFight::KIND_HEAL:
            s_tally.heals++;
            break;
        case PlayerbotFight::KIND_FALL:
            Fall(event.who);
            break;
        case PlayerbotFight::KIND_AURA:
            if (!CharacterFightScene::Prolong(Model(fighter), -event.spell, event.seconds > 0.0f ? event.seconds : 600.0f)) {
                CharacterFightScene::Show(Model(fighter), CharacterFightScene::Find(event.spell).stateKit, event.seconds > 0.0f ? event.seconds : 600.0f, -event.spell);
            }
            break;
        case PlayerbotFight::KIND_AURA_END:
            CharacterFightScene::Hide(Model(fighter), -event.spell);
            break;
        case PlayerbotFight::KIND_LEAP: {
            const C2Vector to = CharacterFightGround::Reachable(C2Vector(event.to[0], event.to[1]));
            s_tally.leaps++;
            fighter.way.clear();
            fighter.running = false;
            fighter.jump = -1.0f;

            if (event.seconds > 0.05f) {
                fighter.leap = to;
                fighter.leapLeft = event.seconds;
            } else {
                fighter.at = to;
                fighter.z = CharacterFightGround::Height(to, event.to[2]);
            }
            break;
        }
        case PlayerbotFight::KIND_JUMP:
            s_tally.jumps++;
            fighter.behind = -1;

            if (fighter.jump < 0.0f) {
                FreeTorso(fighter);
                fighter.jump = 0.0f;
                Play(fighter, ANIM_JUMP_START, 1.0f, true);
            }
            break;
        default:
            break;
    }
}

// Whether it is this one who should take the flag now: nobody of the others near it, and nobody of its own nearer.
bool ShouldCapture(int32_t slot) {
    if (!Here().flag || s_owner == TeamOf(slot)) {
        return false;
    }

    const float distance = FromFlag(s_fighters[slot]);

    for (int32_t i = 0; i < FIGHTERS; i++) {
        if (i == slot || !Stands(i)) {
            continue;
        }

        const float other = FromFlag(s_fighters[i]);

        if (TeamOf(i) != TeamOf(slot) ? other < 9.0f && !s_fighters[i].state.hidden : other < distance || s_fighters[i].capture >= 0.0f) {
            return false;
        }
    }

    return true;
}

void GoTo(Fighter& fighter, const C2Vector& to) {
    if (fighter.careful > 0.0f) {
        CharacterFightGround::SafeWay(fighter.at, fighter.z, CharacterFightGround::Reachable(to), fighter.way);
    } else {
        CharacterFightGround::Way(fighter.at, CharacterFightGround::Reachable(to), fighter.way);
    }

    fighter.running = !fighter.way.empty();
}

void Halt(Fighter& fighter) {
    fighter.running = false;
    fighter.way.clear();
}

// Where somebody of a team stands when there is nobody left to fight.
C2Vector Post(int32_t slot) {
    const float angle = (slot % TEAM_MOST) * (6.2831853f / TEAM_MOST) + TeamOf(slot) * 0.4f;
    const float distance = 4.0f + (slot % 3) * 1.6f;
    return C2Vector(s_middle.x + std::cos(angle) * distance, s_middle.y + std::sin(angle) * distance);
}

bool Sees(const Fighter& fighter, const Fighter& other) {
    return CharacterFightMap::Reach(Chest(fighter), Chest(other), WALLS) > 0.97f;
}

// As far from somebody as one gets in a second or two.
void Flee(Fighter& fighter, const C2Vector& from) {
    const float away = Angle(from, fighter.at);
    C2Vector best = fighter.at;
    float most = Distance(fighter.at, from);

    for (float turn : {0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 1.6f, -1.6f}) {
        const C2Vector to = CharacterFightGround::Reachable(C2Vector(fighter.at.x + std::cos(away + turn) * 11.0f, fighter.at.y + std::sin(away + turn) * 11.0f));
        const float distance = Distance(to, from);

        if (distance > most + 1.0f && CharacterFightGround::Straight(fighter.at, to)) {
            most = distance;
            best = to;
        }
    }

    if (most > Distance(fighter.at, from) + 1.0f) {
        GoTo(fighter, best);
    } else {
        Halt(fighter);
    }
}

// Takes the bot where it wants to be.
void Steer(int32_t slot) {
    Fighter& fighter = s_fighters[slot];
    fighter.steer = Random(0.12f, 0.2f);
    const PlayerbotFight::Order wants = PlayerbotFight::Wants(slot);

    if (wants.wish == PlayerbotFight::WISH_STAND || fighter.capture >= 0.0f) {
        Halt(fighter);
        return;
    }

    if (wants.wish == PlayerbotFight::WISH_STRAY) {
        // Fear runs straight ahead, but never where there is something in the way.
        for (int32_t i = 0; i < 12 && !fighter.running; i++) {
            const float angle = Random(0.0f, 6.2831853f);
            const float distance = i < 6 ? 8.0f : 3.5f;
            const C2Vector to(fighter.at.x + std::cos(angle) * distance, fighter.at.y + std::sin(angle) * distance);

            if (CharacterFightGround::Straight(fighter.at, to)) {
                GoTo(fighter, to);
            }
        }
        return;
    }

    // Its enemies' flag comes first, as at the battleground itself.
    if (wants.wish != PlayerbotFight::WISH_FLEE && ShouldCapture(slot)) {
        if (FromFlag(fighter) > CAPTURE_REACH) {
            const float angle = Angle(C2Vector(s_middle.x, s_middle.y), fighter.at);
            GoTo(fighter, C2Vector(s_middle.x + std::cos(angle) * 2.6f, s_middle.y + std::sin(angle) * 2.6f));
        } else {
            Halt(fighter);
            fighter.capture = 0.0f;
            PlayerbotFight::Occupy(slot, true);
        }
        return;
    }

    if (wants.wish != PlayerbotFight::WISH_NONE) {
        fighter.order = wants;
    }

    const int32_t who = fighter.order.who;

    if (fighter.order.wish == PlayerbotFight::WISH_NONE || who == slot || !Stands(who)) {
        fighter.order.wish = PlayerbotFight::WISH_NONE;

        if (Stands(fighter.state.enemy) || Distance(fighter.at, Post(slot)) < 2.0f) {
            Halt(fighter);
        } else {
            GoTo(fighter, Post(slot));
        }
        return;
    }

    const Fighter& other = s_fighters[who];
    const float distance = Distance(fighter.at, other.at);
    bool there = true;

    switch (fighter.order.wish) {
        case PlayerbotFight::WISH_REACH:
            there = distance <= std::max(fighter.order.range, fighter.body.radius + other.body.radius + 0.6f) && Sees(fighter, other);
            break;
        case PlayerbotFight::WISH_FLEE:
            there = distance >= fighter.order.range + 2.0f;
            break;
        case PlayerbotFight::WISH_BEHIND:
            there = distance < 3.0f && std::fabs(Wrapped(Angle(other.at, fighter.at) - other.facing)) > 2.0f;
            break;
        default:
            break;
    }

    if (there) {
        fighter.order.wish = PlayerbotFight::WISH_NONE;
        Halt(fighter);
    } else if (fighter.order.wish == PlayerbotFight::WISH_FLEE) {
        if (!fighter.running || Distance(fighter.way.back(), other.at) < distance) {
            Flee(fighter, other.at);
        }
    } else if (fighter.order.wish == PlayerbotFight::WISH_BEHIND) {
        GoTo(fighter, C2Vector(other.at.x - std::cos(other.facing) * 2.0f, other.at.y - std::sin(other.facing) * 2.0f));
    } else {
        // Not to where the other is but to its near side, or they would run into each other.
        const float angle = Angle(other.at, fighter.at);
        const float stop = std::min(distance, fighter.body.radius + other.body.radius + 0.4f);
        GoTo(fighter, C2Vector(other.at.x + std::cos(angle) * stop, other.at.y + std::sin(angle) * stop));
    }
}

void Face(Fighter& fighter, float wanted, float step) {
    fighter.facing += Towards(0.0f, Wrapped(wanted - fighter.facing), step);
}

// Whom the bot wants in front of it at once: in a jump to cast at somebody behind, or for a shot.
bool Aims(const Fighter& fighter) {
    return Stands(fighter.state.aim) && Distance(fighter.at, s_fighters[fighter.state.aim].at) > 0.1f;
}

// How far its way goes straight on: a jump to cast at somebody behind needs that much.
float RoomAhead(const Fighter& fighter) {
    if (!fighter.running || fighter.jump >= 0.0f) {
        return 0.0f;
    }

    C2Vector from = fighter.at;
    float room = 0.0f;
    float heading = 0.0f;

    for (const C2Vector& to : fighter.way) {
        const float distance = Distance(from, to);

        if (distance < 0.3f) {
            continue;
        }

        const float angle = Angle(from, to);

        if (room > 0.0f && std::fabs(Wrapped(angle - heading)) > STRAIGHT) {
            break;
        }

        heading = room > 0.0f ? heading : angle;
        room += distance;
        from = to;

        if (room > ROOM_MOST) {
            break;
        }
    }

    return room;
}

void RunOn(Fighter& fighter, float elapsed) {
    float left = RUN * fighter.state.speed * elapsed;

    while (fighter.running && left > 0.0f) {
        const C2Vector to = fighter.way.front();
        const float distance = Distance(fighter.at, to);

        if (distance > left) {
            const float part = left / distance;
            const float facing = Angle(fighter.at, to);
            fighter.at = C2Vector(fighter.at.x + (to.x - fighter.at.x) * part, fighter.at.y + (to.y - fighter.at.y) * part);

            if (!fighter.state.turns) {
                Face(fighter, facing, elapsed * TURN_RUNNING);
            } else {
                fighter.behind = Aims(fighter) ? fighter.state.aim : fighter.behind;
                const bool looks = Stands(fighter.behind) && (Aims(fighter) || (fighter.jump >= 0.0f && fighter.jump < JUMPED_LOOK));
                Face(fighter, looks ? Angle(fighter.at, s_fighters[fighter.behind].at) : facing, elapsed * TURN_JUMPING);
            }

            left = 0.0f;
        } else {
            fighter.at = to;
            left -= distance;
            fighter.way.erase(fighter.way.begin());
            fighter.running = !fighter.way.empty();
        }
    }

    // Players do jump all the time.
    if (fighter.running && !fighter.turned && !fighter.state.hidden && !fighter.state.turns && fighter.jump < 0.0f && fighter.way.size() == 1 && Distance(fighter.at, fighter.way.front()) > 8.0f && Random() < 0.12f * elapsed) {
        FreeTorso(fighter);
        fighter.jump = 0.0f;
        Play(fighter, ANIM_JUMP_START, 1.0f, true);
    }
}

// Whom one cannot see one does not see here either, unless it is on the side of the character in the picture.
float Shown(int32_t slot) {
    const bool friends = s_watched < 0 || TeamOf(s_watched) == TeamOf(slot);
    return !s_fighters[slot].state.hidden ? 1.0f : friends ? 0.4f : 0.0f;
}

void Pose(int32_t slot) {
    Fighter& fighter = s_fighters[slot];
    uint32_t animation = ReadyAnimation(fighter);

    if (fighter.capture >= 0.0f) {
        animation = Model(fighter)->HasSequence(ANIM_USE_STANDING_LOOP) ? ANIM_USE_STANDING_LOOP : ANIM_KNEEL_LOOP;
    } else if (fighter.state.helpless && !fighter.state.changed) {
        animation = ANIM_STUN;
    } else if (fighter.castLeft > 0.0f) {
        animation = fighter.castPose;
    } else if (fighter.state.hidden && !fighter.turned) {
        animation = ANIM_STEALTH_STAND;
    }

    Play(fighter, animation, 1.0f, false);
}

void Live(int32_t slot, float elapsed) {
    Fighter& fighter = s_fighters[slot];
    fighter.state = PlayerbotFight::Look(slot);
    fighter.alpha = Towards(fighter.alpha, Shown(slot), elapsed / FADE);
    fighter.busy = std::max(0.0f, fighter.busy - elapsed);
    fighter.castLeft = std::max(0.0f, fighter.castLeft - elapsed);
    fighter.steer -= elapsed;
    fighter.careful = std::max(0.0f, fighter.careful - elapsed);
    Turn(fighter, CharacterFightBots::DisplayOf(fighter.state.form, fighter.info.m_raceID, fighter.state.changed, fighter.state.owlkin));

    if (fighter.torso > 0.0f && fighter.torso <= elapsed) {
        FreeTorso(fighter);
    }

    fighter.torso = std::max(0.0f, fighter.torso - elapsed);

    if (fighter.capture >= 0.0f) {
        fighter.capture += elapsed;

        if (fighter.state.helpless || fighter.state.afraid || s_owner == TeamOf(slot)) {
            LetGo(slot);
        } else if (fighter.capture >= CAPTURE) {
            LetGo(slot);
            s_owner = TeamOf(slot);
            s_tally.captures++;
            ShowBanner();
        }
    }

    if (fighter.leapLeft > 0.0f) {
        const float part = std::min(1.0f, elapsed / fighter.leapLeft);
        const float facing = Angle(fighter.at, fighter.leap);
        fighter.facing += Distance(fighter.at, fighter.leap) > 0.5f ? Towards(0.0f, Wrapped(facing - fighter.facing), elapsed * 20.0f) : 0.0f;
        fighter.at = C2Vector(fighter.at.x + (fighter.leap.x - fighter.at.x) * part, fighter.at.y + (fighter.leap.y - fighter.at.y) * part);
        fighter.leapLeft -= elapsed;
        fighter.busy = 0.0f;
        PlayRun(fighter, 2.0f * RUN);
        return;
    }

    // Root and fear are not to be waited for, nor is a cast; and nobody changes its way in the middle of such a jump.
    if (fighter.state.turns && fighter.running ? fighter.state.stands : fighter.steer <= 0.0f || (fighter.running && (fighter.state.stands || fighter.state.waits))) {
        Steer(slot);
    }

    if (fighter.running) {
        RunOn(fighter, elapsed);
    }

    if (fighter.jump >= 0.0f) {
        fighter.jump += elapsed;

        if (fighter.jump * GRAVITY >= 2.0f * JUMP_SPEED) {
            fighter.jump = -1.0f;
        } else if (fighter.jump > 0.45f) {
            Play(fighter, ANIM_JUMP, 1.0f, false);
        }
    }

    if (!fighter.running && !fighter.state.helpless) {
        const bool casts = fighter.castLeft > 0.0f && Stands(fighter.castAt);
        const bool aims = !casts && Aims(fighter);
        const int32_t towards = casts ? fighter.castAt : aims ? fighter.state.aim : fighter.state.enemy;
        float wanted = fighter.facing;

        if (fighter.capture >= 0.0f) {
            wanted = Angle(fighter.at, C2Vector(s_middle.x, s_middle.y));
        } else if (Stands(towards) && towards != slot) {
            wanted = Angle(fighter.at, s_fighters[towards].at);
        } else {
            // On guard: away from the flag.
            wanted = Angle(C2Vector(s_middle.x, s_middle.y), fighter.at);
        }

        Face(fighter, wanted, elapsed * (aims ? TURN_AIMING : TURN_STANDING));
    }

    if (fighter.jump < 0.0f) {
        if (fighter.running) {
            fighter.busy = 0.0f;
            PlayRun(fighter, RUN * fighter.state.speed);
        } else if (fighter.busy <= 0.0f) {
            Pose(slot);
        }
    }
}

void Lie(int32_t slot, float elapsed) {
    Fighter& fighter = s_fighters[slot];
    fighter.busy -= elapsed;

    if (fighter.busy <= 0.0f) {
        Play(fighter, ANIM_DEAD, 1.0f, false);
    }

    if (fighter.clock > LIES) {
        fighter.alpha = Towards(fighter.alpha, 0.0f, elapsed / FADE);
    }

    if (fighter.clock > COMES_BACK) {
        ComeIn(slot, false);
    }
}

// Nobody stands in anybody else.
void MakeRoom(float elapsed) {
    for (int32_t a = 0; a < FIGHTERS; a++) {
        for (int32_t b = a + 1; b < FIGHTERS && Stands(a); b++) {
            if (!Stands(b)) {
                continue;
            }

            Fighter& one = s_fighters[a];
            Fighter& other = s_fighters[b];
            const float wanted = one.body.radius + other.body.radius + 0.25f;
            const float distance = Distance(one.at, other.at);

            if (distance >= wanted) {
                continue;
            }

            const float angle = distance > 0.01f ? Angle(one.at, other.at) : a * 1.7f + b;
            const float step = std::min(0.5f * (wanted - distance), 2.5f * elapsed);
            const C2Vector push(std::cos(angle) * step, std::sin(angle) * step);
            const C2Vector back(one.at.x - push.x, one.at.y - push.y);
            const C2Vector forth(other.at.x + push.x, other.at.y + push.y);
            one.at = CharacterFightGround::Straight(one.at, back) ? back : one.at;
            other.at = CharacterFightGround::Straight(other.at, forth) ? forth : other.at;
        }
    }
}

// Whatever has moved somebody, it does not go through anything: it stays, and looks for another way.
void Hold(Fighter& fighter, const C2Vector& before) {
    if (Distance(before, fighter.at) < 0.001f || CharacterFightGround::Clear(before, fighter.z, fighter.at)) {
        return;
    }

    s_blocked++;
    fighter.at = before;
    fighter.leapLeft = 0.0f;
    fighter.careful = 2.5f;
    fighter.steer = 0.0f;
    Halt(fighter);
}

void PutThere(Fighter& fighter) {
    const float before = fighter.z;
    fighter.z = CharacterFightGround::Height(fighter.at, before);
    float up = 0.0f;

    if (fighter.jump >= 0.0f) {
        up = std::max(0.0f, JUMP_SPEED * fighter.jump - 0.5f * GRAVITY * fighter.jump * fighter.jump);
    }

    CharacterFightScene::Thing& thing = fighter.turned ? fighter.shape.thing : fighter.body.thing;

    // Nobody sees it, and nobody should see its shadow.
    if (fighter.alpha <= 0.01f) {
        CharacterFightScene::TakeOut(thing);
        return;
    }

    thing.model->SetWorldTransform(C3Vector(fighter.at.x, fighter.at.y, fighter.z + up), fighter.facing, fighter.turned ? fighter.shape.scale : fighter.body.scale);
    thing.model->m_fadeAlpha = fighter.alpha;
    CharacterFightScene::Move(thing, C44Matrix(thing.model->m_worldTransform), CharacterFightScene::KIND_FIGHTER);
}

void Step(float elapsed) {
    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        Fighter& fighter = s_fighters[slot];

        if (!fighter.used) {
            continue;
        }

        fighter.clock += elapsed;

        if (fighter.place == PLACE_COMING) {
            ComeIn(slot, false);
        } else if (fighter.place == PLACE_DOWN) {
            Lie(slot, elapsed);
        }

        if (fighter.place == PLACE_FIELD) {
            PlayerbotFight::Place(slot, fighter.at.x, fighter.at.y, fighter.z, fighter.facing, fighter.running, RoomAhead(fighter));
        }
    }

    // The bots decide, and then everybody does what they want.
    s_milliseconds += elapsed * 1000.0f;
    const uint32_t whole = static_cast<uint32_t>(s_milliseconds);
    s_milliseconds -= whole;

    for (const PlayerbotFight::Event& event : PlayerbotFight::Step(whole)) {
        Happen(event);
    }

    std::array<C2Vector, FIGHTERS> before;

    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        before[slot] = s_fighters[slot].at;

        if (Stands(slot)) {
            Live(slot, elapsed);
        }
    }

    MakeRoom(elapsed);

    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        Fighter& fighter = s_fighters[slot];

        if (fighter.used && (fighter.place == PLACE_FIELD || fighter.place == PLACE_DOWN)) {
            const C3Vector from(before[slot].x, before[slot].y, fighter.z + 0.9f);
            Hold(fighter, before[slot]);
            PutThere(fighter);
            s_crossed += s_checksWalls && CharacterFightMap::Reach(from, C3Vector(fighter.at.x, fighter.at.y, fighter.z + 0.9f), WALLS) < 1.0f;
            CharacterFightLooks::Refresh(fighter.body, fighter.info);
        }
    }

    Fly(elapsed);
    CharacterFightScene::Idle(elapsed);

    if (!Here().flag) {
        return;
    }

    C44Matrix matrix;
    matrix.RotateAroundZ(FLAG_FACING);
    matrix.d0 = s_middle.x;
    matrix.d1 = s_middle.y;
    matrix.d2 = s_middle.z;
    CharacterFightScene::Move(s_banner, matrix, CharacterFightScene::KIND_FLAG);
}

// --- the camera ---

float ScreenAspect() {
    CRect rect = {0.0f, 0.0f, 0.0f, 0.0f};

    if (!CCharacterSelection::m_modelFrame->GetRect(&rect) || rect.maxY <= rect.minY) {
        return 16.0f / 9.0f;
    }

    return (rect.maxX - rect.minX) / (rect.maxY - rect.minY);
}

// Behind the selected character and above it, looking at what it is up to. It stays with it whatever happens, and
// flies over to another one when that is selected.
void Follow(float elapsed) {
    const int32_t selected = FindSlot(Selected());
    const int32_t before = s_watched;

    // Until a newly selected one is dressed, the one before it stays in the picture, or anybody if it took that place.
    if (InField(selected)) {
        s_watched = selected;
    } else if (!InField(s_watched)) {
        s_watched = -1;

        for (int32_t slot = 0; slot < FIGHTERS && s_watched < 0; slot++) {
            s_watched = Stands(slot) ? slot : -1;
        }
    }

    // Nobody stands: the picture stays as it is.
    if (s_watched < 0) {
        s_watched = before;
        return;
    }

    const Fighter& fighter = s_fighters[s_watched];
    const C3Vector wanted(fighter.at.x, fighter.at.y, fighter.z + fighter.body.height * 0.85f);
    const bool first = before < 0;
    const float away = std::hypot(wanted.x - s_focus.x, wanted.y - s_focus.y);

    float yaw = s_yaw;

    if (Stands(fighter.state.enemy)) {
        yaw = Angle(fighter.at, s_fighters[fighter.state.enemy].at);
    } else if (fighter.place == PLACE_FIELD && !fighter.running) {
        yaw = Angle(fighter.at, C2Vector(s_middle.x, s_middle.y));
    } else if (fighter.place == PLACE_FIELD) {
        yaw = fighter.facing;
    } else {
        yaw = s_yaw + 0.4f;                 // slowly round the fallen
    }

    if (first) {
        s_focus = wanted;
        s_yaw = yaw;
        s_pan = 1.0f;
    } else if (before != s_watched || (s_pan >= 1.0f && away > 12.0f)) {
        s_panFrom = s_focus;
        s_pan = 0.0f;
    }

    if (s_pan < 1.0f) {
        s_pan = std::min(1.0f, s_pan + elapsed / PAN);
        const float part = s_pan * s_pan * (3.0f - 2.0f * s_pan);
        s_focus = s_panFrom + (wanted - s_panFrom) * part;
    } else {
        const float part = 1.0f - std::exp(-9.0f * elapsed);
        s_focus += (wanted - s_focus) * part;
    }

    const float turn = Wrapped(yaw - s_yaw) * (1.0f - std::exp(-1.6f * elapsed));
    const float quickest = (s_pan < 1.0f ? 2.4f : 1.1f) * elapsed;
    s_yaw = Wrapped(s_yaw + std::clamp(turn, -quickest, quickest));

    // The arrows below the list turn the camera round the character.
    const float facing = s_yaw + CCharacterSelection::s_charFacing;
    const C3Vector forward(std::cos(facing) * std::cos(CAMERA_PITCH), std::sin(facing) * std::cos(CAMERA_PITCH), -std::sin(CAMERA_PITCH));
    const float distance = CAMERA_DISTANCE + fighter.body.height;

    // Left of the character list.
    const float aspect = ScreenAspect();
    const float side = distance * std::tan(0.5f * FOV / std::sqrt(1.0f + aspect * aspect)) * LIST_WIDTH;
    const C3Vector right(std::sin(facing) * side, -std::cos(facing) * side, 0.0f);
    const C3Vector wantedEye = s_focus + right - forward * distance;

    // Not behind a wall and not below the ground: in at once, out again slowly.
    const float reach = CharacterFightMap::Reach(s_focus, wantedEye, WALLS);
    const float zoom = reach < 1.0f ? std::max(0.25f, reach * 0.9f) : 1.0f;
    s_zoom = zoom < s_zoom ? std::max(zoom, s_zoom - 6.0f * elapsed) : std::min(zoom, s_zoom + 0.5f * elapsed);
    C3Vector eye = s_focus + (wantedEye - s_focus) * s_zoom;
    float ground;

    if (CharacterFightMap::Ground(eye.x, eye.y, eye.z + 3.0f, eye.z - 1.0f, ground)) {
        eye.z = std::max(eye.z, ground + 0.7f);
    }

    if (s_overlook.x > 0.0f) {
        const C3Vector middle(s_middle.x, s_middle.y, s_middle.z + 2.0f);
        const float from = Here().sides[0] + s_overlook.y;
        eye = C3Vector(middle.x + std::cos(from) * s_overlook.x, middle.y + std::sin(from) * s_overlook.x, s_middle.z + s_overlook.z);
        CharacterFightMap::Look(eye, middle, FOV);
        return;
    }

    CharacterFightMap::Look(eye, eye + forward, FOV);
}

// --- coming and going ---

int32_t Watch(const void* data, void* param) {
    // The screen for a new character gets its computer back. Behind the login screen it waits for the next list.
    if (SStrCmpI(CGlueMgr::m_currentScreen, "charselect", STORM_MAX_STR) && SStrCmpI(CGlueMgr::m_currentScreen, "login", STORM_MAX_STR)) {
        CharacterFight::Stop();
    }

    return 1;
}

int32_t Dressed() {
    int32_t dressed = 0;

    for (const Fighter& fighter : s_fighters) {
        dressed += fighter.used && fighter.body.complete;
    }

    return dressed;
}

// Nobody has to see a loading picture for what is there already.
bool AtOnce() {
    const int32_t selected = FindSlot(Selected());
    return (s_quick || (s_ahead && s_grounded)) && (s_begun || (selected >= 0 && s_fighters[selected].body.complete));
}

void Start() {
    s_seed = OsGetAsyncTimeMs();
    s_times = Times{};
    s_times.began = s_seed;
    s_attempt = 0;
    s_middle = Here().middle;
    s_running = CharacterFightMap::Start(Here().map, C3Vector(s_middle.x, s_middle.y, s_middle.z + 4.0f));
    s_broken = !s_running;

    if (!s_running) {
        return;
    }

    s_times.map = OsGetAsyncTimeMs() - s_times.began;
    CharacterFightObjects::Start(Here().map);

    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        Dismiss(slot);
    }

    s_grounded = false;
    s_looking = false;
    s_begun = false;
    s_synced = false;
    s_quick = false;
    s_waited = 0.0f;
    s_cover = 1.0f;
    s_progress = 0.0f;
    s_watched = -1;
    s_zoom = 1.0f;
    s_owner = -1;
    s_tally = Tally{};
    s_milliseconds = 0.0f;
    EventRegisterEx(EVENT_ID_IDLE, &Watch, nullptr, 0.0f);
}

// A field of the wanted kind that this client has, and another one than last time if there is one. -1 if there is none.
int32_t ChooseField() {
    const int32_t wanted = s_fieldOption ? s_fieldOption->m_intValue : 0;

    if (wanted >= 10 && wanted < 10 + FIELD_COUNT) {
        return CharacterFightMap::Possible(FIELDS[wanted - 10].map) ? wanted - 10 : -1;
    }

    s_seed ^= OsGetAsyncTimeMs();
    std::vector<int32_t> fields[KIND_COUNT];
    std::vector<int32_t> kinds;

    for (int32_t i = 0; i < FIELD_COUNT; i++) {
        if (i != s_field && CharacterFightMap::Possible(FIELDS[i].map)) {
            fields[FIELDS[i].kind].push_back(i);
        }
    }

    // Every kind as often as the others, however many arenas there are.
    for (int32_t kind = KIND_ARATHI; kind < KIND_COUNT; kind++) {
        if (!fields[kind].empty() && (wanted == kind || wanted <= 0 || wanted >= KIND_COUNT)) {
            kinds.push_back(kind);
        }
    }

    if (kinds.empty()) {
        return s_field >= 0 && CharacterFightMap::Possible(Here().map) ? s_field : -1;
    }

    const std::vector<int32_t>& those = fields[kinds[static_cast<size_t>(Random() * kinds.size()) % kinds.size()]];
    return those[static_cast<size_t>(Random() * those.size()) % those.size()];
}

// Begins to look for the ground round the middle of the field, or round the next place where there may be some.
bool LookForGround() {
    const C3Vector& middle = Here().middle;

    for (; s_attempt < ATTEMPTS; s_attempt++) {
        const float along = Here().sides[0];
        const float* off = ELSEWHERE[s_attempt];
        s_middle.x = middle.x - std::sin(along) * off[0] + std::cos(along) * off[1];
        s_middle.y = middle.y + std::cos(along) * off[0] + std::sin(along) * off[1];

        if (CharacterFightMap::Ground(s_middle.x, s_middle.y, middle.z + ABOVE, middle.z - BELOW, s_middle.z)) {
            // The flag stands on a post of its own, whose height is known.
            s_middle.z = Here().flag ? middle.z : s_middle.z;
            CharacterFightGround::Start(s_middle);
            s_attempt++;
            return true;
        }
    }

    return false;
}

// The map, its ground and the fighters, step by step.
enum Way { LOADING, THERE, FAILED };

Way Load(float elapsed) {
    // While the map is being read behind the login screen a few have to do, or its files would wait behind theirs.
    if (s_grounded || !s_ahead || Dressed() < START_FIGHTERS) {
        BuildNext();
    }

    if (!s_grounded) {
        // Behind the loading picture the camera looks round, so that nothing is still missing when it turns later.
        s_waited += elapsed;
        const float angle = CharacterFightMap::Frames() * LOOK_STEP;
        CharacterFightMap::Look(C3Vector(s_middle.x + std::cos(angle) * 10.0f, s_middle.y + std::sin(angle) * 10.0f, s_middle.z + 5.0f), C3Vector(s_middle.x, s_middle.y, s_middle.z + 2.0f), FOV);

        if (!CharacterFightMap::Ready()) {
            return CharacterFightMap::TooLong() ? FAILED : LOADING;
        }

        if (!s_times.read) {
            s_times.read = OsGetAsyncTimeMs() - s_times.began;
        }

        if (!CharacterFightObjects::Stand()) {
            return LOADING;
        }

        if (!s_looking) {
            if (!LookForGround()) {
                // What there is to stand on may still be on its way.
                if (CharacterFightMap::TooLong() || !CharacterFightMap::Reads()) {
                    return FAILED;
                }

                s_attempt = 0;
                return LOADING;
            }

            s_looking = true;
        }

        if (!CharacterFightGround::Look(s_ahead ? LOOK_BUDGET_AHEAD : LOOK_BUDGET)) {
            return LOADING;
        }

        if (!CharacterFightGround::Enough()) {
            s_looking = false;
            return LOADING;
        }

        s_times.ground = OsGetAsyncTimeMs() - s_times.began;
        s_grounded = true;
        s_waited = 0.0f;
        PlayerbotFight::Begin(CharacterFightBots::Knowledge(), s_seed, true);
        ShowBanner();
    }

    return THERE;
}

bool AllDressed() {
    for (const Fighter& fighter : s_fighters) {
        if (fighter.used && fighter.body.component && !fighter.body.complete) {
            return false;
        }
    }

    return true;
}

// The character screen opens and the fight has been behind the login screen.
void Open() {
    s_ahead = false;
    s_times.opened = OsGetAsyncTimeMs();
    s_waited = s_grounded ? 0.0f : s_waited;
    s_quick = s_grounded;
    CharacterFightMap::WorkBehind(false);

    // Somebody else's characters have no business here.
    if (!CharacterFightMemory::Fits()) {
        s_recalled.clear();

        for (int32_t slot = 0; slot < FIGHTERS; slot++) {
            if (s_fighters[slot].used && s_fighters[slot].own) {
                Dismiss(slot);
            }
        }
    }
}

// The first field every client has; should that fail, it is not tried again before the next time the character screen
// is made.
bool GiveUp() {
    CharacterFight::Stop();

    if (s_field > 0 && CharacterFightMap::Possible(FIELDS[0].map)) {
        s_field = 0;
        return true;
    }

    s_broken = true;
    s_chosen = false;
    return false;
}

// Where a fighter's name goes, 0 to 1 from the bottom left corner of the character screen; on a very wide window that is
// only the middle of the picture. False if it is not in the picture.
bool NamePlace(const Fighter& fighter, float& x, float& y) {
    CRect rect = {0.0f, 0.0f, 0.0f, 0.0f};
    const C3Vector head(fighter.at.x, fighter.at.y, fighter.z + fighter.body.height + 0.25f);

    if (!CharacterFightMap::Project(head, x, y) || x <= 0.0f || x >= 1.0f || y <= 0.0f || y >= 1.0f) {
        return false;
    }

    if (CCharacterSelection::m_modelFrame->GetRect(&rect) && rect.maxX > rect.minX) {
        x = (NDCToDDCWidth(x) - rect.minX) / (rect.maxX - rect.minX);
    }

    return true;
}

// CharacterFight(): how black the picture is, 0 to 1, and then for every character of the account in the picture its
// number in the list, its class, and where its name goes (NamePlace). Nothing if there is no fight.
int32_t Script_CharacterFight(lua_State* L) {
    if (!s_chosen) {
        return 0;
    }

    lua_pushnumber(L, s_cover);
    int32_t count = 1;

    for (const Fighter& fighter : s_fighters) {
        if (!fighter.used || !fighter.own || fighter.entry < 0 || fighter.entry >= Listed() || fighter.place != PLACE_FIELD || fighter.alpha < 0.2f || !s_begun) {
            continue;
        }

        float x;
        float y;

        if (NamePlace(fighter, x, y) && lua_checkstack(L, 4)) {
            lua_pushnumber(L, fighter.entry + 1);
            lua_pushnumber(L, fighter.info.m_classID);
            lua_pushnumber(L, x);
            lua_pushnumber(L, y);
            count += 4;
        }
    }

    return count;
}

// How far it has got. Nothing says how much of the map is still to come, so that part only slows down.
float Loaded() {
    if (s_begun) {
        return 1.0f;
    }

    if (!s_running) {
        return 0.0f;
    }

    if (s_grounded) {
        return 0.75f + 0.2f * std::min(1.0f, static_cast<float>(Dressed()) / START_FIGHTERS);
    }

    return CharacterFightMap::Ready() ? 0.7f : 0.65f * (1.0f - std::exp(-s_waited / 0.6f));
}

void DropPicture() {
    if (s_picture) {
        HandleClose(reinterpret_cast<HOBJECT>(s_picture));
        s_picture = nullptr;
    }

    s_pictured = -1;
}

// The place's own loading picture, or the ruined colosseum of Dire Maul for a place without one.
const char* PictureOf(const MapRec* map) {
    const LoadingScreensRec* screen = map ? g_loadingScreensDB.GetRecord(map->m_loadingScreenID) : nullptr;

    if (screen && screen->m_fileName && *screen->m_fileName && SFile::FileExistsInArchives(screen->m_fileName)) {
        return screen->m_fileName;
    }

    return "Interface\\Glues\\LoadingScreens\\LoadScreenDireMaul.blp";
}

// CharacterFightLoading(): how much is loaded, 0 to 1, the name of the place, the file of its loading picture, and the shape of
// the window. Nothing once the fight is in full view.
int32_t Script_CharacterFightLoading(lua_State* L) {
    if (!s_chosen || s_field < 0 || s_cover <= 0.0f || AtOnce()) {
        DropPicture();
        return 0;
    }

    const MapRec* map = g_mapDB.GetRecord(Here().map);
    const char* file = PictureOf(map);

    // Read at once: the field's own files would keep it waiting, and the picture has to be there first.
    if (s_pictured != s_field) {
        DropPicture();
        CStatus status;
        s_picture = TextureCreate(file, CGxTexFlags(GxTex_Linear, 0, 0, 0, 0, 0, 1), &status, 0x17);
        s_pictured = s_field;

        if (s_picture) {
            TextureGetGxTex(s_picture, 1, &status);
        }
    }

    lua_pushnumber(L, s_progress);
    lua_pushstring(L, map && map->m_mapName && *map->m_mapName ? map->m_mapName : Here().name);
    lua_pushstring(L, file);
    lua_pushnumber(L, CoordinateGetAspectRatio());
    return 4;
}

}

void CharacterFight::Register() {
    FrameScript_RegisterFunction("CharacterFight", &Script_CharacterFight);
    FrameScript_RegisterFunction("CharacterFightLoading", &Script_CharacterFightLoading);

    if (!s_fieldOption) {
        s_fieldOption = CVar::Register("characterFight", "Claude FIGHT: where the characters fight: 0 = random, 1 = Arathi Basin, 2 = Warsong Gulch, 3 = an arena", 1, "0", nullptr, 0, false, nullptr, false);
    }

    s_broken = false;
    s_noAhead = false;
    s_login = 0;
}

void CharacterFight::Unregister() {
    FrameScript_UnregisterFunction("CharacterFight");
    FrameScript_UnregisterFunction("CharacterFightLoading");
    DropPicture();
}

bool CharacterFight::Choose(bool wanted) {
    s_chosen = false;
    s_cover = 1.0f;
    s_progress = 0.0f;

    if (wanted && !s_broken) {
        const int32_t field = ChooseField();
        s_chosen = field >= 0;

        if (s_chosen && field != s_field) {
            Stop();
            s_field = field;
        }
    }

    if (!s_chosen) {
        Stop();
    }

    return s_chosen;
}

void CharacterFight::Changed() {
    s_synced = false;
}

int CharacterFight::Standing() {
    int32_t standing = 0;

    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        standing += Stands(slot);
    }

    return s_begun ? standing : 0;
}

void CharacterFight::Leaving(bool gone) {
    (gone ? s_gone : s_leaving) = OsGetAsyncTimeMs();
}

void CharacterFight::Overlook(float away, float from, float up) {
    s_overlook = C3Vector(away, from, up);
}

const char* CharacterFight::Report() {
    static char text[2560];
    s_checksWalls = true;
    int32_t tabards = 0;
    int32_t unpainted = 0;

    for (const Fighter& fighter : s_fighters) {
        tabards += fighter.used && fighter.body.tabard;
        unpainted += fighter.used && fighter.body.complete && fighter.body.component && fighter.body.component->m_dirtySections;
    }

    int32_t missing;
    const int32_t objects = CharacterFightObjects::Count(missing);
    float x = -1.0f;
    float y = -1.0f;
    const bool named = s_watched >= 0 && InField(s_watched) && NamePlace(s_fighters[s_watched], x, y);
    SStrPrintf(text, sizeof(text), "%.0f s, %d stand, %d in the list, falls %d, captures %d, blows %d, spells %d, heals %d, leaps %d, flag %d, camera on %d (%d in the list) zoom %.2f, objects %d missing %d, "
        "crossed %d, blocked %d, held %d, tabards waiting %d, unpainted %d, left over %d, name %d at %.2f %.2f, at %s (%d) attempt %d, middle %.1f %.1f %.1f, ground %d, "
        "map %u ms, read after %u, ground after %u, dressed after %u, %s shown %u ms after the screen opened with %d, building %u, after the world: gone %u, map begun %u, shown %u",
        s_tally.time, Standing(), CountOf(0, true) + CountOf(1, true), s_tally.falls, s_tally.captures, s_tally.blows, s_tally.spells, s_tally.heals, s_tally.leaps,
        s_owner, s_watched, s_watched >= 0 ? s_fighters[s_watched].entry + 1 : 0, s_zoom, objects, missing,
        s_crossed, s_blocked, CharacterFightScene::Held(), tabards, unpainted, CWorldScene::camTargetEntity != nullptr, named, x, y,
        s_field >= 0 ? Here().name : "nowhere", s_field, s_attempt, s_middle.x, s_middle.y, s_middle.z, CharacterFightGround::Size(),
        s_times.map, s_times.read, s_times.ground, s_times.dressed, s_quick ? "made ready ahead," : "", s_times.shown,
        s_times.first, s_times.building, s_gone - s_leaving, s_leaving ? s_times.began - s_leaving : 0, s_leaving ? s_times.shownAt - s_leaving : 0);

    // Who is there, how it is, and what the bot has thought of last.
    size_t length = std::strlen(text);
    int32_t loaded = 0;
    int32_t seen = 0;
    const char* flying = "nothing";

    for (const Missile& missile : s_missiles) {
        loaded += missile.thing.model->IsLoaded(0, 0) != 0;

        if (missile.thing.entity && !missile.thing.entity->m_culled) {
            seen++;
            flying = missile.thing.model->m_shared ? missile.thing.model->m_shared->m_fileNameWithoutPath : flying;
        }
    }

    length += std::snprintf(text + length, sizeof(text) - length, ", thrown %d, shots %d, bare %d, late %d, flying %d, loaded %d, seen %d (%s), backwards %d, turned in the air %d",
        s_tally.thrown, s_tally.shots, s_tally.bare, s_tally.late, static_cast<int32_t>(s_missiles.size()), loaded, seen, flying, s_tally.backwards, s_tally.jumps);

    if (s_watched >= 0 && PlayerbotFight::There(s_watched)) {
        length += std::snprintf(text + length, sizeof(text) - length, ", watched %s %.0f%%: %.80s", PlayerbotFight::TreeOf(s_watched), 100.0f * s_fighters[s_watched].state.health, PlayerbotFight::Thought(s_watched));
    }

    for (int32_t slot = 0; slot < FIGHTERS && length + 100 < sizeof(text); slot++) {
        const Fighter& fighter = s_fighters[slot];

        if (Stands(slot)) {
            length += std::snprintf(text + length, sizeof(text) - length, " | %d %s%s%s%s", slot, PlayerbotFight::TreeOf(slot), fighter.turned ? " turned" : "", fighter.state.hidden ? " hidden" : "", fighter.daggers[0] ? " dagger" : "");

            if (fighter.state.turns || fighter.stabs) {
                length += std::snprintf(text + length, sizeof(text) - length, "%s stabs %d (%u)", fighter.state.turns ? " turning" : "", fighter.stabs, fighter.stab);
            }

            const char* trail = CharacterFightScene::Trail(Model(fighter));

            if (trail && NamePlace(fighter, x, y)) {
                length += std::snprintf(text + length, sizeof(text) - length, " trail %.40s at %.2f %.2f", trail, x, y);
            }
        }
    }

    return text;
}

void CharacterFight::Stop() {
    if (!s_running) {
        return;
    }

    EventUnregister(EVENT_ID_IDLE, &Watch);

    for (Missile& missile : s_missiles) {
        CharacterFightScene::Remove(missile.thing);
    }

    s_missiles.clear();

    for (CM2Model*& kept : s_quiver) {
        if (kept) {
            kept->Release();
            kept = nullptr;
        }
    }

    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        Dismiss(slot);
    }

    PlayerbotFight::End();
    CharacterFightScene::Remove(s_banner);
    CharacterFightObjects::Stop();
    CharacterFightMap::Stop();
    CharacterFightMemory::EndedWell();
    s_running = false;
    s_begun = false;
    s_ahead = false;
    s_quick = false;
}

void CharacterFight::Ahead() {
    // Back from the character screen: everybody waits where they are.
    if (s_running && s_begun) {
        s_ahead = true;
        return;
    }

    if (!s_chosen || s_broken || s_noAhead) {
        return;
    }

    const uint32_t now = OsGetAsyncTimeMs();
    const float elapsed = std::min(0.1f, (now - s_last) * 0.001f);
    s_last = now;

    if (!s_running) {
        // The login screen comes first.
        s_login = s_login ? s_login : now;

        if (now - s_login < LOGIN_FIRST || (AsyncFileReadIsReading() && now - s_login < LOGIN_PATIENCE)) {
            return;
        }

        s_noAhead = !CharacterFightMemory::MayTry();

        if (s_noAhead) {
            return;
        }

        CharacterFightMemory::Began();
        Start();
        s_noAhead = !s_running;

        if (s_noAhead) {
            CharacterFightMemory::EndedWell();
            return;
        }

        CharacterFightMemory::Recall(s_recalled);
    }

    s_ahead = true;
    CharacterFightMap::WorkBehind(!s_times.dressed);

    if (!s_synced) {
        Muster();
        s_synced = true;
    }

    const Way way = Load(elapsed);

    // The character screen tries it once more in its own time.
    if (way == FAILED) {
        Stop();
        s_noAhead = true;
        return;
    }

    if (way == THERE && NextToBuild() < 0 && !s_times.dressed && AllDressed()) {
        s_times.dressed = std::max(1u, now - s_times.began);
    }
}

bool CharacterFight::Idle() {
    const uint32_t now = OsGetAsyncTimeMs();
    const float elapsed = std::min(0.1f, (now - s_last) * 0.001f);
    s_last = now;

    s_progress = std::max(s_progress, s_progress + (Loaded() - s_progress) * (1.0f - std::exp(-6.0f * elapsed)));

    if (s_ahead) {
        Open();
    }

    // Before the server has sent the list, which gives the map a head start.
    if (!s_running) {
        Start();

        if (!s_running) {
            return GiveUp();
        }
    }

    // While a new list is on its way the old teams fight on. Whoever waits for the first one long gets the others to see.
    if (!s_synced && (Listed() || (s_grounded && !s_begun && s_waited > LIST_PATIENCE))) {
        Muster();
        s_synced = true;
    }

    CharacterFightMap::Hasten(!s_begun);
    const Way way = Load(elapsed);

    if (way == FAILED) {
        return GiveUp();
    }

    if (!s_begun) {
        CharacterFightMap::Hurry();
    }

    if (way == LOADING) {
        return true;
    }

    if (!s_times.dressed && NextToBuild() < 0 && AllDressed()) {
        s_times.dressed = std::max(1u, now - s_times.began);
    }

    if (!s_begun) {
        s_waited += elapsed;
        const int32_t selected = FindSlot(Selected());
        const bool ready = selected >= 0 && s_fighters[selected].body.complete && (NextToBuild() < 0 || s_waited > START_SOON) && Dressed() >= START_FIGHTERS;

        // Nobody at all to be seen, for whatever reason: rather another screen than an empty field.
        if (!Dressed() && s_waited > 3.0f * START_PATIENCE) {
            return GiveUp();
        }

        if (!ready && (s_waited < START_PATIENCE || !Dressed())) {
            return true;
        }

        for (int32_t slot = 0; slot < FIGHTERS; slot++) {
            if (s_fighters[slot].place == PLACE_COMING) {
                ComeIn(slot, true);
            }
        }

        PlayerbotFight::Prepare();
        CharacterFightMemory::EndedWell();
        s_times.shown = now - (s_times.opened ? s_times.opened : s_times.began);
        s_times.shownAt = now;
        s_times.first = Dressed();
        s_begun = true;
    }

    s_tally.time += elapsed;
    Step(elapsed);
    Follow(elapsed);
    s_cover = Towards(s_cover, 0.0f, elapsed / UNCOVER);
    return true;
}
