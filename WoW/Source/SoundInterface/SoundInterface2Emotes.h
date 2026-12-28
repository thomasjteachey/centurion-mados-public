#ifndef WOW_SOURCE_SOUNDINTERFACE_SOUNDINTERFACE2EMOTES_H
#define WOW_SOURCE_SOUNDINTERFACE_SOUNDINTERFACE2EMOTES_H

#include <cstddef>
#include <cstdint>

struct TEXTEMOTELOOKUP {
    static constexpr uint32_t kRaceSlots = 32; // Claude RACES: 22 stock, see CCharacterCreation::kRaceSlots
    int32_t m_soundIds[kRaceSlots][2];
    int32_t m_emotesTextId;

    TEXTEMOTELOOKUP();
};

#endif
