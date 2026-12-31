#include "WoW/Source/Ui/MatchMusic.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/SoundEngine/SoundEngine.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/SoundInterface/SoundInterface2.h"
#include "WoW/Source/SoundInterface/SoundInterface2Internal.h"
#include "WoW/Source/Ui/CGWorldStateInfo.h"
#include "WoW/Source/Ui/GameUI.h"

namespace MatchMusic {
namespace {
// map = CenturionMatchMusic_GetMap()
int32_t Script_GetMap(lua_State* L) {
    lua_pushnumber(L, CGGameUI::m_iCurrentMapID);
    return 1;
}

// value = CenturionMatchMusic_GetWorldState(id); 0 for one the server never sent
int32_t Script_GetWorldState(lua_State* L) {
    lua_pushnumber(L, GetWorldState(static_cast<int32_t>(luaL_checknumber(L, 1))));
    return 1;
}

// CenturionMatchMusic_Play(soundKit, why): the track over the zone's own music; 0 gives the zone's back.
int32_t Script_Play(lua_State* L) {
    const int32_t soundKitId = static_cast<int32_t>(luaL_checknumber(L, 1));
    const char* why = luaL_optlstring(L, 2, "", nullptr);
    const VSOUNDKITDEF* kit = SI2::GetSoundKitDef(soundKitId);

    SI2::SetMatchMusic(kit ? soundKitId : 0);
    SE2::Log_Write("Match music: %s, %d %s", why, soundKitId, kit ? kit->m_name : "the zone's own");
    return 0;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// kit, name, file = MadosQAMusic(): what the sound engine is playing as zone music now
int32_t Script_QaMusic(lua_State* L) {
    const int32_t soundKitId = SI2::GetZoneMusicPlaying();
    const VSOUNDKITDEF* kit = SI2::GetSoundKitDef(soundKitId);

    lua_pushnumber(L, soundKitId);
    lua_pushstring(L, kit ? kit->m_name : "");
    lua_pushstring(L, kit && kit->m_lastIndex >= 0 ? kit->m_files[kit->m_lastIndex] : "");
    return 3;
}
#endif
}

void RegisterScriptFunctions() {
    FrameScript_RegisterFunction("CenturionMatchMusic_GetMap", &Script_GetMap);
    FrameScript_RegisterFunction("CenturionMatchMusic_GetWorldState", &Script_GetWorldState);
    FrameScript_RegisterFunction("CenturionMatchMusic_Play", &Script_Play);
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQAMusic", &Script_QaMusic);
#endif
}

void UnregisterScriptFunctions() {
    // The module that would take the track off again is going.
    SI2::SetMatchMusic(0);
    FrameScript_UnregisterFunction("CenturionMatchMusic_GetMap");
    FrameScript_UnregisterFunction("CenturionMatchMusic_GetWorldState");
    FrameScript_UnregisterFunction("CenturionMatchMusic_Play");
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_UnregisterFunction("MadosQAMusic");
#endif
}
}
