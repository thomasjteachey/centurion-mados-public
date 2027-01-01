#include "WoW/Source/WorldClient/ArenaLive.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <vector>
#include "Engine/Source/Base/Status.h"
#include "Engine/Source/Base/Handle.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/CGxTexFlags.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/CImVector.h"
#include "WoW/Source/WorldClient/ArenaStage.h"
#include "WoW/Source/WorldClient/FrameTime.h"

namespace ArenaLive {
namespace {
enum Kind : uint32_t {
    Battleground,
    Arena,
    Duel,
    Fight,
};

constexpr size_t kMostActors = 400;             // in a scene
constexpr size_t kMostNames = 80;               // written at once, for those in the picture
constexpr float kWide = 16.0f;                  // the picture, from its upper left corner
constexpr float kHigh = 9.0f;
constexpr uint32_t kLineStays = 9000;           // ms, in the list of who killed whom
constexpr size_t kLines = 5;
constexpr uint32_t kSilence = 4000;             // ms without news: too far away for the realm, or it has gone on without us
constexpr float kNamedWithin = 38.0f;           // yards from the camera

struct Quad {
    C2Vector at[4];                             // upper left, upper right, lower left, lower right
    C2Vector uv[4];
    uint32_t color;                             // a r g b
};

struct Layer {
    CGxTex* texture;
    uint32_t depth;                             // the higher ones lie in front
    std::vector<Quad> quads;
};

constexpr uint32_t kSheetWide = 1024;
constexpr uint32_t kSheetHigh = 512;

struct Actor {
    std::string name;
    uint32_t side = 0;
    uint32_t cls = 0;
    bool pet = false;
    int32_t cell = -1;                          // where his name is written
    uint32_t used = 0;                          // and when it was needed last
};

struct Line {
    bool kill;
    uint32_t first;                             // killer, or the row of the text
    uint32_t second;
    uint32_t since;
};

// White letters with a dark rim, drawn by Windows once and coloured by the quads that show them.
struct Sheet {
    std::vector<uint32_t> pixels;
    CTexture* texture = nullptr;
    bool changed = false;
};

struct Cell {
    float x, y, w, h;                           // pixels of the sheet
};

struct FileTexture {
    std::string path;
    CTexture* texture = nullptr;
};

uint32_t s_scene;
uint32_t s_kind;
std::string s_title;
uint32_t s_score[2];
bool s_scored;
bool s_replay;                                  // a saved match
std::vector<Actor> s_actors;
int32_t s_cells[kMostNames];                    // whose name it is
std::vector<Line> s_lines;
uint32_t s_nextRow;

Sheet s_names;                                  // four columns of twenty
Sheet s_things;                                 // the rest, see Cells below
float s_nameWide[kMostNames];                   // pixels
float s_titleWide;
float s_sideWide[2];
float s_rowWide[kLines + 1];
float s_digitWide[10];
float s_liveWide;
float s_replayWide;
std::vector<FileTexture> s_pictures;

uint32_t s_lastNews;

std::vector<Layer> s_layers;

Cell NameCell(size_t n) { return { static_cast<float>(n / 20 * 256), static_cast<float>(n % 20 * 25), 256.0f, 25.0f }; }
Cell DigitCell(uint32_t n) { return { n * 48.0f, 0.0f, 48.0f, 64.0f }; }
constexpr Cell kWhite = { 488.0f, 8.0f, 16.0f, 16.0f };
constexpr Cell kDisc = { 520.0f, 0.0f, 64.0f, 64.0f };
constexpr Cell kArrow = { 592.0f, 0.0f, 64.0f, 64.0f };
constexpr Cell kLive = { 672.0f, 12.0f, 160.0f, 40.0f };
constexpr Cell kReplay = { 848.0f, 12.0f, 160.0f, 40.0f };
constexpr Cell kTitle = { 0.0f, 64.0f, 1024.0f, 48.0f };
Cell SideCell(uint32_t side) { return { side * 512.0f, 112.0f, 512.0f, 48.0f }; }
Cell RowCell(uint32_t row) { return { 0.0f, 160.0f + row * 32.0f, 1024.0f, 32.0f }; }

// ---------------------------------------------------------------- letters

uint32_t Level(uint32_t level, uint32_t& w, uint32_t& h) {
    uint32_t at = 0;
    w = kSheetWide;
    h = kSheetHigh;
    for (; level; level--) {
        at += w * h;
        if (w == 1 && h == 1) {
            break;
        }
        w = std::max(w / 2, 1u);
        h = std::max(h / 2, 1u);
    }
    return at;
}

void Shrink(std::vector<uint32_t>& pixels) {
    uint32_t w;
    uint32_t h;
    const uint32_t* from = &pixels[Level(0, w, h)];
    for (uint32_t level = 1; w > 1 || h > 1; level++) {
        const uint32_t stride = w;
        const uint32_t right = w > 1;
        const uint32_t down = h > 1 ? w : 0;
        uint32_t* to = &pixels[Level(level, w, h)];
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                const uint32_t* p = from + y * 2 * stride + x * 2;
                const uint32_t a = p[0], b = p[right], c = p[down], d = p[down + right];
                const uint32_t even = (a & 0xFF00FF) + (b & 0xFF00FF) + (c & 0xFF00FF) + (d & 0xFF00FF) + 0x020002;
                const uint32_t odd = (a >> 8 & 0xFF00FF) + (b >> 8 & 0xFF00FF) + (c >> 8 & 0xFF00FF) + (d >> 8 & 0xFF00FF) + 0x020002;
                to[y * w + x] = (even >> 2 & 0xFF00FF) | (odd >> 2 & 0xFF00FF) << 8;
            }
        }
        from = to;
    }
}

