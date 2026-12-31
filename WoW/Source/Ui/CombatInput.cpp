#include "WoW/Source/Ui/CombatInput.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Storm/H/storm.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/CreatureTypeRec.h"
#include "WoW/Source/Magic/MagicClient/Spell_C.h"
#include "WoW/Source/Object/ObjectClient/GameObject_C.h"
#include "WoW/Source/Object/ObjectClient/UnitMountFlip.h"
#include "WoW/Source/Ui/MatchEnd.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Cursor.h"
#include "WoW/Source/UIUtil/GamePad.h"
#include "WoW/Source/UIUtil/Tooltip.h"
#include "WoW/Source/Ui/GameUI.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/Ui/SpellBookFrame.h"
#include "WoW/Source/Ui/Types.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/World.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace CombatInput {
namespace {
// Enum.SoftTargetEnableFlags in Forever: 1 = gamepad, 2 = keyboard and mouse.
constexpr int32_t kKbm = 2;
constexpr uint32_t kScanMs = 100;
// The client's tab targeting area (TargetUpdateProc): 41 yards inside 30 degrees either side of
// the facing, 10 yards anywhere else.
constexpr float kTabConeCos = 0.8660254f;
constexpr float kTabFrontSq = 1681.0f;
constexpr float kTabNearSq = 100.0f;
// SoftTarget*Arc 1, "must be in front yaw arc": the 70 degrees the gamepad port already uses.
constexpr float kFrontArcCos = 0.34202f;

CVar* interactVar;
CVar* interactArcVar;
CVar* interactRangeVar;
CVar* interactRangeHardVar;
CVar* interactOnlyInRangeVar;
CVar* enemyVar;
CVar* enemyArcVar;
CVar* enemyRangeVar;
CVar* forceVar;
CVar* matchLockedVar;
CVar* withLockedVar;
CVar* nameplateEnemyVar;
CVar* autoLockVar;
CVar* leftClickVar;

Interact softInteract;      // the gamepad's while a pad is in use, else the keyboard's
WOWGUID softEnemy;
bool targetLoose;           // the target was set by soft targeting and nothing has locked it
bool looseFromSoft;         // ... and soft targeting may take it away again
bool lockedAlive;           // the locked enemy target was alive at the last scan
bool settingSoft;
uint32_t lastScan;
#ifdef MADOS_DEV_CLIENT_AUTOMATION
WOWGUID qaHover;
#endif

CVar* Setting(const char* name, const char* value, const char* help) {
    return CVar::Register(name, help, 0x10, value, nullptr, CATEGORY_GAME, false, nullptr, false);
}

// SoftTarget*Arc: 0 = "directly in front" (the client's own in-front cone, Tab's), 1 = the front
// arc, 2 = anywhere in the tab targeting area.
bool InArc(int32_t arc, float facing, float distanceSq, float frontArcCos = kFrontArcCos) {
    if (arc >= 2) {
        return distanceSq <= (facing >= kTabConeCos ? kTabFrontSq : kTabNearSq);
    }
    return facing >= (arc == 1 ? frontArcCos : kTabConeCos);
}

bool IsNpc(CGPlayer_C* player, CGUnit_C* unit) {
    return player->CanInteractNow(unit) && unit->m_unit->m_unitNpcFlags;
}

// The cursor the client's own hover rules (CGWorldFrame::CursorTrackUnit) would show.
int32_t UnitMode(CGPlayer_C* player, CGUnit_C* unit, float distanceSq, bool& unable, char* file, uint32_t size) {
    const float reach = unit->m_unit->m_unitFieldCombatreach + 4.0f;
    unable = reach * reach < distanceSq;
    if (IsNpc(player, unit)) {
        // the usable form of the cursor; the prompt shows "too far" itself
        if (const int32_t mode = unit->GetCursorOverride(0)) {
            if (mode == 53) {
                unit->GetCursorFile(0, file, size);
            }
            return mode;
        }
        const uint32_t flags = unit->m_unit->m_unitNpcFlags;
        if (flags & 0x1000) return 18;                      // repair
        if (flags & 0x10000) return 22;                     // innkeeper
        if (flags & 0x2000) return 9;                       // flight master
        if (flags & 0x10) return 10;                        // trainer
        if (flags & 0xC000) return 6;                       // spirit healer / guide
        if (flags & 0x820000) return 3;                     // banker, auctioneer
        if (flags & 0x1C0000) return 6;                     // tabard, battlemaster, petition
        if (flags & 0x200000) return 3;                     // stable
        if (flags & 0x400000) return 6;
        if (flags & 0x80) return 8;                         // vendor
        if (flags & 0x1) return 6;                          // gossip
        if (flags & 0x1000000) return 5;                    // spell click
        if (unit->CanBeSpellClickedByLocalPlayer(player)) return 26;
        return 0;
    }
    if (unit->CanBeLooted(FrameTime::s_curTimeMs)) {
        unable = false;
        if (player->CanLoot(unit) || player->m_lootTarget == unit->m_obj->m_guid) {
            return CGGameUI::IsAutoLooting() ? 16 : 8;
        }
        return 0;
    }
    if ((unit->m_unit->m_unitFieldFlags & 0x4000000) && !(unit->m_obj->m_type & TYPEMASK_PLAYER)
        && CGSpellBook::GetSkinningSpell(unit)) {
        unable = 25.0f < distanceSq;
        switch (unit->GetSkinningType()) {
            case 0: return 12;
            case 1: return 13;
            case 2:
            case 3: return 11;
            default: return 0;
        }
    }
    return 0;
}

struct Facing {
    C3Vector origin;
    float x, y;

