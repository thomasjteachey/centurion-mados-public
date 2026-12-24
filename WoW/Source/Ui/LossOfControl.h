#pragma once

#include <cstdint>

class CGUnit_C;
struct WOWGUID;

// What the Lua loss-of-control alert (Gameplay/Realm/Modules/CenturionButtonVisuals.lua, a port of
// WoW Forever's LossOfControlFrame and the red cooldown on action buttons) needs from the client.
//
// Forever's client keeps a list of what has taken control from the player. This is that list for a
// 3.3.5 server: it is worked out from the active player's auras (stun, fear, silence, root,
// disarm and so on) and from the interrupts that lock a spell school, and it sends Forever's
// events as the list changes:
//   LOSS_OF_CONTROL_ADDED ("player", index)
//   LOSS_OF_CONTROL_UPDATE ("player")
namespace LossOfControl {
void RegisterScriptFunctions();
void UnregisterScriptFunctions();

// The active player's auras changed.
void OnPlayerAurasChanged(CGUnit_C* player);
// A spell interrupted a cast: spellId is the interrupt, interruptedSpellId the cast it stopped.
void OnInterrupt(const WOWGUID& target, int32_t spellId, int32_t interruptedSpellId);
}