void Texels(EGxTexCommand command, uint32_t, uint32_t, uint32_t, uint32_t level, void* userArg, uint32_t& stride, const void*& texels) {
    if (command == GxTex_Latch) {
        uint32_t w;
        uint32_t h;
        const uint32_t at = Level(level, w, h);
        const auto& pixels = static_cast<Sheet*>(userArg)->pixels;
        stride = w * sizeof(uint32_t);
        texels = at < pixels.size() ? &pixels[at] : nullptr;
    }
}

CGxTex* Upload(Sheet& sheet) {
    if (sheet.pixels.empty()) {
        return nullptr;
    }
    if (sheet.changed || !sheet.texture) {
        Shrink(sheet.pixels);
    }
    if (!sheet.texture) {
        sheet.texture = TextureCreate(kSheetWide, kSheetHigh, GxTex_Argb8888, GxTex_Argb8888, CGxTexFlags(GxTex_LinearMipLinear), &sheet, &Texels, "ArenaLive", 0);
        sheet.changed = false;
    }
    CGxTex* texture = sheet.texture ? TextureGetGxTex(sheet.texture, 1, nullptr) : nullptr;
    if (texture && sheet.changed) {
        GxTexUpdate(texture, 0, 0, kSheetWide, kSheetHigh, 1);
        sheet.changed = false;
    }
    return texture;
}

void Free(CTexture*& texture) {
    if (texture) {
        HandleClose(reinterpret_cast<HOBJECT>(texture));
        texture = nullptr;
    }
}

// The game's own letters, lent to Windows; letters they do not have come from its fonts.
const wchar_t* Face() {
    static const wchar_t* s_face;
    if (!s_face) {
        s_face = L"Arial";
        void* data = nullptr;
        uint32_t size = 0;
        if (SFile::LoadFile("Fonts\\FRIZQT__.TTF", &data, &size, 0, nullptr) && data) {
            DWORD fonts = 0;
            if (AddFontMemResourceEx(data, size, nullptr, &fonts) && fonts) {
                s_face = L"Friz Quadrata TT";
            }
            SFile::Unload(data);
        }
    }
    return s_face;
}

// What Windows writes on, kept for the next word: a scene may begin with eighty names.
struct Ink {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ bitmapBefore = nullptr;
    HGDIOBJ fontBefore = nullptr;
    uint32_t* bits = nullptr;               // kSheetWide by 64
    std::vector<std::pair<int32_t, HFONT>> fonts;
} s_ink;

