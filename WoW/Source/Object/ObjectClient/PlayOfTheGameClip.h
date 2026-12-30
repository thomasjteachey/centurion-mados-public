#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_PLAYOFTHEGAMECLIP_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_PLAYOFTHEGAMECLIP_H

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

// Claude POTG: what the server sends for the Play of the Game, taken apart. Only standard C++: the server's test
// (tc-lplus, clientedits/mados/test_play_of_the_game.cpp) reads the server's own clips with this header. The format is
// the server's BattlegroundPlayClip.cpp (Cut) and, for the pieces, BattlegroundPlay.cpp (SendClip).
struct PlayOfTheGameClip {
    static constexpr uint32_t s_magic = 0x59414C50;     // "PLAY"
    static constexpr uint8_t s_version = 1;

    // One server packet and when it came, in milliseconds from the clip's first.
    struct Packet {
        uint32_t m_time = 0;
        uint16_t m_opcode = 0;
        uint32_t m_offset = 0;                          // into m_data
        uint32_t m_size = 0;
    };

    uint8_t m_reason = 0;
    uint16_t m_value = 0;
    uint8_t m_carried = 0;
    uint8_t m_race = 0;
    uint8_t m_gender = 0;
    uint8_t m_class = 0;
    bool m_bot = false;
    uint64_t m_star = 0;
    std::string m_starName;
    std::string m_targetName;
    uint32_t m_from = 0;                                // shown from here ...
    uint32_t m_to = 0;                                  // ... to here; what is before only sets the stage
    float m_place[3] = {0.0f, 0.0f, 0.0f};
    std::vector<std::pair<uint32_t, uint64_t>> m_keys;  // when who is what it is about
    std::vector<uint64_t> m_actors;                     // the stand-ins
    std::vector<uint64_t> m_creatures;                  // the real creatures that have one
    std::vector<Packet> m_packets;                      // in order
    std::vector<uint8_t> m_data;

    // False: not a clip, one from another version, or cut short.
    bool Read(std::vector<uint8_t> data) {
        *this = PlayOfTheGameClip();
        m_data = std::move(data);
        size_t at = 0;
        bool ok = true;

        const auto take = [&](void* value, size_t size) {
            if (!ok || m_data.size() - at < size) {
                ok = false;
                std::memset(value, 0, size);
                return;
            }
            std::memcpy(value, m_data.data() + at, size);
            at += size;
        };
        const auto text = [&](std::string& value) {
            for (char letter = 1; ok && letter && value.size() < 256;) {
                take(&letter, 1);
                if (letter) {
                    value += letter;
                }
            }
        };

        uint32_t magic = 0;
        uint8_t version = 0;
        take(&magic, 4);
        take(&version, 1);
        if (!ok || magic != s_magic || version != s_version) {
            return false;
        }

        uint8_t bot = 0;
        take(&m_reason, 1);
        take(&m_value, 2);
        take(&m_carried, 1);
        take(&m_race, 1);
        take(&m_gender, 1);
        take(&m_class, 1);
        take(&bot, 1);
        m_bot = bot != 0;
        take(&m_star, 8);
        text(m_starName);
        text(m_targetName);
        take(&m_from, 4);
        take(&m_to, 4);
        take(m_place, sizeof(m_place));

        uint8_t keys = 0;
        take(&keys, 1);
        for (uint32_t i = 0; ok && i < keys; ++i) {
            std::pair<uint32_t, uint64_t> key;
            take(&key.first, 4);
            take(&key.second, 8);
            m_keys.push_back(key);
        }

        for (std::vector<uint64_t>* list : {&m_actors, &m_creatures}) {
            uint16_t count = 0;
            take(&count, 2);
            for (uint32_t i = 0; ok && i < count; ++i) {
                uint64_t guid = 0;
                take(&guid, 8);
                list->push_back(guid);
            }
        }

        uint32_t packets = 0;
        take(&packets, 4);
        uint32_t last = 0;
        for (uint32_t i = 0; ok && i < packets; ++i) {
            Packet packet;
            take(&packet.m_time, 4);
            take(&packet.m_opcode, 2);
            take(&packet.m_size, 4);
            packet.m_offset = static_cast<uint32_t>(at);
            if (!ok || m_data.size() - at < packet.m_size || packet.m_time < last) {
                return false;
            }
            at += packet.m_size;
            last = packet.m_time;
            m_packets.push_back(packet);
        }

        return ok && at == m_data.size() && m_from < m_to && m_star && !m_actors.empty();
    }
};

// The clip comes packed and in pieces, each an SMSG_PROFILE_DATA_RESPONSE (the client this one stands in for never got
// one): u32 "POTG", u16 the clip's number, u8 which piece, u8 how many, u32 packed size, u32 size, then the bytes.
struct PlayOfTheGamePieces {
    static constexpr uint32_t s_magic = 0x47544F50;     // "POTG"
    static constexpr uint32_t s_header = 16;
    static constexpr uint32_t s_packedMost = 2 * 1024 * 1024;
    static constexpr uint32_t s_sizeMost = 4 * 1024 * 1024;

    uint16_t m_serial = 0;
    uint8_t m_next = 0;
    uint8_t m_count = 0;
    uint32_t m_packedSize = 0;
    uint32_t m_size = 0;
    std::vector<uint8_t> m_packed;

    // True when this piece was the last one: m_packed is whole. Anything unexpected throws away what there was.
    bool Add(const uint8_t* data, size_t size) {
        uint32_t magic = 0, packedSize = 0, wholeSize = 0;
        uint16_t serial = 0;
        if (size < s_header) {
            *this = PlayOfTheGamePieces();
            return false;
        }
        std::memcpy(&magic, data, 4);
        std::memcpy(&serial, data + 4, 2);
        const uint8_t index = data[6], count = data[7];
        std::memcpy(&packedSize, data + 8, 4);
        std::memcpy(&wholeSize, data + 12, 4);

        if (magic != s_magic || !count || index >= count || !packedSize || packedSize > s_packedMost || !wholeSize || wholeSize > s_sizeMost) {
            *this = PlayOfTheGamePieces();
            return false;
        }
        if (!index) {
            *this = PlayOfTheGamePieces();
            m_serial = serial;
            m_count = count;
            m_packedSize = packedSize;
            m_size = wholeSize;
        }
        if (serial != m_serial || index != m_next || count != m_count || packedSize != m_packedSize || wholeSize != m_size
            || m_packed.size() + (size - s_header) > m_packedSize) {
            *this = PlayOfTheGamePieces();
            return false;
        }

        m_packed.insert(m_packed.end(), data + s_header, data + size);
        ++m_next;
        return m_next == m_count && m_packed.size() == m_packedSize;
    }
};

#endif