    explicit Facing(CGUnit_C* unit) : origin(unit->GetPosition()) {
        const float facing = unit->GetFacing();
        x = std::cos(facing);
        y = std::sin(facing);
    }

    // The squared distance to a point and the cosine of its angle off the facing.
    float To(const C3Vector& position, float& cosine) const {
        const float dx = position.x - origin.x;
        const float dy = position.y - origin.y;
        const float dz = position.z - origin.z;
        const float flat = std::sqrt(dx * dx + dy * dy);
        cosine = flat > 0.5f ? (dx * x + dy * y) / flat : 1.0f;
        return dx * dx + dy * dy + dz * dz;
    }
};

struct InteractScan {
    CGPlayer_C* player;
    const InteractSearch* search;
    Facing facing;
    float bestScore;
    Interact* result;
};

int32_t CollectInteract(WOWGUID guid, void* param) {
    auto& scan = *static_cast<InteractScan*>(param);
    if (guid == scan.player->m_obj->m_guid) {
        return 1;
    }
    CGObject_C* object = ClntObjMgrObjectPtr(guid, TYPEMASK_OBJECT, __FILE__, __LINE__);
    if (!object || !(object->m_obj->m_type & (TYPEMASK_UNIT | TYPEMASK_GAMEOBJECT)) || !object->CanHighlight()) {
        return 1;
    }
    float facing;
    const float distanceSq = scan.facing.To(object->GetPosition(), facing);
    const InteractSearch& search = *scan.search;
    const bool beyond = distanceSq > search.range * search.range;
    if ((beyond && search.rangeIsHard) || !InArc(search.arc, facing, distanceSq, search.arcCos)) {
        return 1;
    }

    bool unable = false;
    char file[260] = {};
    int32_t mode = 0;
    if (object->m_obj->m_type & TYPEMASK_UNIT) {
        mode = UnitMode(scan.player, static_cast<CGUnit_C*>(object), distanceSq, unable, file, sizeof(file));
    } else {
        auto* gameObject = static_cast<CGGameObject_C*>(object);
        mode = gameObject->CanChangeCursor();
        if (mode == 53) {
            gameObject->GetCursorFile(file, sizeof(file));
        }
        // 3.3.5 objects use from about 5 yards (the cursor's own "unable" art is for units)
        unable = distanceSq > 25.0f;
    }
    if (!mode || (mode >= 27 && mode < 53)) {
        return 1;
    }
    // beyond the range only what can be used right now counts
    if ((beyond || search.onlyInRange) && unable) {
        return 1;
    }
    // nearest wins, with what is straight ahead counted closer
    const float score = std::sqrt(distanceSq) * (2.0f - facing);
    if (score < scan.bestScore) {
        scan.bestScore = score;
        scan.result->guid = guid;
        scan.result->mode = mode;
        scan.result->unable = unable;
        std::memcpy(scan.result->file, file, sizeof(file));
    }
    return 1;
}

struct EnemyScan {
    CGPlayer_C* player;
    Facing facing;
    float rangeSq;
    int32_t arc;
    float bestScore;
    WOWGUID best;
};

int32_t CollectEnemy(WOWGUID guid, void* param) {
    auto& scan = *static_cast<EnemyScan*>(param);
    CGUnit_C* unit = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__));
    if (!unit || unit == scan.player || !UnitMatchesTargetType(scan.player, unit, 1)) {
        return 1;
    }
    float facing;
    const float distanceSq = scan.facing.To(unit->GetPosition(), facing);
    // "limited to tab targeting range": never further than Tab reaches in that direction
    if (distanceSq > scan.rangeSq || !InArc(2, facing, distanceSq) || !InArc(scan.arc, facing, distanceSq)) {
        return 1;
    }
    CreatureTypeRec* creatureType = g_creatureTypeDB.GetRecord(unit->GetCreatureType());
    if ((creatureType && (creatureType->m_flags & 1)) || !World::QueryObjectVisible(unit->m_worldObject)
        || ((unit->m_obj->m_type & TYPEMASK_PLAYER) && static_cast<CGPlayer_C*>(unit)->IsCommentatorUberOrInArena())) {
        return 1;
    }
    float score = std::sqrt(distanceSq) * (2.0f - facing);
    if (facing < kTabConeCos) {
        // as Tab does: what is in front comes before what is merely close
        score += 1000.0f;
    }
    if (guid == CGGameUI::m_lockedTarget) {
        // the loose target holds on a little, or two mobs side by side trade it every scan
        score *= 0.8f;
    }
    if (score < scan.bestScore) {
        scan.bestScore = score;
        scan.best = guid;
    }
    return 1;
}

