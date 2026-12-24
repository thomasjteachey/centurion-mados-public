#include "CGCooldown.h"
#include <cstdint>
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/FrameScript/FrameScript_Object.h"
#include "Engine/Source/Frame/CSimpleRender.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/FrameXML/LoadXML.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"

// VERIFY: a013e686 manual
// OFFSET: 0x005EC9A0
static int32_t Script_SetReverse(lua_State* L) {
    CGCooldown* cooldown = static_cast<CGCooldown*>(FrameScript_GetObjectThis(L, CGCooldown::GetObjectType()));
    cooldown->m_reverse = StringToBOOL(L, 2, 1);
    return 0;
}

// VERIFY: 6a92da70 manual
// OFFSET: 0x005EC9F0
static int32_t Script_GetReverse(lua_State* L) {
    CGCooldown* cooldown = static_cast<CGCooldown*>(FrameScript_GetObjectThis(L, CGCooldown::GetObjectType()));
    lua_pushboolean(L, cooldown->m_reverse);
    return 1;
}

// VERIFY: 7b0d18d4 manual
// OFFSET: 0x005ECA30
static int32_t Script_SetDrawEdge(lua_State* L) {
    CGCooldown* cooldown = static_cast<CGCooldown*>(FrameScript_GetObjectThis(L, CGCooldown::GetObjectType()));
    cooldown->m_drawEdge = StringToBOOL(L, 2, 1);
    cooldown->NotifyDrawLayerChanged(3);
    return 0;
}

// VERIFY: 776af0bc manual
// OFFSET: 0x005ECA80
static int32_t Script_GetDrawEdge(lua_State* L) {
    CGCooldown* cooldown = static_cast<CGCooldown*>(FrameScript_GetObjectThis(L, CGCooldown::GetObjectType()));
    lua_pushboolean(L, cooldown->m_drawEdge);
    return 1;
}

