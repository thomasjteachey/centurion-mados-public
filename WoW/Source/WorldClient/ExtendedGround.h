#pragma once

#include <cstdint>
#include <cstring>

namespace ExtendedGround {
    constexpr uint32_t MapBytes = 64 * 64 * 4;
    constexpr uint32_t RecordBytes = 8 * 4 + 2 * MapBytes;
    constexpr uint32_t FooterBytes = 256 * 2 + 8;

    // The optional final IFF block is indexed from its end so legacy ADTs need no scan.
    // A zero slot keeps the chunk's MCLY/MCAL. Offsets in the ADT need not be aligned.
    inline const uint8_t* Find(const void* file, int32_t length, uint32_t index, uint32_t textureCount) {
        if (!file || length < int32_t(FooterBytes + 8) || index >= 256) return nullptr;
        const auto* end = static_cast<const uint8_t*>(file) + length;
        if (std::memcmp(end - 4, "MCL8", 4)) return nullptr;
        uint32_t size, headerSize;
        std::memcpy(&size, end - 8, 4);
        if (size > uint32_t(length) - 8 || size < FooterBytes || (size - FooterBytes) % RecordBytes) return nullptr;
        const auto* records = end - size;
        std::memcpy(&headerSize, records - 4, 4);
        if (headerSize != size || std::memcmp(records - 8, "8LCM", 4)) return nullptr;
        uint16_t slot;
        std::memcpy(&slot, end - FooterBytes + index * 2, 2);
        if (!slot || slot > (size - FooterBytes) / RecordBytes) return nullptr;
        const auto* record = records + (slot - 1) * RecordBytes;
        uint32_t ids[8];
        std::memcpy(ids, record, sizeof(ids));
        for (auto id : ids) if (id >= textureCount) return nullptr;
        return record;
    }
}
