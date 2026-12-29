#pragma once

#include <cstdint>

// Forever 1.60.1.71619. RGB swatches in UI order, excluding non-player and
// class-locked choices. Index zero is reserved for the legacy conversion.
namespace EyeColors {
// Eternity maps the two Skyborne races to 23 and 24. They use nine
// consecutive skin rows for each of their nine extra eye textures.
inline constexpr bool Skyborne(uint32_t race) { return race == 23 || race == 24; }
inline constexpr uint32_t SkinCount = 9;

struct Palette {
    uint32_t count;
    uint32_t rgb[19];
};

inline const Palette& For(uint32_t race) {
    static constexpr Palette none = {};
    static constexpr Palette race1 = {19, {0x645141, 0xd04417, 0x974206, 0x7c4f14, 0x8f6429, 0xb5891b, 0x82784e, 0x90914c, 0x5f9344, 0x5c836c, 0x27855c, 0x3fabb0, 0x4f9ba1, 0x79a8b0, 0x277ebd, 0xb618ab, 0xa8709d, 0xa1a19f, 0x4b6c8a}};
    static constexpr Palette race2 = {15, {0xa52801, 0x94393a, 0xba6000, 0xba6000, 0xd0d842, 0xd0d842, 0x7b6839, 0x7b6839, 0x564b41, 0x88be29, 0x82b397, 0x2dadb5, 0x2dadb5, 0x4b5f9b, 0x913168}};
    static constexpr Palette race3 = {19, {0x8f0719, 0xad0900, 0xe86200, 0xfc8102, 0xc46f06, 0xf59e00, 0xa59c50, 0x867f25, 0xadb00c, 0x209124, 0x2ea22c, 0x61ad66, 0x659f98, 0x08bbb9, 0x108193, 0x4c7989, 0xa53288, 0xcc619a, 0x8a9c92}};
    static constexpr Palette race6 = {7, {0xaa6237, 0xc6a34f, 0xb8bf79, 0x5c936c, 0x6aaab8, 0x8e598b, 0x939c9d}};
    static constexpr Palette race7 = {13, {0xa02b00, 0xc26111, 0xd49100, 0xe5bf00, 0xa4bf2a, 0x71ab3e, 0x7db52f, 0x39c236, 0x97a157, 0x8ba39f, 0x248f81, 0x329691, 0x7c5086}};
    static constexpr Palette race8 = {10, {0x872620, 0xee2727, 0xff6600, 0xdfe038, 0x10ad22, 0x42ddd7, 0x3b9bfb, 0x1040a2, 0xa732d5, 0xc31e6b}};
    static constexpr Palette race10 = {11, {0xeb9401, 0xeab112, 0xf5d75c, 0x51c011, 0x49ff38, 0x5dce8a, 0x4abea1, 0x00d0ff, 0x4cdbff, 0x0091ff, 0x8079f7}};
    static constexpr Palette skyborne = {9, {0x5effff, 0x0b80db, 0x6af2ff, 0xe2d27c, 0xcb74a2, 0xf17b50, 0xb1d9e2, 0xffb286, 0x70b9e1}};
    if (Skyborne(race)) return skyborne;
    switch (race) {
        case 1: return race1;
        case 2: return race2;
        case 3: return race3;
        case 6: return race6;
        case 7: return race7;
        case 8: return race8;
        case 10: return race10;
        default: return none;
    }
}

// ChrCustomizationConversion stores face defaults, including skin-specific
// overrides for human and dwarf men. Blood elves have no legacy conversion
// rows in this build. Keep their familiar green until a color is selected.
inline uint32_t Default(uint32_t race, uint32_t sex, uint32_t skin, uint32_t face) {
    if (Skyborne(race)) return skin / SkinCount + 1;
    if (race == 10) return 5;
    switch (race * 2 + sex) {
        case 2: {
            static constexpr uint8_t skin0[] = {8, 12, 4, 11, 14, 1, 3, 8, 12, 11, 1, 9};
            static constexpr uint8_t skin9[] = {6, 18, 4, 7, 18, 1, 3, 6, 18, 18, 1, 18};
            if (skin == 9 && face < 12) return skin9[face];
            return face < 12 ? skin0[face] : 0;
        }
        case 3: {
            static constexpr uint8_t skin0[] = {8, 2, 7, 10, 3, 9, 9, 5, 17, 3, 6, 14, 14, 6, 16};
            return face < 15 ? skin0[face] : 0;
        }
        case 4: {
            static constexpr uint8_t skin0[] = {1, 1, 4, 13, 6, 8, 1, 1, 4};
            return face < 9 ? skin0[face] : 0;
        }
        case 5: {
            static constexpr uint8_t skin0[] = {3, 10, 15, 5, 12, 5, 2, 14, 12};
            return face < 9 ? skin0[face] : 0;
        }
        case 6: {
            static constexpr uint8_t skin0[] = {12, 19, 6, 9, 14, 3, 4, 10, 17, 10};
            static constexpr uint8_t skin4[] = {19, 19, 6, 9, 14, 3, 4, 10, 17, 10};
            if (skin == 4 && face < 10) return skin4[face];
            static constexpr uint8_t skin5[] = {12, 19, 6, 15, 14, 3, 4, 10, 17, 10};
            if (skin == 5 && face < 10) return skin5[face];
            static constexpr uint8_t skin6[] = {4, 15, 2, 2, 14, 3, 4, 19, 15, 2};
            if (skin == 6 && face < 10) return skin6[face];
            static constexpr uint8_t skin7[] = {10, 10, 10, 10, 10, 10, 12, 3, 10, 2};
            if (skin == 7 && face < 10) return skin7[face];
            static constexpr uint8_t skin8[] = {15, 1, 15, 15, 17, 15, 15, 4, 17, 2};
            if (skin == 8 && face < 10) return skin8[face];
            return face < 10 ? skin0[face] : 0;
        }
        case 7: {
            static constexpr uint8_t skin0[] = {9, 16, 5, 7, 18, 3, 5, 13, 9, 6};
            return face < 10 ? skin0[face] : 0;
        }
        case 12: {
            static constexpr uint8_t skin0[] = {7, 3, 4, 1, 5};
            return face < 5 ? skin0[face] : 0;
        }
        case 13: {
            static constexpr uint8_t skin0[] = {6, 1, 4, 2};
            return face < 4 ? skin0[face] : 0;
        }
        case 14: {
            static constexpr uint8_t skin0[] = {13, 3, 4, 12, 7, 4, 9};
            return face < 7 ? skin0[face] : 0;
        }
        case 15: {
            static constexpr uint8_t skin0[] = {8, 11, 5, 10, 11, 2, 1};
            return face < 7 ? skin0[face] : 0;
        }
        case 16: {
            static constexpr uint8_t skin0[] = {1, 1, 1, 1, 4};
            return face < 5 ? skin0[face] : 0;
        }
        case 17: {
            static constexpr uint8_t skin0[] = {3, 3, 3, 3, 3, 1};
            return face < 6 ? skin0[face] : 0;
        }
        default: return 0;
    }
}
}