void DropInk() {
    if (s_ink.dc) {
        SelectObject(s_ink.dc, s_ink.fontBefore);
        SelectObject(s_ink.dc, s_ink.bitmapBefore);
        DeleteObject(s_ink.bitmap);
        DeleteDC(s_ink.dc);
    }
    for (const auto& font : s_ink.fonts) {
        DeleteObject(font.second);
    }
    s_ink = {};
}

bool Ready(int32_t size) {
    if (!s_ink.dc) {
        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = kSheetWide;
        info.bmiHeader.biHeight = -64;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        const HDC dc = CreateCompatibleDC(nullptr);
        const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dc || !bitmap || !bits) {
            DeleteObject(bitmap);
            DeleteDC(dc);
            return false;
        }
        s_ink.dc = dc;
        s_ink.bitmap = bitmap;
        s_ink.bits = static_cast<uint32_t*>(bits);
        s_ink.bitmapBefore = SelectObject(dc, bitmap);
        s_ink.fontBefore = GetCurrentObject(dc, OBJ_FONT);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
    }
    for (const auto& font : s_ink.fonts) {
        if (font.first == size) {
            SelectObject(s_ink.dc, font.second);
            return true;
        }
    }
    const HFONT font = CreateFontW(-size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, Face());
    if (!font) {
        return false;
    }
    s_ink.fonts.push_back({ size, font });
    SelectObject(s_ink.dc, font);
    return true;
}

// Writes into a cell from its left edge. How many pixels it took.
float Write(Sheet& sheet, const Cell& cell, int32_t size, const std::string& text) {
    if (sheet.pixels.empty()) {
        uint32_t w;
        uint32_t h;
        sheet.pixels.resize(Level(~0u, w, h));
    }
    sheet.changed = true;
    const int32_t w = static_cast<int32_t>(cell.w);
    const int32_t h = static_cast<int32_t>(cell.h);
    uint32_t* to = &sheet.pixels[static_cast<uint32_t>(cell.y) * kSheetWide + static_cast<uint32_t>(cell.x)];
    for (int32_t y = 0; y < h; y++) {
        std::fill_n(to + y * kSheetWide, w, 0u);
    }
    wchar_t wide[256];
    const int32_t letters = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), wide, 256);
    if (letters <= 0) {
        return 0.0f;
    }

    if (!Ready(size)) {
        return 0.0f;
    }
    const HDC dc = s_ink.dc;
    for (int32_t y = 0; y < h; y++) {
        std::fill_n(s_ink.bits + y * kSheetWide, w, 0u);
    }
    const int32_t rim = size >= 36 ? 2 : 1;
    SIZE extent = {};
    GetTextExtentPoint32W(dc, wide, letters, &extent);
    RECT rect = { rim + 1, 0, w - rim - 1, h };
    DrawTextW(dc, wide, letters, &rect, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    GdiFlush();

    const uint32_t* ink = s_ink.bits;
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            uint32_t around = 0;
            for (int32_t dy = std::max(y - rim, 0); dy <= std::min(y + rim, h - 1); dy++) {
                for (int32_t dx = std::max(x - rim, 0); dx <= std::min(x + rim, w - 1); dx++) {
                    around = std::max(around, ink[dy * kSheetWide + dx] & 0xFF);
                }
            }
            to[y * kSheetWide + x] = around << 24 | (ink[y * kSheetWide + x] & 0xFF) * 0x010101;
        }
    }
    return static_cast<float>(std::min<int32_t>(extent.cx + 2 * rim + 2, w));
}

void Shape(const Cell& cell, float (*inside)(float x, float y)) {
    for (int32_t y = 0; y < static_cast<int32_t>(cell.h); y++) {
        for (int32_t x = 0; x < static_cast<int32_t>(cell.w); x++) {
            // Pixels inside of the edge, from -32 to 32 in both directions.
            const float cover = std::clamp(inside(x + 0.5f - cell.w / 2.0f, y + 0.5f - cell.h / 2.0f) + 0.5f, 0.0f, 1.0f);
            s_things.pixels[(static_cast<uint32_t>(cell.y) + y) * kSheetWide + static_cast<uint32_t>(cell.x) + x] = static_cast<uint32_t>(cover * 255.0f + 0.5f) << 24 | 0xFFFFFF;
        }
    }
}

