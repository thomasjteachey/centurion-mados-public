#pragma once

#include <cstdint>

class CDataStore;

// The victory podium: up to three players of the winning side beside the final scoreboard. The server names
// them, and says what they look like, behind the score rows of a finished match (BattlegroundPodium.h in the
// server's source). A server that does not leaves the scoreboard as it always was.
//
// The panel itself is Gameplay/Realm/Modules/CenturionVictoryPodium.lua. It uses the frame type
// "VictoryPodiumModel", a dressing room that can wear a look the server sent, and these functions:
//   CenturionPodium_GetNumPlaces()          -> 0 to 3
//   CenturionPodium_GetPlace(place)         -> name, class token, reason, value (place 1 = middle)
//   CenturionPodium_SetPlace(frame, place)  dresses the frame as that winner (0 empties it)
//   CenturionPodium_PlayEmote(frame, animation) -> its length in seconds, nil when the model has none
namespace VictoryPodium {
// The rest of MSG_PVP_LOG_DATA, after its last score row.
void Read(CDataStore* msg, bool matchOver);

void RegisterCVars();
void RegisterFrames();
void RegisterScriptFunctions();
void UnregisterScriptFunctions();
}
