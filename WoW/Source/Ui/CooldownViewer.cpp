#include "WoW/Source/Ui/CooldownViewer.h"
#include "Engine/Source/Event/Event.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Os/TimeManager.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/Magic/Spell.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/SpellBookFrame.h"
#include "WoW/Source/Ui/Types.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

namespace CooldownViewer {
namespace {
struct CooldownViewerSet {
    int32_t id;
    int32_t classId;     // 0 = every class
    uint32_t raceMask;   // 0 = every race
};

struct CooldownViewerLink {
    int32_t spell;
    int32_t flags;       // Enum.CooldownSetLinkedSpellFlags
};

struct CooldownViewerRow {
    int32_t id;          // the cooldown id Lua knows the row by
    int32_t set;         // index into s_cooldownSets
    int32_t spell;       // 0 for an equipment slot row
    int32_t category;
    int32_t flags;       // Enum.CooldownSetSpellFlags
    int32_t order;
    int32_t equipSlot;
    int32_t firstLink;
    int32_t numLinks;
    int32_t firstKnown;  // the spells that mean "the player has this"
    int32_t numKnown;
    int32_t label;       // index into s_cooldownLabels, or -1
};

#include "WoW/Source/Ui/CooldownViewerData.inc"

constexpr int32_t kNumRows = static_cast<int32_t>(sizeof(s_cooldownRows) / sizeof(s_cooldownRows[0]));
constexpr int32_t kFlagHideByDefault = 2;
constexpr int32_t kFlagSelectHighestLinked = 4;
constexpr int32_t kLinkUseAsTooltip = 1;
constexpr uint32_t kPollMs = 500;

// The spell each row showed when Lua was last told (0 = not looked at yet).
int32_t shownSpell[kNumRows];
bool dataLoadedSent;
bool pollRegistered;
uint32_t lastPoll;

bool RowApplies(const CooldownViewerRow& row) {
    const CooldownViewerSet& set = s_cooldownSets[row.set];
    if (set.classId && set.classId != ClientServices::GetCharacterClass()) {
        return false;
    }
    if (set.raceMask) {
        const uint32_t race = ClientServices::GetCharacterRace();
        if (!race || !(set.raceMask & (1u << (race - 1)))) {
            return false;
        }
    }
    return true;
}

// The table can be ahead of the player's patches: a spell his Spell.dbc lacks has no name or icon.
bool RowInClient(const CooldownViewerRow& row) {
    SpellRec spell;
    return row.equipSlot || g_spellDB.GetRecord(row.spell, &spell);
}

bool Known(uint32_t spell) {
    return spell && HasSpell(spell);
}

bool RowKnown(const CooldownViewerRow& row) {
    if (row.equipSlot) {
        return true;
    }
    for (int32_t i = 0; i < row.numKnown; i++) {
        if (Known(static_cast<uint32_t>(s_cooldownKnownSpells[row.firstKnown + i]))) {
            return true;
        }
    }
    return false;
}

int32_t SpellLevel(int32_t spellId) {
    SpellRec spell;
    return g_spellDB.GetRecord(spellId, &spell) ? spell.m_spellLevel : 0;
}

// The spell a row stands for right now: its own while the player knows it, else the first linked
// spell the player knows; a row that follows ranks shows the highest rank known.
int32_t DisplaySpell(const CooldownViewerRow& row) {
    if (!row.spell) {
        return 0;
    }
    const bool highest = (row.flags & kFlagSelectHighestLinked) != 0;
    int32_t best = 0;
    int32_t bestLevel = -1;
    auto consider = [&](int32_t spellId) {
        if (!Known(static_cast<uint32_t>(spellId))) {
            return;
        }
        if (!best) {
            best = spellId;
            bestLevel = SpellLevel(spellId);
        } else if (highest) {
            const int32_t level = SpellLevel(spellId);
            if (level > bestLevel) {
                best = spellId;
                bestLevel = level;
            }
        }
    };
    consider(row.spell);
    for (int32_t i = 0; i < row.numLinks; i++) {
        const CooldownViewerLink& link = s_cooldownLinks[row.firstLink + i];
        if (!(link.flags & kLinkUseAsTooltip)) {
            consider(link.spell);
        }
    }
    return best ? best : row.spell;
}

// Use the displayed rank on this realm. The global cooldown uses start recovery
// and does not qualify. HideByDefault keeps the spell available in custom layouts.
int32_t DefaultFlags(const CooldownViewerRow& row, int32_t display) {
    if (row.category == Essential || row.category == Utility || row.category == SpecAgnosticEssential) {
        SpellRec spell;
        if (g_spellDB.GetRecord(display, &spell) && spell.m_recoveryTime <= 0 && spell.m_categoryRecoveryTime <= 0) {
            return row.flags | kFlagHideByDefault;
        }
    }
    return row.flags;
}

const CooldownViewerRow* FindRow(int32_t cooldownId) {
    for (int32_t i = 0; i < kNumRows; i++) {
        if (s_cooldownRows[i].id == cooldownId) {
            return &s_cooldownRows[i];
        }
    }
    return nullptr;
}

// Does the spell put an aura on something, and is that something the caster?
void AuraShape(int32_t spellId, bool& hasAura, bool& selfAura) {
    hasAura = false;
    selfAura = false;
    SpellRec spell;
    if (!g_spellDB.GetRecord(spellId, &spell)) {
        return;
    }
    for (uint32_t i = 0; i < 3; i++) {
        if (Spell_IsAuraEffect(spell.m_effect[i])) {
            hasAura = true;
            if (spell.m_implicitTargetA[i] == 1) {
                selfAura = true;
            }
        }
    }
}

void SetNumber(lua_State* L, const char* key, double value) {
    lua_pushnumber(L, value);
    lua_setfield(L, -2, key);
}

void SetBool(lua_State* L, const char* key, bool value) {
    lua_pushboolean(L, value);
    lua_setfield(L, -2, key);
}

// CenturionCooldownViewer_GetCategorySet(category[, allowUnlearned]) -> { cooldownID, ... }
// C_CooldownViewer.GetCooldownViewerCategorySet: the cooldowns a category starts with for this
// character, in the order they are listed.
int32_t Script_GetCategorySet(lua_State* L) {
    if (!lua_isnumber(L, 1)) {
        return luaL_error(L, "Usage: CenturionCooldownViewer_GetCategorySet(category[, allowUnlearned])");
    }
    const int32_t category = static_cast<int32_t>(lua_tonumber(L, 1));
    const bool allowUnlearned = lua_toboolean(L, 2) != 0;
    lua_createtable(L, 0, 0);
    int32_t count = 0;
    for (int32_t i = 0; i < kNumRows; i++) {
        const CooldownViewerRow& row = s_cooldownRows[i];
        if (row.category != category || !RowApplies(row)) {
            continue;
        }
        if ((!allowUnlearned && !RowKnown(row)) || !RowInClient(row)) {
            continue;
        }
        lua_pushnumber(L, row.id);
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

// CenturionCooldownViewer_GetCooldownInfo(cooldownID) -> info table, or nil
// C_CooldownViewer.GetCooldownViewerCooldownInfo. label is Centurion's: the name of a row that
// stands for several spells (Stances, Seals, Aspects).
int32_t Script_GetCooldownInfo(lua_State* L) {
    if (!lua_isnumber(L, 1)) {
        return luaL_error(L, "Usage: CenturionCooldownViewer_GetCooldownInfo(cooldownID)");
    }
    const CooldownViewerRow* row = FindRow(static_cast<int32_t>(lua_tonumber(L, 1)));
    if (!row) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 0);
    SetNumber(L, "cooldownID", row->id);
    SetNumber(L, "category", row->category);
    const int32_t display = DisplaySpell(*row);
    SetNumber(L, "flags", DefaultFlags(*row, display));
    SetBool(L, "isKnown", RowKnown(*row));
    SetBool(L, "isInvisible", false);
    SetBool(L, "charges", false);

    lua_createtable(L, 0, 0);
    int32_t tooltipSpell = 0;
    for (int32_t i = 0; i < row->numLinks; i++) {
        const CooldownViewerLink& link = s_cooldownLinks[row->firstLink + i];
        lua_pushnumber(L, link.spell);
        lua_rawseti(L, -2, i + 1);
        if ((link.flags & kLinkUseAsTooltip) && !tooltipSpell) {
            tooltipSpell = link.spell;
        }
    }
    lua_setfield(L, -2, "linkedSpellIDs");

    bool hasAura = false;
    bool selfAura = false;
    if (row->equipSlot) {
        SetNumber(L, "equipSlot", row->equipSlot);
    } else {
        SetNumber(L, "spellID", row->spell);
        if (display != row->spell) {
            SetNumber(L, "overrideSpellID", display);
        }
        if (tooltipSpell) {
            SetNumber(L, "overrideTooltipSpellID", tooltipSpell);
        }
        AuraShape(display, hasAura, selfAura);
        if (!hasAura && display != row->spell) {
            // the player holds a stand-in that only casts the row's own spell
            AuraShape(row->spell, hasAura, selfAura);
        }
        for (int32_t i = 0; i < row->numLinks && !hasAura; i++) {
            bool linkSelf = false;
            AuraShape(s_cooldownLinks[row->firstLink + i].spell, hasAura, linkSelf);
            selfAura = selfAura || linkSelf;
        }
    }
    SetBool(L, "hasAura", hasAura);
    SetBool(L, "selfAura", selfAura);
    if (row->label >= 0) {
        lua_pushstring(L, s_cooldownLabels[row->label]);
        lua_setfield(L, -2, "label");
    }
    return 1;
}

// CenturionCooldownViewer_GetGroupBuffItems() -> { { cooldownID, spellID, displaySpellID, flags, isKnown }, ... }
// C_CooldownViewer.GetGroupBuffItems; Lua adds the name and the icon.
int32_t Script_GetGroupBuffItems(lua_State* L) {
    lua_createtable(L, 0, 0);
    int32_t count = 0;
    for (int32_t i = 0; i < kNumRows; i++) {
        const CooldownViewerRow& row = s_cooldownRows[i];
        if (row.category != GroupBuff || !RowApplies(row) || !RowInClient(row)) {
            continue;
        }
        lua_createtable(L, 0, 0);
        SetNumber(L, "cooldownID", row.id);
        SetNumber(L, "spellID", row.spell);
        SetNumber(L, "displaySpellID", DisplaySpell(row));
        SetNumber(L, "flags", row.flags);
        SetBool(L, "isKnown", RowKnown(row));
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

// CenturionCooldownViewer_IsAvailable() -> isAvailable[, failureReason]
// C_CooldownViewer.IsCooldownViewerAvailable: false for a class no list was written for.
int32_t Script_IsAvailable(lua_State* L) {
    const int32_t classId = ClientServices::GetCharacterClass();
    for (int32_t i = 0; i < kNumRows; i++) {
        if (s_cooldownSets[s_cooldownRows[i].set].classId == classId) {
            lua_pushboolean(L, 1);
            return 1;
        }
    }
    lua_pushboolean(L, 0);
    lua_pushstring(L, "The Cooldown Manager has no spell list for this class.");
    return 2;
}

// CenturionCooldownViewer_GetValidAlertTypes(cooldownID) -> { alertType, ... }
// C_CooldownViewer.GetValidAlertTypes: Enum.CooldownViewerAlertType Sound (1) and Visual (2).
int32_t Script_GetValidAlertTypes(lua_State* L) {
    lua_createtable(L, 0, 0);
    if (lua_isnumber(L, 1) && FindRow(static_cast<int32_t>(lua_tonumber(L, 1)))) {
        lua_pushnumber(L, 1);
        lua_rawseti(L, -2, 1);
        lua_pushnumber(L, 2);
        lua_rawseti(L, -2, 2);
    }
    return 1;
}

// Twice a second: tell Lua the data is there once the player is, and afterwards which rows
// changed the spell they show (a new rank was learned, a talent was dropped).
int32_t Poll(const void*, void*) {
    const uint32_t now = OsGetAsyncTimeMs();
    if (now - lastPoll < kPollMs) {
        return 1;
    }
    lastPoll = now;
    if (!ClntObjMgrGetActivePlayerObj()) {
        return 1;
    }
    const bool first = !dataLoadedSent;
    for (int32_t i = 0; i < kNumRows; i++) {
        const CooldownViewerRow& row = s_cooldownRows[i];
        if (!row.spell || !RowApplies(row)) {
            continue;
        }
        const int32_t display = DisplaySpell(row);
        if (display == shownSpell[i]) {
            continue;
        }
        shownSpell[i] = display;
        if (!first) {
            FrameScript_SignalEvent(SCRIPT_EVENT_COOLDOWN_VIEWER_SPELL_OVERRIDE_UPDATED, "%d%d", row.spell, display);
        }
    }
    if (first) {
        dataLoadedSent = true;
        FrameScript_SignalEvent(SCRIPT_EVENT_COOLDOWN_VIEWER_DATA_LOADED, nullptr);
    }
    return 1;
}

void SetPolling(bool wanted) {
    if (wanted == pollRegistered) {
        return;
    }
    pollRegistered = wanted;
    if (wanted) {
        EventRegister(EVENT_ID_IDLE, Poll);
    } else {
        EventUnregister(EVENT_ID_IDLE, Poll);
    }
}
}

void RegisterScriptFunctions() {
    for (int32_t i = 0; i < kNumRows; i++) {
        shownSpell[i] = 0;
    }
    dataLoadedSent = false;
    lastPoll = 0;
    SetPolling(true);
    FrameScript_RegisterFunction("CenturionCooldownViewer_GetCategorySet", &Script_GetCategorySet);
    FrameScript_RegisterFunction("CenturionCooldownViewer_GetCooldownInfo", &Script_GetCooldownInfo);
    FrameScript_RegisterFunction("CenturionCooldownViewer_GetGroupBuffItems", &Script_GetGroupBuffItems);
    FrameScript_RegisterFunction("CenturionCooldownViewer_IsAvailable", &Script_IsAvailable);
    FrameScript_RegisterFunction("CenturionCooldownViewer_GetValidAlertTypes", &Script_GetValidAlertTypes);
}

void UnregisterScriptFunctions() {
    SetPolling(false);
    FrameScript_UnregisterFunction("CenturionCooldownViewer_GetCategorySet");
    FrameScript_UnregisterFunction("CenturionCooldownViewer_GetCooldownInfo");
    FrameScript_UnregisterFunction("CenturionCooldownViewer_GetGroupBuffItems");
    FrameScript_UnregisterFunction("CenturionCooldownViewer_IsAvailable");
    FrameScript_UnregisterFunction("CenturionCooldownViewer_GetValidAlertTypes");
}
}