void GuidText(WOWGUID guid, char* text, size_t size) {
    std::snprintf(text, size, "0x%016llX", static_cast<unsigned long long>(guid.m_guid));
}

void SignalChange(uint32_t event, WOWGUID from, WOWGUID to) {
    char before[24];
    char after[24];
    GuidText(from, before, sizeof(before));
    GuidText(to, after, sizeof(after));
    FrameScript_SignalEvent(event, "%s%s", from ? before : nullptr, to ? after : nullptr);
}

void SetInteract(const Interact& found) {
    const WOWGUID before = softInteract.guid;
    softInteract = found;
    if (!softInteract.mode) {
        softInteract.guid = WOWGUID();
    }
    if (before != softInteract.guid) {
        SignalChange(SCRIPT_EVENT_PLAYER_SOFT_INTERACT_CHANGED, before, softInteract.guid);
    }
}

void SetEnemy(WOWGUID guid) {
    if (softEnemy == guid) {
        return;
    }
    const WOWGUID before = softEnemy;
    softEnemy = guid;
    SignalChange(SCRIPT_EVENT_PLAYER_SOFT_ENEMY_CHANGED, before, guid);
}

WOWGUID FindEnemy(CGPlayer_C* player) {
    float range = enemyRangeVar->m_floatValue;
    if (!(range > 0.0f)) {
        return WOWGUID();
    }
    EnemyScan scan{player, Facing(player), range * range, enemyArcVar->m_intValue, 1.0e9f, WOWGUID()};
    ClntObjMgrEnumVisibleObjects(CollectEnemy, &scan);
    return scan.best;
}

void UpdateEnemy(CGPlayer_C* player, bool active) {
    const WOWGUID locked = CGGameUI::m_lockedTarget;
    if (!locked) {
        targetLoose = false;
    }
    if (!active) {
        // switched off (or dead, or in a vehicle): what is targeted stays, as an ordinary target
        targetLoose = false;
        SetEnemy(WOWGUID());
        return;
    }

    CGUnit_C* target = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(locked, TYPEMASK_UNIT, __FILE__, __LINE__));
    const bool hostile = target && player->CanAttack(target);
    const bool alive = target && !target->IsDeadOrGhost();
    if (locked && !targetLoose) {
        if (hostile && !alive && lockedAlive) {
            // the locked enemy died: the next one in front may take its place, the corpse stays
            // targeted until then
            targetLoose = true;
            looseFromSoft = false;
        }
        lockedAlive = hostile && alive;
    }

    if (locked && !targetLoose) {
        if (hostile && alive && matchLockedVar->m_intValue) {
            SetEnemy(locked);
        } else {
            SetEnemy(withLockedVar->m_intValue ? FindEnemy(player) : WOWGUID());
        }
        return;
    }

    const WOWGUID best = FindEnemy(player);
    SetEnemy(best);
    if (forceVar->m_intValue != 1 || Spell_C_IsTargeting() || lua_tainted) {
        return;
    }
    if (best) {
        if (best != locked) {
            settingSoft = true;
            CGGameUI::Target(best);
            settingSoft = false;
        }
    } else if (locked && looseFromSoft) {
        settingSoft = true;
        CGGameUI::Target(WOWGUID());
        settingSoft = false;
    }
}

