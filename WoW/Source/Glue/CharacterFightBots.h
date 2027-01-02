#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHTBOTS_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHTBOTS_H

#include <cstdint>

namespace PlayerbotData {
class Source;
}

// Claude FIGHT: what the realm's bots (WoW/Source/Playerbot) have to know of this client: its tables and the ground of
// the fight.
namespace CharacterFightBots {
    PlayerbotData::Source* Knowledge();

    // The creature a druid, a shaman or a sheep looks like, 0 for its own body.
    int32_t DisplayOf(int32_t form, int32_t raceID, bool sheep, bool owlkin);

    // Whether a spell is a blow with what one has in one's hands, or a shot.
    bool IsBlow(int32_t spellID);
    bool IsShot(int32_t spellID);

    // Whether whom it is cast at has to be in front.
    bool IsForward(int32_t spellID);

    // For the self-test.
    bool IsBackstab(int32_t spellID);
}

#endif