void DrawThings() {
    if (!s_things.pixels.empty()) {
        return;
    }
    for (uint32_t n = 0; n < 10; n++) {
        s_digitWide[n] = Write(s_things, DigitCell(n), 52, std::string(1, static_cast<char>('0' + n)));
    }
    s_liveWide = Write(s_things, kLive, 30, "LIVE");
    s_replayWide = Write(s_things, kReplay, 30, "REPLAY");
    Shape({ kWhite.x - 8.0f, 0.0f, 32.0f, 32.0f }, [](float, float) { return 1.0f; });
    Shape(kDisc, [](float x, float y) { return 30.0f - sqrtf(x * x + y * y); });
    Shape(kArrow, [](float x, float y) { return std::min(24.0f - y, (y + 24.0f) * 0.447f - fabsf(x) * 0.894f); });     // points up
}

// ---------------------------------------------------------------- what the realm says

std::string Until(const char*& text, char end) {
    const char* stop = strchr(text, end);
    std::string part(text, stop ? stop - text : strlen(text));
    text = stop ? stop + 1 : text + part.size();
    return part;
}

void FreePictures() {
    for (FileTexture& one : s_pictures) {
        Free(one.texture);
    }
    s_pictures.clear();
}

void Show(const char* text) {
    unsigned scene = 0;
    unsigned kind = 0;
    int map = 0;
    int read = 0;
    Clear();
    if (sscanf(text, "%u:%u:%d:%n", &scene, &kind, &map, &read) != 3 || !read || !scene || kind > Fight) {
        return;
    }
    text += read;
    DrawThings();
    s_scene = scene;
    s_kind = kind;
    for (uint32_t side = 0; side < 2; side++) {
        s_sideWide[side] = Write(s_things, SideCell(side), 38, Until(text, ':'));
    }
    s_title = text;
    s_titleWide = Write(s_things, kTitle, 34, s_title);
    ArenaStage::Open(map, s_kind == Fight ? 0.04f : 0.16f);
}

// <n>:<side>:<class and the rest of his looks>:<name>
void Look(const char* text) {
    unsigned n = 0;
    unsigned side = 0;
    int read = 0;
    const char* name = strrchr(text, ':');
    if (sscanf(text, "%u:%u:%n", &n, &side, &read) != 2 || !read || n >= kMostActors || !name || name < text + read) {
        return;
    }
    if (s_actors.size() <= n) {
        s_actors.resize(n + 1);
    }
    Actor& actor = s_actors[n];
    actor.side = std::min(side, 2u);
    // In a saved match he may be somebody else in his next life.
    if (actor.cell >= 0 && actor.name != name + 1) {
        s_cells[actor.cell] = -1;
        actor.cell = -1;
    }
    actor.name = name + 1;
    const std::string looks(text + read, name);
    unsigned v[11] = {};
    sscanf(looks.c_str(), "%u:%u:%u:%u:%u:%u:%u:%u:%u:%u:%u", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9], &v[10]);
    actor.cls = v[0];
    actor.pet = (v[10] & 4) != 0;
    ArenaStage::Look(n, looks);
}

// The cell with his name; it is written when it is needed, in the place of the one nobody has needed for longest.
int32_t NameOf(uint32_t n, uint32_t now) {
    if (n >= s_actors.size()) {
        return -1;
    }
    Actor& actor = s_actors[n];
    actor.used = now;
    if (actor.cell < 0) {
        int32_t cell = 0;
        uint32_t longest = 0;
        for (int32_t i = 0; i < static_cast<int32_t>(kMostNames); i++) {
            const uint32_t idle = s_cells[i] < 0 ? ~0u : now - s_actors[s_cells[i]].used;
            if (idle > longest) {
                longest = idle;
                cell = i;
            }
        }
        if (s_cells[cell] >= 0) {
            s_actors[s_cells[cell]].cell = -1;
        }
        s_cells[cell] = static_cast<int32_t>(n);
        actor.cell = cell;
        s_nameWide[cell] = Write(s_names, NameCell(cell), 19, actor.name);
    }
    return actor.cell;
}

void AddLine(const Line& line) {
    s_lines.push_back(line);
    if (s_lines.size() > kLines) {
        s_lines.erase(s_lines.begin());
    }
}

