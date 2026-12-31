#include "WoW/Source/Glue/CharacterFight.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "Engine/Source/Base/Coordinate.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/Event/Event.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/Tempest/CRect.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/ItemDisplayInfoRec.h"
#include "WoW/Source/DB/Rec/ItemRec.h"
#include "WoW/Source/Glue/CGlueMgr.h"
#include "WoW/Source/Glue/CSimpleModelFFX.h"
#include "WoW/Source/Glue/CharacterFightFields.h"
#include "WoW/Source/Glue/CharacterFightGround.h"
#include "WoW/Source/Glue/CharacterFightLooks.h"
#include "WoW/Source/Glue/CharacterFightMap.h"
#include "WoW/Source/Glue/CharacterFightScene.h"
#include "WoW/Source/Glue/CharacterSelection.h"
#include "WoW/Source/Object/ObjectClient/Types.h"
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
constexpr float HEALTH = 130.0f;
constexpr float LIES = 5.0f;                // the dead, before they fade
constexpr float COMES_BACK = 7.0f;
constexpr float FADE = 0.6f;
constexpr float CAPTURE = 4.0f;
constexpr float CAPTURE_REACH = 3.2f;
constexpr float SIGHT = 60.0f;
constexpr float JUMP_SPEED = 7.96f;
constexpr float GRAVITY = 19.29f;
constexpr uint32_t WALLS = 0x100171;
constexpr uint32_t LOOK_BUDGET = 4;         // milliseconds a frame to find the ground
constexpr float LOOK_ROUND = 1.5f;          // seconds
constexpr float START_SOON = 2.5f;          // seconds for everybody to be dressed, and at most for the first ones
constexpr float START_PATIENCE = 6.0f;
constexpr float LIST_PATIENCE = 3.0f;       // for the character list, then the others begin alone
constexpr int32_t START_FIGHTERS = 5;
constexpr int32_t ARROW = 2512;
constexpr int32_t BULLET = 2516;

constexpr float FOV = 1.35f;
constexpr float CAMERA_DISTANCE = 8.0f;
constexpr float CAMERA_PITCH = 0.3f;
constexpr float LIST_WIDTH = 0.335f;        // of the character list on the right, in screen heights
constexpr float PAN = 1.3f;

// A blow or a spell. Without a spell it is the weapon's own.
struct Move {
    int32_t spell;
    float cast;                             // seconds
    float power;                            // health taken, or given
};

// What a class does. A move left out has no power.
struct Craft {
    bool fromAfar;
    Move moves[2];                          // the second one now and then, for the ones who swing
    Move heal;
};

constexpr Craft SWINGS = {false, {{0, 0.0f, 0.0f}, {0, 0.0f, 0.0f}}, {0, 0.0f, 0.0f}};

const Craft& CraftOf(int32_t classID) {
    static constexpr Craft warrior = {false, {{0, 0.0f, 0.0f}, {78, 0.0f, 24.0f}}, {0, 0.0f, 0.0f}};
    static constexpr Craft paladin = {false, {{0, 0.0f, 0.0f}, {0, 0.0f, 0.0f}}, {635, 2.0f, 40.0f}};
    static constexpr Craft hunter = {true, {{0, 0.0f, 14.0f}, {3044, 0.0f, 20.0f}}, {0, 0.0f, 0.0f}};
    static constexpr Craft rogue = {false, {{0, 0.0f, 0.0f}, {2098, 0.0f, 26.0f}}, {0, 0.0f, 0.0f}};
    static constexpr Craft priest = {true, {{585, 1.8f, 17.0f}, {585, 1.8f, 17.0f}}, {2050, 1.8f, 34.0f}};
    static constexpr Craft shaman = {true, {{403, 1.9f, 20.0f}, {403, 1.9f, 20.0f}}, {0, 0.0f, 0.0f}};
    static constexpr Craft mage = {true, {{116, 1.9f, 20.0f}, {133, 2.3f, 25.0f}}, {0, 0.0f, 0.0f}};
    static constexpr Craft warlock = {true, {{686, 2.1f, 23.0f}, {686, 2.1f, 23.0f}}, {0, 0.0f, 0.0f}};
    static constexpr Craft druid = {true, {{5176, 1.7f, 17.0f}, {5176, 1.7f, 17.0f}}, {5185, 2.2f, 38.0f}};

    switch (classID) {
        case 1: return warrior;
        case 2: return paladin;
        case 3: return hunter;
        case 4: return rogue;
        case 5: return priest;
        case 7: return shaman;
        case 8: return mage;
        case 9: return warlock;
        case 11: return druid;
        default: return SWINGS;
    }
}

enum Place { PLACE_NONE, PLACE_COMING, PLACE_FIELD, PLACE_DOWN };
enum Deed { DEED_NONE, DEED_BLOW, DEED_CAST, DEED_CAPTURE };

struct Fighter {
    bool used;
    bool own;
    int32_t entry;                          // in the character list, -1 if it is on it no longer
    CHARACTER_INFO info;
    Body body;
    bool tried;                             // to build it

    Place place;
    float clock;                            // since it came to that place
    C2Vector at;
    float z;
    float facing;
    float alpha;
    float health;