bool ScreenPosition(CGObject_C* object, float& x, float& y) {
    CGWorldFrame* worldFrame = CGWorldFrame::s_currentWorldFrame;
    if (!worldFrame) {
        return false;
    }
    C3Vector position = object->GetNamePosition();
    position.z += 0.5f;
    C3Vector screen;
    const float width = worldFrame->m_rect.maxX - worldFrame->m_rect.minX;
    const float height = worldFrame->m_rect.maxY - worldFrame->m_rect.minY;
    if (!worldFrame->GetScreenCoordinates(position, &screen, nullptr) || width <= 0.0f || height <= 0.0f) {
        return false;
    }
    x = screen.x / width;
    y = screen.y / height;
    return true;
}

bool IsEnemyKind(lua_State* L) {
    const char* kind = lua_tolstring(L, 1, nullptr);
    return kind && !SStrCmpI(kind, "enemy", STORM_MAX_STR);
}

// CenturionSoftTarget_GetInfo("interact" | "enemy") -> nil | cursor, x, y, unable, isGameObject, lowPriority
// For the icon Forever shows over a soft target: cursor is a cursor file name
// (Interface\Cursor\<name>) or a full texture path, x and y are fractions of the world frame
// from its bottom left. lowPriority: something else already marks it (a quest mark, loot
// sparkles), which SoftTargetLowPriorityIcons is about. The gamepad draws its own prompt, so
// "interact" is nil while a pad is in use.
int32_t Script_GetInfo(lua_State* L) {
    const bool enemy = IsEnemyKind(L);
    const WOWGUID guid = enemy ? softEnemy : softInteract.guid;
    CGObject_C* object = guid && (enemy || !GamePad::Active()) ? ClntObjMgrObjectPtr(guid, TYPEMASK_OBJECT, __FILE__, __LINE__) : nullptr;
    float x, y;
    if (!object || !ScreenPosition(object, x, y)) {
        lua_pushnil(L);
        return 1;
    }
    const char* cursor = enemy ? CursorGetModeName(4) : softInteract.mode == 53 ? softInteract.file : CursorGetModeName(softInteract.mode);
    if (!cursor || !*cursor) {
        lua_pushnil(L);
        return 1;
    }
    const bool isUnit = (object->m_obj->m_type & TYPEMASK_UNIT) != 0;
    lua_pushstring(L, cursor);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    lua_pushboolean(L, !enemy && softInteract.unable);
    lua_pushboolean(L, !isUnit);
    // a quest mark overhead, or the sparkles of a corpse with loot
    lua_pushboolean(L, !enemy && isUnit && (object->m_questStatus
        || static_cast<CGUnit_C*>(object)->CanBeLooted(FrameTime::s_curTimeMs)));
    return 6;
}

// CenturionSoftTarget_SetTooltip("interact" | "enemy") -> shown
// SoftTargetTooltip*: the game tooltip for the soft target, at its default place.
int32_t Script_SetTooltip(lua_State* L) {
    const WOWGUID guid = IsEnemyKind(L) ? softEnemy : softInteract.guid;
    CGObject_C* object = guid ? ClntObjMgrObjectPtr(guid, TYPEMASK_OBJECT, __FILE__, __LINE__) : nullptr;
    if (!object || !CGGameUI::m_gameTooltip) {
        lua_pushboolean(L, 0);
        return 1;
    }
    CGGameUI::m_gameTooltip->SetDefaultAnchor();
    if (object->m_obj->m_type & TYPEMASK_UNIT) {
        WOWGUID none = { 0 };
        CGGameUI::m_gameTooltip->SetUnit(guid, 1, none, 0);
    } else {
        CGGameUI::m_gameTooltip->SetObject(guid);
    }
    lua_pushboolean(L, 1);
    return 1;
}