// ---------------------------------------------------------------- the picture

uint32_t SideColor(uint32_t side) {
    if (side > 1) {
        return 0xFFFF8A2A;
    }
    return s_kind == Arena ? (side ? 0xFF4CC84C : 0xFFFFC93C) : (side ? 0xFFF04438 : 0xFF4A9BFF);
}

Layer& LayerOf(CGxTex* texture, uint32_t depth) {
    for (Layer& layer : s_layers) {
        if (layer.texture == texture && layer.depth == depth) {
            return layer;
        }
    }
    s_layers.push_back({ texture, depth, {} });
    return s_layers.back();
}

// A piece of a texture on a piece of the picture, cut off at the picture's edge.
void Put(CGxTex* texture, uint32_t depth, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t color) {
    if (!texture || x1 <= x0 || y1 <= y0 || x1 <= 0.0f || y1 <= 0.0f || x0 >= kWide || y0 >= kHigh) {
        return;
    }
    const float du = (u1 - u0) / (x1 - x0);
    const float dv = (v1 - v0) / (y1 - y0);
    const float cx0 = std::max(x0, 0.0f);
    const float cy0 = std::max(y0, 0.0f);
    const float cx1 = std::min(x1, kWide);
    const float cy1 = std::min(y1, kHigh);
    const float cu0 = u0 + (cx0 - x0) * du;
    const float cv0 = v0 + (cy0 - y0) * dv;
    const float cu1 = u0 + (cx1 - x0) * du;
    const float cv1 = v0 + (cy1 - y0) * dv;
    LayerOf(texture, depth).quads.push_back({ { { cx0, cy0 }, { cx1, cy0 }, { cx0, cy1 }, { cx1, cy1 } }, { { cu0, cv0 }, { cu1, cv0 }, { cu0, cv1 }, { cu1, cv1 } }, color });
}

void PutCell(CGxTex* sheet, uint32_t depth, const Cell& cell, float x0, float y0, float x1, float y1, uint32_t color) {
    Put(sheet, depth, x0, y0, x1, y1, cell.x / kSheetWide, cell.y / kSheetHigh, (cell.x + cell.w) / kSheetWide, (cell.y + cell.h) / kSheetHigh, color);
}

// Letters of that height, from x to the right. Where they end.
float PutText(CGxTex* sheet, uint32_t depth, Cell cell, float wide, float x, float y, float high, uint32_t color) {
    cell.w = wide;
    const float w = high * wide / cell.h;
    PutCell(sheet, depth, cell, x, y, x + w, y + high, color);
    return x + w;
}

CGxTex* File(const std::string& path) {
    for (const FileTexture& one : s_pictures) {
        if (one.path == path) {
            return one.texture && TextureIsLoaded(one.texture) ? TextureGetGxTex(one.texture, 0, nullptr) : nullptr;
        }
    }
    FileTexture one;
    one.path = path;
    if (SFile::FileExists(path.c_str())) {
        CStatus status;
        one.texture = TextureCreate(path.c_str(), CGxTexFlags(GxTex_Linear), &status, 0);
    }
    s_pictures.push_back(one);
    return nullptr;         // from the next frame on
}

// Where a class is on UI-Classes-Circles, four by four.
int32_t ClassPlace(uint32_t cls) {
    static const int8_t s_place[12] = { -1, 0, 8, 4, 2, 6, 9, 5, 1, 7, -1, 3 };
    return cls < 12 ? s_place[cls] : -1;
}

void PutClass(CGxTex* classes, uint32_t depth, uint32_t cls, float x, float y, float half, uint32_t color) {
    const int32_t place = ClassPlace(cls);
    if (place >= 0) {
        const float u = place % 4 * 0.25f;
        const float v = place / 4 * 0.25f;
        Put(classes, depth, x - half, y - half, x + half, y + half, u + 0.002f, v + 0.002f, u + 0.248f, v + 0.248f, color);
    }
}

