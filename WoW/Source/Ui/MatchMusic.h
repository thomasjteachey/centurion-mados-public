#pragma once

// Match music: what the Lua module (Gameplay/Realm/Modules/CenturionMatchMusic.lua) needs from the client.
// The module works out how the match is going from the scores and flags the server already sends to
// everybody in it, and picks the track; this side reads the world states and hands the track to the sound
// interface. CVar matchMusic (GameUI_CVar.cpp): 1 = on.
namespace MatchMusic {
void RegisterScriptFunctions();
void UnregisterScriptFunctions();
}
