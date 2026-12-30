#pragma once

#include <cstdint>

class CDataStore;
struct lua_State;

// What Centurion's server adds to the scoreboard, behind its score rows (BattlegroundPodium.h in the server's
// source). A server that does not leaves the scoreboard as it always was.
//
// How long everybody kept enemies in hard crowd control is one more column. It stands behind the battleground's
// own ones, so the stock scoreboard shows and sorts it without knowing.
//
// The victory podium is the three best players of the winning side, beside the final scoreboard: the server ranks
// them and says what they look like.
//
// The panel itself is Gameplay/Realm/Modules/CenturionVictoryPodium.lua. It uses the frame type
// "VictoryPodiumModel", a dressing room that can wear a look the server sent, and these functions:
//   CenturionPodium_GetNumPlaces()          -> 0 to 3
//   CenturionPodium_GetPlace(place)         -> name, class token, reason, value (place 1 = the best)
//   CenturionPodium_SetPlace(frame, place)  dresses the frame as that winner (0 empties it)
//   CenturionPodium_PlayEmote(frame, animation) -> its length in seconds, nil when the model has none
namespace VictoryPodium {
// The rest of MSG_PVP_LOG_DATA, after its last score row.
void Read(CDataStore* msg, bool matchOver);

// The columns behind the battleground's own: 1 when the server sent the hard control times, or 0.
uint32_t ExtraColumns();
// GetBattlefieldStatInfo's three values for that column.
int32_t PushColumnInfo(lua_State* L);

void RegisterCVars();
void RegisterFrames();
void RegisterScriptFunctions();
void UnregisterScriptFunctions();
}
