#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHTMEMORY_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHTMEMORY_H

#include <cstdint>
#include <vector>

class CHARACTER_INFO;

// Claude FIGHT: what the fight behind the character screen remembers from one start of the game to the next, so that it can
// be made ready behind the login screen: who was in the character list last time, and whether making ready went well.
namespace CharacterFightMemory {
    // Notes down the list that is on the character screen now.
    void Keep();

    // The list noted down last; false if there is none.
    bool Recall(std::vector<CHARACTER_INFO>& list);

    // Whether the noted list is of the account and realm that are logged in now.
    bool Fits();

    // A computer that cannot take the loading behind the login screen would never get past it. So every attempt is noted
    // down before it begins and crossed out when it has ended well. After two that did not this build makes no more.
    bool MayTry();
    void Began();
    void EndedWell();
}

#endif