// Over everybody's head how he is, and over who is near who he is.
void DrawTags(uint32_t now, CGxTex* things, CGxTex* names) {
    struct Place {
        float x0, y0, x1, y1;
    };
    static std::vector<Place> s_taken;
    s_taken.clear();
    const float ceiling = s_kind == Fight ? 0.55f : 1.6f;
    for (uint32_t n = 0; n < s_actors.size(); n++) {
        const Actor& actor = s_actors[n];
        const ArenaStage::Tag tag = ArenaStage::Where(n);
        if (!tag.seen || !tag.alive) {
            continue;
        }
        const float scale = std::clamp(14.0f / tag.away, 0.45f, 1.1f);
        const float x = tag.above.x * kWide;
        float y = tag.above.y * kHigh;
        // Under the score and over the title.
        y = std::max(y, ceiling);
        const float half = (actor.pet ? 0.5f : 0.8f) * scale;
        const float high = 0.13f * scale;
        const float tall = 0.42f * scale;
        const int32_t cell = !actor.pet && tag.away < kNamedWithin ? NameOf(n, now) : -1;
        // Names do not lie on each other: the later one goes over the earlier, or under it at the upper edge.
        const float reach = cell >= 0 ? std::max(half, tall * s_nameWide[cell] / 50.0f) : half;
        const float over = high + (cell >= 0 ? 0.06f + tall : 0.0f);
        const float stood = y;
        for (bool down : { false, true }) {
            y = stood;
            for (size_t i = 0; i < s_taken.size(); i++) {
                const Place& one = s_taken[i];
                if (x - reach < one.x1 && x + reach > one.x0 && y - over < one.y1 && y > one.y0) {
                    y = down ? one.y1 + over + 0.06f : one.y0 - 0.06f;
                    i = ~size_t(0);
                    if (y < ceiling || y > kHigh) {
                        break;
                    }
                }
            }
            if (y >= ceiling) {
                break;
            }
        }
        s_taken.push_back({ x - reach, y - over, x + reach, y });
        const uint32_t color = SideColor(actor.side);
        PutCell(things, 4, kWhite, x - half - 0.03f, y - high - 0.03f, x + half + 0.03f, y + 0.03f, 0xC0000000);
        PutCell(things, 5, kWhite, x - half, y - high, x - half + 2.0f * half * tag.health, y, color);
        if (cell >= 0) {
            PutText(names, 4, NameCell(cell), s_nameWide[cell], x - tall * s_nameWide[cell] / 50.0f, y - over, tall, 0xFFFFFFFF);
        }
    }
}

// From x to the left or to the right.
void PutNumber(CGxTex* things, uint32_t number, float middle, float y, float high, uint32_t color) {
    const std::string digits = std::to_string(number);
    float wide = 0.0f;
    for (const char c : digits) {
        wide += s_digitWide[c - '0'] * 0.9f / 64.0f * high;
    }
    float x = middle - wide / 2.0f;
    for (const char c : digits) {
        PutText(things, 7, DigitCell(c - '0'), s_digitWide[c - '0'], x, y, high, color);
        x += s_digitWide[c - '0'] * 0.9f / 64.0f * high;
    }
}

