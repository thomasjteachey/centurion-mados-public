#include "WoW/Source/WorldClient/ArenaLive.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include "Engine/Source/Base/Status.h"
#include "Engine/Source/Base/Handle.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/Gx/CGxTexFlags.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Services/Texture.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/Ui/MinimapFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"

namespace ArenaLive {
namespace {
enum Kind : uint32_t {
    Battleground,
    Arena,
    Duel,
    Fight,
};

constexpr uint32_t kBase = 85;                  // of the realm's digits
constexpr size_t kMostActors = 80;
constexpr float kStep = 550.0f;                 // ms a step of somebody takes; the realm tells one every 500
constexpr float kLeap = 60.0f;                  // yards: he did not walk that
constexpr uint32_t kLineStays = 9000;           // ms, in the list of who killed whom
constexpr size_t kLines = 5;
constexpr uint32_t kSilence = 4000;             // ms without news: too far away for the realm, or it has gone on without us
constexpr uint32_t kWideShot = 8000;            // the whole battleground, then close to where they fight
constexpr uint32_t kCloseShot = 12000;
constexpr float kTile = 533.33333f;             // yards of a minimap tile
constexpr uint32_t kSheetWide = 1024;
constexpr uint32_t kSheetHigh = 512;
constexpr float kPixels = 64.0f;                // of a sheet for each unit of the picture

struct Actor {
    bool known = false;
    uint32_t side = 0;
    uint32_t cls = 0;
    bool seen = false;
    bool placed = false;
    C2Vector from;                              // world x, y
    C2Vector to;
    uint32_t since = 0;
    float facing = 0.0f;
    float health = 0.0f;
    bool flag = false;
    bool combat = false;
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
int32_t s_map;
int32_t s_zone;
C2Vector s_origin;
float s_step;
std::string s_title;
uint32_t s_score[2];
bool s_scored;
Actor s_actors[kMostActors];
std::vector<Line> s_lines;
uint32_t s_nextRow;

Sheet s_names;                                  // four columns of twenty
Sheet s_things;                                 // the rest, see Cells below
float s_nameWide[kMostActors];                  // pixels
float s_titleWide;
float s_sideWide[2];
float s_rowWide[kLines + 1];
float s_digitWide[10];
float s_liveWide;
std::vector<FileTexture> s_pictures;

C2Vector s_eye;                                 // the middle of what is seen, and its height in yards
float s_yards;
bool s_eyeSet;
uint32_t s_lastPicture;
uint32_t s_lastNews;
uint32_t s_shotSince;
int32_t s_star = -1;                            // the one a close shot follows
const WorldMapAreaRec* s_area;
bool s_useArea;

std::vector<Layer> s_layers;

Cell NameCell(size_t n) { return { static_cast<float>(n / 20 * 256), static_cast<float>(n % 20 * 25), 256.0f, 25.0f }; }
Cell DigitCell(uint32_t n) { return { n * 48.0f, 0.0f, 48.0f, 64.0f }; }
constexpr Cell kWhite = { 488.0f, 8.0f, 16.0f, 16.0f };
constexpr Cell kDisc = { 520.0f, 0.0f, 64.0f, 64.0f };
constexpr Cell kArrow = { 592.0f, 0.0f, 64.0f, 64.0f };
constexpr Cell kLive = { 672.0f, 12.0f, 160.0f, 40.0f };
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
    Shape({ kWhite.x - 8.0f, 0.0f, 32.0f, 32.0f }, [](float, float) { return 1.0f; });
    Shape(kDisc, [](float x, float y) { return 30.0f - sqrtf(x * x + y * y); });
    Shape(kArrow, [](float x, float y) { return std::min(24.0f - y, (y + 24.0f) * 0.447f - fabsf(x) * 0.894f); });     // points up
}

// ---------------------------------------------------------------- what the realm says

int32_t Digit(char c) {
    const int32_t value = c - '#';
    return value >= 0 && value < static_cast<int32_t>(kBase) ? value : -1;
}

C2Vector At(const Actor& actor, uint32_t now) {
    const float t = std::clamp(static_cast<float>(now - actor.since) / kStep, 0.0f, 1.0f);
    return C2Vector(actor.from.x + (actor.to.x - actor.from.x) * t, actor.from.y + (actor.to.y - actor.from.y) * t);
}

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
    int zone = 0;
    float x = 0.0f;
    float y = 0.0f;
    float step = 0.0f;
    int read = 0;
    Clear();
    if (sscanf(text, "%u:%u:%d:%d:%f:%f:%f:%n", &scene, &kind, &map, &zone, &x, &y, &step, &read) != 7 || !read || !scene || kind > Fight || !(step > 0.0f)) {
        return;
    }
    text += read;
    DrawThings();
    s_scene = scene;
    s_kind = kind;
    s_map = map;
    s_zone = zone;
    s_origin = C2Vector(x, y);
    s_step = step;
    for (uint32_t side = 0; side < 2; side++) {
        s_sideWide[side] = Write(s_things, SideCell(side), 38, Until(text, ':'));
    }
    s_title = text;
    s_titleWide = Write(s_things, kTitle, 34, s_title);

