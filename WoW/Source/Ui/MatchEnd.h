#pragma once

#include "WoW/Source/Object/ObjectClient/PlayOfTheGame.h"
#include "WoW/Source/Ui/VictoryPodium.h"

// Centurion: what is to be seen once a match is decided, the Play of the Game and then the victory podium. Both look at
// some other place, at stand-ins that only this client knows of, so the rest of the client has to treat both alike.
namespace MatchEnd {

// The camera is somewhere else: so are the ears, and there is nobody to be targeted.
inline bool Showing() {
    return PlayOfTheGame::Showing() || VictoryPodium::IsUp();
}

// Somebody who is nobody: not in the combat log or the damage meter, not among the arena's opponents.
inline bool IsStandIn(const WOWGUID& guid) {
    return PlayOfTheGame::IsStandIn(guid) || VictoryPodium::IsStandIn(guid);
}

}