void DrawWords(uint32_t now, CGxTex* things, CGxTex* names, CGxTex* classes, CGxTex* skull) {
    if (s_kind != Fight) {
        PutCell(things, 6, kWhite, 0.0f, 0.0f, kWide, 1.0f, 0xC0080A0E);
        const float high = 0.66f;
        for (uint32_t side = 0; side < 2; side++) {
            const float wide = s_sideWide[side] / 48.0f * high;
            const uint32_t color = SideColor(side);
            if (s_kind == Duel) {
                // Two bars that run out towards the edges.
                const ArenaStage::Tag tag = ArenaStage::Where(side);
                const uint32_t cls = side < s_actors.size() ? s_actors[side].cls : 0;
                const float outer = side ? kWide - 1.1f : 1.1f;
                const float inner = side ? 8.3f : 7.7f;
                const float end = inner + (outer - inner) * std::clamp(tag.health, 0.0f, 1.0f);
                PutCell(things, 6, kWhite, std::min(inner, outer), 0.64f, std::max(inner, outer), 0.90f, 0xFF202228);
                PutCell(things, 7, kWhite, std::min(inner, end), 0.66f, std::max(inner, end), 0.88f, color);
                PutClass(classes, 7, cls, side ? kWide - 0.55f : 0.55f, 0.5f, 0.42f, 0xFFFFFFFF);
                PutText(things, 7, SideCell(side), s_sideWide[side], side ? outer - wide * 0.8f : outer, 0.06f, high * 0.8f, 0xFFFFFFFF);
            } else {
                PutText(things, 7, SideCell(side), s_sideWide[side], side ? 9.9f : 6.1f - wide, 0.17f, high, color);
                if (s_scored) {
                    PutNumber(things, s_score[side], side ? 9.0f : 7.0f, 0.07f, 0.86f, 0xFFFFFFFF);
                    PutCell(things, 7, kWhite, 7.9f, 0.46f, 8.1f, 0.54f, 0xFFB0B0B0);
                }
            }
        }
    }

    PutCell(things, 6, kWhite, 0.0f, kHigh - 0.8f, kWide, kHigh, 0xC0080A0E);
    float x;
    if (s_replay) {
        x = PutText(things, 7, kReplay, s_replayWide, 0.25f, kHigh - 0.68f, 0.56f, 0xFF7FC4FF);
    } else {
        const float pulse = 0.65f + 0.35f * sinf(now * 0.004f);
        PutCell(things, 7, kDisc, 0.25f, kHigh - 0.55f, 0.55f, kHigh - 0.25f, static_cast<uint32_t>(pulse * 255.0f) << 24 | 0xFF2A20);
        x = PutText(things, 7, kLive, s_liveWide, 0.65f, kHigh - 0.68f, 0.56f, 0xFFFF5040);
    }
    PutText(things, 7, kTitle, s_titleWide, x + 0.3f, kHigh - 0.72f, 0.64f, 0xFFFFE0A0);

    float y = s_kind == Fight ? 0.3f : 1.25f;
    for (const Line& line : s_lines) {
        const uint32_t age = now - line.since;
        if (age >= kLineStays) {
            continue;
        }
        const uint32_t alpha = static_cast<uint32_t>(std::min((kLineStays - age) / 1000.0f, 1.0f) * 255.0f) << 24;
        const float high = 0.44f;
        if (line.kill) {
            const int32_t one = NameOf(line.first, now);
            const int32_t two = NameOf(line.second, now);
            if (one < 0 || two < 0) {
                continue;
            }
            const float end = PutText(names, 7, NameCell(one), s_nameWide[one], 0.3f, y, high, alpha | (SideColor(s_actors[line.first].side) & 0xFFFFFF));
            Put(skull, 7, end + 0.08f, y, end + 0.52f, y + 0.44f, 0.0f, 0.0f, 1.0f, 1.0f, alpha | 0xFFFFFF);
            PutText(names, 7, NameCell(two), s_nameWide[two], end + 0.6f, y, high, alpha | (SideColor(s_actors[line.second].side) & 0xFFFFFF));
        } else {
            PutText(things, 7, RowCell(line.first), s_rowWide[line.first], 0.3f, y, high * 1.1f, alpha | 0xFFD860);
        }
        y += 0.5f;
    }
}
}

bool OnMessage(const char* text) {
    const uint32_t now = FrameTime::s_curTimeMs;
    if (!strncmp(text, "SHOW:", 5)) {
        Show(text + 5);
        s_lastNews = now;
        return true;
    }
    static const char* const s_verbs[] = { "LOOK:", "MOVE:", "DO:", "SCORE:", "KILL:", "SAY:", "REPLAY:", "CUT:" };
    for (size_t i = 0; i < std::size(s_verbs); i++) {
        const char* verb = s_verbs[i];
        const size_t length = strlen(verb);
        if (strncmp(text, verb, length)) {
            continue;
        }
        char* rest = nullptr;
        const uint32_t scene = strtoul(text + length, &rest, 10);
        if (!s_scene || scene != s_scene) {
            return true;
        }
        rest += *rest == ':';
        unsigned a = 0;
        unsigned b = 0;
        switch (i) {
            case 0:
                Look(rest);
                break;
            case 1:
                s_lastNews = now;
                ArenaStage::Move(rest, now);
                break;
            case 2:
                ArenaStage::Do(rest);
                break;
            case 3:
                s_scored = sscanf(rest, "%u:%u", &s_score[0], &s_score[1]) == 2;
                break;
            case 4:
                if (sscanf(rest, "%u:%u", &a, &b) == 2 && a < s_actors.size() && b < s_actors.size()) {
                    AddLine({ true, a, b, now });
                }
                break;
            case 5:
                s_rowWide[s_nextRow] = Write(s_things, RowCell(s_nextRow), 26, rest);
                AddLine({ false, s_nextRow, 0, now });
                s_nextRow = (s_nextRow + 1) % (kLines + 1);
                break;
            case 6:
                s_replay = true;
                break;
            default:
                Clear();
                break;
        }
        return true;
    }
    return false;
}

