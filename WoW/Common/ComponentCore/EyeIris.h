#pragma once

#include "EyeColors.h"
#include "Engine/Source/Model2/HdPlayerEyes.h"
#include "Engine/Source/BLPFile/Types.h"
#include <algorithm>
#include <cmath>

namespace EyeColors {
// Positions in the 512-square Centurion HD body layout, in texels.
// The two human eyes have separate UVs (CM2Shared::FinishLoadingSkinProfile).
struct Iris { int x, y, radius; };
inline Iris Location(uint32_t race, uint32_t sex) {
    switch (race) {
        case 1: return sex ? Iris{154,479,7} : Iris{218,473,7};
        case 2: return {21,490,5};
        case 3: return sex ? Iris{32,480,7} : Iris{218,473,8};
        case 6: return sex ? Iris{14,358,5} : Iris{14,340,5};
        case 7: return {210,471,10};
        case 8: return sex ? Iris{20,490,5} : Iris{174,496,5};
        case 10: return sex ? Iris{28,489,10} : Iris{218,473,10};
        default: return {};
    }
}

// Work only on the character's composite, after overlays and before DXT
// compression. Keep the original pupil, highlights, shading and coverage.
inline void Tint(C4Pixel* pixels, int width, Iris iris, uint32_t rgb, bool bright, bool glow) {
    int const step = 512 / width;
    int const r = iris.radius;
    for (int y = (iris.y - r) / step; y <= (iris.y + r) / step && y < width; ++y) {
        for (int x = (iris.x - r) / step; x <= (iris.x + r) / step && x < width; ++x) {
            float const dx = (x + 0.5f) * step - iris.x;
            float const dy = (y + 0.5f) * step - iris.y;
            float const d = std::sqrt(dx * dx + dy * dy);
            float const blend = std::clamp(0.5f + (r - d) / step, 0.0f, 1.0f);
            if (!blend) continue;
            auto& px = pixels[y * width + x];
            float const light = float(std::max({px.m_r, px.m_g, px.m_b}));
            float const shade = glow ? light / 220 : std::min(1.25f, light / (bright ? 92 : 145));
            float const specular = std::clamp((light - 190) / 65, 0.0f, 1.0f);
            auto channel = [&](uint8_t original, uint32_t value) {
                float const tint = (value & 255) * shade;
                float const tinted = tint + (255 - tint) * specular;
                return static_cast<uint8_t>(std::clamp(original + (tinted - original) * blend, 0.0f, 255.0f));
            };
            px.m_r = channel(px.m_r, rgb >> 16);
            px.m_g = channel(px.m_g, rgb >> 8);
            px.m_b = channel(px.m_b, rgb);
        }
    }
}

inline void Paint(MipBits* mips, int size, uint32_t race, uint32_t sex, uint32_t color) {
    if (!race) return;
    Iris const iris = Location(race, sex);
    auto const& palette = For(race);
    if (!iris.radius || color > palette.count) return;
    // Orc pairs share a UI swatch, with bright and shaded material variants.
    bool const bright = race == 2 && (color == 3 || color == 5 || color == 7 || color == 12);
    for (int level = 0; size >= 64; ++level, size /= 2) {
        auto* pixels = mips->m_mip[level];
        if (race == 1) {
            // Duplicate the unmodified eye even for default and glowing faces.
            int const step = 512 / size;
            int const dx = HdPlayerEyes::HumanOffsetX(sex != 0);
            int const dy = HdPlayerEyes::HumanOffsetY(sex != 0);
            for (int y = (iris.y - 27) / step; y <= (iris.y + 27) / step; ++y) {
                for (int x = (iris.x - 26) / step; x <= (iris.x + 26) / step; ++x)
                    pixels[(y + dy / step) * size + x + dx / step] = pixels[y * size + x];
            }
            if (color) {
                uint32_t const other = color == 19 ? 0x5c836c : palette.rgb[color - 1];
                Tint(pixels, size, {iris.x + dx, iris.y + dy, iris.radius}, other, false, false);
            }
        }
        if (color) Tint(pixels, size, iris, palette.rgb[color - 1], bright, race == 10);
    }
}
}
