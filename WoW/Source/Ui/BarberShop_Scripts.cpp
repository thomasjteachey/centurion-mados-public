#include "WoW/Common/ComponentCore/EyeColors.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Source/Object/Player.h"
#include "BarberShop.h"
#include <cstdint>
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/FrameScript/FrameScript_Object.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/FrameXML/LoadXML.h"
#include "WoW/Source/DB/Rec/BarberShopStyleRec.h"
#include "WoW/Source/Magic/MagicClient/Spell_C.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"

// VERIFY: 350bfeb0 auto
// OFFSET: 0x0052E4F0
static int32_t Script_CanAlterSkin(lua_State* L) {
    lua_pushboolean(L, CGBarberShop::m_currentSkinColor != 0);
    return 1;
}

static int32_t Script_GetBarberEyeColor(lua_State* L) {
    auto* player = CGBarberShop::m_barberShopEnabled ? ClntObjMgrGetActivePlayerObj() : nullptr;
    auto* character = player ? player->m_characterComponent : nullptr;
    uint32_t const count = character ? character->EyeColorCount() : 0;
    if (!count) return 0;
    uint32_t const current = character->EffectiveEyeColor();
    int const index = luaL_optint(L, 1, int(current));
    if (index <= 0 || index > int(count)) return 0;
    auto const& p = character->m_data.m_preferences;
    uint32_t const rgb = EyeColors::For(p.m_raceID).rgb[index - 1];
    lua_pushinteger(L, current);
    lua_pushinteger(L, count);
    lua_pushinteger(L, rgb);
    lua_pushinteger(L, p.m_raceID == 1 && index == 19 ? 0x5c836c : rgb);
    lua_pushboolean(L, CGBarberShop::IsCurrentStyle(4));
    return 5;
}

// VERIFY: edda00c4 manual
// OFFSET: 0x0052E850
static int32_t Script_GetBarberShopStyleInfo(lua_State* L) {
    if (!CGBarberShop::m_barberShopEnabled) {
        return 0;
    }

    if (!lua_isnumber(L, 1)) {
        luaL_error(L, "Usage: GetBarberShopInfo(type)");
        return 0;
    }

    uint32_t index = static_cast<uint32_t>(lua_tonumber(L, 1)) - 1;

    if (index > 3) {
        return 0;
    }

    if (index == 3 && !CGBarberShop::m_currentSkinColor) {
        return 0;
    }

    int32_t cost;

    if (index == 1) {
        lua_pushnil(L);
        lua_pushnil(L);
        float value = GetGameTableValue(0, ClntObjMgrGetActivePlayerObj()->m_unit->m_unitFieldLevel - 1, 0) * 0.5f;
        cost = static_cast<int32_t>(value);
    } else {
        const BarberShopStyleRec* style = CGBarberShop::GetCurrentStyle(index);
        lua_pushstring(L, style->m_displayName);
        lua_pushstring(L, style->m_description);
        float value = GetGameTableValue(0, ClntObjMgrGetActivePlayerObj()->m_unit->m_unitFieldLevel - 1, 0) * style->m_costModifier;
        cost = static_cast<int32_t>(value);
    }

    lua_pushinteger(L, cost);

    if (CGBarberShop::IsCurrentStyle(index)) {
        lua_pushnumber(L, 1.0);
    } else {
        lua_pushnil(L);
    }

    return 4;
}

// VERIFY: 1b6918c6 auto
// OFFSET: 0x0052ED60
static int32_t Script_GetBarberShopTotalCost(lua_State* L) {
    lua_pushinteger(L, CGBarberShop::GetTotalCost());
    return 1;
}

// VERIFY: ed3c2281 auto
// OFFSET: 0x0052ED80
static int32_t Script_CancelBarberShop(lua_State* L) {
    CGBarberShop::DisableBarberShop();
    return 0;
}

// VERIFY: 8d6f7910 auto
// OFFSET: 0x0052EEF0
static int32_t Script_ApplyBarberShopStyle(lua_State* L) {
    CGBarberShop::ApplyAppearanceChange();
    return 0;
}

// VERIFY: 600e509f auto
// OFFSET: 0x0052F900
static int32_t Script_BarberShopReset(lua_State* L) {
    CGBarberShop::Reset();
    return 1;
}

// VERIFY: 969003f7 manual
// OFFSET: 0x0052FDD0
static int32_t Script_SetNextBarberShopStyle(lua_State* L) {
    if (!lua_isnumber(L, 1)) {
        luaL_error(L, "Usage: SetNextBarberShopStyle(type[, backward])");
        return 0;
    }

    uint32_t index = static_cast<uint32_t>(lua_tonumber(L, 1)) - 1;

    if (index <= 4 && (index != 3 || CGBarberShop::m_currentSkinColor)) {
        bool backward = StringToBOOL(L, 2, 0) != 0;
        CGBarberShop::SetNextBarberShopStyle(index, backward, static_cast<uint32_t>(luaL_optint(L, 3, 0)));
    }

    return 0;
}

// VERIFY: 270ee40e auto
// OFFSET: 0x0052E9B0
static int32_t Script_GetHairCustomization(lua_State* L) {
    lua_pushstring(L, CGPlayer_C::GetHairCustomizationName());
    return 1;
}

// VERIFY: eceedfeb auto
// OFFSET: 0x0052E9D0
static int32_t Script_GetFacialHairCustomization(lua_State* L) {
    lua_pushstring(L, CGPlayer_C::GetFacialHairCustomizationName());
    return 1;
}

// STATIC: 0x00ACC790
static FrameScript_Method s_ScriptFunctions[] = {
    { "GetBarberEyeColor", &Script_GetBarberEyeColor },
    { "GetBarberShopStyleInfo", &Script_GetBarberShopStyleInfo },
    { "SetNextBarberShopStyle", &Script_SetNextBarberShopStyle },
    { "GetBarberShopTotalCost", &Script_GetBarberShopTotalCost },
    { "ApplyBarberShopStyle", &Script_ApplyBarberShopStyle },
    { "CancelBarberShop", &Script_CancelBarberShop },
    { "GetHairCustomization", &Script_GetHairCustomization },
    { "GetFacialHairCustomization", &Script_GetFacialHairCustomization },
    { "BarberShopReset", &Script_BarberShopReset },
    { "CanAlterSkin", &Script_CanAlterSkin },
};

// VERIFY: 5397546f auto
// OFFSET: 0x0052E520
void CGBarberShop::RegisterScriptFunctions() {
    for (uint32_t i = 0; i < sizeof(s_ScriptFunctions) / sizeof(s_ScriptFunctions[0]); i++) {
        FrameScript_RegisterFunction(s_ScriptFunctions[i].m_name, s_ScriptFunctions[i].m_method);
    }
}

// VERIFY: 86a5e76c auto
// OFFSET: 0x0052E550
void CGBarberShop::UnregisterScriptFunctions() {
    for (uint32_t i = 0; i < sizeof(s_ScriptFunctions) / sizeof(s_ScriptFunctions[0]); i++) {
        FrameScript_UnregisterFunction(s_ScriptFunctions[i].m_name);
    }
}