// IsTargetLoose() -> whether soft targeting set the target and nothing has locked it yet.
int32_t Script_IsTargetLoose(lua_State* L) {
    lua_pushboolean(L, targetLoose && CGGameUI::m_lockedTarget);
    return 1;
}

// UnitIsGameObject(unit) -> whether the token (softinteract, anyinteract, mouseover) is an object.
int32_t Script_UnitIsGameObject(lua_State* L) {
    const char* token = lua_tolstring(L, 1, nullptr);
    WOWGUID guid{};
    if (token && !SStrCmpI(token, "mouseover", STORM_MAX_STR)) {
        guid = CGGameUI::m_currentObjectTrack;
    } else if (token) {
        GuidFromToken(token, guid);
    }
    lua_pushboolean(L, guid && ClntObjMgrObjectPtr(guid, TYPEMASK_GAMEOBJECT, __FILE__, __LINE__));
    return 1;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness. CenturionCombatInput_Qa("hover", unit | nil): that unit counts as under the
// mouse. CenturionCombatInput_Qa("leftclick", unit): a left click on it in the world.
// CenturionCombatInput_Qa("softobject") -> whether the soft interact target is a game object.
int32_t Script_Qa(lua_State* L) {
    const char* what = lua_tolstring(L, 1, nullptr);
    const char* token = lua_tolstring(L, 2, nullptr);
    WOWGUID guid{};
    if (token) {
        Script_GetGUIDFromToken(token, guid, false);
    }
    if (what && !SStrCmpI(what, "hover", STORM_MAX_STR)) {
        qaHover = ClntObjMgrObjectPtr(guid, TYPEMASK_OBJECT, __FILE__, __LINE__) ? guid : WOWGUID();
    } else if (what && !SStrCmpI(what, "leftclick", STORM_MAX_STR)) {
        const char* taint = lua_tainted;
        lua_tainted = nullptr;
        lua_pushboolean(L, CGGameUI::OnSpriteLeftClick(guid));
        lua_tainted = taint;
        return 1;
    }
    return 0;
}

// MadosQASecure(text): runs the text as secure code, so an unattended scenario can do what
// otherwise needs a key press (RunBinding, TargetUnit, InteractUnit).
int32_t Script_QaSecure(lua_State* L) {
    const char* source = lua_tolstring(L, 1, nullptr);
    if (!source) {
        return 0;
    }
    const char* taint = lua_tainted;
    const auto closure = lua_taintedclosure;
    lua_tainted = nullptr;
    lua_taintedclosure = {};
    FrameScript_Execute(source, "MadosQASecure", nullptr);
    lua_taintedclosure = closure;
    lua_tainted = taint;
    return 0;
}

// MadosQAMovement() -> x, y, z, movement flags, fall time (ms), fall start speed, ground speed of the player.
// MadosQAMovement("throw" | "throwstun" | "release"): first queues what the server's packets would, a knock-back
// straight ahead, one with a stun in the same hit, or the end of a stun.
int32_t Script_QaMovement(lua_State* L) {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    if (!player) {
        return 0;
    }
    CMovement_C& movement = player->m_movementData;
    if (const char* event = lua_tolstring(L, 1, nullptr)) {
        const uint32_t now = OsGetAsyncTimeMs();
        if (!std::strncmp(event, "throw", 5)) {
            const float facing = player->GetFacing();
            movement.OnLaunchLocal(now, 0, C2Vector(std::cos(facing), std::sin(facing)), 10.0f, -8.0f);
        }
        if (!std::strcmp(event, "throwstun")) {
            movement.OnRootLocal(now, 0, 1);
        } else if (!std::strcmp(event, "release")) {
            movement.OnRootLocal(now, 0, 0);
        }
    }
    lua_pushnumber(L, movement.m_position.x);
    lua_pushnumber(L, movement.m_position.y);
    lua_pushnumber(L, movement.m_position.z);
    lua_pushnumber(L, movement.m_flags);
    lua_pushnumber(L, movement.m_fallTimeMs);
    lua_pushnumber(L, movement.m_fallVelocity);
    lua_pushnumber(L, movement.m_currentSpeed);
    return 7;
}

// MadosQAMountFlipOdds(n): one mounted jump in n flips, for a character with Acrobatics.
int32_t Script_QaMountFlipOdds(lua_State* L) {
    UnitMountFlip::SetOdds(static_cast<uint32_t>(lua_tonumber(L, 1)));
    return 0;
}

// MadosQAAnimation([unit]) -> the animation ids of the whole body and of the upper body (-1: none of its own), the
// shapeshift form, how far round an Acrobatics flip has the mount (0 to 1). MadosQAAnimation(unit, id) also plays that animation, as a spell or a swing would.
int32_t Script_QaAnimation(lua_State* L) {
    const char* name = lua_tolstring(L, 1, nullptr);
    CGUnit_C* unit = GetUnitFromName(name ? name : "player");
    if (!unit || !unit->m_worldModel || !unit->m_worldModel->IsLoaded(0, 0)) {
        return 0;
    }
    if (lua_isnumber(L, 2)) {
        unit->PlayBaseAnimation(static_cast<uint32_t>(lua_tonumber(L, 2)), 0);
    }
    const auto playing = [&](uint32_t bone) { return static_cast<int32_t>(unit->m_worldModel->GetBoneSequenceId(bone)); };
    lua_pushnumber(L, playing(0xFFFFFFFF));
    lua_pushnumber(L, unit->m_torsoKeyBone == -1 ? -1 : playing(unit->m_torsoKeyBone));
    lua_pushnumber(L, unit->GetShapeshiftForm());
    lua_pushnumber(L, UnitMountFlip::Turn(*unit));
    return 4;
}
#endif
}

