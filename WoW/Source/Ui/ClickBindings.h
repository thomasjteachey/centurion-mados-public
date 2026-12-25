#pragma once

#include <cstdint>
#include "Engine/Source/Os/OsFile.h"
#include "WoW/Source/Ui/Types.h"

// Click Cast Bindings: the C_ClickBindings API, under the names WoW Forever gives it, for the Lua
// window and the unit frames' click rule (Gameplay/Realm/Modules/CenturionClickBindings.lua).
//
// A profile is a list of { type, actionID, button, modifiers }; the character has one per talent
// group, as Forever has one per specialization. A profile that was never saved is the default one:
// Target on the left button and Open Context Menu on the right button.
//
// Storage: Forever keeps the profiles in a per-character account-data block of their own
// (AccountData.ClickBindings), which a 3.3.5 server does not have. They ride in the per-character
// key bindings block instead (bindings-cache.wtf, account data 3), as extra lines beside the
// "bind" lines, so they follow the character the way its key bindings do:
//
//   clickprofile <talent group>                               this group has a saved profile
//   clickbind <talent group> <type> <action> <button> <modifiers>
//
// A macro's <action> is its macro ID (stable), not its index in the sorted list; the Lua API
// speaks indices, as Forever's does. Whether the tutorial has been seen is one line in the account
// key bindings block (account data 2): "clickbindtutorial 1".
namespace ClickBindings {
// Enum.ClickBindingType in Forever.
enum Type : int32_t {
    None = 0,
    Spell = 1,
    Macro = 2,
    Interaction = 3,
    PetAction = 4,
};

// Enum.ClickBindingInteraction in Forever.
enum InteractionType : int32_t {
    Target = 1,
    OpenContextMenu = 2,
};

void RegisterScriptFunctions();
void UnregisterScriptFunctions();

// Called by CGUIBindings while it reads or writes a key bindings block.
void BeginLoad(BINDING_SET set);
bool LoadLine(BINDING_SET set, const char* text);
void Save(BINDING_SET set, HOSFILE file);

// The player learned a rank that replaces a spell: bindings follow, as action buttons do.
void ReplaceSpell(uint32_t oldSpellId, uint32_t newSpellId);
}
