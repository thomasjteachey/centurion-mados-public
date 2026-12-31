#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHTTALENTS_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHTTALENTS_H

#include <cstdint>
#include <vector>

struct WOWGUID;

// Claude FIGHT: the talents of the account's own characters. The character list has no room for them, so the client asks
// for them as soon as it has the list (the server's Miscellaneous/CharacterScreen.h, "TALENTS"). The last answer is kept in
// a file for a fight that begins before the next one is there, and for a realm that does not answer.
namespace CharacterFightTalents {
    void Ask();

    // The spells of the talents a character has in its active spec; empty if nobody knows.
    const std::vector<int32_t>& Of(const WOWGUID& guid);
}

#endif
