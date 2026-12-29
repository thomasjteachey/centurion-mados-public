#pragma once

#include <cstdint>

namespace HdPlayerEyes {
// Offset in the 512x512 HD atlas to the unused second human iris region.
// Multiples of eight keep the region aligned through the 64x64 mip.
inline constexpr int HumanOffsetX(bool female) { return female ? 64 : -120; }
inline constexpr int HumanOffsetY(bool female) { return female ? 0 : 8; }

inline bool Matches(const char* path, uint32_t race, uint32_t sex) {
    static constexpr const char* names[] = {
        "", "human", "orc", "dwarf", "", "", "tauren", "gnome", "troll", "", "bloodelf"
    };
    if (!path || race >= 11 || !*names[race] || sex > 1) return false;
    auto match = [&path](const char* part) {
        while (*part) {
            char c = *path++;
            if (c == '\\') c = '/';
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
            if (c != *part++) return false;
        }
        return true;
    };
    const char* gender = sex ? "female" : "male";
    return match("character/") && match(names[race]) && match("/") && match(gender)
        && match("/hd/") && match(names[race]) && match(gender) && match(".m2") && !*path;
}
}