void FindInteract(CGPlayer_C* player, const InteractSearch& search, Interact& result) {
    result = Interact();
    InteractScan scan{player, &search, Facing(player), 1.0e9f, &result};
    ClntObjMgrEnumVisibleObjects(CollectInteract, &scan);
}

void RegisterCVars() {
    // Forever's names and defaults; the help texts are ours.
    Setting("ActionButtonUseKeyDown", "1", "1: an action bar key acts when pressed. 0: when released");
    Setting("ActionButtonUseKeyHeldSpell", "0", "1: holding an action bar key casts its spell again and again");
    Setting("enableMouseoverCast", "0", "1: action bar keys cast on the unit under the mouse pointer");
    leftClickVar = Setting("interactOnLeftClick", "1", "1: a left click uses objects and friendly NPCs");
    enemyVar = Setting("SoftTargetEnemy", "1", "Action targeting of enemies. 0 off, 1 with a gamepad, 2 with mouse and keyboard, 3 both");
    enemyArcVar = Setting("SoftTargetEnemyArc", "2", "Where an enemy must be. 0 straight ahead, 1 in the front arc, 2 anywhere Tab would reach");
    enemyRangeVar = Setting("SoftTargetEnemyRange", "45", "Yards within which enemies are picked (never beyond Tab's reach)");
    forceVar = Setting("SoftTargetForce", "1", "Makes the soft target your target. 1 enemies, 2 friends");
    Setting("SoftTargetFriend", "0", "Action targeting of friends. 0 off, 1 with a gamepad, 2 with mouse and keyboard, 3 both");
    Setting("SoftTargetFriendArc", "2", "Where a friend must be. 0 straight ahead, 1 in the front arc, 2 anywhere in reach");
    Setting("SoftTargetFriendRange", "45", "Yards within which friends are picked");
    Setting("SoftTargetIconEnemy", "0", "1: an icon over the soft enemy target");
    Setting("SoftTargetIconFriend", "0", "1: an icon over the soft friend target");
    Setting("SoftTargetIconGameObject", "0", "1: an icon over an object the Interact Key would use");
    Setting("SoftTargetIconInteract", "1", "1: an icon over the NPC the Interact Key would use");
    interactVar = Setting("SoftTargetInteract", "1", "The Interact Key's own target. 0 off, 1 with a gamepad, 2 with mouse and keyboard, 3 both");
    interactArcVar = Setting("SoftTargetInteractArc", "0", "Where it must be. 0 straight ahead, 1 in the front arc, 2 anywhere in reach");
    Setting("softTargetInteractionTutorialTotalInteractions", "0", "How many times the Interact Key has been used");
    interactOnlyInRangeVar = Setting("SoftTargetInteractOnlyInRange", "0", "1: only what is close enough to use right now");
    interactRangeVar = Setting("SoftTargetInteractRange", "10", "Yards within which the Interact Key looks");
    interactRangeHardVar = Setting("SoftTargetInteractRangeIsHard", "0", "1: nothing beyond SoftTargetInteractRange, even if it could be used from there");
    Setting("SoftTargetLowPriorityIcons", "0", "1: icons also over what a quest mark or loot sparkle already points out");
    matchLockedVar = Setting("SoftTargetMatchLocked", "1", "The soft target follows a target you picked. 1 picked targets, 2 also ones you attack");
    nameplateEnemyVar = Setting("SoftTargetNameplateEnemy", "1", "1: the soft enemy target always has its nameplate");
    Setting("SoftTargetNameplateFriend", "0", "1: the soft friend target always has its nameplate");
    Setting("SoftTargetNameplateInteract", "0", "1: the Interact Key's target always has its nameplate");
    Setting("SoftTargetNameplateSize", "19", "Icon size on a nameplate (0: none)");
    Setting("softTargettingInteractKeySound", "0", "1: a sound when something comes into or leaves the Interact Key's reach");
    Setting("SoftTargetTooltipDurationMs", "2000", "Milliseconds a soft target's tooltip stays");
    Setting("SoftTargetTooltipEnemy", "0", "1: tooltip of the soft enemy target");
    Setting("SoftTargetTooltipFriend", "0", "1: tooltip of the soft friend target");
    Setting("SoftTargetTooltipInteract", "0", "1: tooltip of the Interact Key's target");
    Setting("SoftTargetTooltipLocked", "0", "1: that tooltip also for a target you picked yourself");
    withLockedVar = Setting("SoftTargetWithLocked", "1", "Soft targets while you have a target of your own. 2: always");
    Setting("SoftTargetWorldtextFarDist", "40", "Yards at which a world icon is smallest");
    Setting("SoftTargetWorldtextNearDist", "4", "Yards at which a world icon is full size");
    Setting("SoftTargetWorldtextNearScale", "1", "Scale of a world icon up close");
    Setting("SoftTargetWorldtextSize", "32", "Size of an icon over an object in the world");
    autoLockVar = Setting("TargetAutoLock", "1", "1: a target the game picked becomes yours once you act on it");
}

