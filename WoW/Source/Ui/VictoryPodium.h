#pragma once

#include <cstdint>

class CDataStore;
class CGCamera;
class CGObject_C;
class C3Vector;
struct WOWGUID;
struct lua_State;

// What Centurion's server adds to the scoreboard, behind its score rows (BattlegroundPodium.h in the server's
// source). A server that does not leaves the scoreboard as it always was.
//
// How long everybody kept enemies in hard crowd control is one more column. It stands behind the battleground's
// own ones, so the stock scoreboard shows and sorts it without knowing.
//
// The victory podium is the three best players of the winning side, in the world: they stand on a podium at a spot
// of the match's own map, the camera looks at them, and nobody else is to be seen. Nobody has gone anywhere. The
// server says what the three look like and where the podium is, and every client puts that up for itself, with
// stand-ins that only it knows of; the camera and everybody else are merely shown differently until it is taken
// down. So whatever ends it (leaving, the match closing, a lost connection) leaves nothing to put right.
//
// When it is put up and taken down, and the words and buttons, are
// Gameplay/Realm/Modules/CenturionVictoryPodium.lua, with these functions:
//   CenturionPodium_GetNumPlaces()           -> 0 to 3, how many winners the server has sent
//   CenturionPodium_GetPlace(place)          -> name, class token, reason, value, title (place 1 = the best)
//   CenturionPodium_Show(show)               puts it up, or takes it down
//   CenturionPodium_IsReady()                -> true once everything to be seen there is loaded
//   CenturionPodium_SetView(left, right)     the part of the screen the podium is to be seen in, 0 to 1
//   CenturionPodium_GetAnchor(place)         -> x, y on the screen, 0 to 1, of the upper edge of that winner's step
//   CenturionPodium_GetHead(place)           -> x, y on the screen likewise, a little above that winner's head
//   CenturionPodium_Emote(place, emote)      by its number in Emotes.dbc
namespace VictoryPodium {
// The rest of MSG_PVP_LOG_DATA, after its last score row.
void Read(CDataStore* msg, bool matchOver);

// The columns behind the battleground's own: 1 when the server sent the hard control times, or 0.
uint32_t ExtraColumns();
// GetBattlefieldStatInfo's three values for that column.
int32_t PushColumnInfo(lua_State* L);

// The world frame's, in this order, every frame.
void Frame();
int32_t Pose(CGObject_C* object, int32_t visible);
void PlaceCamera(CGCamera* camera);
void PlaceWorld(C3Vector* position);
// While it is up there is nobody to be targeted.
bool IsUp();
bool IsStandIn(const WOWGUID& guid);
// Out of the world.
void Leave();

void RegisterCVars();
void RegisterScriptFunctions();
void UnregisterScriptFunctions();
}
