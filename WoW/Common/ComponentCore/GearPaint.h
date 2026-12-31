#ifndef WOW_COMMON_COMPONENTCORE_GEARPAINT_H
#define WOW_COMMON_COMPONENTCORE_GEARPAINT_H

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "Engine/Source/BLPFile/Types.h"
#include "Engine/Source/Tempest/C2iVector.h"

// Gear paint: what a player painted on their own gear. Each item has a painting of its own.
//
// Armor on the body: the canvas covers the square texture the client puts together for a character's body and armor
// (skin, then a layer for each worn piece). An item's paint shows where that item's layer is on top, so what is worn
// under a glove has its own paint there, or none. The left and the right of a body share their part of the texture,
// so both sides always look the same.
//
// Helm, shoulders, cape and weapons have a texture file each: a piece is a small canvas for one of those files. When
// the item gets another look its paint waits for the old one, and a new piece may be painted for the new one. Two
// shoulders may have a file each. Every cape lies on the body in the same way: one piece does for all looks.
namespace GearPaint {
constexpr int32_t kSize = 256;              // cells across the whole texture
constexpr int32_t kPieceSize = 128;         // cells across the texture of a piece
constexpr size_t kPieces = 4;               // pieces in one painting: the item's look, and looks it had
constexpr int32_t kColors = 64;             // different colors in one painting
constexpr size_t kMaxPacked = 12000;        // bytes a painting may take, packed
constexpr size_t kLayers = 12;              // the ITEM_SLOTs
constexpr uint8_t kNobody = 0xFF;           // no item
constexpr uint32_t kCape = 1;               // the piece for every cape

// Which piece a texture file is: never 0, that is the body.
uint32_t PieceKey(const char* texture);

struct Piece {
    uint32_t key = 0;
    std::array<uint8_t, kPieceSize * kPieceSize> cells = {};

    bool Empty() const;
    bool operator==(const Piece& other) const { return this->key == other.key && this->cells == other.cells; }
};

// What is edited and sent: a palette and a cell each, 0 = no paint, else the color's number plus one. How thin the
// paint is belongs to the color.
struct Painting {
    std::vector<uint32_t> colors;                       // 0xTTRRGGBB; TT: how far the armor shows through, 0 = not
    std::array<uint8_t, kSize * kSize> cells = {};
    std::vector<Piece> pieces;                          // the oldest first

    bool Empty() const;
    bool BodyEmpty() const;
    const Piece* Find(uint32_t key) const;
    Piece* Find(uint32_t key);
    void DropEmptyPieces();
    // The cell value for a color. A full palette first drops what is not used any more, then takes the nearest.
    uint8_t ColorCell(uint32_t color);
};

std::vector<uint8_t> Pack(const Painting& painting);
// Takes what another player's client made: false for anything that is not a whole, sane painting.
bool Unpack(const uint8_t* data, size_t size, Painting& painting);

// Cells as a premultiplied picture with its smaller sizes. Never changes once made, so the component worker may
// read it while the game thread makes the next one.
class Picture {
    public:
    struct Texel {
        float r, g, b, a;
    };

    // `cells`: size * size of them.
    Picture(const uint8_t* cells, int32_t size, const std::vector<uint32_t>& colors);
    // The paint for one texel of a texture of any size: read off where the sizes meet, smoothed between them.
    Texel Sample(int32_t x, int32_t y, int32_t width, int32_t height) const;
    const std::vector<uint32_t>& Full() const { return this->m_mips[0]; }

    private:
    int32_t m_size;
    std::vector<std::vector<uint32_t>> m_mips;          // size, size / 2, ... 1; AARRGGBB, premultiplied
};

// The paint on the body.
class Canvas {
    public:
    explicit Canvas(const Painting& painting);
    // Any paint in this part of the texture, given for a texture of the size `size`?
    bool Covers(const C2iVector& pos, const C2iVector& extent, int32_t size) const;

    private:
    friend void Lay(const Canvas* canvas, MipBits* target, const MipBits* black, const MipBits* white, MipBits* open, const C2iVector& pos, const C2iVector& extent, int32_t size, uint32_t levels);
    Picture m_picture;
};

// The paint of all that a character wears on the body, by ITEM_SLOT.
struct Outfit {
    std::array<std::shared_ptr<const Canvas>, kLayers> layers;
};

// One layer of armor on a finished picture, from the top one down. black and white: that layer alone over a black and
// over a white ground; where they are equal it hides what is under it, where they are 255 apart it is not there.
// open: how much the layers above leave to see, 255 at first; this one takes its share. No canvas: no paint.
void Lay(const Canvas* canvas, MipBits* target, const MipBits* black, const MipBits* white, MipBits* open, const C2iVector& pos, const C2iVector& extent, int32_t size, uint32_t levels);

// The cells where a layer of armor hides what is under it and no layer above does. `owners`: kNobody at first.
using Owners = std::array<uint8_t, kSize * kSize>;
void Own(Owners& owners, uint8_t owner, const MipBits* black, const MipBits* white, const C2iVector& pos, const C2iVector& extent, int32_t size);
// Cells next to one that is owned, or paint would end before the edge of a texture's part does.
void Widen(Owners& owners, const C2iVector& pos, const C2iVector& extent, int32_t size);

// A part of a piece, in cells.
struct Cells {
    int32_t left = kPieceSize, top = kPieceSize, right = 0, bottom = 0;

    static Cells All() { return { 0, 0, kPieceSize, kPieceSize }; }
    bool Empty() const { return this->left >= this->right || this->top >= this->bottom; }
    void Add(int32_t x, int32_t y);
    void Add(const Cells& other);
    // The part of a texture this shows on, with some room and on even corners, so that its smaller sizes fit too.
    void OnTexture(int32_t width, int32_t height, int32_t (&rect)[4]) const;
};

// The paint on a piece.
class PieceCanvas {
    public:
    PieceCanvas(const Piece& piece, const std::vector<uint32_t>& colors);
    // `plain` is the texture as it comes, `target` gets it with the paint, within `cells`. Its transparency stays:
    // that is the shape of a torn cape, or where a blade shines.
    void Blend(MipBits* target, const MipBits* plain, int32_t width, int32_t height, uint32_t levels, const Cells& cells) const;

    private:
    Picture m_picture;
};

void Fill(MipBits* target, const C2iVector& pos, const C2iVector& extent, int32_t size, uint32_t levels, uint8_t value);
}

#endif