void RegisterScriptFunctions() {
    softInteract = Interact();
    softEnemy = WOWGUID();
    targetLoose = looseFromSoft = lockedAlive = false;
    FrameScript_RegisterFunction("IsTargetLoose", &Script_IsTargetLoose);
    FrameScript_RegisterFunction("UnitIsGameObject", &Script_UnitIsGameObject);
    FrameScript_RegisterFunction("CenturionSoftTarget_GetInfo", &Script_GetInfo);
    FrameScript_RegisterFunction("CenturionSoftTarget_SetTooltip", &Script_SetTooltip);
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    qaHover = WOWGUID();
    FrameScript_RegisterFunction("CenturionCombatInput_Qa", &Script_Qa);
    FrameScript_RegisterFunction("MadosQASecure", &Script_QaSecure);
    FrameScript_RegisterFunction("MadosQAMovement", &Script_QaMovement);
    FrameScript_RegisterFunction("MadosQAAnimation", &Script_QaAnimation);
    FrameScript_RegisterFunction("MadosQAMountFlipOdds", &Script_QaMountFlipOdds);
#endif
}

void UnregisterScriptFunctions() {
    FrameScript_UnregisterFunction("IsTargetLoose");
    FrameScript_UnregisterFunction("UnitIsGameObject");
    FrameScript_UnregisterFunction("CenturionSoftTarget_GetInfo");
    FrameScript_UnregisterFunction("CenturionSoftTarget_SetTooltip");
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_UnregisterFunction("CenturionCombatInput_Qa");
    FrameScript_UnregisterFunction("MadosQASecure");
    FrameScript_UnregisterFunction("MadosQAMovement");
    FrameScript_UnregisterFunction("MadosQAAnimation");
    FrameScript_UnregisterFunction("MadosQAMountFlipOdds");
#endif
}

