#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_PLAYOFTHEGAMECLIP_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_PLAYOFTHEGAMECLIP_H

#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

// Claude POTG: what the server sends for the Play of the Game, taken apart. Only standard C++: the server's test
// (tc-lplus, clientedits/mados/test_play_of_the_game.cpp) reads the server's own clips with this header. The format is
// the server's BattlegroundPlayClip.cpp: Cut, Card and Packer.
//
// It all comes as SMSG_PROFILE_DATA_RESPONSE, which the client this one stands in for never got. First the card, in one
// small message as the match ends: u32 "CARD", u16 the clip's number, then the clip up to the two names. The clip
// itself follows in pieces, behind everything else the end of a match has to send.
struct PlayOfTheGameClip {
    static constexpr uint32_t s_cardMagic = 0x44524143; // "CARD"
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

    // What a clip may hold: how somebody else looks, moves, fights and casts, as told to those who stand around. Nothing
    // that is the player's own business (cooldowns, chat, the bags, the match) is ever handled out of a clip, whatever
    // is in it. The server's PlayClip::Records, and the three packets it makes itself.
    static bool Allowed(uint16_t opcode) {
        if (opcode >= 0x0B5 && opcode <= 0x0DB) {       // MSG_MOVE_*
            switch (opcode) {
                case 0x0C4: case 0x0C6: case 0x0C7: case 0x0C8: case 0x0CC: case 0x0CE:
                case 0x0D0: case 0x0D2: case 0x0D4: case 0x0D6: case 0x0D7: case 0x0D9:
                    return false;
                default:
                    return true;
            }
        }

        if (opcode >= 0x2FE && opcode <= 0x30E) {       // SMSG_SPLINE_*
            return true;
        }

        switch (opcode) {
            case 0x051: case 0x0A9: case 0x0AA:         // a name, an object that comes or changes, one that goes
            case 0x0DD:                                 // SMSG_MONSTER_MOVE
            case 0x0EC: case 0x0ED: case 0x0EE: case 0x0F1: case 0x0F7: case 0x2B0: case 0x2B1: case 0x31A: case 0x34A:
            case 0x359: case 0x35A: case 0x37E: case 0x380: case 0x385: case 0x386: case 0x3A7: case 0x3AD: case 0x422:
            case 0x423: case 0x45B: case 0x45E: case 0x4D2: case 0x4D3: case 0x4D4: // the rest of moving
            case 0x103:                                 // SMSG_EMOTE: the animation, not the words
            case 0x131: case 0x132: case 0x133: case 0x139: case 0x13A: case 0x2A6: // casting
            case 0x143: case 0x144: case 0x14A:         // swinging
            case 0x1F3: case 0x1F7:                     // spell visuals
            case 0x495: case 0x496:                     // auras
                return true;
            default:
                return false;
        }
    }

    // One value after the other out of a message. Past its end everything is 0 and m_ok false.
    struct Source {
        const std::vector<uint8_t>& m_data;
        size_t m_at = 0;
        bool m_ok = true;

        void Take(void* value, size_t size) {
            if (!m_ok || m_data.size() - m_at < size) {
                m_ok = false;
                std::memset(value, 0, size);
                return;
            }
            std::memcpy(value, m_data.data() + m_at, size);
            m_at += size;
        }

        void Text(std::string& value) {
            for (char letter = 1; m_ok && letter && value.size() < 256;) {
                Take(&letter, 1);
                if (letter) {
                    value += letter;
                }
            }
        }
    };

    // Who and what: how a clip begins, and all that the card has to say.
    bool ReadHead(Source& in) {
        uint32_t magic = 0;
        uint8_t version = 0;
        in.Take(&magic, 4);
        in.Take(&version, 1);
        if (!in.m_ok || magic != s_magic || version != s_version) {
            return false;
        }

        uint8_t bot = 0;
        in.Take(&m_reason, 1);
        in.Take(&m_value, 2);
        in.Take(&m_carried, 1);
        in.Take(&m_race, 1);
        in.Take(&m_gender, 1);
        in.Take(&m_class, 1);
        in.Take(&bot, 1);
        m_bot = bot != 0;
        in.Take(&m_star, 8);
        in.Text(m_starName);
        in.Text(m_targetName);
        return in.m_ok && m_star;
    }

    // The first message. False: it is something else.
    bool ReadCard(const std::vector<uint8_t>& message, uint16_t& serial) {
        *this = PlayOfTheGameClip();
        Source in{message};
        uint32_t magic = 0;
        in.Take(&magic, 4);
        in.Take(&serial, 2);
        return in.m_ok && magic == s_cardMagic && ReadHead(in) && in.m_at == message.size();
    }

    // False: not a clip, one from another version, cut short, or with something in it that has no place in a clip.
    bool Read(std::vector<uint8_t> data) {
        *this = PlayOfTheGameClip();
        m_data = std::move(data);
        Source in{m_data};
        const auto take = [&](void* value, size_t size) { in.Take(value, size); };
        const bool& ok = in.m_ok;
        const size_t& at = in.m_at;

        if (!ReadHead(in)) {
            return false;
        }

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
            if (!ok || m_data.size() - at < packet.m_size || packet.m_time < last || !Allowed(packet.m_opcode)) {
                return false;
            }
            in.m_at += packet.m_size;
            last = packet.m_time;
            m_packets.push_back(packet);
        }

        return ok && at == m_data.size() && m_from < m_to && m_star && !m_actors.empty();
    }
};

// The pieces of a packed clip: u32 "POTG", u16 the clip's number, u8 which piece, u8 whether it is the last, u32 the
// clip's size unpacked, then the bytes.
struct PlayOfTheGamePieces {
    static constexpr uint32_t s_magic = 0x47544F50;     // "POTG"
    static constexpr uint32_t s_header = 12;
    static constexpr uint32_t s_packedMost = 1024 * 1024;
    static constexpr uint32_t s_sizeMost = 2 * 1024 * 1024;

    uint16_t m_serial = 0;                              // the card's: no other clip's pieces are taken
    uint8_t m_next = 0;
    bool m_broken = false;                              // one was missing or wrong: the rest is no use
    uint32_t m_size = 0;
    std::vector<uint8_t> m_packed;

    PlayOfTheGamePieces() = default;
    explicit PlayOfTheGamePieces(uint16_t serial) : m_serial(serial) {}

    // True when this piece was the last one: m_packed is whole.
    bool Add(const std::vector<uint8_t>& message) {
        uint32_t magic = 0, size = 0;
        uint16_t serial = 0;
        if (m_broken || message.size() <= s_header) {
            return false;
        }
        std::memcpy(&magic, message.data(), 4);
        std::memcpy(&serial, message.data() + 4, 2);
        std::memcpy(&size, message.data() + 8, 4);
        if (magic != s_magic || serial != m_serial) {
            return false;
        }

        if (message[6] != m_next || !size || size > s_sizeMost || (m_next && size != m_size) || m_packed.size() + message.size() - s_header > s_packedMost) {
            m_broken = true;
            return false;
        }

        m_size = size;
        m_packed.insert(m_packed.end(), message.begin() + s_header, message.end());
        ++m_next;
        m_broken = message[7] != 0;                     // nothing comes after the last one
        return message[7] != 0;
    }
};

#endif