    // The drawn map of the place: the whole battleground's, or the zone's.
    s_area = nullptr;
    for (int32_t i = 0; i < g_worldMapAreaDB.m_numRecords; i++) {
        const WorldMapAreaRec* rec = g_worldMapAreaDB.GetRecordByIndex(i);
        if (rec && rec->m_mapID == map && rec->m_areaName && *rec->m_areaName && rec->m_locLeft != rec->m_locRight && rec->m_locTop != rec->m_locBottom
            && (rec->m_areaID == zone || (kind <= Arena && !s_area))) {
            s_area = rec;
        }
    }
    // Close to the ground the minimap's tiles are sharper; a battleground's own map is the better one.
    char path[260];
    s_useArea = s_area && (kind <= Arena || !MinimapTilePath(map, static_cast<int32_t>(floorf(32.0f - y / kTile)), static_cast<int32_t>(floorf(32.0f - x / kTile)), path, sizeof(path)));
}

void Cast(const char* text) {
    while (*text) {
        unsigned n = 0;
        unsigned side = 0;
        unsigned cls = 0;
        int read = 0;
        if (sscanf(text, "%u,%u,%u,%n", &n, &side, &cls, &read) != 3 || !read || n >= kMostActors) {
            return;
        }
        text += read;
        const std::string name = Until(text, ';');
        Actor& actor = s_actors[n];
        actor = {};
        actor.known = true;
        actor.side = std::min(side, 2u);
        actor.cls = cls;
        s_nameWide[n] = Write(s_names, NameCell(n), 19, name);
    }
}

void Move(const char* text, uint32_t now) {
    s_lastNews = now;
    for (Actor& actor : s_actors) {
        actor.seen = false;
    }
    for (; strlen(text) >= 7; text += 7) {
        int32_t d[7];
        bool good = true;
        for (int32_t i = 0; i < 7; i++) {
            d[i] = Digit(text[i]);
            good &= d[i] >= 0;
        }
        if (!good || d[0] >= static_cast<int32_t>(kMostActors) || !s_actors[d[0]].known) {
            continue;
        }
        Actor& actor = s_actors[d[0]];
        const float low = -static_cast<float>(kBase * kBase / 2) * s_step;
        const C2Vector to(s_origin.x + low + (d[1] * static_cast<int32_t>(kBase) + d[2]) * s_step, s_origin.y + low + (d[3] * static_cast<int32_t>(kBase) + d[4]) * s_step);
        const C2Vector from = At(actor, now);
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        actor.from = actor.placed && dx * dx + dy * dy < kLeap * kLeap ? from : to;
        actor.to = to;
        actor.since = now;
        actor.placed = true;
        actor.seen = true;
        actor.facing = d[5] * 6.2831853f / kBase;
        actor.combat = d[6] >= 42;
        actor.flag = d[6] % 42 >= 21;
        actor.health = d[6] % 21 / 20.0f;
    }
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
    if (!texture || x1 <= x0 || y1 <= y0 || x1 <= 0.0f || y1 <= 0.0f || x0 >= WIDE || y0 >= HIGH) {
        return;
    }
    const float du = (u1 - u0) / (x1 - x0);
    const float dv = (v1 - v0) / (y1 - y0);
    const float cx0 = std::max(x0, 0.0f);
    const float cy0 = std::max(y0, 0.0f);
    const float cx1 = std::min(x1, WIDE);
    const float cy1 = std::min(y1, HIGH);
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

C2Vector ToPicture(const C2Vector& world) {
    const float scale = HIGH / s_yards;
    return C2Vector(WIDE / 2.0f + (s_eye.y - world.y) * scale, HIGH / 2.0f + (s_eye.x - world.x) * scale);
}

// Where to look: at all of them, or in a battleground by turns at where the most of them fight.
void Aim(uint32_t now) {
    C2Vector low(1e9f, 1e9f);
    C2Vector high(-1e9f, -1e9f);
    uint32_t count = 0;
    for (const Actor& actor : s_actors) {
        if (actor.seen) {
            const C2Vector at = At(actor, now);
            low = C2Vector(std::min(low.x, at.x), std::min(low.y, at.y));
            high = C2Vector(std::max(high.x, at.x), std::max(high.y, at.y));
            count++;
        }
    }
    if (!count) {
        return;
    }
    const float least = s_kind == Duel ? 70.0f : s_kind == Fight ? 75.0f : 80.0f;
    C2Vector eye((low.x + high.x) / 2.0f, (low.y + high.y) / 2.0f);
    // Room above for the score and below for the title.
    float yards = std::max({ least, (high.x - low.x) * 1.45f + 12.0f, (high.y - low.y) * 1.15f * HIGH / WIDE + 10.0f });

    const uint32_t shot = now - s_shotSince;
    if (s_kind == Battleground && yards > 130.0f) {
        if (s_star < 0 && shot > kWideShot) {
            int32_t most = 1;
            for (int32_t i = 0; i < static_cast<int32_t>(kMostActors); i++) {
                if (!s_actors[i].seen || !s_actors[i].combat || s_actors[i].health <= 0.0f) {
                    continue;
                }
                int32_t near_ = 0;
                for (const Actor& other : s_actors) {
                    const float dx = other.to.x - s_actors[i].to.x;
                    const float dy = other.to.y - s_actors[i].to.y;
                    near_ += other.seen && other.combat && dx * dx + dy * dy < 35.0f * 35.0f;
                }
                if (near_ > most) {
                    most = near_;
                    s_star = i;
                }
            }
            if (s_star >= 0) {
                s_shotSince = now;
            }
        } else if (s_star >= 0 && (shot > kCloseShot || !s_actors[s_star].seen)) {
            s_star = -1;
            s_shotSince = now;
        }
    } else {
        s_star = -1;
    }
    if (s_star >= 0) {
        const C2Vector star = At(s_actors[s_star], now);
        C2Vector sum(0.0f, 0.0f);
        float n = 0.0f;
        for (const Actor& actor : s_actors) {
            const C2Vector at = At(actor, now);
            if (actor.seen && (at.x - star.x) * (at.x - star.x) + (at.y - star.y) * (at.y - star.y) < 35.0f * 35.0f) {
                sum = C2Vector(sum.x + at.x, sum.y + at.y);
                n += 1.0f;
            }
        }
        eye = C2Vector(sum.x / n, sum.y / n);
        yards = 80.0f;
    }

    if (!s_eyeSet) {
        s_eyeSet = true;
        s_eye = eye;
        s_yards = yards;
    }
    const float part = 1.0f - expf(-static_cast<float>(std::min(now - s_lastPicture, 1000u)) / 700.0f);
    s_eye = C2Vector(s_eye.x + (eye.x - s_eye.x) * part, s_eye.y + (eye.y - s_eye.y) * part);
    s_yards *= powf(yards / s_yards, part);
}

void DrawMap() {
    constexpr uint32_t kShade = 0xFFC8C8C8;
    if (s_useArea) {
        // Twelve tiles of 256 pixels, of which 1002 by 668 are the map.
        const float perYardX = 1002.0f / (s_area->m_locLeft - s_area->m_locRight);
        const float perYardY = 668.0f / (s_area->m_locTop - s_area->m_locBottom);
        for (int32_t i = 0; i < 12; i++) {
            const float px0 = i % 4 * 256.0f;
            const float py0 = i / 4 * 256.0f;
            const float px1 = std::min(px0 + 256.0f, 1002.0f);
            const float py1 = std::min(py0 + 256.0f, 668.0f);
            const C2Vector a = ToPicture(C2Vector(s_area->m_locTop - py0 / perYardY, s_area->m_locLeft - px0 / perYardX));
            const C2Vector b = ToPicture(C2Vector(s_area->m_locTop - py1 / perYardY, s_area->m_locLeft - px1 / perYardX));
            if (b.x <= 0.0f || b.y <= 0.0f || a.x >= WIDE || a.y >= HIGH) {
                continue;
            }
            const std::string name = s_area->m_areaName;
            Put(File("Interface\\WorldMap\\" + name + "\\" + name + std::to_string(i + 1) + ".blp"), 1, a.x, a.y, b.x, b.y, 0.0f, 0.0f, (px1 - px0) / 256.0f, (py1 - py0) / 256.0f, kShade);
        }
        return;
    }
    const float halfWide = s_yards * WIDE / HIGH / 2.0f;
    const int32_t left = static_cast<int32_t>(floorf(32.0f - (s_eye.y + halfWide) / kTile));
    const int32_t right = static_cast<int32_t>(floorf(32.0f - (s_eye.y - halfWide) / kTile));
    const int32_t top = static_cast<int32_t>(floorf(32.0f - (s_eye.x + s_yards / 2.0f) / kTile));
    const int32_t bottom = static_cast<int32_t>(floorf(32.0f - (s_eye.x - s_yards / 2.0f) / kTile));
    for (int32_t row = std::max(top, 0); row <= std::min({ bottom, 63, top + 5 }); row++) {
        for (int32_t column = std::max(left, 0); column <= std::min({ right, 63, left + 8 }); column++) {
            char path[260];
            if (MinimapTilePath(s_map, column, row, path, sizeof(path))) {
                const C2Vector a = ToPicture(C2Vector((32.0f - row) * kTile, (32.0f - column) * kTile));
                const C2Vector b = ToPicture(C2Vector((31.0f - row) * kTile, (31.0f - column) * kTile));
                Put(File(path), 1, a.x, a.y, b.x, b.y, 0.0f, 0.0f, 1.0f, 1.0f, kShade);
            }
        }
    }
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

void DrawActors(uint32_t now, CGxTex* things, CGxTex* names, CGxTex* classes, CGxTex* skull) {
    uint32_t inView = 0;
    for (const Actor& actor : s_actors) {
        if (actor.seen) {
            const C2Vector p = ToPicture(At(actor, now));
            inView += p.x > 0.0f && p.y > 0.0f && p.x < WIDE && p.y < HIGH;
        }
    }
    const float half = s_kind >= Duel ? 0.42f : std::clamp(36.0f / s_yards, 0.22f, 0.36f);
    const bool named = s_kind != Duel && inView <= 24 && s_yards < 140.0f;
    for (size_t n = 0; n < kMostActors; n++) {
        const Actor& actor = s_actors[n];
        if (!actor.seen) {
            continue;
        }
        const C2Vector p = ToPicture(At(actor, now));
        if (p.x < -1.0f || p.y < -1.0f || p.x > WIDE + 1.0f || p.y > HIGH + 1.0f) {
            continue;
        }
        const bool alive = actor.health > 0.0f;
        const uint32_t color = alive ? SideColor(actor.side) : 0xFF3A3A3A;
        if (alive && p.x > 1.0f && p.y > 1.0f && p.x < WIDE - 1.0f && p.y < HIGH - 1.0f) {
            // Which way he looks. North is up and west to the left.
            const C2Vector ahead(-sinf(actor.facing), -cosf(actor.facing));
            const C2Vector side(-ahead.y, ahead.x);
            const float tip = half * 1.62f;
            const float foot = half * 0.72f;
            const float wing = half * 0.5f;
            const auto corner = [&](float along, float across) {
                return C2Vector(p.x + ahead.x * along + side.x * across, p.y + ahead.y * along + side.y * across);
            };
            const float u0 = kArrow.x / kSheetWide;
            const float u1 = (kArrow.x + kArrow.w) / kSheetWide;
            const float v1 = kArrow.h / kSheetHigh;
            if (things) {
                LayerOf(things, 2).quads.push_back({ { corner(tip, -wing), corner(tip, wing), corner(foot, -wing), corner(foot, wing) }, { { u0, 0.0f }, { u1, 0.0f }, { u0, v1 }, { u1, v1 } }, color });
            }
        }
        PutCell(things, 2, kDisc, p.x - half * 1.2f, p.y - half * 1.2f, p.x + half * 1.2f, p.y + half * 1.2f, color);
        if (actor.cls) {
            PutClass(classes, 3, actor.cls, p.x, p.y, half, alive ? 0xFFFFFFFF : 0xFF606060);
        } else {
            Put(skull, 3, p.x - half * 0.8f, p.y - half * 0.8f, p.x + half * 0.8f, p.y + half * 0.8f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFF);
        }
        if (alive) {
            const float y = p.y + half * 1.3f;
            PutCell(things, 4, kWhite, p.x - half * 1.1f, y, p.x + half * 1.1f, y + 0.13f, 0xD0000000);
            PutCell(things, 5, kWhite, p.x - half * 1.1f + 0.02f, y + 0.02f, p.x - half * 1.1f + 0.02f + (half * 2.2f - 0.04f) * actor.health, y + 0.11f,
                actor.health > 0.5f ? 0xFF3CD04C : actor.health > 0.25f ? 0xFFE8C030 : 0xFFE84030);
        }
        if (actor.flag) {
            // He carries the other side's.
            Put(File(actor.side ? "Interface\\WorldStateFrame\\AllianceFlag.blp" : "Interface\\WorldStateFrame\\HordeFlag.blp"), 5,
                p.x + half * 0.3f, p.y - half * 2.2f, p.x + half * 2.1f, p.y - half * 0.4f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFF);
        }
        if (named) {
            const float high = 0.36f;
            const float wide = high * s_nameWide[n] / 25.0f;
            PutText(names, 4, NameCell(n), s_nameWide[n], p.x - wide / 2.0f, p.y - half * 1.25f - high, high, alive ? 0xFFFFFFFF : 0xFF909090);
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
        PutCell(things, 6, kWhite, 0.0f, 0.0f, WIDE, 1.0f, 0xC0080A0E);
        const float high = 0.66f;
        for (uint32_t side = 0; side < 2; side++) {
            const float wide = s_sideWide[side] / 48.0f * high;
            const uint32_t color = SideColor(side);
            if (s_kind == Duel) {
                // Two bars that run out towards the edges.
                const Actor& actor = s_actors[side];
                const float outer = side ? WIDE - 1.1f : 1.1f;
                const float inner = side ? 8.3f : 7.7f;
                const float end = inner + (outer - inner) * (actor.seen ? actor.health : 0.0f);
                PutCell(things, 6, kWhite, std::min(inner, outer), 0.64f, std::max(inner, outer), 0.90f, 0xFF202228);
                PutCell(things, 7, kWhite, std::min(inner, end), 0.66f, std::max(inner, end), 0.88f, color);
                PutClass(classes, 7, actor.cls, side ? WIDE - 0.55f : 0.55f, 0.5f, 0.42f, 0xFFFFFFFF);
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

    PutCell(things, 6, kWhite, 0.0f, HIGH - 0.8f, WIDE, HIGH, 0xC0080A0E);
    const float pulse = 0.65f + 0.35f * sinf(now * 0.004f);
    PutCell(things, 7, kDisc, 0.25f, HIGH - 0.55f, 0.55f, HIGH - 0.25f, static_cast<uint32_t>(pulse * 255.0f) << 24 | 0xFF2A20);
    const float x = PutText(things, 7, kLive, s_liveWide, 0.65f, HIGH - 0.68f, 0.56f, 0xFFFF5040);
    PutText(things, 7, kTitle, s_titleWide, x + 0.3f, HIGH - 0.72f, 0.64f, 0xFFFFE0A0);

    float y = s_kind == Fight ? 0.3f : 1.25f;
    for (const Line& line : s_lines) {
        const uint32_t age = now - line.since;
        if (age >= kLineStays) {
            continue;
        }
        const uint32_t alpha = static_cast<uint32_t>(std::min((kLineStays - age) / 1000.0f, 1.0f) * 255.0f) << 24;
        const float high = 0.44f;
        if (line.kill) {
            const float end = PutText(names, 7, NameCell(line.first), s_nameWide[line.first], 0.3f, y, high, alpha | (SideColor(s_actors[line.first].side) & 0xFFFFFF));
            Put(skull, 7, end + 0.08f, y, end + 0.52f, y + 0.44f, 0.0f, 0.0f, 1.0f, 1.0f, alpha | 0xFFFFFF);
            PutText(names, 7, NameCell(line.second), s_nameWide[line.second], end + 0.6f, y, high, alpha | (SideColor(s_actors[line.second].side) & 0xFFFFFF));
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
        s_shotSince = now;
        return true;
    }
    static const char* const s_verbs[] = { "CAST:", "MOVE:", "SCORE:", "KILL:", "SAY:", "CUT:" };
    for (size_t i = 0; i < 6; i++) {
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
                Cast(rest);
                break;
            case 1:
                Move(rest, now);
                break;
            case 2:
                s_scored = sscanf(rest, "%u:%u", &s_score[0], &s_score[1]) == 2;
                break;
            case 3:
                if (sscanf(rest, "%u:%u", &a, &b) == 2 && a < kMostActors && b < kMostActors && s_actors[a].known && s_actors[b].known) {
                    AddLine({ true, a, b, now });
                }
                break;
            case 4:
                s_rowWide[s_nextRow] = Write(s_things, RowCell(s_nextRow), 26, rest);
                AddLine({ false, s_nextRow, 0, now });
                s_nextRow = (s_nextRow + 1) % (kLines + 1);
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
    s_lines.clear();
    s_eyeSet = false;
    s_star = -1;
    for (Actor& actor : s_actors) {
        actor = {};
    }
    FreePictures();
}

void Leave() {
    Clear();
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

const std::vector<Layer>& Picture(uint32_t now) {
    for (Layer& layer : s_layers) {
        layer.quads.clear();
    }
    if (!s_scene) {
        s_layers.clear();
        return s_layers;
    }
    CGxTex* things = Upload(s_things);
    CGxTex* names = Upload(s_names);
    CGxTex* classes = File("Interface\\TargetingFrame\\UI-Classes-Circles.blp");
    CGxTex* skull = File("Interface\\TargetingFrame\\UI-TargetingFrame-Skull.blp");
    Aim(now);
    s_lastPicture = now;
    PutCell(things, 0, kWhite, 0.0f, 0.0f, WIDE, HIGH, 0xFF14181C);
    if (s_eyeSet) {
        DrawMap();
        DrawActors(now, things, names, classes, skull);
    }
    DrawWords(now, things, names, classes, skull);
    s_layers.erase(std::remove_if(s_layers.begin(), s_layers.end(), [](const Layer& layer) { return layer.quads.empty(); }), s_layers.end());
    std::stable_sort(s_layers.begin(), s_layers.end(), [](const Layer& a, const Layer& b) { return a.depth < b.depth; });
    return s_layers;
}
}
