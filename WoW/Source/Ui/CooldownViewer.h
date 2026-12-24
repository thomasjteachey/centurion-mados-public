#pragma once

#include <cstdint>

// Centurion: the client side of the Cooldown Viewer (Gameplay/Realm/Modules/CenturionCooldownViewer*.lua).
// It owns the table of spells the viewer offers each class (CooldownViewerData.inc, generated from
// the category data WoW Forever's Cooldown Manager uses, kept to the spells Centurion has) and
// answers the C_CooldownViewer questions about it: which cooldowns a category starts with, what one
// cooldown is, which group buffs exist. It also sends COOLDOWN_VIEWER_DATA_LOADED once the player
// is in the world and COOLDOWN_VIEWER_SPELL_OVERRIDE_UPDATED when a higher rank replaces a spell.
namespace CooldownViewer {
// Enum.CooldownViewerCategory
enum Category : int32_t {
    Essential = 0,
    Utility = 1,
    TrackedBuff = 2,
    TrackedBar = 3,
    GroupBuff = 4,
    SpecAgnosticEssential = 5,
    SpecAgnosticTracked = 6,
    EquipSlotEssential = 7,
    EquipSlotTracked = 8,
};

void RegisterScriptFunctions();
void UnregisterScriptFunctions();
}
