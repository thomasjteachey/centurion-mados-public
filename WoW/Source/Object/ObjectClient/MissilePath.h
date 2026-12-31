#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_MISSILEPATH_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_MISSILEPATH_H

#include <cstdint>
#include "Engine/Source/Base/CDataStore.h"

// Centurion: the way a missile really takes. For some spells (Sniper Shot) the realm walks the arrow over the ground, up
// slopes and off ledges, and hits what stands on that way. It sends the heights of that walk behind everything else in
// SMSG_SPELL_GO (WorldPackets::Spells::MissilePath there), and the missile is drawn along them instead of straight to the
// end. Without them (another spell, an older realm) nothing changes.
namespace MissilePath {
    constexpr uint16_t MARKER = 0x504D; // "MP"

    // Heights above the destination, one every m_step yards along the ground line that ends there. The last one is 0.
    struct Data {
        float m_step = 0.0f;
        uint32_t m_count = 0;
        float m_heights[255];

        bool Read(CDataStore* msg) {
            this->m_count = 0;

            if (msg->m_size < msg->m_read || msg->m_size - msg->m_read < 7) {
                return false;
            }

            uint16_t marker = 0;
            uint8_t count = 0;
            msg->Get(marker);

            if (marker != MARKER) {
                return false;
            }

            msg->Get(count);
            msg->Get(this->m_step);

            if (count < 2 || !(this->m_step > 0.0f) || msg->m_size - msg->m_read < count * 2u) {
                return false;
            }

            for (uint32_t i = 0; i < count; i++) {
                uint16_t height = 0;
                msg->Get(height);
                this->m_heights[i] = static_cast<int16_t>(height) * 0.01f;
            }

            this->m_count = count;
            return true;
        }
    };

    // The height of the way, left yards (along the ground) before its end.
    inline float At(const float* heights, uint32_t count, float step, float left) {
        float place = left > 0.0f ? left / step : 0.0f;
        uint32_t last = count - 1;

        if (place >= last) {
            return heights[0];
        }

        uint32_t index = static_cast<uint32_t>(place);
        float part = place - index;
        return heights[last - index] * (1.0f - part) + heights[last - index - 1] * part;
    }

    // The height of a missile that has done t (0 to 1) of the length yards between its launch and the destination. It leaves
    // the weapon at launch, not on the way itself, and joins the way within the first yards.
    inline float Fly(const float* heights, uint32_t count, float step, float length, float t, float launch) {
        constexpr float JOIN = 3.0f;
        float height = At(heights, count, step, length * (1.0f - t));
        float join = length < JOIN ? length : JOIN;
        float travelled = length * t;

        if (travelled < join) {
            height += (launch - At(heights, count, step, length)) * (1.0f - travelled / join);
        }

        return height;
    }
}

#endif