    int32_t enemy;                          // -1 = nobody
    float think;                            // until it looks round again
    std::vector<C2Vector> way;
    bool running;
    float jump;                             // since it left the ground, below 0 = on it
    float away;                             // still runs from somebody at its throat

    Deed deed;
    Move move;
    float deedClock;
    float deedLength;
    float strikes;                          // when in the deed the blow lands
    bool struck;
    int32_t deedTarget;
    float rest;                             // until the next blow
    int32_t blows;

    uint32_t animation;
    float animationSpeed;
    float busy;                             // the animation is not to be changed for another one yet
};

struct Missile {
    CharacterFightScene::Thing thing;
    C3Vector at;
    float scale;
    float speed;
    int32_t from;
    int32_t target;
    float power;
    int32_t impactKit;
    float age;
};

Fighter s_fighters[FIGHTERS];
std::vector<Missile> s_missiles;
CharacterFightScene::Thing s_banner;
CVar* s_fieldOption;                        // 0 = any, 1 to 3 = one kind, from 10 on a certain field (for the self-test)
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
float s_waited;
float s_cover = 1.0f;                       // of black over the picture
uint32_t s_last;
uint32_t s_seed;

// For the self-test: what has happened since the fight began.
struct Tally {
    int32_t falls;
    int32_t captures;
    int32_t blows;
    int32_t spells;
    int32_t heals;
    float time;
};

Tally s_tally;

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
    return slot >= 0 && s_fighters[slot].used && s_fighters[slot].place == PLACE_FIELD;
}

float Angle(const C2Vector& from, const C2Vector& to) {
    return std::atan2(to.y - from.y, to.x - from.x);
}

C3Vector Chest(const Fighter& fighter) {
    return C3Vector(fighter.at.x, fighter.at.y, fighter.z + fighter.body.height * 0.6f);
}

float Reach(const Fighter& a, const Fighter& b) {
    return a.body.radius + b.body.radius + 1.3f;
}

bool Shoots(const Fighter& fighter) {
    return fighter.body.hold == HOLD_BOW || fighter.body.hold == HOLD_GUN;
}

// A hunter without a bow and a shaman with somebody in front use what they have in their hands.
bool FightsFromAfar(const Fighter& fighter) {
    return CraftOf(fighter.info.m_classID).fromAfar && (fighter.info.m_classID != 3 || Shoots(fighter));
}

void Play(Fighter& fighter, uint32_t animation, float speed, bool again) {
    if (!again && fighter.animation == animation && std::fabs(fighter.animationSpeed - speed) < 0.1f) {
        return;
    }

    fighter.animation = animation;
    fighter.animationSpeed = speed;
    fighter.body.thing.model->SetBoneSequence(0xFFFFFFFF, animation, 0xFFFFFFFF, 0, speed, 1, 1);
}

float LengthOf(const Fighter& fighter, uint32_t animation) {
    M2SequenceInfo info;
    info.Clear();
    fighter.body.thing.model->GetSequenceInfo(animation, 0, info);
    return info.m_duration ? info.m_duration * 0.001f : 1.0f;
}

void PlayRun(Fighter& fighter) {
    M2SequenceInfo info;
    info.Clear();
    fighter.body.thing.model->GetSequenceInfo(ANIM_RUN, 0, info);
    const float stride = std::fabs(info.m_moveSpeed) * fighter.body.scale;
    Play(fighter, ANIM_RUN, stride > 0.5f ? std::clamp(RUN / stride, 0.5f, 2.0f) : 1.0f, false);
}

uint32_t ReadyAnimation(Hold hold) {
    switch (hold) {
        case HOLD_FISTS: return ANIM_READY_UNARMED;
        case HOLD_TWO: return ANIM_READY_2H;
        case HOLD_LONG: return ANIM_READY_2HL;
        case HOLD_BOW: return ANIM_READY_BOW;
        case HOLD_GUN: return ANIM_READY_RIFLE;
        default: return ANIM_READY_1H;
    }
}

uint32_t BlowAnimation(const Fighter& fighter) {
    switch (fighter.body.hold) {
        case HOLD_FISTS: return fighter.blows % 2 ? ANIM_ATTACK_UNARMED_OFF : ANIM_ATTACK_UNARMED;
        case HOLD_PAIR: return fighter.blows % 2 ? ANIM_ATTACK_OFF : ANIM_ATTACK_1H;
        case HOLD_TWO: return ANIM_ATTACK_2H;
        case HOLD_LONG: return ANIM_ATTACK_2HL;
        case HOLD_BOW: return ANIM_ATTACK_BOW;
        case HOLD_GUN: return ANIM_ATTACK_RIFLE;
        default: return ANIM_ATTACK_1H;
    }
}

// What a blow takes, and the seconds from one to the next.
void Weapon(Hold hold, float& power, float& pause) {
    switch (hold) {
        case HOLD_FISTS: power = 7.0f; pause = 1.7f; break;
        case HOLD_PAIR: power = 9.0f; pause = 1.3f; break;
        case HOLD_TWO: power = 19.0f; pause = 2.8f; break;
        case HOLD_LONG: power = 14.0f; pause = 2.6f; break;
        case HOLD_BOW:
        case HOLD_GUN: power = 14.0f; pause = 2.3f; break;
        default: power = 12.0f; pause = 2.0f; break;
    }
}

