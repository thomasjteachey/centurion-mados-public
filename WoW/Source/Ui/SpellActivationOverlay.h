#pragma once

#include <cstdint>

class CGUnit_C;

// What the Lua spell alerts (Gameplay/Realm/Modules/CenturionButtonVisuals.lua, a port of WoW
// Forever's SpellActivationOverlayFrame and action button spell alerts) need from the client.
//
// Forever's server tells the client when a proc starts and ends. A 3.3.5 server never does, so the
// client works it out: the Lua side registers the SpellActivationOverlay rows (proc aura, texture,
// place, scale, colour, and the class mask of the spells to light up) and this module sends
// Forever's four events as the active player gains and loses those auras:
//   SPELL_ACTIVATION_OVERLAY_SHOW (spellID, texture, locationType, scale, r, g, b)
//   SPELL_ACTIVATION_OVERLAY_HIDE (spellID)
//   SPELL_ACTIVATION_OVERLAY_GLOW_SHOW (spellID)
//   SPELL_ACTIVATION_OVERLAY_GLOW_HIDE (spellID)
namespace SpellActivationOverlay {
void RegisterScriptFunctions();
void UnregisterScriptFunctions();

// The active player's auras changed.
void OnPlayerAurasChanged(CGUnit_C* player);
}