// VERIFY: 4ca46386 manual
// OFFSET: 0x005ECE80
static int32_t Script_SetCooldown(lua_State* L) {
    CGCooldown* cooldown = static_cast<CGCooldown*>(FrameScript_GetObjectThis(L, CGCooldown::GetObjectType()));

    if (!lua_isnumber(L, 2) || !lua_isnumber(L, 3)) {
        const char* name = cooldown->GetName();
        luaL_error(L, "Usage: %s:SetCooldown(start, duration)", name ? name : "<unnamed>");
        return 0;
    }

    // GetTime uses an unsigned millisecond clock. Also accept starts computed
    // from an expiry and duration on the other side of its 32-bit wrap.
    double startMs = lua_tonumber(L, 2) * 1000.0;
    uint32_t start = (startMs >= -4294967296.0 && startMs < 8589934592.0)
        ? static_cast<uint32_t>(static_cast<int64_t>(startMs)) : 0;
    int32_t duration = static_cast<int32_t>(lua_tonumber(L, 3) * 1000.0);
    cooldown->SetCooldown(start, duration);
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Centurion: WoW Forever's Cooldown methods (FrameAPICooldownDocumentation.lua).
// ---------------------------------------------------------------------------------------------

static CGCooldown* This(lua_State* L) {
    return static_cast<CGCooldown*>(FrameScript_GetObjectThis(L, CGCooldown::GetObjectType()));
}

static int32_t Script_Clear(lua_State* L) {
    This(L)->Clear();
    return 0;
}

static int32_t Script_SetHideCountdownNumbers(lua_State* L) {
    CGCooldown* cooldown = This(L);
    cooldown->m_hideCountdownNumbers = StringToBOOL(L, 2, 0) != 0;
    cooldown->UpdateCountdown();
    return 0;
}

static int32_t Script_GetHideCountdownNumbers(lua_State* L) {
    lua_pushboolean(L, This(L)->m_hideCountdownNumbers);
    return 1;
}

static int32_t Script_SetCountdownFont(lua_State* L) {
    CGCooldown* cooldown = This(L);

    if (!lua_isstring(L, 2)) {
        const char* name = cooldown->GetName();
        return luaL_error(L, "Usage: %s:SetCountdownFont(fontName)", name ? name : "<unnamed>");
    }

    cooldown->SetCountdownFont(lua_tolstring(L, 2, nullptr));
    return 0;
}

static int32_t Script_GetCountdownFontString(lua_State* L) {
    CSimpleFontString* fontString = This(L)->GetCountdownFontString();

    if (!fontString) {
        lua_pushnil(L);
        return 1;
    }

    if (!fontString->m_luaRegistered) {
        fontString->RegisterScriptObject(nullptr);
    }

    lua_rawgeti(L, LUA_REGISTRYINDEX, fontString->m_luaObjectRef);
    return 1;
}

static int32_t Script_SetCountdownAbbrevThreshold(lua_State* L) {
    CGCooldown* cooldown = This(L);
    cooldown->m_countdownAbbrevThreshold = static_cast<float>(lua_tonumber(L, 2));
    cooldown->UpdateCountdown();
    return 0;
}

static int32_t Script_GetCountdownAbbrevThreshold(lua_State* L) {
    lua_pushnumber(L, This(L)->m_countdownAbbrevThreshold);
    return 1;
}

static int32_t Script_SetCountdownMillisecondsThreshold(lua_State* L) {
    CGCooldown* cooldown = This(L);
    cooldown->m_countdownMillisecondsThreshold = static_cast<float>(lua_tonumber(L, 2));
    cooldown->UpdateCountdown();
    return 0;
}

static int32_t Script_GetCountdownMillisecondsThreshold(lua_State* L) {
    lua_pushnumber(L, This(L)->m_countdownMillisecondsThreshold);
    return 1;
}

static int32_t Script_SetMinimumCountdownDuration(lua_State* L) {
    CGCooldown* cooldown = This(L);
    double milliseconds = lua_tonumber(L, 2);
    cooldown->m_minCountdownMs = milliseconds > 0.0 ? static_cast<uint32_t>(milliseconds) : 0;
    cooldown->UpdateCountdown();
    return 0;
}

static int32_t Script_GetMinimumCountdownDuration(lua_State* L) {
    lua_pushnumber(L, This(L)->m_minCountdownMs);
    return 1;
}

// A cooldown that was set and has not run out. A hidden frame still counts: the loss-of-control
// alert hides its sweep while it opens and asks this to know whether to bring it back.
static bool Running(const CGCooldown* cooldown) {
    return !cooldown->m_flashing && cooldown->m_duration && OsGetAsyncTimeMs() - cooldown->m_startTime < cooldown->m_duration;
}

// start and duration in milliseconds, as Forever returns them; 0, 0 when no cooldown is shown.
static int32_t Script_GetCooldownTimes(lua_State* L) {
    CGCooldown* cooldown = This(L);
    bool running = Running(cooldown);
    lua_pushnumber(L, running ? cooldown->m_startTime : 0);
    lua_pushnumber(L, running ? cooldown->m_duration : 0);
    return 2;
}

static int32_t Script_GetCooldownDuration(lua_State* L) {
    CGCooldown* cooldown = This(L);
    lua_pushnumber(L, Running(cooldown) ? cooldown->m_duration : 0);
    return 1;
}

static int32_t Script_SetSwipeColor(lua_State* L) {
    CGCooldown* cooldown = This(L);

    if (!lua_isnumber(L, 2) || !lua_isnumber(L, 3) || !lua_isnumber(L, 4)) {
        const char* name = cooldown->GetName();
        return luaL_error(L, "Usage: %s:SetSwipeColor(r, g, b [, a])", name ? name : "<unnamed>");
    }

    auto channel = [L](int32_t index, double fallback) {
        double value = lua_isnumber(L, index) ? lua_tonumber(L, index) : fallback;
        value = value < 0.0 ? 0.0 : (value > 1.0 ? 1.0 : value);
        return static_cast<uint8_t>(value * 255.0 + 0.5);
    };

    cooldown->m_swipeColor = CImVector(channel(4, 0.0), channel(3, 0.0), channel(2, 0.0), channel(5, 1.0));
    cooldown->UpdateColors();
    return 0;
}

static int32_t Script_SetDrawSwipe(lua_State* L) {
    CGCooldown* cooldown = This(L);
    cooldown->m_drawSwipe = StringToBOOL(L, 2, 0) != 0;
    cooldown->NotifyDrawLayerChanged(2);
    return 0;
}

static int32_t Script_GetDrawSwipe(lua_State* L) {
    lua_pushboolean(L, This(L)->m_drawSwipe);
    return 1;
}

static int32_t Script_SetDrawBling(lua_State* L) {
    CGCooldown* cooldown = This(L);
    cooldown->m_drawBling = StringToBOOL(L, 2, 0) != 0;
    cooldown->NotifyDrawLayerChanged(2);
    return 0;
}

static int32_t Script_GetDrawBling(lua_State* L) {
    lua_pushboolean(L, This(L)->m_drawBling);
    return 1;
}

static int32_t Script_SetEdgeTexture(lua_State* L) {
    CGCooldown* cooldown = This(L);

    if (!lua_isstring(L, 2)) {
        const char* name = cooldown->GetName();
        return luaL_error(L, "Usage: %s:SetEdgeTexture(texture)", name ? name : "<unnamed>");
    }

    cooldown->SetEdgeTexture(lua_tolstring(L, 2, nullptr));
    return 0;
}

// VERIFY: 8c9950ea auto
// OFFSET: 0x005EBE30
void CGCooldown::DestroyScriptMetaTable() {
    luaL_unref(FrameScript_GetContext(), LUA_REGISTRYINDEX, CGCooldown::s_metatable);
    CGCooldown::s_metatable = LUA_NOREF;
}

// VERIFY: 61b90397 auto
// OFFSET: 0x005ECAC0
void CGCooldown::CreateScriptMetaTable() {
    CGCooldown::s_metatable = FrameScript_Object::CreateScriptMetaTable(FrameScript_GetContext(), &CGCooldown::RegisterScriptMethods);
}

// STATIC: 0x00AD13A4
static FrameScript_Method s_ScriptMethods[] = {
    { "SetCooldown", &Script_SetCooldown },
    { "SetReverse", &Script_SetReverse },
    { "GetReverse", &Script_GetReverse },
    { "SetDrawEdge", &Script_SetDrawEdge },
    { "GetDrawEdge", &Script_GetDrawEdge },
    { "Clear", &Script_Clear },
    { "SetHideCountdownNumbers", &Script_SetHideCountdownNumbers },
    { "GetHideCountdownNumbers", &Script_GetHideCountdownNumbers },
    { "SetCountdownFont", &Script_SetCountdownFont },
    { "GetCountdownFontString", &Script_GetCountdownFontString },
    { "SetCountdownAbbrevThreshold", &Script_SetCountdownAbbrevThreshold },
    { "GetCountdownAbbrevThreshold", &Script_GetCountdownAbbrevThreshold },
    { "SetCountdownMillisecondsThreshold", &Script_SetCountdownMillisecondsThreshold },
    { "GetCountdownMillisecondsThreshold", &Script_GetCountdownMillisecondsThreshold },
    { "SetMinimumCountdownDuration", &Script_SetMinimumCountdownDuration },
    { "GetMinimumCountdownDuration", &Script_GetMinimumCountdownDuration },
    { "GetCooldownTimes", &Script_GetCooldownTimes },
    { "GetCooldownDuration", &Script_GetCooldownDuration },
    { "SetSwipeColor", &Script_SetSwipeColor },
    { "SetDrawSwipe", &Script_SetDrawSwipe },
    { "GetDrawSwipe", &Script_GetDrawSwipe },
    { "SetDrawBling", &Script_SetDrawBling },
    { "GetDrawBling", &Script_GetDrawBling },
    { "SetEdgeTexture", &Script_SetEdgeTexture },
};

// VERIFY: 778d16d5 auto
// OFFSET: 0x005EBE10
void CGCooldown::RegisterScriptMethods(lua_State* L) {
    CSimpleFrame::RegisterScriptMethods(L);
    FrameScript_Object::FillScriptMethodTable(L, s_ScriptMethods, sizeof(s_ScriptMethods) / sizeof(s_ScriptMethods[0]));
}
