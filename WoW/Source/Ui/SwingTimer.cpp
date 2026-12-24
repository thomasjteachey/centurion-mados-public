#include "WoW/Source/Ui/SwingTimer.h"
#include "Engine/Source/Event/Event.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Os/TimeManager.h"
#include "WoW/Source/DB/DBClient/DBCacheInstances.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/Magic/MagicClient/Spell_C.h"
#include "WoW/Source/Object/ItemStats.h"
#include "WoW/Source/Object/ObjectClient/Bag_C.h"
#include "WoW/Source/Object/ObjectClient/Item_C.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/GameUI.h"
#include "WoW/Source/Ui/SpellBookFrame.h"
#include "WoW/Source/Ui/Types.h"

namespace SwingTimer {
namespace {
constexpr int32_t kAutoShot = 75;
constexpr int32_t kWandShoot = 5019;
constexpr uint32_t kRangePollMs = 100;

// Range state as last told to Lua: -2 = nothing sent yet, -1 = no check could be made.
bool rangeEnabled[NumTypes];
int32_t rangeSent[NumTypes];
bool pollRegistered;
uint32_t lastPoll;

// The spell whose range is the player's ranged auto attack range.
int32_t RangedSpell() {
    if (HasSpell(static_cast<uint32_t>(kAutoShot))) {
        return kAutoShot;
    }
    if (HasSpell(static_cast<uint32_t>(kWandShoot))) {
        return kWandShoot;
    }
    return 0;
}

float SwingSeconds(CGPlayer_C* player, int32_t type) {
    const uint32_t ms = type == Ranged ? player->m_unit->m_unitFieldRangedattacktime
                                       : player->m_unit->m_unitFieldBaseattacktime[type == OffHand ? 1 : 0];
    return ms / 1000.0f;
}

void SignalSwing(int32_t type) {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    if (!player) {
        return;
    }
    const float seconds = SwingSeconds(player, type);
    if (seconds > 0.0f) {
        FrameScript_SignalEvent(SCRIPT_EVENT_PLAYER_SWING, "%f%d", static_cast<double>(seconds), type);
    }
}

// 1 = the target is in range of that auto attack, 0 = it is not, -1 = no check can be made
// (no target, the target can't be attacked, or no ranged attack is known).
int32_t RangeState(int32_t type) {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    if (!player || !CGGameUI::m_lockedTarget) {
        return -1;
    }
    CGUnit_C* target = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(CGGameUI::m_lockedTarget, TYPEMASK_UNIT, __FILE__, __LINE__));
    if (!target || target == player || !player->CanAttack(target)) {
        return -1;
    }
    if (type != Ranged) {
        return player->IsInMeleeRange(target) ? 1 : 0;
    }
    const int32_t spell = RangedSpell();
    if (!spell) {
        return -1;
    }
    float minRange = 0.0f;
    float maxRange = 0.0f;
    Spell_C::GetSpellRange(player, spell, &minRange, &maxRange, target);
    const C3Vector toTarget = target->GetPosition() - player->GetPosition();
    const float distanceSq = toTarget.x * toTarget.x + toTarget.y * toTarget.y + toTarget.z * toTarget.z;
    return distanceSq <= maxRange * maxRange && distanceSq >= minRange * minRange ? 1 : 0;
}

void SendRange(int32_t type) {
    const int32_t state = RangeState(type);
    if (state == rangeSent[type]) {
        return;
    }
    rangeSent[type] = state;
    FrameScript_SignalEvent(SCRIPT_EVENT_PLAYER_SWING_RANGE_UPDATE, "%d%b%b", type, state == 1, state >= 0);
}

int32_t PollRange(const void*, void*) {
    const uint32_t now = OsGetAsyncTimeMs();
    if (now - lastPoll < kRangePollMs) {
        return 1;
    }
    lastPoll = now;
    for (int32_t type = 0; type < NumTypes; type++) {
        if (rangeEnabled[type]) {
            SendRange(type);
        }
    }
    return 1;
}

void UpdatePoll() {
    const bool wanted = rangeEnabled[MainHand] || rangeEnabled[OffHand] || rangeEnabled[Ranged];
    if (wanted == pollRegistered) {
        return;
    }
    pollRegistered = wanted;
    if (wanted) {
        EventRegister(EVENT_ID_IDLE, PollRange);
    } else {
        EventUnregister(EVENT_ID_IDLE, PollRange);
    }
}

bool SwingTypeArg(lua_State* L, int32_t& type) {
    if (!lua_isnumber(L, 1)) {
        return false;
    }
    type = static_cast<int32_t>(lua_tonumber(L, 1));
    return type >= 0 && type < NumTypes;
}

// CenturionSwingTimer_EnableRangeCheck(swingType, enable): C_SwingTimer.EnableRangeCheck.
int32_t Script_EnableRangeCheck(lua_State* L) {
    int32_t type;
    if (!SwingTypeArg(L, type)) {
        return luaL_error(L, "Usage: CenturionSwingTimer_EnableRangeCheck(swingType, enable)");
    }
    rangeEnabled[type] = lua_toboolean(L, 2) != 0;
    rangeSent[type] = -2;
    UpdatePoll();
    return 0;
}

// CenturionSwingTimer_IsTargetWithinSwingRange(swingType) -> true | false | nil:
// C_SwingTimer.IsTargetWithinSwingRange. Nil means no check could be made.
int32_t Script_IsTargetWithinSwingRange(lua_State* L) {
    int32_t type;
    if (!SwingTypeArg(L, type)) {
        return luaL_error(L, "Usage: CenturionSwingTimer_IsTargetWithinSwingRange(swingType)");
    }
    const int32_t state = RangeState(type);
    if (state < 0) {
        lua_pushnil(L);
    } else {
        lua_pushboolean(L, state);
    }
    return 1;
}

// CenturionSwingTimer_GetRangedWeaponSpeed() -> the ranged weapon's own speed in seconds, before
// haste, or nil without one. The swing timer places its Auto Shot and Multi-Shot lines with it.
int32_t Script_GetRangedWeaponSpeed(lua_State* L) {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    uint32_t delay = 0;

    if (player) {
        CGItem_C* item = static_cast<CGItem_C*>(ClntObjMgrObjectPtr(WOWGUID{ player->m_bag.GetItemGuid(17) }, TYPEMASK_ITEM, __FILE__, __LINE__));

        if (item) {
            ItemStats_C* stats = g_itemDBCache.GetRecord(item->m_obj->m_entryID, player->m_obj->m_guid, nullptr, nullptr, false);

            if (stats) {
                delay = stats->m_delay;
            }
        }
    }

    if (delay) {
        lua_pushnumber(L, delay / 1000.0);
    } else {
        lua_pushnil(L);
    }

    return 1;
}
}

