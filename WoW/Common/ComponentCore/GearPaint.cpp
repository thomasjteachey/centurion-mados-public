#include "WoW/Common/ComponentCore/GearPaint.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include "ThirdParty/zlib/zlib.h"

namespace GearPaint {
namespace {
constexpr uint8_t kVersion = 1;             // the body alone
constexpr uint8_t kVersionPieces = 2;       // pieces after it: how many, then key and cells of each
constexpr size_t kPieceBytes = 4 + kPieceSize * kPieceSize;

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

template <class T>
bool Blank(const T& cells) {
    return std::all_of(cells.begin(), cells.end(), [](uint8_t cell) { return !cell; });
}

// The armor's own light and dark stay visible through the paint, weakly.
float Shade(const C4Pixel& texel) {
    const float shine = static_cast<float>(std::max({ texel.m_r, texel.m_g, texel.m_b })) / 255.0f;
    return std::min(0.6f + 0.8f * shine, 1.25f);
}

uint8_t Mix(uint8_t old, float keep, float color) {
    return static_cast<uint8_t>(std::clamp(old * keep + color + 0.5f, 0.0f, 255.0f));
}
}

uint32_t PieceKey(const char* texture) {
    // The folder and the name, however the path was written: "Weapon\\Axe_1H_A" and "...\\WEAPON\\Axe_1H_A.blp" are one.
    std::string name(texture ? texture : "");
    for (char& c : name) {
        c = c == '/' ? '\\' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }

    const size_t slash = name.rfind('\\');
    const size_t dot = name.rfind('.');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) {
        name.resize(dot);
    }

    if (slash != std::string::npos && slash) {
        const size_t folder = name.rfind('\\', slash - 1);
        name.erase(0, folder == std::string::npos ? 0 : folder + 1);
    }

    if (!name.compare(0, 5, "cape\\")) {
        return kCape;
    }

    const uint32_t key = static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(name.data()), static_cast<uInt>(name.size())));
    return key > kCape ? key : key + 2;
}

bool Piece::Empty() const {
    return Blank(this->cells);
}

bool Painting::BodyEmpty() const {
    return Blank(this->cells);
}

bool Painting::Empty() const {
    return this->BodyEmpty() && std::all_of(this->pieces.begin(), this->pieces.end(), [](const Piece& piece) { return piece.Empty(); });
}

const Piece* Painting::Find(uint32_t key) const {
    const auto at = std::find_if(this->pieces.begin(), this->pieces.end(), [key](const Piece& piece) { return piece.key == key; });
    return at == this->pieces.end() ? nullptr : &*at;
}

Piece* Painting::Find(uint32_t key) {
    return const_cast<Piece*>(static_cast<const Painting*>(this)->Find(key));
}