void Update(CGUnit_C* mover) {
    if (!interactVar || MatchEnd::Showing() /* Centurion: nobody to meet there */) {
        return;
    }
    const uint32_t now = OsGetAsyncTimeMs();
    if (now - lastScan < kScanMs) {
        return;
    }
    lastScan = now;
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    const bool allowed = player && mover == player && player->m_unit->m_unitFieldHealth > 0 && CGGameUI::CanPerformAction(0);

    Interact found;
    if (GamePad::Active()) {
        // the pad picks with its own range and arc (GamePad.cpp); the tokens and events follow it
        GamePad::SoftInteract(found);
    } else if (allowed && (interactVar->m_intValue & kKbm)) {
        const InteractSearch search{interactRangeVar->m_floatValue, interactArcVar->m_intValue, kFrontArcCos,
            interactRangeHardVar->m_intValue != 0, interactOnlyInRangeVar->m_intValue != 0};
        FindInteract(player, search, found);
    }
    SetInteract(found);

    if (player) {
        UpdateEnemy(player, allowed && (enemyVar->m_intValue & kKbm));
    } else {
        softEnemy = WOWGUID();
        targetLoose = false;
    }
}

bool GuidFromToken(const char*& token, WOWGUID& guid) {
    if (!SStrCmpI(token, "softinteract", 12)) {
        token += 12;
        guid = softInteract.guid;
    } else if (!SStrCmpI(token, "softenemy", 9)) {
        token += 9;
        guid = softEnemy;
    } else if (!SStrCmpI(token, "softfriend", 10)) {
        token += 10;
        guid = WOWGUID();
    } else if (!SStrCmpI(token, "anyinteract", 11)) {
        token += 11;
        guid = softInteract.guid ? softInteract.guid : CGGameUI::m_lockedTarget;
    } else {
        return false;
    }
    return true;
}

bool InteractToken(const char* token, WOWGUID& guid, bool& soft) {
    const bool softOnly = !SStrCmpI(token, "softinteract", STORM_MAX_STR);
    if (!softOnly && SStrCmpI(token, "anyinteract", STORM_MAX_STR)) {
        return false;
    }
    // "softinteract" never starts an attack; "anyinteract" falls back to the target
    soft = softOnly || softInteract.guid;
    guid = soft ? softInteract.guid : CGGameUI::m_lockedTarget;
    return true;
}

void OnInteract(WOWGUID guid) {
    if (guid && guid == softInteract.guid) {
        lastScan = 0;
        FrameScript_SignalEvent(SCRIPT_EVENT_PLAYER_SOFT_TARGET_INTERACTION, nullptr);
    }
}

void OnTargetSet() {
    targetLoose = looseFromSoft = settingSoft;
    lockedAlive = true;
}

void OnTargetCleared() {
    targetLoose = looseFromSoft = false;
}

void LockTarget(WOWGUID guid) {
    if (!settingSoft && targetLoose && guid && guid == CGGameUI::m_lockedTarget) {
        targetLoose = looseFromSoft = false;
        lockedAlive = true;
    }
}

void OnSpellSent(WOWGUID guid) {
    if (autoLockVar && autoLockVar->m_intValue) {
        LockTarget(guid);
    }
}

bool ForcesNamePlate(WOWGUID guid) {
    return guid && guid == softEnemy && nameplateEnemyVar && nameplateEnemyVar->m_intValue;
}

bool LeftClickInteracts(CGPlayer_C* player, CGObject_C* object) {
    if (!leftClickVar || !leftClickVar->m_intValue || Spell_C_IsTargeting() || CGGameUI::m_cursorItem || CGGameUI::m_cursorMoney) {
        return false;
    }
    if (object->m_obj->m_type & TYPEMASK_GAMEOBJECT) {
        const int32_t mode = static_cast<CGGameObject_C*>(object)->CanChangeCursor();
        return mode && !(mode >= 27 && mode < 53);
    }
    if (!(object->m_obj->m_type & TYPEMASK_UNIT) || (object->m_obj->m_type & TYPEMASK_PLAYER)) {
        return false;
    }
    // a friendly NPC with something to say, within reach: further away the click only targets
    CGUnit_C* unit = static_cast<CGUnit_C*>(object);
    if (unit->IsDeadOrGhost() || player->CanAttack(unit) || !IsNpc(player, unit)) {
        return false;
    }
    float facing;
    bool unable = false;
    char file[260];
    return UnitMode(player, unit, Facing(player).To(unit->GetPosition(), facing), unable, file, sizeof(file)) && !unable;
}

bool QaGetHover(WOWGUID& guid) {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    if (qaHover && ClntObjMgrObjectPtr(qaHover, TYPEMASK_OBJECT, __FILE__, __LINE__)) {
        guid = qaHover;
        return true;
    }
#endif
    return false;
}
}