void Clear() {
    s_scene = 0;
    s_title.clear();
    s_scored = false;
    s_replay = false;
    s_lines.clear();
    s_actors.clear();
    std::fill(std::begin(s_cells), std::end(s_cells), -1);
    ArenaStage::Close();
}

void Leave() {
    Clear();
    ArenaStage::Leave();
    FreePictures();
    for (Sheet* sheet : { &s_names, &s_things }) {
        Free(sheet->texture);
        std::vector<uint32_t>().swap(sheet->pixels);
    }
    std::vector<Layer>().swap(s_layers);
    DropInk();
}

bool On() {
    if (s_scene && FrameTime::s_curTimeMs - s_lastNews > kSilence) {
        Clear();
    }
    return s_scene != 0;
}

const char* Title() {
    return s_title.c_str();
}

bool IsReplay() {
    return s_replay;
}

void Draw(uint32_t now, float pixels) {
    if (!On() || !ArenaStage::Begin(now, pixels)) {
        return;
    }
    for (Layer& layer : s_layers) {
        layer.quads.clear();
    }
    CGxTex* classes = File("Interface\\TargetingFrame\\UI-Classes-Circles.blp");
    CGxTex* skull = File("Interface\\TargetingFrame\\UI-TargetingFrame-Skull.blp");
    // The letters of the last picture: what is new on the sheets is there with the next one.
    CGxTex* things = Upload(s_things);
    CGxTex* names = Upload(s_names);
    DrawTags(now, things, names);
    DrawWords(now, things, names, classes, skull);
    s_layers.erase(std::remove_if(s_layers.begin(), s_layers.end(), [](const Layer& layer) { return layer.quads.empty(); }), s_layers.end());
    std::stable_sort(s_layers.begin(), s_layers.end(), [](const Layer& a, const Layer& b) { return a.depth < b.depth; });

    std::vector<C3Vector> positions;
    std::vector<C2Vector> coords;
    std::vector<CImVector> colors;
    std::vector<uint16_t> indices;
    const C3Vector normal(0.0f, 0.0f, 1.0f);
    for (const Layer& layer : s_layers) {
        positions.clear();
        coords.clear();
        colors.clear();
        indices.clear();
        for (const Quad& quad : layer.quads) {
            const uint16_t first = static_cast<uint16_t>(positions.size());
            CImVector color;
            memcpy(&color, &quad.color, 4);
            for (int32_t i = 0; i < 4; i++) {
                positions.push_back(C3Vector(quad.at[i].x, kHigh - quad.at[i].y, 0.0f));
                coords.push_back(quad.uv[i]);
                colors.push_back(color);
            }
            for (const uint16_t i : { 0, 1, 2, 2, 1, 3 }) {
                indices.push_back(first + i);
            }
        }
        GxTexSetWrap(layer.texture, GxTex_Clamp, GxTex_Clamp);
        g_theGxDevicePtr->RsSet(GxRs_Texture0, layer.texture);
        GxPrimLockVertexPtrs(static_cast<uint32_t>(positions.size()), positions.data(), sizeof(C3Vector), &normal, 0, colors.data(), sizeof(CImVector),
            nullptr, 0, coords.data(), sizeof(C2Vector), nullptr, 0);
        GxDrawLockedElements(GxPrim_Triangles, static_cast<uint32_t>(indices.size()), indices.data());
        GxPrimUnlockVertexPtrs();
    }
    ArenaStage::End();
}

CGxTex* Picture() {
    return s_scene ? ArenaStage::Picture() : nullptr;
}

const char* Report() {
    return ArenaStage::Report();
}
}
