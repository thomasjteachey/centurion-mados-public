#pragma once

struct CombatLogEntry;

// The client side of C_DamageMeter, the API WoW Forever's damage meter reads (the Lua is
// Gameplay/Realm/Modules/CenturionDamageMeter.lua). Every combat log entry the client raises as
// COMBAT_LOG_EVENT_UNFILTERED is counted here; the counting itself is Ui/DamageMeterCore.cpp.
namespace DamageMeter {
void RegisterScriptFunctions();
void UnregisterScriptFunctions();

// Called for each entry as SendCombatLogEvents hands it to Lua, names and flags resolved.
void OnCombatLogEntry(const CombatLogEntry& entry);
}
