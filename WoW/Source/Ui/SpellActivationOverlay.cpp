#include "WoW/Source/Ui/SpellActivationOverlay.h"
#include <cstring>
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/Object/ObjectClient/AuraData.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ActionBarFrame.h"
#include "WoW/Source/Ui/SpellBookFrame.h"
#include "WoW/Source/Ui/Types.h"

namespace SpellActivationOverlay {
namespace {
constexpr uint32_t kMaxRows = 512;
constexpr uint32_t kMaxGlows = 256;

// One SpellActivationOverlay row, as the Lua side registered it.
struct Row {
    int32_t spellId;        // the proc aura
    char texture[128];      // empty: the row only lights buttons up
    int32_t location;       // Enum.ScreenLocationType
    float scale;
    uint8_t r, g, b;
    int32_t classSet;       // the spell family of the spells to light up
    uint32_t classMask[3];
    bool active;
};

Row s_rows[kMaxRows];
uint32_t s_numRows;

// The spells told to Lua as glowing.
int32_t s_glows[kMaxGlows];
uint32_t s_numGlows;

bool RowLights(const Row& row, const SpellRec& spell) {
    if (!row.classSet || row.classSet != spell.m_spellClassSet) {
        return false;
    }

    for (uint32_t i = 0; i < 3; i++) {
        if (row.classMask[i] & static_cast<uint32_t>(spell.m_spellClassMask[i])) {
            return true;
        }
    }

    return false;
}

// Whether an active row lights this spell's buttons up.
bool IsOverlayed(int32_t spellId) {
    SpellRec spell;

    if (spellId <= 0 || !g_spellDB.GetRecord(spellId, &spell)) {
        return false;
    }

    for (uint32_t i = 0; i < s_numRows; i++) {
        if (s_rows[i].active && RowLights(s_rows[i], spell)) {
            return true;
        }
    }

    return false;
}

bool HasActiveAura(CGUnit_C* unit, int32_t spellId) {
    for (uint32_t i = 0; i < unit->GetAuraCount(); i++) {
        AuraData* aura = unit->GetAura(i);

        if (aura && aura->m_spellId == spellId && (aura->m_flags & 0x7)) {
            return true;
        }
    }

    return false;
}

// Sends the glow events for what changed among the player's known spells.
void UpdateGlows() {
    int32_t glows[kMaxGlows];
    uint32_t numGlows = 0;
    bool anyActive = false;

    for (uint32_t i = 0; i < s_numRows && !anyActive; i++) {
        anyActive = s_rows[i].active && s_rows[i].classSet;
    }

    if (anyActive) {
        for (int32_t slot = 0; slot < 1024 && numGlows < kMaxGlows; slot++) {
            int32_t spellId = GetSpellIdBySlot(slot, 0);

            if (!spellId) {
                break;
            }

            if (IsOverlayed(spellId)) {
                glows[numGlows++] = spellId;
            }
        }
    }

    for (uint32_t i = 0; i < s_numGlows; i++) {
        bool still = false;

        for (uint32_t j = 0; j < numGlows && !still; j++) {
            still = glows[j] == s_glows[i];
        }

        if (!still) {
            FrameScript_SignalEvent(SCRIPT_EVENT_SPELL_ACTIVATION_OVERLAY_GLOW_HIDE, "%d", s_glows[i]);
        }
    }

    for (uint32_t i = 0; i < numGlows; i++) {
        bool had = false;

        for (uint32_t j = 0; j < s_numGlows && !had; j++) {
            had = glows[i] == s_glows[j];
        }

        if (!had) {
            FrameScript_SignalEvent(SCRIPT_EVENT_SPELL_ACTIVATION_OVERLAY_GLOW_SHOW, "%d", glows[i]);
        }
    }

    memcpy(s_glows, glows, sizeof(glows[0]) * numGlows);
    s_numGlows = numGlows;
}

void Update(CGUnit_C* player) {
    bool changed = false;

    for (uint32_t i = 0; i < s_numRows; i++) {
        Row& row = s_rows[i];
        bool active = player && HasActiveAura(player, row.spellId);

        if (active == row.active) {
            continue;
        }

        row.active = active;
        changed = true;

        if (!row.texture[0]) {
            continue;
        }

        if (active) {
            FrameScript_SignalEvent(SCRIPT_EVENT_SPELL_ACTIVATION_OVERLAY_SHOW, "%d%s%d%f%d%d%d", row.spellId, row.texture, row.location, static_cast<double>(row.scale), row.r, row.g, row.b);
        } else {
            // A spell can have several rows (a left and a right half): Forever's frame hides them
            // all on one event, so one is sent per spell.
            bool sent = false;

            for (uint32_t j = 0; j < i && !sent; j++) {
                sent = s_rows[j].spellId == row.spellId && s_rows[j].texture[0];
            }

            if (!sent) {
                FrameScript_SignalEvent(SCRIPT_EVENT_SPELL_ACTIVATION_OVERLAY_HIDE, "%d", row.spellId);
            }
        }
    }

    if (changed) {
        UpdateGlows();
    }
}

uint8_t ColorArg(lua_State* L, int32_t index) {
    double value = lua_isnumber(L, index) ? lua_tonumber(L, index) : 255.0;
    return static_cast<uint8_t>(value < 0.0 ? 0.0 : (value > 255.0 ? 255.0 : value));
}

// CenturionSpellAlert_AddOverlay(spellID, texture, locationType, scale, r, g, b
//     [, classSet, classMask1, classMask2, classMask3])
// One SpellActivationOverlay row. texture nil or "": the row only lights buttons up. r, g, b are
// 0-255 as Forever sends them. The class set and masks name the spells whose buttons glow.
int32_t Script_AddOverlay(lua_State* L) {
    if (!lua_isnumber(L, 1)) {
        return luaL_error(L, "Usage: CenturionSpellAlert_AddOverlay(spellID, texture, locationType, scale, r, g, b [, classSet, classMask1, classMask2, classMask3])");
    }

    if (s_numRows >= kMaxRows) {
        return 0;
    }

    Row& row = s_rows[s_numRows++];
    memset(&row, 0, sizeof(row));
    row.spellId = static_cast<int32_t>(lua_tonumber(L, 1));

    if (lua_isstring(L, 2)) {
        SStrCopy(row.texture, lua_tolstring(L, 2, nullptr), sizeof(row.texture));
    }

    row.location = static_cast<int32_t>(lua_tonumber(L, 3));
    row.scale = lua_isnumber(L, 4) ? static_cast<float>(lua_tonumber(L, 4)) : 1.0f;
    row.r = ColorArg(L, 5);
    row.g = ColorArg(L, 6);
    row.b = ColorArg(L, 7);
    row.classSet = static_cast<int32_t>(lua_tonumber(L, 8));

    for (uint32_t i = 0; i < 3; i++) {
        row.classMask[i] = static_cast<uint32_t>(lua_tonumber(L, 9 + i));
    }

    return 0;
}

// CenturionSpellAlert_ClearOverlays(): hides what is showing and forgets every row.
int32_t Script_ClearOverlays(lua_State* L) {
    Update(nullptr);
    s_numRows = 0;
    return 0;
}

// CenturionSpellAlert_Refresh(): sends the events again for everything that is active now (the
// frames were just built, or the rows just changed).
int32_t Script_Refresh(lua_State* L) {
    Update(nullptr);
    Update(ClntObjMgrGetActivePlayerObj());
    return 0;
}

// CenturionSpellAlert_GetActionSpell(action) -> the spell an action slot casts, for a spell or a
// macro that casts one; nil for anything else (Forever lights up those two kinds of button).
int32_t Script_GetActionSpell(lua_State* L) {
    int32_t action = lua_isnumber(L, 1) ? static_cast<int32_t>(lua_tonumber(L, 1)) : 0;
    const int32_t numSlots = sizeof(CGActionBar::m_slotActions) / sizeof(CGActionBar::m_slotActions[0]);

    if (action < 1 || action > numSlots) {
        return 0;
    }

    uint32_t slot = action - 1;
    uint32_t value = CGActionBar::m_slotActions[slot];
    int32_t petSpell = 0;
    int32_t spellId = 0;

    if (value && !(value & 0xF0000000)) {
        spellId = value;
    } else if (CGActionBar::IsMacro(slot) && CGActionBar::HasMacro(slot)) {
        spellId = CGActionBar::GetMacroSpell(slot, petSpell);
    }

    if (spellId <= 0 || petSpell) {
        return 0;
    }

    lua_pushnumber(L, spellId);
    return 1;
}

// CenturionSpellAlert_IsSpellOverlayed(spellID): C_SpellActivationOverlay.IsSpellOverlayed.
int32_t Script_IsSpellOverlayed(lua_State* L) {
    lua_pushboolean(L, lua_isnumber(L, 1) && IsOverlayed(static_cast<int32_t>(lua_tonumber(L, 1))));
    return 1;
}
}

void RegisterScriptFunctions() {
    s_numRows = 0;
    s_numGlows = 0;
    FrameScript_RegisterFunction("CenturionSpellAlert_AddOverlay", &Script_AddOverlay);
    FrameScript_RegisterFunction("CenturionSpellAlert_ClearOverlays", &Script_ClearOverlays);
    FrameScript_RegisterFunction("CenturionSpellAlert_Refresh", &Script_Refresh);
    FrameScript_RegisterFunction("CenturionSpellAlert_IsSpellOverlayed", &Script_IsSpellOverlayed);
    FrameScript_RegisterFunction("CenturionSpellAlert_GetActionSpell", &Script_GetActionSpell);
}

void UnregisterScriptFunctions() {
    s_numRows = 0;
    s_numGlows = 0;
    FrameScript_UnregisterFunction("CenturionSpellAlert_AddOverlay");
    FrameScript_UnregisterFunction("CenturionSpellAlert_ClearOverlays");
    FrameScript_UnregisterFunction("CenturionSpellAlert_Refresh");
    FrameScript_UnregisterFunction("CenturionSpellAlert_IsSpellOverlayed");
    FrameScript_UnregisterFunction("CenturionSpellAlert_GetActionSpell");
}

void OnPlayerAurasChanged(CGUnit_C* player) {
    if (s_numRows) {
        Update(player);
    }
}
}
