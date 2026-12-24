#pragma once

#include <cstdint>

// What the Lua swing timer (Gameplay/Realm/Modules/CenturionSwingTimer.lua, a port of WoW
// Forever's Blizzard_SwingTimer) needs from the client: the PLAYER_SWING and
// PLAYER_SWING_RANGE_UPDATE events and the two C_SwingTimer functions.
namespace SwingTimer {
// Enum.PlayerSwingType in Forever.
enum Type : int32_t {
    MainHand = 0,
    OffHand = 1,
    Ranged = 2,
    NumTypes = 3,
};

void RegisterScriptFunctions();
void UnregisterScriptFunctions();

// The active player made a white attack: hitInfo is the attack round's (bit 4 = off hand).
void OnPlayerAttackRound(uint32_t hitInfo);
// A spell of the active player went off. Auto-repeat shots and next-swing strikes are swings.
void OnPlayerSpellGo(int32_t spellId);
}