void Painting::DropEmptyPieces() {
    this->pieces.erase(std::remove_if(this->pieces.begin(), this->pieces.end(), [](const Piece& piece) { return piece.Empty(); }), this->pieces.end());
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

        for (const Piece& piece : this->pieces) {
            for (const uint8_t cell : piece.cells) {
                renamed[cell] = 1;
            }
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

        for (Piece& piece : this->pieces) {
            for (uint8_t& cell : piece.cells) {
                cell = renamed[cell];
            }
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
    plain.reserve(3 + kColors * 3 + painting.cells.size() + painting.pieces.size() * kPieceBytes);
    // Without pieces it stays what a client from before them can read.
    plain.push_back(painting.pieces.empty() ? kVersion : kVersionPieces);
    plain.push_back(static_cast<uint8_t>(painting.colors.size()));
    for (const uint32_t color : painting.colors) {
        plain.push_back(static_cast<uint8_t>(color >> 16));
        plain.push_back(static_cast<uint8_t>(color >> 8));
        plain.push_back(static_cast<uint8_t>(color));
    }

    plain.insert(plain.end(), painting.cells.begin(), painting.cells.end());
    if (!painting.pieces.empty()) {
        plain.push_back(static_cast<uint8_t>(painting.pieces.size()));
        for (const Piece& piece : painting.pieces) {
            for (int32_t shift = 24; shift >= 0; shift -= 8) {
                plain.push_back(static_cast<uint8_t>(piece.key >> shift));
            }

            plain.insert(plain.end(), piece.cells.begin(), piece.cells.end());
        }
    }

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

    std::vector<uint8_t> plain(3 + kColors * 3 + painting.cells.size() + kPieces * kPieceBytes);
    uLongf length = static_cast<uLongf>(plain.size());
    if (uncompress(plain.data(), &length, data, static_cast<uLong>(size)) != Z_OK || length < 2) {
        return false;
    }

    const size_t colors = plain[1];
    const size_t body = 2 + colors * 3 + painting.cells.size();
    size_t pieces = 0;
    if (colors > kColors) {
        return false;
    }

    if (plain[0] == kVersionPieces && length > body) {
        pieces = plain[body];
        if (!pieces || pieces > kPieces || length != body + 1 + pieces * kPieceBytes) {
            return false;
        }
    } else if (plain[0] != kVersion || length != body) {
        return false;
    }

    painting.colors.clear();
    for (size_t i = 0; i < colors; i++) {
        const uint8_t* color = &plain[2 + i * 3];
        painting.colors.push_back(static_cast<uint32_t>(color[0]) << 16 | static_cast<uint32_t>(color[1]) << 8 | color[2]);
    }

    memcpy(painting.cells.data(), &plain[2 + colors * 3], painting.cells.size());
    painting.pieces.clear();
    for (size_t i = 0; i < pieces; i++) {
        const uint8_t* from = &plain[body + 1 + i * kPieceBytes];
        Piece piece;
        piece.key = static_cast<uint32_t>(from[0]) << 24 | static_cast<uint32_t>(from[1]) << 16 | static_cast<uint32_t>(from[2]) << 8 | from[3];
        memcpy(piece.cells.data(), from + 4, piece.cells.size());
        if (!piece.key || painting.Find(piece.key)) {
            return false;
        }

        painting.pieces.push_back(piece);
    }

    const auto known = [colors](uint8_t cell) { return cell <= colors; };
    return std::all_of(painting.cells.begin(), painting.cells.end(), known) &&
        std::all_of(painting.pieces.begin(), painting.pieces.end(), [&](const Piece& piece) { return std::all_of(piece.cells.begin(), piece.cells.end(), known); });
}

Picture::Picture(const uint8_t* cells, int32_t size, const std::vector<uint32_t>& colors) : m_size(size) {
    std::vector<uint32_t> full(size * size);
    for (int32_t i = 0; i < size * size; i++) {
        if (cells[i] && cells[i] <= colors.size()) {
            full[i] = 0xFF000000u | colors[cells[i] - 1];
        }
    }

    this->m_mips.push_back(std::move(full));
    for (size /= 2; size; size /= 2) {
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

Picture::Texel Picture::Sample(int32_t x, int32_t y, int32_t width, int32_t height) const {
    const auto split = [](uint32_t c, float share, Texel& sum) {
        sum.a += static_cast<float>(c >> 24) * share;
        sum.r += static_cast<float>((c >> 16) & 255) * share;
        sum.g += static_cast<float>((c >> 8) & 255) * share;
        sum.b += static_cast<float>(c & 255) * share;
    };

    // The smallest of its sizes that still has a cell for every texel both ways.
    int32_t size = this->m_size;
    size_t level = 0;
    while (size / 2 >= std::max(width, height)) {
        size /= 2;
        level++;
    }

    const std::vector<uint32_t>& cells = this->m_mips[level];
    Texel sum = {};
    if (size == width && size == height) {
        split(cells[y * size + x], 1.0f, sum);
        return sum;
    }

    const float fx = (x + 0.5f) * size / width - 0.5f;
    const float fy = (y + 0.5f) * size / height - 0.5f;
    const int32_t x0 = static_cast<int32_t>(fx + 1.0f) - 1;
    const int32_t y0 = static_cast<int32_t>(fy + 1.0f) - 1;
    for (int32_t j = 0; j < 2; j++) {
        for (int32_t i = 0; i < 2; i++) {
            const int32_t cx = std::clamp(x0 + i, 0, size - 1);
            const int32_t cy = std::clamp(y0 + j, 0, size - 1);
            const float share = (i ? fx - x0 : 1.0f - (fx - x0)) * (j ? fy - y0 : 1.0f - (fy - y0));
            split(cells[cy * size + cx], share, sum);
        }
    }

    return sum;
}

static std::array<uint8_t, kSize * kSize> WithoutHead(std::array<uint8_t, kSize * kSize> cells) {
    for (int32_t y = 0; y < kSize; y++) {
        for (int32_t x = 0; x < kSize; x++) {
            if (IsHead(x, y)) {
                cells[y * kSize + x] = 0;
            }
        }
    }

    return cells;
}

Canvas::Canvas(const Painting& painting) : m_picture(WithoutHead(painting.cells).data(), kSize, painting.colors) {
}

bool Canvas::Covers(const C2iVector& pos, const C2iVector& extent, int32_t size) const {
    const int32_t left = pos.x * kSize / size;
    const int32_t right = (pos.x + extent.x) * kSize / size;
    for (int32_t y = pos.y * kSize / size; y < (pos.y + extent.y) * kSize / size; y++) {
        const uint32_t* row = &this->m_picture.Full()[y * kSize];
        if (std::any_of(row + left, row + right, [](uint32_t texel) { return texel != 0; })) {
            return true;
        }
    }

    return false;
}

// How far a layer hides what is under it, 0 to 255.
static int32_t Hides(const C4Pixel& dark, const C4Pixel& light) {
    return 255 - std::max({ light.m_r - dark.m_r, light.m_g - dark.m_g, light.m_b - dark.m_b, 0 });
}

void Lay(const Canvas* canvas, MipBits* target, const MipBits* black, const MipBits* white, MipBits* open, const C2iVector& pos, const C2iVector& extent, int32_t size, uint32_t levels) {
    for (uint32_t level = 0; level < levels; level++) {
        const Part part(pos, extent, size, level);
        for (int32_t y = part.top; y < part.bottom; y++) {
            for (int32_t x = part.left; x < part.right; x++) {
                const int32_t at = y * part.width + x;
                uint8_t& left = open->m_mip[level][at].m_r;
                const int32_t hides = Hides(black->m_mip[level][at], white->m_mip[level][at]);
                if (!left || !hides) {
                    continue;
                }

                const float armor = static_cast<float>(hides * left) / (255.0f * 255.0f);
                left = static_cast<uint8_t>((left * (255 - hides) + 127) / 255);
                if (!canvas) {
                    continue;
                }

                const Picture::Texel paint = canvas->m_picture.Sample(x, y, part.width, part.width);
                if (paint.a < 1.0f) {
                    continue;
                }

                C4Pixel& texel = target->m_mip[level][at];
                const float shade = Shade(texel) * armor;
                const float keep = 1.0f - paint.a / 255.0f * armor;
                texel.m_r = Mix(texel.m_r, keep, paint.r * shade);
                texel.m_g = Mix(texel.m_g, keep, paint.g * shade);
                texel.m_b = Mix(texel.m_b, keep, paint.b * shade);
            }
        }
    }
}

void Own(Owners& owners, uint8_t owner, const MipBits* black, const MipBits* white, const C2iVector& pos, const C2iVector& extent, int32_t size) {
    for (int32_t y = pos.y * kSize / size; y < (pos.y + extent.y) * kSize / size; y++) {
        for (int32_t x = pos.x * kSize / size; x < (pos.x + extent.x) * kSize / size; x++) {
            uint8_t& cell = owners[y * kSize + x];
            const int32_t at = (y * size + size / 2) / kSize * size + (x * size + size / 2) / kSize;
            if (cell == kNobody && Hides(black->m_mip[0][at], white->m_mip[0][at]) >= 128) {
                cell = owner;
            }
        }
    }
}

void Widen(Owners& owners, const C2iVector& pos, const C2iVector& extent, int32_t size) {
    const int32_t left = pos.x * kSize / size;
    const int32_t top = pos.y * kSize / size;
    const int32_t right = (pos.x + extent.x) * kSize / size;
    const int32_t bottom = (pos.y + extent.y) * kSize / size;
    for (int32_t step = 0; step < 2; step++) {
        const Owners before = owners;
        for (int32_t y = top; y < bottom; y++) {
            for (int32_t x = left; x < right; x++) {
                uint8_t& cell = owners[y * kSize + x];
                const int32_t near[][2] = { { x - 1, y }, { x + 1, y }, { x, y - 1 }, { x, y + 1 } };
                for (const auto& [nx, ny] : near) {
                    if (cell == kNobody && nx >= left && nx < right && ny >= top && ny < bottom) {
                        cell = before[ny * kSize + nx];
                    }
                }
            }
        }
    }
}

void Cells::Add(int32_t x, int32_t y) {
    this->left = std::min(this->left, x);
    this->top = std::min(this->top, y);
    this->right = std::max(this->right, x + 1);
    this->bottom = std::max(this->bottom, y + 1);
}

void Cells::Add(const Cells& other) {
    if (!other.Empty()) {
        this->Add(other.left, other.top);
        this->Add(other.right - 1, other.bottom - 1);
    }
}

void Cells::OnTexture(int32_t width, int32_t height, int32_t (&rect)[4]) const {
    constexpr int32_t kEven = 32;
    const auto low = [&](int32_t cell, int32_t size) { return std::max((cell - 2) * size / kPieceSize, 0) / kEven * kEven; };
    const auto high = [&](int32_t cell, int32_t size) { return std::min(((cell + 2) * size / kPieceSize + kEven) / kEven * kEven, size); };
    rect[0] = low(this->left, width);
    rect[1] = low(this->top, height);
    rect[2] = high(this->right, width);
    rect[3] = high(this->bottom, height);
}

PieceCanvas::PieceCanvas(const Piece& piece, const std::vector<uint32_t>& colors) : m_picture(piece.cells.data(), kPieceSize, colors) {
}

void PieceCanvas::Blend(MipBits* target, const MipBits* plain, int32_t width, int32_t height, uint32_t levels, const Cells& cells) const {
    int32_t rect[4];
    cells.OnTexture(width, height, rect);
    for (uint32_t level = 0; level < levels; level++) {
        const int32_t w = std::max(width >> level, 1);
        const int32_t h = std::max(height >> level, 1);
        const int32_t right = std::min((rect[2] + (1 << level) - 1) >> level, w);
        const int32_t bottom = std::min((rect[3] + (1 << level) - 1) >> level, h);
        for (int32_t y = std::min(rect[1] >> level, h - 1); y < bottom; y++) {
            for (int32_t x = std::min(rect[0] >> level, w - 1); x < right; x++) {
                C4Pixel texel = plain->m_mip[level][y * w + x];
                const Picture::Texel paint = this->m_picture.Sample(x, y, w, h);
                if (paint.a >= 1.0f) {
                    const float shade = Shade(texel);
                    const float keep = 1.0f - paint.a / 255.0f;
                    texel.m_r = Mix(texel.m_r, keep, paint.r * shade);
                    texel.m_g = Mix(texel.m_g, keep, paint.g * shade);
                    texel.m_b = Mix(texel.m_b, keep, paint.b * shade);
                }

                target->m_mip[level][y * w + x] = texel;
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
