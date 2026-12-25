#pragma once

#include "WoW/Source/Object/WGUID.h"

#include <cstdint>

class CGObject_C;
class CGPlayer_C;
class CGUnit_C;

// WoW Forever's combat input options, for a client that has none of them: the cvars behind cast
// on key press, press and hold casting and mouseover casting (the Lua side is
// Gameplay/Realm/Modules/CenturionCombatInput.lua) and Forever's soft targeting: the soft
// interact target, the soft enemy target ("action targeting"), their unit tokens and events,
// loose targets and interact on left click.
namespace CombatInput {
// What interacting with something would do, as the hover cursor shows it.
struct Interact {
    WOWGUID guid{};
    int32_t mode = 0;      // CursorSetMode index, 0 = nothing to interact with
    bool unable = false;   // out of reach right now
    char file[260] = {};   // the cursor texture when mode is 53
};

struct InteractSearch {
    float range;           // yards
    int32_t arc;           // SoftTargetInteractArc: 0 directly in front, 1 front arc, 2 tab targeting area
    float arcCos;          // for arcs 0 and 1: the cosine of the half angle
    bool rangeIsHard;      // SoftTargetInteractRangeIsHard
    bool onlyInRange;      // SoftTargetInteractOnlyInRange
};

// The best thing in front of the player to interact with: the nearest, with what is straight
// ahead counted closer. The gamepad and the keyboard both pick with this.
void FindInteract(CGPlayer_C* player, const InteractSearch& search, Interact& result);

void RegisterCVars();
void RegisterScriptFunctions();
void UnregisterScriptFunctions();

// Each frame, after the gamepad: keeps the soft targets, their events and the loose target.
void Update(CGUnit_C* mover);

// The unit tokens softinteract, softenemy, softfriend and anyinteract. Moves token past a match.
bool GuidFromToken(const char*& token, WOWGUID& guid);
// InteractUnit("softinteract" / "anyinteract"): false when the token is neither. soft: the guid
// is the soft interact target, to be used where it stands without targeting it.
bool InteractToken(const char* token, WOWGUID& guid, bool& soft);
// An interaction went to this object: PLAYER_SOFT_TARGET_INTERACTION when it was the soft target.
void OnInteract(WOWGUID guid);

// CGGameUI::Target and ClearTarget: every target not set by soft targeting is a locked one.
void OnTargetSet();
void OnTargetCleared();
// TargetAutoLock: attacking a loose target, or casting at it, locks it.
void LockTarget(WOWGUID guid);
void OnSpellSent(WOWGUID target);
// SoftTargetNameplateEnemy: the soft enemy shows its nameplate though enemy nameplates are off.
bool ForcesNamePlate(WOWGUID guid);
// interactOnLeftClick: whether a left click on this object should also interact with it.
bool LeftClickInteracts(CGPlayer_C* player, CGObject_C* object);

// Self-test harness only: a unit or object that counts as under the mouse.
bool QaGetHover(WOWGUID& guid);
}
