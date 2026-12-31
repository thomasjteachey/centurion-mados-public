#ifndef WOW_COMMON_COMPONENTCORE_GEARPAINT_H
#define WOW_COMMON_COMPONENTCORE_GEARPAINT_H

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "Engine/Source/BLPFile/Types.h"
#include "Engine/Source/Tempest/C2iVector.h"

// Gear paint: what a player painted on their own armor.
//
// The canvas covers the square texture the client puts together for a character's body and armor (skin,
// then a layer for each worn piece). Paint goes on top of that, and only as far as armor covers the skin.
// Helm, shoulders, cape and weapons have textures of their own and are not painted. The left and the right
// of a body share their part of the texture, so both sides always look the same.
namespace GearPaint {
constexpr int32_t kSize = 256;              // cells across the whole texture
constexpr int32_t kColors = 64;             // different colors in one painting
constexpr size_t kMaxPacked = 12000;        // bytes a painting may take, packed

// What is edited and sent: a palette and a cell each, 0 = no paint, else the color's number plus one.
struct Painting {
    std::vector<uint32_t> colors;                       // 0xRRGGBB
    std::array<uint8_t, kSize * kSize> cells = {};

    bool Empty() const;
    // The cell value for a color. A full palette first drops what is not used any more, then takes the nearest.
    uint8_t ColorCell(uint32_t rgb);
};

std::vector<uint8_t> Pack(const Painting& painting);
// Takes what another player's client made: false for anything that is not a whole, sane painting.
bool Unpack(const uint8_t* data, size_t size, Painting& painting);

// What is drawn: the painting as a premultiplied picture with its smaller sizes. Never changes once made,
// so the component worker may read it while the game thread makes the next one.
class Canvas {
    public:
    explicit Canvas(const Painting& painting);
    // Any paint in this part of the texture, given for a texture of the size `size`?
    bool Covers(const C2iVector& pos, const C2iVector& extent, int32_t size) const;
    // black and white: the same armor layers over a black and over a white ground. Where they are equal the
    // armor hides the skin; where they are 255 apart there is none.
    void Blend(MipBits* target, const MipBits* black, const MipBits* white, const C2iVector& pos, const C2iVector& extent, int32_t size, uint32_t levels) const;

    private:
    struct Texel {
        float r, g, b, a;
    };
    Texel Sample(int32_t x, int32_t y, int32_t size) const;

    std::vector<std::vector<uint32_t>> m_mips;          // 256, 128, ... 1; AARRGGBB, premultiplied
};

void Fill(MipBits* target, const C2iVector& pos, const C2iVector& extent, int32_t size, uint32_t levels, uint8_t value);
}

#endif