void RegisterScriptFunctions() {
    for (int32_t type = 0; type < NumTypes; type++) {
        rangeEnabled[type] = false;
        rangeSent[type] = -2;
    }
    UpdatePoll();
    FrameScript_RegisterFunction("CenturionSwingTimer_EnableRangeCheck", &Script_EnableRangeCheck);
    FrameScript_RegisterFunction("CenturionSwingTimer_IsTargetWithinSwingRange", &Script_IsTargetWithinSwingRange);
    FrameScript_RegisterFunction("CenturionSwingTimer_GetRangedWeaponSpeed", &Script_GetRangedWeaponSpeed);
}

void UnregisterScriptFunctions() {
    for (int32_t type = 0; type < NumTypes; type++) {
        rangeEnabled[type] = false;
    }
    UpdatePoll();
    FrameScript_UnregisterFunction("CenturionSwingTimer_EnableRangeCheck");
    FrameScript_UnregisterFunction("CenturionSwingTimer_IsTargetWithinSwingRange");
    FrameScript_UnregisterFunction("CenturionSwingTimer_GetRangedWeaponSpeed");
}

void OnPlayerAttackRound(uint32_t hitInfo) {
    SignalSwing(hitInfo & 0x4 ? OffHand : MainHand);
}

void OnPlayerSpellGo(int32_t spellId) {
    SpellRec spell;
    if (!g_spellDB.GetRecord(spellId, &spell)) {
        return;
    }
    if (spell.m_attributesExB & 0x20) {
        // Auto-repeat: Auto Shot and wand Shoot.
        SignalSwing(Ranged);
    } else if (spell.m_attributes & 0x404) {
        // "On next swing" strikes (Heroic Strike, Maul, Raptor Strike) replace the main hand swing.
        SignalSwing(MainHand);
    }
}
}