void ShowBanner() {
    CharacterFightScene::Remove(s_banner);

    if (Here().flag) {
        s_banner = CharacterFightScene::Add(BANNERS[s_owner + 1]);
    }
}

void Quit(Fighter& fighter) {
    if (fighter.deed == DEED_CAST && fighter.body.thing.model) {
        CharacterFightScene::Hide(fighter.body.thing.model);
    }

    fighter.deed = DEED_NONE;
    fighter.busy = 0.0f;
}

void Forget(int32_t slot) {
    for (Fighter& other : s_fighters) {
        if (other.enemy == slot) {
            other.enemy = -1;
            other.think = 0.0f;
        }
    }

    for (Missile& missile : s_missiles) {
        missile.target = missile.target == slot ? -1 : missile.target;
        missile.from = missile.from == slot ? -1 : missile.from;
    }
}

void Dismiss(int32_t slot) {
    Forget(slot);
    CharacterFightLooks::Free(s_fighters[slot].body);
    s_fighters[slot] = Fighter{};
    s_fighters[slot].entry = -1;
    s_fighters[slot].enemy = -1;
}

void Enlist(int32_t slot, const CHARACTER_INFO& info, bool own) {
    Dismiss(slot);
    Fighter& fighter = s_fighters[slot];
    fighter.used = true;
    fighter.own = own;
    fighter.info = info;
    fighter.jump = -1.0f;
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

const CHARACTER_INFO& Entry(int32_t index) {
    return CCharacterSelection::s_characterList[index].m_characterInfo;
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
    const int32_t count = Listed();
    const int32_t selected = std::clamp(CCharacterSelection::s_selectionIndex, 0, std::max(0, count - 1));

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

        const bool selected = fighter.own && fighter.entry == CCharacterSelection::s_selectionIndex;
        const int32_t rank = selected ? 0 : (fighter.own ? 10 : 100) + 2 * (slot % TEAM_MOST) + TeamOf(slot);

        if (rank < bestRank) {
            bestRank = rank;
            best = slot;
        }
    }

    return best;
}

void ComeIn(int32_t slot, bool first) {
    Fighter& fighter = s_fighters[slot];
    const int32_t team = TeamOf(slot);
    const int32_t number = slot % TEAM_MOST;
    // To begin with they stand in two rows in front of each other, later they come from their own side.
    const float side = first ? (number % 4 - 1.5f) * 3.2f + Random(-0.6f, 0.6f) : Random(-6.0f, 6.0f);
    const float back = first ? 13.0f + (FightsFromAfar(fighter) ? 5.0f : 0.0f) + Random(-0.8f, 0.8f) : Here().base + Random(-2.0f, 2.0f);
    const float x = std::cos(Here().sides[team]);
    const float y = std::sin(Here().sides[team]);
    fighter.at = CharacterFightGround::Reachable(C2Vector(s_middle.x + x * back - y * side, s_middle.y + y * back + x * side));
    fighter.z = CharacterFightGround::Height(fighter.at, s_middle.z);
    fighter.facing = Angle(fighter.at, C2Vector(s_middle.x, s_middle.y));
    fighter.place = PLACE_FIELD;
    fighter.clock = 0.0f;
    fighter.alpha = first ? 1.0f : 0.0f;
    fighter.health = HEALTH;
    fighter.enemy = -1;
    fighter.think = first ? Random(0.7f, 1.3f) : 0.0f;
    fighter.way.clear();
    fighter.running = false;
    fighter.jump = -1.0f;
    fighter.away = 0.0f;
    fighter.deed = DEED_NONE;
    fighter.rest = Random(0.0f, 0.6f);
    fighter.busy = 0.0f;
    fighter.animation = 0xFFFFFFFF;
    Play(fighter, ReadyAnimation(fighter.body.hold), 1.0f, true);
}

void BuildNext() {
    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        Fighter& fighter = s_fighters[slot];

        if (fighter.used && fighter.body.component && !fighter.body.complete) {
            if (CharacterFightLooks::Complete(fighter.body)) {
                fighter.place = PLACE_COMING;
            }

            return;
        }
    }

    const int32_t slot = NextToBuild();

    if (slot >= 0) {
        Fighter& fighter = s_fighters[slot];
        fighter.tried = true;
        CharacterFightLooks::Build(fighter.body, fighter.info, !fighter.own);
    }
}

// --- the fight ---

void Fall(int32_t slot) {
    Fighter& fighter = s_fighters[slot];
    Quit(fighter);
    CharacterFightScene::Hide(fighter.body.thing.model);
    s_tally.falls++;
    fighter.place = PLACE_DOWN;
    fighter.clock = 0.0f;
    fighter.running = false;
    fighter.jump = -1.0f;
    fighter.way.clear();
    Play(fighter, ANIM_DEATH, 1.0f, true);
    fighter.busy = LengthOf(fighter, ANIM_DEATH);

    for (Fighter& other : s_fighters) {
        if (other.enemy == slot) {
            other.enemy = -1;
            other.think = Random(0.1f, 0.5f);
        }
    }
}

