#include "WoW/Common/ComponentCore/GearPaint.h"

#include <algorithm>
#include <cstring>
#include "ThirdParty/zlib/zlib.h"

namespace GearPaint {
namespace {
constexpr uint8_t kVersion = 1;

// The part of a level that a part of the full size covers; empty at the sizes too small for it.
struct Part {
    int32_t left, top, right, bottom, width;

    Part(const C2iVector& pos, const C2iVector& extent, int32_t size, uint32_t level)
        : left(pos.x >> level), top(pos.y >> level), right((pos.x + extent.x) >> level), bottom((pos.y + extent.y) >> level), width(size >> level) {}
};

// The two parts of the texture that hold the face: nothing there is armor.
bool IsHead(int32_t x, int32_t y) {
    return x < kSize / 2 && y >= kSize * 5 / 8;
}
}

bool Painting::Empty() const {
    return std::all_of(this->cells.begin(), this->cells.end(), [](uint8_t cell) { return !cell; });
}

uint8_t Painting::ColorCell(uint32_t rgb) {
    rgb &= 0xFFFFFF;
    const auto find = [&] {
        const auto at = std::find(this->colors.begin(), this->colors.end(), rgb);
        return at == this->colors.end() ? 0 : static_cast<uint8_t>(at - this->colors.begin() + 1);
    };

    if (const uint8_t cell = find()) {
        return cell;
    }

    if (this->colors.size() >= kColors) {
        std::array<uint8_t, 256> renamed = {};
        for (const uint8_t cell : this->cells) {
            renamed[cell] = 1;
        }

        std::vector<uint32_t> used;
        for (size_t i = 0; i < this->colors.size(); i++) {
            if (renamed[i + 1]) {
                used.push_back(this->colors[i]);
                renamed[i + 1] = static_cast<uint8_t>(used.size());
            }
        }

        renamed[0] = 0;
        for (uint8_t& cell : this->cells) {
            cell = renamed[cell];
        }

        this->colors.swap(used);
    }

    if (this->colors.size() < kColors) {
        this->colors.push_back(rgb);
        return static_cast<uint8_t>(this->colors.size());
    }

    size_t nearest = 0;
    int32_t best = INT32_MAX;
    for (size_t i = 0; i < this->colors.size(); i++) {
        int32_t away = 0;
        for (int32_t shift = 0; shift < 24; shift += 8) {
            const int32_t d = static_cast<int32_t>((this->colors[i] >> shift) & 255) - static_cast<int32_t>((rgb >> shift) & 255);
            away += d * d;
        }

        if (away < best) {
            best = away;
            nearest = i;
        }
    }

    return static_cast<uint8_t>(nearest + 1);
}

std::vector<uint8_t> Pack(const Painting& painting) {
    std::vector<uint8_t> plain;
    plain.reserve(2 + kColors * 3 + painting.cells.size());
    plain.push_back(kVersion);
    plain.push_back(static_cast<uint8_t>(painting.colors.size()));
    for (const uint32_t color : painting.colors) {
        plain.push_back(static_cast<uint8_t>(color >> 16));
        plain.push_back(static_cast<uint8_t>(color >> 8));
        plain.push_back(static_cast<uint8_t>(color));
    }

    plain.insert(plain.end(), painting.cells.begin(), painting.cells.end());

    uLongf size = compressBound(static_cast<uLong>(plain.size()));
    std::vector<uint8_t> packed(size);
    if (compress2(packed.data(), &size, plain.data(), static_cast<uLong>(plain.size()), Z_BEST_COMPRESSION) != Z_OK) {
        return {};
    }

    packed.resize(size);
    return packed;
}

bool Unpack(const uint8_t* data, size_t size, Painting& painting) {
    if (!data || !size || size > kMaxPacked) {
        return false;
    }

    std::vector<uint8_t> plain(2 + kColors * 3 + painting.cells.size());
    uLongf length = static_cast<uLongf>(plain.size());
    if (uncompress(plain.data(), &length, data, static_cast<uLong>(size)) != Z_OK || length < 2) {
        return false;
    }

    const size_t colors = plain[1];
    if (plain[0] != kVersion || colors > kColors || length != 2 + colors * 3 + painting.cells.size()) {
        return false;
    }

    painting.colors.clear();
    for (size_t i = 0; i < colors; i++) {
        const uint8_t* color = &plain[2 + i * 3];
        painting.colors.push_back(static_cast<uint32_t>(color[0]) << 16 | static_cast<uint32_t>(color[1]) << 8 | color[2]);
    }

    memcpy(painting.cells.data(), &plain[2 + colors * 3], painting.cells.size());
    return std::all_of(painting.cells.begin(), painting.cells.end(), [&](uint8_t cell) { return cell <= colors; });
}

Canvas::Canvas(const Painting& painting) {
    std::vector<uint32_t> full(kSize * kSize);
    for (int32_t y = 0; y < kSize; y++) {
        for (int32_t x = 0; x < kSize; x++) {
            const uint8_t cell = painting.cells[y * kSize + x];
            if (cell && cell <= painting.colors.size() && !IsHead(x, y)) {
                full[y * kSize + x] = 0xFF000000u | painting.colors[cell - 1];
            }
        }
    }

    this->m_mips.push_back(std::move(full));
    for (int32_t size = kSize / 2; size; size /= 2) {
        const std::vector<uint32_t>& above = this->m_mips.back();
        std::vector<uint32_t> level(size * size);
        for (int32_t y = 0; y < size; y++) {
            for (int32_t x = 0; x < size; x++) {
                const uint32_t* from = &above[y * 2 * size * 2 + x * 2];
                const uint32_t four[] = { from[0], from[1], from[size * 2], from[size * 2 + 1] };
                uint32_t mean = 0;
                for (int32_t shift = 0; shift < 32; shift += 8) {
                    uint32_t sum = 2;
                    for (const uint32_t one : four) {
                        sum += (one >> shift) & 255;
                    }

                    mean |= (sum / 4) << shift;
                }

                level[y * size + x] = mean;
            }
        }

        this->m_mips.push_back(std::move(level));
    }
}

bool Canvas::Covers(const C2iVector& pos, const C2iVector& extent, int32_t size) const {
    const int32_t left = pos.x * kSize / size;
    const int32_t right = (pos.x + extent.x) * kSize / size;
    for (int32_t y = pos.y * kSize / size; y < (pos.y + extent.y) * kSize / size; y++) {
        const uint32_t* row = &this->m_mips[0][y * kSize];
        if (std::any_of(row + left, row + right, [](uint32_t texel) { return texel != 0; })) {
            return true;
        }
    }

    return false;
}

// The paint for one texel of a texture `size` across: read off at the canvas's own sizes, smoothed above them.
Canvas::Texel Canvas::Sample(int32_t x, int32_t y, int32_t size) const {
    const auto split = [](uint32_t c, float share, Texel& sum) {
        sum.a += static_cast<float>(c >> 24) * share;
        sum.r += static_cast<float>((c >> 16) & 255) * share;
        sum.g += static_cast<float>((c >> 8) & 255) * share;
        sum.b += static_cast<float>(c & 255) * share;
    };

    Texel sum = {};
    if (size <= kSize) {
        size_t level = 0;
        while ((kSize >> level) > size) {
            level++;
        }

        split(this->m_mips[level][y * size + x], 1.0f, sum);
        return sum;
    }

    const float step = static_cast<float>(kSize) / size;
    const float fx = (x + 0.5f) * step - 0.5f;
    const float fy = (y + 0.5f) * step - 0.5f;
    const int32_t x0 = static_cast<int32_t>(fx + 1.0f) - 1;
    const int32_t y0 = static_cast<int32_t>(fy + 1.0f) - 1;
    for (int32_t j = 0; j < 2; j++) {
        for (int32_t i = 0; i < 2; i++) {
            const int32_t cx = std::clamp(x0 + i, 0, kSize - 1);
            const int32_t cy = std::clamp(y0 + j, 0, kSize - 1);
            const float share = (i ? fx - x0 : 1.0f - (fx - x0)) * (j ? fy - y0 : 1.0f - (fy - y0));
            split(this->m_mips[0][cy * kSize + cx], share, sum);
        }
    }

    return sum;
}

void Canvas::Blend(MipBits* target, const MipBits* black, const MipBits* white, const C2iVector& pos, const C2iVector& extent, int32_t size, uint32_t levels) const {
    for (uint32_t level = 0; level < levels; level++) {
        const Part part(pos, extent, size, level);
        for (int32_t y = part.top; y < part.bottom; y++) {
            for (int32_t x = part.left; x < part.right; x++) {
                const Texel paint = this->Sample(x, y, part.width);
                if (paint.a < 1.0f) {
                    continue;
                }

                const C4Pixel& dark = black->m_mip[level][y * part.width + x];
                const C4Pixel& light = white->m_mip[level][y * part.width + x];
                const int32_t apart = std::max({ light.m_r - dark.m_r, light.m_g - dark.m_g, light.m_b - dark.m_b, 0 });
                const float armor = static_cast<float>(255 - apart) / 255.0f;
                if (armor <= 0.0f) {
                    continue;
                }

                // The armor's own light and dark stay visible through the paint, weakly.
                C4Pixel& texel = target->m_mip[level][y * part.width + x];
                const float shine = static_cast<float>(std::max({ texel.m_r, texel.m_g, texel.m_b })) / 255.0f;
                const float shade = std::min(0.6f + 0.8f * shine, 1.25f);
                const float keep = 1.0f - paint.a / 255.0f * armor;
                const auto mix = [&](uint8_t old, float color) {
                    return static_cast<uint8_t>(std::clamp(old * keep + color * shade * armor + 0.5f, 0.0f, 255.0f));
                };
                texel.m_r = mix(texel.m_r, paint.r);
                texel.m_g = mix(texel.m_g, paint.g);
                texel.m_b = mix(texel.m_b, paint.b);
            }
        }
    }
}

void Fill(MipBits* target, const C2iVector& pos, const C2iVector& extent, int32_t size, uint32_t levels, uint8_t value) {
    for (uint32_t level = 0; level < levels; level++) {
        const Part part(pos, extent, size, level);
        for (int32_t y = part.top; y < part.bottom; y++) {
            memset(&target->m_mip[level][y * part.width + part.left], value, sizeof(C4Pixel) * std::max(part.right - part.left, 0));
        }
    }
}
}