void Hurt(int32_t slot, int32_t by, float power) {
    if (!Stands(slot)) {
        return;
    }

    // Whoever is being watched should have something to show for it.
    const float luck = slot == s_watched ? 0.65f : by >= 0 && by == s_watched ? 1.25f : 1.0f;
    Fighter& fighter = s_fighters[slot];
    fighter.health -= power * Random(0.8f, 1.2f) * luck;

    if (fighter.health <= 0.0f) {
        Fall(slot);
        return;
    }

    if (fighter.deed == DEED_CAPTURE) {
        Quit(fighter);
        fighter.think = 0.0f;
    }

    if (fighter.enemy < 0 && by >= 0) {
        fighter.enemy = by;
        fighter.think = 0.0f;
    }

    if (fighter.deed == DEED_NONE && !fighter.running && fighter.busy <= 0.0f && Random() < 0.5f) {
        Play(fighter, ANIM_COMBAT_WOUND, 1.0f, true);
        fighter.busy = std::min(0.6f, LengthOf(fighter, ANIM_COMBAT_WOUND));
    }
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

void Loose(int32_t from, int32_t target, float power, const CharacterFightScene::Spell& spell, bool ammunition) {
    const Fighter& fighter = s_fighters[from];
    Missile missile = {};
    missile.thing = spell.missile ? CharacterFightScene::Add(spell.missile) : CharacterFightScene::Thing{ammunition ? Ammunition(fighter) : nullptr, nullptr};
    missile.scale = spell.missile ? spell.missileScale : 1.0f;
    missile.speed = ammunition ? 38.0f : 24.0f;
    missile.at = Chest(fighter);
    missile.at.x += std::cos(fighter.facing) * 0.8f;
    missile.at.y += std::sin(fighter.facing) * 0.8f;
    missile.from = from;
    missile.target = target;
    missile.power = power;
    missile.impactKit = spell.impactKit;
    s_missiles.push_back(missile);
}

void Fly(float elapsed) {
    for (size_t i = s_missiles.size(); i-- > 0;) {
        Missile& missile = s_missiles[i];
        missile.age += elapsed;
        const bool lost = missile.target < 0 || !s_fighters[missile.target].used || missile.age > 4.0f;
        C3Vector way = lost ? C3Vector(0.0f, 0.0f, 0.0f) : Chest(s_fighters[missile.target]) - missile.at;
        const float length = std::sqrt(way.SquaredMag());
        const float step = missile.speed * elapsed;

        if (lost || length < step + 0.3f) {
            if (!lost && Stands(missile.target)) {
                CharacterFightScene::Show(s_fighters[missile.target].body.thing.model, missile.impactKit, 1.2f);
                Hurt(missile.target, missile.from, missile.power);
            }

            CharacterFightScene::Remove(missile.thing);
            s_missiles.erase(s_missiles.begin() + i);
            continue;
        }

        way = way * (1.0f / length);
        missile.at += way * step;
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

void Begin(Fighter& fighter, Deed deed, const Move& move, int32_t target) {
    fighter.deed = deed;
    fighter.move = move;
    fighter.deedClock = 0.0f;
    fighter.deedTarget = target;
    fighter.struck = false;
    fighter.running = false;
    fighter.way.clear();
    CM2Model* model = fighter.body.thing.model;

    if (deed == DEED_CAPTURE) {
        fighter.deedLength = CAPTURE;
        fighter.strikes = CAPTURE;
        Play(fighter, model->HasSequence(ANIM_USE_STANDING_LOOP) ? ANIM_USE_STANDING_LOOP : ANIM_KNEEL_LOOP, 1.0f, true);
        return;
    }

    const CharacterFightScene::Spell spell = CharacterFightScene::Find(move.spell);

    if (move.cast > 0.0f) {
        s_tally.spells++;
        fighter.deedLength = move.cast + 0.7f;
        fighter.strikes = move.cast;
        const uint32_t animation = CharacterFightScene::AnimationOf(spell.precastKit, ANIM_READY_SPELL_DIRECTED);
        Play(fighter, model->HasSequence(animation) ? animation : ANIM_READY_SPELL_DIRECTED, 1.0f, true);
        CharacterFightScene::Show(model, spell.precastKit, move.cast);
        return;
    }

    float power;
    float pause;
    Weapon(fighter.body.hold, power, pause);
    uint32_t animation = BlowAnimation(fighter);

    if (move.spell && !Shoots(fighter)) {
        animation = fighter.body.hold == HOLD_TWO || fighter.body.hold == HOLD_LONG ? ANIM_SPECIAL_2H : ANIM_SPECIAL_1H;
        CharacterFightScene::Show(model, spell.castKit, 1.0f);
    }

    const float length = std::clamp(LengthOf(fighter, animation), 0.5f, 1.5f);
    fighter.move.power = move.power > 0.0f ? move.power : power;
    fighter.deedLength = length;
    fighter.strikes = length * (Shoots(fighter) ? 0.3f : 0.45f);
    fighter.rest = std::max(length, pause * Random(0.9f, 1.1f));
    fighter.blows++;
    s_tally.blows++;
    Play(fighter, animation, 1.0f, true);
}

void Strike(int32_t slot) {
    Fighter& fighter = s_fighters[slot];

    if (fighter.deed == DEED_CAPTURE) {
        s_owner = TeamOf(slot);
        s_tally.captures++;
        ShowBanner();
        return;
    }

    const CharacterFightScene::Spell spell = CharacterFightScene::Find(fighter.move.spell);
    const int32_t target = fighter.deedTarget;

    if (fighter.move.cast > 0.0f) {
        const uint32_t animation = CharacterFightScene::AnimationOf(spell.castKit, ANIM_SPELL_CAST_DIRECTED);
        Play(fighter, fighter.body.thing.model->HasSequence(animation) ? animation : ANIM_SPELL_CAST_DIRECTED, 1.0f, true);
        CharacterFightScene::Show(fighter.body.thing.model, spell.castKit, 1.0f);
        fighter.rest = Random(0.1f, 0.5f) + 0.7f;
    }

    if (!Stands(target)) {
        return;
    }

    Fighter& other = s_fighters[target];

    if (TeamOf(target) == TeamOf(slot)) {
        s_tally.heals++;
        other.health = std::min(HEALTH, other.health + fighter.move.power);
        CharacterFightScene::Show(other.body.thing.model, spell.impactKit, 1.5f);
    } else if (spell.missile || Shoots(fighter)) {
        Loose(slot, target, fighter.move.power, spell, Shoots(fighter));
    } else if (fighter.move.cast > 0.0f || Distance(fighter.at, other.at) < Reach(fighter, other) + 1.5f) {
        if (fighter.move.spell) {
            CharacterFightScene::Show(other.body.thing.model, spell.impactKit, 1.2f);
        }

        Hurt(target, slot, fighter.move.power);
    }
}

int32_t ChooseEnemy(int32_t slot) {
    const Fighter& fighter = s_fighters[slot];
    int32_t best = -1;
    float bestScore = 1.0e9f;

    for (int32_t i = 0; i < FIGHTERS; i++) {
        if (TeamOf(i) == TeamOf(slot) || !Stands(i)) {
            continue;
        }

        const Fighter& other = s_fighters[i];
        const float distance = Distance(fighter.at, other.at);
        int32_t busy = 0;

        for (int32_t k = 0; k < FIGHTERS; k++) {
            busy += k != slot && TeamOf(k) == TeamOf(slot) && Stands(k) && s_fighters[k].enemy == i;
        }

        float score = distance + 3.0f * busy + Random(0.0f, 3.0f);
        score -= other.deed == DEED_CAPTURE ? 15.0f : 0.0f;
        score -= other.enemy == slot ? 4.0f : 0.0f;
        score -= i == fighter.enemy ? 3.0f : 0.0f;

        if (distance < SIGHT && score < bestScore) {
            bestScore = score;
            best = i;
        }
    }

    return best;
}

int32_t MostHurtFriend(int32_t slot) {
    int32_t best = -1;
    float least = HEALTH * 0.55f;

    for (int32_t i = TeamOf(slot) * TEAM_MOST; i < (TeamOf(slot) + 1) * TEAM_MOST; i++) {
        if (Stands(i) && s_fighters[i].health < least && Distance(s_fighters[i].at, s_fighters[slot].at) < 28.0f) {
            least = s_fighters[i].health;
            best = i;
        }
    }

    return best;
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

        if (TeamOf(i) != TeamOf(slot) ? other < 9.0f : other < distance || s_fighters[i].deed == DEED_CAPTURE) {
            return false;
        }
    }

    return true;
}

void GoTo(Fighter& fighter, const C2Vector& to) {
    CharacterFightGround::Way(fighter.at, CharacterFightGround::Reachable(to), fighter.way);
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

void Think(int32_t slot) {
    Fighter& fighter = s_fighters[slot];
    fighter.think = Random(0.3f, 0.55f);
    const Craft& craft = CraftOf(fighter.info.m_classID);

    if (craft.heal.power > 0.0f && fighter.rest <= 0.0f) {
        const int32_t hurt = MostHurtFriend(slot);

        // A paladin has a sword as well.
        if (hurt >= 0 && Random() < (craft.fromAfar ? 0.8f : 0.12f)) {
            Begin(fighter, DEED_CAST, craft.heal, hurt);
            return;
        }
    }

    if (ShouldCapture(slot)) {
        if (FromFlag(fighter) > CAPTURE_REACH) {
            const float angle = Angle(C2Vector(s_middle.x, s_middle.y), fighter.at);
            GoTo(fighter, C2Vector(s_middle.x + std::cos(angle) * 2.6f, s_middle.y + std::sin(angle) * 2.6f));
        } else {
            Begin(fighter, DEED_CAPTURE, Move{}, -1);
        }
        return;
    }

    fighter.enemy = ChooseEnemy(slot);

    if (fighter.enemy < 0) {
        if (Distance(fighter.at, Post(slot)) > 2.0f) {
            GoTo(fighter, Post(slot));
        } else {
            Halt(fighter);
        }
        return;
    }

    const Fighter& enemy = s_fighters[fighter.enemy];
    const float distance = Distance(fighter.at, enemy.at);
    const bool close = distance < Reach(fighter, enemy);
    const bool afar = FightsFromAfar(fighter) && !(fighter.info.m_classID == 7 && distance < 5.0f);

    if (!afar) {
        if (close) {
            Halt(fighter);
        } else {
            // Not to where the other is but to its near side, or they would run into each other.
            const float angle = Angle(enemy.at, fighter.at);
            const float stop = Reach(fighter, enemy) - 0.5f;
            GoTo(fighter, C2Vector(enemy.at.x + std::cos(angle) * stop, enemy.at.y + std::sin(angle) * stop));
            fighter.think = std::min(fighter.think, std::max(0.12f, distance * 0.03f));
        }
        return;
    }

    if (fighter.away > 0.0f) {
        return;
    }

    if (distance < 4.0f && !Shoots(fighter) && Random() < 0.15f) {
        // Off to somewhere the other has to run to first.
        const float angle = Angle(enemy.at, fighter.at) + Random(-0.7f, 0.7f);
        const C2Vector to(fighter.at.x + std::cos(angle) * 13.0f, fighter.at.y + std::sin(angle) * 13.0f);
        GoTo(fighter, to);
        fighter.away = 1.8f;
        return;
    }

    const bool sees = distance < 25.0f && CharacterFightMap::Reach(Chest(fighter), Chest(enemy), WALLS) > 0.97f;

    if (sees) {
        Halt(fighter);
    } else {
        GoTo(fighter, enemy.at);
    }
}

void Attack(int32_t slot) {
    Fighter& fighter = s_fighters[slot];

    if (fighter.rest > 0.0f || fighter.running || !Stands(fighter.enemy)) {
        return;
    }

    const Fighter& enemy = s_fighters[fighter.enemy];
    const Craft& craft = CraftOf(fighter.info.m_classID);
    const float distance = Distance(fighter.at, enemy.at);
    const bool turned = std::fabs(Wrapped(Angle(fighter.at, enemy.at) - fighter.facing)) < 0.6f;

    if (!turned) {
        return;
    }

    if (FightsFromAfar(fighter) && !(fighter.info.m_classID == 7 && distance < 5.0f)) {
        const Move& move = craft.moves[Random() < 0.35f];
        Begin(fighter, move.cast > 0.0f ? DEED_CAST : DEED_BLOW, move, fighter.enemy);
    } else if (distance < Reach(fighter, enemy) + 0.3f) {
        const bool special = !craft.fromAfar && craft.moves[1].spell && fighter.blows % 4 == 3;
        Begin(fighter, DEED_BLOW, special ? craft.moves[1] : Move{}, fighter.enemy);
    }
}

void RunOn(Fighter& fighter, float elapsed) {
    float left = RUN * elapsed;

    while (fighter.running && left > 0.0f) {
        const C2Vector to = fighter.way.front();
        const float distance = Distance(fighter.at, to);

        if (distance > left) {
            const float part = left / distance;
            const float facing = Angle(fighter.at, to);
            fighter.at = C2Vector(fighter.at.x + (to.x - fighter.at.x) * part, fighter.at.y + (to.y - fighter.at.y) * part);
            fighter.facing += Towards(0.0f, Wrapped(facing - fighter.facing), elapsed * 12.0f);
            left = 0.0f;
        } else {
            fighter.at = to;
            left -= distance;
            fighter.way.erase(fighter.way.begin());
            fighter.running = !fighter.way.empty();
        }
    }

    // Players do jump all the time.
    if (fighter.running && fighter.jump < 0.0f && fighter.way.size() == 1 && Distance(fighter.at, fighter.way.front()) > 8.0f && Random() < 0.12f * elapsed) {
        fighter.jump = 0.0f;
        Play(fighter, ANIM_JUMP_START, 1.0f, true);
    }
}

void Live(int32_t slot, float elapsed) {
    Fighter& fighter = s_fighters[slot];
    fighter.alpha = Towards(fighter.alpha, 1.0f, elapsed / FADE);
    fighter.rest = std::max(0.0f, fighter.rest - elapsed);
    fighter.busy = std::max(0.0f, fighter.busy - elapsed);
    fighter.think -= elapsed;
    fighter.away -= elapsed;

    if (fighter.deed != DEED_NONE) {
        fighter.deedClock += elapsed;

        if (!fighter.struck && fighter.deedClock >= fighter.strikes) {
            fighter.struck = true;
            Strike(slot);
        }

        // Nobody finishes a spell for somebody who has fallen.
        const bool vain = fighter.deed == DEED_CAST && !fighter.struck && !Stands(fighter.deedTarget);

        if (vain || fighter.deedClock >= fighter.deedLength) {
            Quit(fighter);
        }
    } else {
        if (fighter.think <= 0.0f) {
            Think(slot);
        }

        if (fighter.deed == DEED_NONE) {
            Attack(slot);
        }
    }

    if (fighter.running) {
        RunOn(fighter, elapsed);
    }

    if (fighter.jump >= 0.0f) {
        fighter.jump += elapsed;

        if (fighter.jump * GRAVITY >= 2.0f * JUMP_SPEED) {
            fighter.jump = -1.0f;
        } else if (fighter.jump > 0.45f && fighter.deed == DEED_NONE) {
            Play(fighter, ANIM_JUMP, 1.0f, false);
        }
    }

    if (!fighter.running) {
        const int32_t towards = fighter.deed == DEED_CAST || fighter.deed == DEED_BLOW ? fighter.deedTarget : fighter.enemy;
        float wanted = fighter.facing;

        if (fighter.deed == DEED_CAPTURE) {
            wanted = Angle(fighter.at, C2Vector(s_middle.x, s_middle.y));
        } else if (Stands(towards) && towards != slot) {
            wanted = Angle(fighter.at, s_fighters[towards].at);
        } else if (towards < 0) {
            // On guard: away from the flag.
            wanted = Angle(C2Vector(s_middle.x, s_middle.y), fighter.at);
        }

        fighter.facing += Towards(0.0f, Wrapped(wanted - fighter.facing), elapsed * 9.0f);
    }

    if (fighter.jump < 0.0f && fighter.deed == DEED_NONE) {
        if (fighter.running) {
            fighter.busy = 0.0f;
            PlayRun(fighter);
        } else if (fighter.busy <= 0.0f) {
            Play(fighter, ReadyAnimation(fighter.body.hold), 1.0f, false);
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
            one.at = CharacterFightGround::Walkable(back) ? back : one.at;
            other.at = CharacterFightGround::Walkable(forth) ? forth : other.at;
        }
    }
}

void PutThere(Fighter& fighter) {
    const float before = fighter.z;
    fighter.z = CharacterFightGround::Height(fighter.at, before);
    float up = 0.0f;

    if (fighter.jump >= 0.0f) {
        up = std::max(0.0f, JUMP_SPEED * fighter.jump - 0.5f * GRAVITY * fighter.jump * fighter.jump);
    }

    CM2Model* model = fighter.body.thing.model;
    model->SetWorldTransform(C3Vector(fighter.at.x, fighter.at.y, fighter.z + up), fighter.facing, fighter.body.scale);
    model->m_fadeAlpha = fighter.alpha;
    CharacterFightScene::Move(fighter.body.thing, C44Matrix(model->m_worldTransform), CharacterFightScene::KIND_FIGHTER);
}

void Step(float elapsed) {
    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        Fighter& fighter = s_fighters[slot];

        if (!fighter.used) {
            continue;
        }

        fighter.clock += elapsed;

        switch (fighter.place) {
            case PLACE_COMING:
                ComeIn(slot, false);
                break;
            case PLACE_FIELD:
                Live(slot, elapsed);
                break;
            case PLACE_DOWN:
                Lie(slot, elapsed);
                break;
            default:
                break;
        }
    }

    MakeRoom(elapsed);

    for (Fighter& fighter : s_fighters) {
        if (fighter.used && (fighter.place == PLACE_FIELD || fighter.place == PLACE_DOWN)) {
            PutThere(fighter);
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

bool InPicture(int32_t slot) {
    return slot >= 0 && s_fighters[slot].used && (s_fighters[slot].place == PLACE_FIELD || s_fighters[slot].place == PLACE_DOWN);
}

// Behind the selected character and above it, looking at what it is up to. It stays with it whatever happens, and
// flies over to another one when that is selected.
void Follow(float elapsed) {
    const int32_t selected = FindSlot(CCharacterSelection::s_selectionIndex);
    const int32_t before = s_watched;

    // Until a newly selected one is dressed, the one before it stays in the picture, or anybody if it took that place.
    if (InPicture(selected)) {
        s_watched = selected;
    } else if (!InPicture(s_watched)) {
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

    if (Stands(fighter.enemy)) {
        yaw = Angle(fighter.at, s_fighters[fighter.enemy].at);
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

    CharacterFightMap::Look(eye, eye + forward, FOV);
}

// --- coming and going ---

int32_t Watch(const void* data, void* param) {
    // The other screens get their computer back: the one for a new character as much as the login.
    if (SStrCmpI(CGlueMgr::m_currentScreen, "charselect", STORM_MAX_STR)) {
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

void Start() {
    s_seed = OsGetAsyncTimeMs();
    s_attempt = 0;
    s_middle = Here().middle;
    s_running = CharacterFightMap::Start(Here().map, C3Vector(s_middle.x, s_middle.y, s_middle.z + 4.0f));
    s_broken = !s_running;

    if (!s_running) {
        return;
    }

    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        Dismiss(slot);
    }

    s_grounded = false;
    s_looking = false;
    s_begun = false;
    s_synced = false;
    s_waited = 0.0f;
    s_cover = 1.0f;
    s_watched = -1;
    s_zoom = 1.0f;
    s_owner = -1;
    s_tally = Tally{};
    EventRegisterEx(EVENT_ID_IDLE, &Watch, nullptr, 0.0f);
}

// A field of the wanted kind that this client has, and another one than last time if there is one. -1 if there is none.
int32_t ChooseField() {
    int32_t wanted = s_fieldOption ? s_fieldOption->m_intValue : 0;

    if (wanted >= 10 && wanted < 10 + FIELD_COUNT) {
        return CharacterFightMap::Possible(FIELDS[wanted - 10].map) ? wanted - 10 : -1;
    }

    s_seed ^= OsGetAsyncTimeMs();
    std::vector<int32_t> fields[KIND_COUNT];
    std::vector<int32_t> kinds;

    // The arenas wait until their gates, elevators and pillars are there: the server places those, and the map's own files
    // know nothing of them. Whoever chose the arenas gets one of the battlegrounds.
    if (wanted == KIND_ARENA) {
        wanted = 0;
    }

    for (int32_t i = 0; i < FIELD_COUNT; i++) {
        if (i != s_field && FIELDS[i].kind != KIND_ARENA && CharacterFightMap::Possible(FIELDS[i].map)) {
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
        if (!fighter.used || !fighter.own || fighter.entry < 0 || fighter.place != PLACE_FIELD || !s_begun) {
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

}

void CharacterFight::Register() {
    FrameScript_RegisterFunction("CharacterFight", &Script_CharacterFight);

    if (!s_fieldOption) {
        s_fieldOption = CVar::Register("characterFight", "Claude FIGHT: where the characters fight: 0 = random, 1 = Arathi Basin, 2 = Warsong Gulch, 3 = an arena", 1, "0", nullptr, 0, false, nullptr, false);
    }

    s_broken = false;
}

void CharacterFight::Unregister() {
    FrameScript_UnregisterFunction("CharacterFight");
}

bool CharacterFight::Choose(bool wanted) {
    s_chosen = false;
    s_cover = 1.0f;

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

const char* CharacterFight::Report() {
    static char text[512];
    int32_t tabards = 0;
    int32_t unpainted = 0;

    for (const Fighter& fighter : s_fighters) {
        tabards += fighter.used && fighter.body.tabard;
        unpainted += fighter.used && fighter.body.complete && fighter.body.component && fighter.body.component->m_dirtySections;
    }

    float x = -1.0f;
    float y = -1.0f;
    const bool named = s_watched >= 0 && InPicture(s_watched) && NamePlace(s_fighters[s_watched], x, y);
    SStrPrintf(text, sizeof(text), "%.0f s, %d stand, %d in the list, falls %d, captures %d, blows %d, spells %d, heals %d, flag %d, camera on %d (%d in the list) zoom %.2f, "
        "tabards waiting %d, unpainted %d, left over %d, name %d at %.2f %.2f, at %s (%d) attempt %d, middle %.1f %.1f %.1f, ground %d",
        s_tally.time, Standing(), CountOf(0, true) + CountOf(1, true), s_tally.falls, s_tally.captures, s_tally.blows, s_tally.spells, s_tally.heals,
        s_owner, s_watched, s_watched >= 0 ? s_fighters[s_watched].entry + 1 : 0, s_zoom,
        tabards, unpainted, CWorldScene::camTargetEntity != nullptr, named, x, y,
        s_field >= 0 ? Here().name : "nowhere", s_field, s_attempt, s_middle.x, s_middle.y, s_middle.z, CharacterFightGround::Size());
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

    for (int32_t slot = 0; slot < FIGHTERS; slot++) {
        Dismiss(slot);
    }

    CharacterFightScene::Remove(s_banner);
    CharacterFightMap::Stop();
    s_running = false;
    s_begun = false;
}

bool CharacterFight::Idle() {
    const uint32_t now = OsGetAsyncTimeMs();
    const float elapsed = std::min(0.1f, (now - s_last) * 0.001f);
    s_last = now;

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

    // While the map is being read a few have to do, or its files would wait behind theirs.
    if (s_grounded || Dressed() < START_FIGHTERS) {
        BuildNext();
    }

    if (!s_grounded) {
        // Behind the black picture the camera looks round once, so that nothing is still missing when it turns later.
        s_waited += elapsed;
        const float angle = s_waited / LOOK_ROUND * 6.2831853f;
        CharacterFightMap::Look(C3Vector(s_middle.x + std::cos(angle) * 10.0f, s_middle.y + std::sin(angle) * 10.0f, s_middle.z + 5.0f), C3Vector(s_middle.x, s_middle.y, s_middle.z + 2.0f), FOV);

        if (CharacterFightMap::TooLong()) {
            return GiveUp();
        }

        if (!CharacterFightMap::Ready() || s_waited < LOOK_ROUND) {
            return true;
        }

        if (!s_looking) {
            if (!LookForGround()) {
                return GiveUp();
            }

            s_looking = true;
        }

        if (!CharacterFightGround::Look(LOOK_BUDGET)) {
            return true;
        }

        if (!CharacterFightGround::Enough()) {
            s_looking = false;
            return true;
        }

        s_grounded = true;
        s_waited = 0.0f;

        ShowBanner();
    }

    if (!s_begun) {
        s_waited += elapsed;
        const int32_t selected = FindSlot(CCharacterSelection::s_selectionIndex);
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

        s_begun = true;
    }

    s_tally.time += elapsed;
    Step(elapsed);
    Follow(elapsed);
    s_cover = Towards(s_cover, 0.0f, elapsed / 0.8f);
    return true;
}
