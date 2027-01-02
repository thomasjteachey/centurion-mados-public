#include "WoW/Source/WorldClient/InnPictures.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/Base/Handle.h"
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/CGxTexFlags.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Gxu/Gxu.h"
#include "Engine/Source/Model2/M2Light.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/ShaderEffect/ShaderEffect.h"
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/Tempest/CiRect.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/Net/Types.h"
#include "WoW/Source/Object/ObjectClient/GameObject_C.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ChatFrame.h"
#include "WoW/Source/Ui/Types.h"
#include "WoW/Source/WorldClient/ArenaLive.h"
#include "WoW/Source/WorldClient/ArenaStage.h"
#include "WoW/Source/WorldClient/CWorldSceneRender.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/MapLoad.h"
#include "WoW/Source/WorldClient/OilPaint.h"
#include "WoW/Source/WorldClient/World.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

namespace InnPictures {
namespace {
constexpr int32_t kWide = 720;              // what is painted, 4 to 3
constexpr int32_t kHigh = 540;
constexpr uint32_t kCanvas = 512;           // and what hangs, which the graphics card wants in powers of two
constexpr uint32_t kPlateWide = 512;
constexpr uint32_t kPlateHigh = 128;
constexpr float kShape = 3.0f / 4.0f;       // high by wide
constexpr float kSeenFrom = 75.0f;          // yards
constexpr float kPaintFrom = 65.0f;         // and from here on it is made ready
constexpr size_t kKept = 16;                // finished ones, over all inns
constexpr uint32_t kAskAgain = 8000;        // ms, for what was to be seen in it
constexpr uint32_t kTell = 200;             // between two lines of who stands where, as the realm of a live fight has it
constexpr uint32_t kBehind = 500;           // ArenaStage shows what happens so much later
constexpr uint32_t kPatient = 6000;         // this long it waits for every bush around them
constexpr uint32_t kLongest = 30000;        // for one picture: then it is given up and tried again later
constexpr float kFov = 0.82f;               // ArenaStage's, from top to bottom
constexpr uint32_t kBright = 0xA8A29A;      // the light of an inn on it; the full screen glow adds some
constexpr uint32_t kPlateBright = 0xB0A890;
constexpr float kRoom = 0.6f;                // the light on somebody in such an inn

struct Hanging {
    uint32_t id = 0;
    C3Vector place;                         // the middle of the canvas, on the wall
    float facing = 0.0f;                    // away from the wall
    float width = 1.6f;                     // of the canvas, yards
    std::string name;
    std::string title;
    uint32_t asked = 0;
    uint32_t tries = 0;
};

// What was to be seen when it was sketched, as the realm kept it.
struct Sketch {
    uint32_t id = 0;
    int32_t map = -1;
    std::vector<std::string> looks;
    std::string stand;                      // ArenaStage::Move
    std::string deeds;                      // what lasts: shapes, spells on them
    std::string moment;                     // what somebody is in the middle of
    uint32_t after = 400;                   // ms into that
    bool whole = false;
};

struct Painted {
    uint32_t id = 0;
    std::vector<uint32_t> canvasPixels;     // with all its smaller copies
    std::vector<uint32_t> platePixels;
    CTexture* canvas = nullptr;
    CTexture* plate = nullptr;
    uint32_t seen = 0;
};

// One picture is made at a time.
struct Studio {
    enum Step : uint8_t {
        IDLE,
        SETTING,                            // they are dressed and the place is read
        FRAMING,                            // the camera has gone to where they fill the picture
        POSING,                             // the blow falls
        PAINTING,                           // on a thread of its own
    } step = IDLE;
    uint32_t id = 0;
    uint32_t began = 0;
    uint32_t since = 0;
    uint32_t told = 0;
    uint32_t shot = 1;
    C3Vector eye;
    std::thread hand;
    std::atomic<bool> done{false};
    std::vector<uint32_t> pixels;
};

std::vector<Hanging> s_wall;
std::vector<Hanging> s_coming;
size_t s_expected;
std::vector<Sketch> s_sketches;
std::vector<std::unique_ptr<Painted>> s_painted;
Studio s_studio;
CTexture* s_white;
CTexture* s_bare;                           // the primed canvas, until the picture is ready
std::vector<uint32_t> s_barePixels;
CVar* s_show;
char s_report[700];
uint32_t s_took;                            // ms, the last one from first to last
uint32_t s_grabbed;                         // and what reading it back cost

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float Length(const C3Vector& v) {
    return sqrtf(Dot(v, v));
}

void Free(CTexture*& texture) {
    if (texture) {
        HandleClose(reinterpret_cast<HOBJECT>(texture));
        texture = nullptr;
    }
}

void Send(const std::string& text) {
    const char* name = ClientServices::GetCharacterName();
    if (!name || !*name) {
        return;
    }
    const std::string message = "CCGAMEREQ\tPICTURE:" + text;
    CDataStore msg;
    msg.Put(static_cast<uint32_t>(CMSG_MESSAGECHAT));
    msg.Put(static_cast<uint32_t>(CHAT_MSG_WHISPER));
    msg.Put(static_cast<uint32_t>(0xFFFFFFFF));
    msg.PutString(name);
    msg.PutString(message.c_str());
    msg.Finalize();
    ClientServices::Send2(&msg);
}

Sketch* SketchOf(uint32_t id) {
    for (Sketch& sketch : s_sketches) {
        if (sketch.id == id) {
            return &sketch;
        }
    }
    return nullptr;
}

Painted* PaintedOf(uint32_t id) {
    for (const auto& one : s_painted) {
        if (one->id == id) {
            return one.get();
        }
    }
    return nullptr;
}

// ---------------------------------------------------------------- textures

// Where a smaller copy begins among the pixels; ~0: how many there are in all.
size_t LevelAt(uint32_t level, uint32_t& w, uint32_t& h) {
    size_t at = 0;
    for (uint32_t i = 0; i < level; i++) {
        at += static_cast<size_t>(w) * h;
        if (w == 1 && h == 1) {
            return at;
        }
        w = std::max(w / 2, 1u);
        h = std::max(h / 2, 1u);
    }
    return at;
}

void Shrink(std::vector<uint32_t>& pixels, uint32_t w, uint32_t h) {
    uint32_t cw = w;
    uint32_t ch = h;
    pixels.resize(LevelAt(~0u, cw, ch));
    cw = w;
    ch = h;
    size_t from = 0;
    while (cw > 1 || ch > 1) {
        const uint32_t nw = std::max(cw / 2, 1u);
        const uint32_t nh = std::max(ch / 2, 1u);
        const size_t to = from + static_cast<size_t>(cw) * ch;
        for (uint32_t y = 0; y < nh; y++) {
            for (uint32_t x = 0; x < nw; x++) {
                uint32_t sum[4] = {};
                for (uint32_t i = 0; i < 4; i++) {
                    const uint32_t one = pixels[from + std::min(y * 2 + i / 2, ch - 1) * cw + std::min(x * 2 + i % 2, cw - 1)];
                    for (uint32_t part = 0; part < 4; part++) {
                        sum[part] += one >> part * 8 & 0xFF;
                    }
                }
                pixels[to + static_cast<size_t>(y) * nw + x] = (sum[0] + 2) / 4 | (sum[1] + 2) / 4 << 8 | (sum[2] + 2) / 4 << 16 | (sum[3] + 2) / 4 << 24;
            }
        }
        from = to;
        cw = nw;
        ch = nh;
    }
}

template <uint32_t Wide, uint32_t High>
void Texels(EGxTexCommand command, uint32_t, uint32_t, uint32_t, uint32_t level, void* userArg, uint32_t& stride, const void*& texels) {
    if (command == GxTex_Latch) {
        const auto& pixels = *static_cast<const std::vector<uint32_t>*>(userArg);
        uint32_t w = Wide;
        uint32_t h = High;
        const size_t at = LevelAt(level, w, h);
        stride = w * sizeof(uint32_t);
        texels = at < pixels.size() ? &pixels[at] : nullptr;
    }
}

// The pixels have to live as long as the texture does: the card asks for them again after it was lost.
template <uint32_t Wide, uint32_t High>
CGxTex* Ready(CTexture*& texture, std::vector<uint32_t>& pixels, const char* name) {
    if (!texture && !pixels.empty()) {
        texture = TextureCreate(Wide, High, GxTex_Argb8888, GxTex_Argb8888, CGxTexFlags(GxTex_LinearMipLinear), &pixels, &Texels<Wide, High>, name, 0);
    }
    return texture ? TextureGetGxTex(texture, 1, nullptr) : nullptr;
}

CGxTex* White() {
    if (!s_white) {
        CImVector white;
        white.a = white.r = white.g = white.b = 0xFF;
        s_white = TextureCreateSolid(white);
    }
    return s_white ? TextureGetGxTex(s_white, 1, nullptr) : nullptr;
}

CGxTex* Bare() {
    if (s_barePixels.empty()) {
        s_barePixels.resize(static_cast<size_t>(64) * 64);
        for (uint32_t i = 0; i < 64 * 64; i++) {
            const uint32_t grain = (i * 2654435761u >> 24) % 14 + ((i / 64 + i % 64) % 2 ? 6 : 0);
            s_barePixels[i] = 0xFF000000u | (168 + grain) << 16 | (146 + grain) << 8 | (112 + grain);
        }
        Shrink(s_barePixels, 64, 64);
    }
    return Ready<64, 64>(s_bare, s_barePixels, "InnCanvas");
}

// ---------------------------------------------------------------- the plate

// Two lines engraved in brass: the name, and what the painter calls it.
void Engrave(std::vector<uint32_t>& pixels, const std::string& name, const std::string& title) {
    static const wchar_t* s_face;
    if (!s_face) {
        s_face = L"Georgia";
        void* data = nullptr;
        uint32_t size = 0;
        if (SFile::LoadFile("Fonts\\MORPHEUS.TTF", &data, &size, 0, nullptr) && data) {
            DWORD fonts = 0;
            if (AddFontMemResourceEx(data, size, nullptr, &fonts) && fonts) {
                s_face = L"Morpheus";
            }
            SFile::Unload(data);
        }
    }
    constexpr int32_t w = kPlateWide;
    constexpr int32_t h = kPlateHigh;
    std::vector<uint8_t> ink(static_cast<size_t>(w) * h);
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    const HDC dc = CreateCompatibleDC(nullptr);
    const HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dc && bitmap && bits) {
        const HGDIOBJ before = SelectObject(dc, bitmap);
        memset(bits, 0, static_cast<size_t>(w) * h * 4);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        const auto line = [&](const std::string& text, int32_t size, RECT rect) {
            wchar_t wide[200];
            const int32_t letters = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), wide, 200);
            if (letters <= 0) {
                return;
            }
            // As large as there is room for.
            for (; size >= 12; size -= 2) {
                const HFONT font = CreateFontW(-size, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, s_face);
                const HGDIOBJ old = SelectObject(dc, font);
                SIZE extent = {};
                GetTextExtentPoint32W(dc, wide, letters, &extent);
                const bool fits = extent.cx <= rect.right - rect.left;
                if (fits || size < 14) {
                    DrawTextW(dc, wide, letters, &rect, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
                }
                SelectObject(dc, old);
                DeleteObject(font);
                if (fits) {
                    break;
                }
            }
        };
        line(name, 62, { 26, 8, w - 26, 76 });
        line(title, 34, { 26, 72, w - 26, h - 10 });
        GdiFlush();
        for (size_t i = 0; i < ink.size(); i++) {
            ink[i] = static_cast<uint8_t>(static_cast<uint32_t*>(bits)[i] & 0xFF);
        }
        SelectObject(dc, before);
    }
    DeleteObject(bitmap);
    DeleteDC(dc);

    pixels.assign(static_cast<size_t>(w) * h, 0);
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            const int32_t edge = std::min({ x, y, w - 1 - x, h - 1 - y });
            // Brushed from left to right, brighter at the top, a line cut in along the rim.
            const float grain = ((static_cast<uint32_t>(y * 7919 + x / 23 * 104729) * 2654435761u >> 24) / 255.0f - 0.5f) * 0.05f;
            float light = 0.80f - 0.22f * y / h + grain + 0.07f * sinf(x * 0.012f + 0.8f);
            if (edge < 4) {
                light *= y < 4 || x < 4 ? 1.18f : 0.6f;
            } else if (edge >= 8 && edge < 10) {
                light *= 0.62f;
            }
            const float cut = ink[static_cast<size_t>(y) * w + x] / 255.0f;
            const float below = y ? ink[static_cast<size_t>(y - 1) * w + x] / 255.0f : 0.0f;
            light += std::max(below - cut, 0.0f) * 0.25f;       // the lower lip of each letter catches the light
            const float dark = 1.0f - cut * 0.86f;
            const auto byte = [&](float part) { return static_cast<uint32_t>(std::clamp(light * part * dark, 0.0f, 1.0f) * 255.0f); };
            pixels[static_cast<size_t>(y) * w + x] = 0xFF000000u | byte(1.0f) << 16 | byte(0.80f) << 8 | byte(0.45f);
        }
    }
    Shrink(pixels, kPlateWide, kPlateHigh);
}

// ---------------------------------------------------------------- the studio

void CloseStudio() {
    if (s_studio.step != Studio::IDLE && s_studio.step != Studio::PAINTING) {
        ArenaStage::Leave();
    }
    if (s_studio.hand.joinable()) {
        s_studio.hand.join();
    }
    s_studio.done = false;
    s_studio.pixels.clear();
    s_studio.step = Studio::IDLE;
}

// The realm's line says where the camera could go at most; it comes nearer until they fill the picture.
void Frame(const Sketch& sketch) {
    C3Vector eye;
    C3Vector focus;
    unsigned number = 0;
    if (sscanf(sketch.stand.c_str(), "%u:%f %f %f:%f %f %f:", &number, &eye.x, &eye.y, &eye.z, &focus.x, &focus.y, &focus.z) != 7) {
        return;
    }
    const C3Vector way = eye - focus;
    const float most = std::max(Length(way), 1.0f);
    const C3Vector back = way * (1.0f / most);
    const float flat = std::max(hypotf(back.x, back.y), 0.01f);
    const C3Vector right(-back.y / flat, back.x / flat, 0.0f);
    const float high = tanf(kFov * 0.5f);
    const float wide = high / kShape;
    float away = 3.6f;
    for (uint32_t n = 0; n < sketch.looks.size(); n++) {
        C3Vector at;
        float tall = 0.0f;
        if (!ArenaStage::Stands(n, at, tall)) {
            continue;
        }
        const C3Vector off = at - focus;
        const float near_ = Dot(off, back);         // so much nearer to the camera than the middle
        const float aside = fabsf(Dot(off, right)) + std::clamp(tall * 0.48f, 0.9f, 4.0f);
        away = std::max({ away, near_ + aside / (wide * 0.92f), near_ + tall * 0.5f / (high * 0.74f) });
    }
    s_studio.eye = focus + back * std::min(away, most);
}

void Tell(const Sketch& sketch, uint32_t now) {
    if (now - s_studio.told < kTell) {
        return;
    }
    s_studio.told = now;
    const char* rest = strchr(sketch.stand.c_str(), ':');
    rest = rest ? strchr(rest + 1, ':') : nullptr;
    if (rest) {
        char line[120];
        snprintf(line, sizeof(line), "%u:%.2f %.2f %.2f", s_studio.shot, s_studio.eye.x, s_studio.eye.y, s_studio.eye.z);
        ArenaStage::Move((line + std::string(rest)).c_str(), now);
    }
}

// The card draws the stage in the corner of the window, before the world is drawn over it, and there it can be read.
bool Grab(CGxTex* texture) {
    LARGE_INTEGER began;
    QueryPerformanceCounter(&began);
    CRect window;
    g_theGxDevicePtr->CapsWindowSize(window);
    const float windowWide = window.maxX - window.minX;
    const float windowHigh = window.maxY - window.minY;
    int32_t w = static_cast<int32_t>(std::min(windowWide, 960.0f));
    int32_t h = w * 9 / 16;
    if (h > static_cast<int32_t>(windowHigh)) {
        h = static_cast<int32_t>(windowHigh);
        w = h * 16 / 9;
    }
    if (w < 320 || h < 180) {
        return false;
    }

    float port[6];
    C44Matrix projection;
    C44Matrix view;
    GxXformViewport(port[0], port[1], port[2], port[3], port[4], port[5]);
    GxXformProjection(projection);
    GxXformView(view);
    GxXformSetViewport(0.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f);
    C44Matrix flat;
    GxuXformCreateOrtho(0.0f, windowWide, windowHigh, 0.0f, 0.0f, 500.0f, flat);
    GxXformSetProjection(flat);
    GxXformSetView(C44Matrix());
    CShaderEffect::UpdateProjMatrix();
    g_theGxDevicePtr->RsPush();
    GxXformPush(GxXform_World, C44Matrix());
    GxRsSet(GxRs_VertexShader, 0);
    GxRsSet(GxRs_PixelShader, 0);
    GxRsSet(GxRs_Culling, 0);
    GxRsSet(GxRs_Fog, 0);
    GxRsSet(GxRs_Lighting, 0);
    GxRsSet(GxRs_ColorOp0, 0);
    GxRsSet(GxRs_AlphaOp0, 0);
    GxRsSet(GxRs_TextureShader0, 1);
    GxRsSet(GxRs_ColorWrite, 15);
    GxRsSet(GxRs_DepthTest, 0);
    GxRsSet(GxRs_DepthWrite, 0);
    GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(GxBlend_Opaque));
    g_theGxDevicePtr->RsSet(GxRs_Texture0, texture);
    g_theGxDevicePtr->RsSet(GxRs_Texture1, static_cast<CGxTex*>(nullptr));
    const float fw = static_cast<float>(w);
    const float fh = static_cast<float>(h);
    const C3Vector at[4] = { C3Vector(0.0f, 0.0f, 0.0f), C3Vector(fw, 0.0f, 0.0f), C3Vector(0.0f, fh, 0.0f), C3Vector(fw, fh, 0.0f) };
    const C2Vector uv[4] = { C2Vector(0.0f, 0.0f), C2Vector(1.0f, 0.0f), C2Vector(0.0f, 1.0f), C2Vector(1.0f, 1.0f) };
    CImVector color[4];
    for (CImVector& c : color) {
        c.a = c.r = c.g = c.b = 0xFF;
    }
    static const uint16_t s_order[6] = { 0, 1, 2, 2, 1, 3 };
    const C3Vector normal(0.0f, 0.0f, 1.0f);
    GxPrimLockVertexPtrs(4, at, sizeof(C3Vector), &normal, 0, color, sizeof(CImVector), nullptr, 0, uv, sizeof(C2Vector), nullptr, 0);
    GxDrawLockedElements(GxPrim_Triangles, 6, s_order);
    GxPrimUnlockVertexPtrs();
    GxXformPop(GxXform_World);
    g_theGxDevicePtr->RsPop();

    CiRect rect;
    rect.minX = 0;
    rect.minY = 0;
    rect.maxX = w;
    rect.maxY = h;
    TSGrowableArray<CImVector> read;
    g_theGxDevicePtr->DeviceReadPixels(rect, read);

    GxXformSetViewport(port[0], port[1], port[2], port[3], port[4], port[5]);
    GxXformSetProjection(projection);
    GxXformSetView(view);
    CShaderEffect::UpdateProjMatrix();

    if (read.Count() != static_cast<uint32_t>(w) * h) {
        return false;
    }
    // The middle of it, 4 to 3.
    const float scale = fh / kHigh;
    const float left = (fw - kWide * scale) * 0.5f;
    std::vector<uint32_t>& to = s_studio.pixels;
    to.resize(static_cast<size_t>(kWide) * kHigh);
    uint32_t lowest = ~0u;
    uint32_t highest = 0;
    for (int32_t y = 0; y < kHigh; y++) {
        for (int32_t x = 0; x < kWide; x++) {
            const float px = std::clamp(left + (x + 0.5f) * scale - 0.5f, 0.0f, fw - 1.001f);
            const float py = std::clamp((y + 0.5f) * scale - 0.5f, 0.0f, fh - 1.001f);
            const int32_t ix = static_cast<int32_t>(px);
            const int32_t iy = static_cast<int32_t>(py);
            const CImVector* row = read.Ptr() + static_cast<size_t>(iy) * w + ix;
            const auto part = [&](uint8_t CImVector::*of) {
                const float a = row[0].*of + (row[1].*of - row[0].*of) * (px - ix);
                const float b = row[w].*of + (row[w + 1].*of - row[w].*of) * (px - ix);
                return static_cast<uint32_t>(a + (b - a) * (py - iy) + 0.5f);
            };
            const uint32_t g = part(&CImVector::g);
            lowest = std::min(lowest, g);
            highest = std::max(highest, g);
            to[static_cast<size_t>(y) * kWide + x] = 0xFF000000u | part(&CImVector::r) << 16 | g << 8 | part(&CImVector::b);
        }
    }
    LARGE_INTEGER ended;
    LARGE_INTEGER each;
    QueryPerformanceCounter(&ended);
    QueryPerformanceFrequency(&each);
    s_grabbed = static_cast<uint32_t>((ended.QuadPart - began.QuadPart) * 1000 / each.QuadPart);
    return highest > lowest + 8;            // all of one colour: the card had nothing to give
}

// To the size that hangs.
std::vector<uint32_t> Fitted(const std::vector<uint32_t>& from) {
    std::vector<uint32_t> to(static_cast<size_t>(kCanvas) * kCanvas);
    for (uint32_t y = 0; y < kCanvas; y++) {
        for (uint32_t x = 0; x < kCanvas; x++) {
            uint32_t sum[3] = {};
            for (uint32_t i = 0; i < 4; i++) {
                const int32_t px = static_cast<int32_t>((x + 0.25f + 0.5f * (i % 2)) * kWide / kCanvas);
                const int32_t py = static_cast<int32_t>((y + 0.25f + 0.5f * (i / 2)) * kHigh / kCanvas);
                const uint32_t one = from[static_cast<size_t>(std::min(py, kHigh - 1)) * kWide + std::min(px, kWide - 1)];
                sum[0] += one & 0xFF;
                sum[1] += one >> 8 & 0xFF;
                sum[2] += one >> 16 & 0xFF;
            }
            to[static_cast<size_t>(y) * kCanvas + x] = 0xFF000000u | sum[2] / 4 << 16 | sum[1] / 4 << 8 | sum[0] / 4;
        }
    }
    Shrink(to, kCanvas, kCanvas);
    return to;
}

void GiveUp(uint32_t now) {
    for (Hanging& one : s_wall) {
        if (one.id == s_studio.id) {
            one.tries++;
            one.asked = now;
        }
    }
    CloseStudio();
}

void Keep(Painted* made, uint32_t now) {
    made->seen = now;
    s_painted.emplace_back(made);
    while (s_painted.size() > kKept) {
        const auto oldest = std::min_element(s_painted.begin(), s_painted.end(), [now](const auto& a, const auto& b) { return now - a->seen > now - b->seen; });
        Free((*oldest)->canvas);
        Free((*oldest)->plate);
        s_painted.erase(oldest);
    }
}

void Work(uint32_t now) {
    const Sketch* sketch = SketchOf(s_studio.id);
    if (s_studio.step == Studio::PAINTING) {
        if (!s_studio.done) {
            return;
        }
        s_studio.hand.join();
        auto made = std::make_unique<Painted>();
        made->id = s_studio.id;
        made->canvasPixels = std::move(s_studio.pixels);
        for (const Hanging& one : s_wall) {
            if (one.id == made->id) {
                Engrave(made->platePixels, one.name, one.title);
            }
        }
        if (!made->platePixels.empty()) {
            Keep(made.release(), now);
        }
        s_took = now - s_studio.began;
        CloseStudio();
        return;
    }
    // The stage belongs to the arena screen when there is something on it.
    if (!sketch || ArenaLive::On() || now - s_studio.began > kLongest) {
        GiveUp(now);
        return;
    }
    Tell(*sketch, now);
    const bool drawn = ArenaStage::Begin(now, 1100.0f);
    if (drawn) {
        ArenaStage::End();
    }
    switch (s_studio.step) {
        case Studio::SETTING:
            if (drawn && !*ArenaStage::Lacks(now - s_studio.began < kPatient)) {
                Frame(*sketch);
                s_studio.shot++;
                s_studio.step = Studio::FRAMING;
                s_studio.since = now;
            }
            break;
        case Studio::FRAMING:
            // It is where it goes, and the last textures of their clothes are there.
            if (now - s_studio.since > kBehind + 900) {
                ArenaStage::Do(sketch->moment.c_str());
                s_studio.step = Studio::POSING;
                s_studio.since = now;
            }
            break;
        case Studio::POSING:
            if (drawn && now - s_studio.since >= kBehind + sketch->after) {
                CGxTex* picture = ArenaStage::Picture();
                if (!picture || !Grab(picture)) {
                    GiveUp(now);
                    return;
                }
                ArenaStage::Leave();
                s_studio.step = Studio::PAINTING;
                s_studio.done = false;
                s_studio.hand = std::thread([seed = s_studio.id] {
                    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
                    OilPaint::Paint(s_studio.pixels, kWide, kHigh, seed);
                    s_studio.pixels = Fitted(s_studio.pixels);
                    s_studio.done = true;
                });
            }
            break;
        default:
            break;
    }
}

// The nearest picture that is not made yet.
void Begin(uint32_t now) {
    Hanging* next = nullptr;
    float nearest = kPaintFrom;
    for (Hanging& one : s_wall) {
        const float away = Length(one.place - CWorldScene::s_activeWorldView);
        if (away < nearest && !PaintedOf(one.id) && one.tries < 4 && (!one.asked || now - one.asked > kAskAgain || SketchOf(one.id))) {
            if (one.tries && now - one.asked < kAskAgain) {
                continue;
            }
            nearest = away;
            next = &one;
        }
    }
    if (!next) {
        return;
    }
    const Sketch* sketch = SketchOf(next->id);
    if (!sketch || !sketch->whole) {
        if (!next->asked || now - next->asked > kAskAgain) {
            next->asked = std::max(now, 1u);
            next->tries += next->tries ? 1 : 0;
            Send("GET:" + std::to_string(next->id));
        }
        return;
    }
    C3Vector eye;
    unsigned number = 0;
    if (sscanf(sketch->stand.c_str(), "%u:%f %f %f:", &number, &eye.x, &eye.y, &eye.z) != 4) {
        next->tries = 4;
        return;
    }
    ArenaStage::Open(sketch->map, 0.06f);
    for (uint32_t n = 0; n < sketch->looks.size(); n++) {
        ArenaStage::Look(n, sketch->looks[n]);
    }
    s_studio.id = next->id;
    s_studio.step = Studio::SETTING;
    s_studio.began = now;
    s_studio.since = now;
    s_studio.shot = 1;
    s_studio.eye = eye;
    s_studio.told = now - kTell;
    Tell(*sketch, now);
    ArenaStage::Do(sketch->deeds.c_str());
}

// ---------------------------------------------------------------- on the wall

struct Builder {
    std::vector<C3Vector> positions;
    std::vector<C2Vector> coords;
    std::vector<CImVector> colors;
    std::vector<uint16_t> indices;

    // Upper left, upper right, lower left, lower right.
    void Quad(const C3Vector (&at)[4], uint32_t color, float u0 = 0.0f, float v0 = 0.0f, float u1 = 1.0f, float v1 = 1.0f) {
        const uint16_t first = static_cast<uint16_t>(positions.size());
        for (int32_t i = 0; i < 4; i++) {
            positions.push_back(at[i]);
            coords.push_back(C2Vector(i % 2 ? u1 : u0, i / 2 ? v1 : v0));
            CImVector c;
            c.a = 0xFF;
            c.r = static_cast<uint8_t>(color >> 16);
            c.g = static_cast<uint8_t>(color >> 8);
            c.b = static_cast<uint8_t>(color);
            colors.push_back(c);
        }
        for (const uint16_t i : { 0, 1, 2, 2, 1, 3 }) {
            indices.push_back(first + i);
        }
    }

    void Draw(CGxTex* texture) {
        if (!texture || indices.empty()) {
            return;
        }
        const C3Vector normal(0.0f, 0.0f, 1.0f);
        GxTexSetWrap(texture, GxTex_Clamp, GxTex_Clamp);
        g_theGxDevicePtr->RsSet(GxRs_Texture0, texture);
        GxPrimLockVertexPtrs(static_cast<uint32_t>(positions.size()), positions.data(), sizeof(C3Vector), &normal, 0, colors.data(), sizeof(CImVector),
            nullptr, 0, coords.data(), sizeof(C2Vector), nullptr, 0);
        GxDrawLockedElements(GxPrim_Triangles, static_cast<uint32_t>(indices.size()), indices.data());
        GxPrimUnlockVertexPtrs();
    }
};

// How light it is in here: what falls on the player, who stands in the same room, against what it is in a human inn. It follows
// slowly, for the player walks from a lamp into a corner and the picture does not.
C3Vector s_room(1.0f, 1.0f, 1.0f);
uint32_t s_roomAt;

void SeeRoom(uint32_t now) {
    CGPlayer_C* me = ClntObjMgrGetActivePlayerObj();
    CM2Model* model = me ? me->GetObjectModel() : nullptr;
    if (!model || !model->m_scene || model->m_lightingCallback != &CMapStaticEntity::ModelLightingCallback) {
        return;
    }
    CAaSphere sphere;
    sphere.c = CWorldScene::s_activeWorldView;
    sphere.r = 0.0f;
    CM2Lighting lighting;
    lighting.Initialize(model->m_scene, sphere);
    CMapStaticEntity::ModelLightingCallback(model, &lighting, model->m_lightingArg);
    C3Vector way;
    C3Vector ambient;
    C3Vector diffuse;
    C3Vector specular;
    lighting.GetSunLight(way, ambient, diffuse, specular);
    // Mostly how much of it: the colour of a lamp would drown the painter's.
    const C3Vector light = ambient + diffuse * 0.5f;
    const float grey = light.x * 0.3f + light.y * 0.59f + light.z * 0.11f;
    const auto part = [grey](float one) { return std::clamp((grey + (one - grey) * 0.25f) / kRoom, 0.35f, 1.05f); };
    const C3Vector wanted(part(light.x), part(light.y), part(light.z));
    const float step = now - s_roomAt > 2000 ? 1.0f : std::min(1.0f, (now - s_roomAt) * 0.0015f);
    s_room = s_room + (wanted - s_room) * step;
    s_roomAt = now;
}

uint32_t Lit(uint32_t color) {
    const auto part = [&](int32_t shift, float light) { return static_cast<uint32_t>(std::clamp((color >> shift & 0xFF) * light, 0.0f, 255.0f)) << shift; };
    return part(16, s_room.x) | part(8, s_room.y) | part(0, s_room.z);
}

uint32_t Shade(uint32_t color, float light) {
    const auto part = [&](int32_t shift) { return static_cast<uint32_t>(std::clamp((color >> shift & 0xFF) * light, 0.0f, 255.0f)) << shift; };
    return part(16) | part(8) | part(0);
}

void Hang(const Hanging& one, const C3Vector& eye, Builder& frames, Builder& canvas, Builder& plate) {
    const C3Vector ahead(cosf(one.facing), sinf(one.facing), 0.0f);
    const C3Vector right(-sinf(one.facing), cosf(one.facing), 0.0f);   // of somebody who looks at it
    const C3Vector place = one.place - eye;
    const float w = one.width * 0.5f;
    const float h = w * kShape;
    const auto at = [&](float along, float up, float before) { return place + right * along + C3Vector(0.0f, 0.0f, up) + ahead * before; };

    // The moulding: from the wall up to a ridge, down into a hollow, and a thin bright lip around the canvas.
    const float s = one.width / 1.6f;
    const struct {
        float out, before;
        uint32_t color;
    } rings[] = { { 0.155f * s, 0.005f, 0x3A2817 }, { 0.145f * s, 0.055f * s, 0x5B3F22 }, { 0.115f * s, 0.075f * s, 0xA47A34 }, { 0.085f * s, 0.062f * s, 0x8A6328 },
        { 0.045f * s, 0.035f * s, 0x6B4A20 }, { 0.022f * s, 0.040f * s, 0xC09A4C }, { 0.0f, 0.028f * s, 0x4A3418 } };
    // The light in an inn comes from above.
    const float lights[4] = { 1.15f, 0.62f, 0.86f, 0.80f };            // the upper, the lower, the left, the right piece
    for (size_t i = 0; i + 1 < std::size(rings); i++) {
        const auto& a = rings[i];
        const auto& b = rings[i + 1];
        const bool rises = b.before > a.before;
        const auto corner = [&](const auto& ring, float x, float y) { return at(x * (w + ring.out), y * (h + ring.out), ring.before); };
        for (int32_t side = 0; side < 4; side++) {
            // A slope that falls inwards turns to the other side.
            const float light = lights[rises ? side : side ^ 1];
            const uint32_t color = Lit(Shade(b.color, light * 0.95f));
            switch (side) {
                case 0: frames.Quad({ corner(a, -1, 1), corner(a, 1, 1), corner(b, -1, 1), corner(b, 1, 1) }, color); break;
                case 1: frames.Quad({ corner(b, -1, -1), corner(b, 1, -1), corner(a, -1, -1), corner(a, 1, -1) }, color); break;
                case 2: frames.Quad({ corner(a, -1, 1), corner(b, -1, 1), corner(a, -1, -1), corner(b, -1, -1) }, color); break;
                default: frames.Quad({ corner(b, 1, 1), corner(a, 1, 1), corner(b, 1, -1), corner(a, 1, -1) }, color); break;
            }
        }
    }
    const float lie = 0.022f * s;
    // Its rim is under the lip.
    const float x = w + 0.012f * s;
    const float y = h + 0.012f * s;
    canvas.Quad({ at(-x, y, lie), at(x, y, lie), at(-x, -y, lie), at(x, -y, lie) }, Lit(kBright));
    // The plate is screwed to the wall under it.
    const float pw = w * 0.74f;
    const float ph = pw * kPlateHigh / kPlateWide;
    const float top = -h - 0.155f * s - 0.05f * s;
    plate.Quad({ at(-pw, top, 0.02f), at(pw, top, 0.02f), at(-pw, top - ph * 2.0f, 0.02f), at(pw, top - ph * 2.0f, 0.02f) }, Lit(kPlateBright));
}

// ---------------------------------------------------------------- the easel

// What the painter sets up out there is a framed picture to the realm, for the game has no easel (custom_painter.cpp, EASEL). Here
// it is one, with the first strokes of two who fight on the canvas.
constexpr uint32_t kEasel = 177287;
constexpr float kEaselFrom = 80.0f;

struct Easel {
    C3Vector place;
    float facing;                           // to the painter
};
std::vector<Easel> s_easels;
uint32_t s_easelsAt;

int32_t FindEasel(WOWGUID guid, void*) {
    const auto object = static_cast<CGGameObject_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_GAMEOBJECT, __FILE__, __LINE__));
    if (object && object->m_obj->m_entryID == kEasel && object->m_worldObject) {
        World::ObjectSetHidden(object->m_worldObject, !s_show || s_show->m_intValue);
        s_easels.push_back({ object->GetPosition(), object->GetFacing() });
    }
    return 1;
}

void FindEasels(uint32_t now) {
    if (now - s_easelsAt < 200) {
        return;
    }
    s_easelsAt = now;
    s_easels.clear();
    if (ClntObjMgrGetMapID() <= 1) {        // the one in Stratholme is a picture
        ClntObjMgrEnumVisibleObjects(&FindEasel, nullptr);
    }
}

// A piece of wood from one place to another.
void Beam(Builder& wood, const C3Vector& from, const C3Vector& to, float thick, uint32_t color) {
    C3Vector way = to - from;
    way = way * (1.0f / std::max(Length(way), 0.001f));
    C3Vector side = fabsf(way.z) > 0.9f ? C3Vector(way.z, 0.0f, -way.x) : C3Vector(-way.y, way.x, 0.0f);
    side = side * (1.0f / std::max(Length(side), 0.001f));
    const C3Vector other(way.y * side.z - way.z * side.y, way.z * side.x - way.x * side.z, way.x * side.y - way.y * side.x);
    const C3Vector out[4] = { side, other, side * -1.0f, other * -1.0f };
    const float half = thick * 0.5f;
    for (int32_t i = 0; i < 4; i++) {
        const C3Vector a = (out[i] + out[(i + 1) % 4]) * half;
        const C3Vector b = (out[i] - out[(i + 1) % 4]) * half;
        const C3Vector middle = out[i];
        const float light = 0.78f + 0.24f * middle.z + 0.08f * middle.x;
        wood.Quad({ from + a, to + a, from + b, to + b }, Lit(Shade(color, light)));
    }
}

void Stand(const Easel& one, const C3Vector& eye, Builder& wood, Builder& canvas) {
    const C3Vector ahead(cosf(one.facing), sinf(one.facing), 0.0f);
    const C3Vector right(-sinf(one.facing), cosf(one.facing), 0.0f);
    const C3Vector place = one.place - eye;
    const auto at = [&](float along, float up, float before) { return place + right * along + C3Vector(0.0f, 0.0f, up) + ahead * before; };
    constexpr uint32_t kWood = 0x8A6238;
    constexpr uint32_t kDark = 0x5E4226;
    Beam(wood, at(-0.46f, -0.05f, 0.22f), at(-0.07f, 2.02f, -0.12f), 0.065f, kWood);
    Beam(wood, at(0.46f, -0.05f, 0.22f), at(0.07f, 2.02f, -0.12f), 0.065f, kWood);
    Beam(wood, at(0.0f, -0.05f, -0.78f), at(0.0f, 1.95f, -0.15f), 0.060f, kDark);
    Beam(wood, at(-0.34f, 0.52f, 0.10f), at(0.34f, 0.52f, 0.10f), 0.045f, kDark);
    Beam(wood, at(-0.58f, 0.80f, 0.15f), at(0.58f, 0.80f, 0.15f), 0.085f, kWood);
    // The canvas leans back on them: along, and up along itself, from its middle.
    const auto on = [&](float x, float y, float before) { return at(x, 1.28f + y, 0.072f - y * 0.16f + before); };
    constexpr float w = 0.60f;
    constexpr float h = 0.44f;
    canvas.Quad({ on(-w, h, 0.03f), on(w, h, 0.03f), on(-w, -h, 0.03f), on(w, -h, 0.03f) }, Lit(0xC8C0B4));
    wood.Quad({ on(-w, h, -0.01f), on(w, h, -0.01f), on(-w, -h, -0.01f), on(w, -h, -0.01f) }, Lit(0x8C7C64));
    for (const float side : { -1.0f, 1.0f }) {
        wood.Quad({ on(side * w, h, 0.03f), on(side * w, h, -0.01f), on(side * w, -h, 0.03f), on(side * w, -h, -0.01f) }, Lit(0xA08E72));
        wood.Quad({ on(-w, side * h, 0.03f), on(w, side * h, 0.03f), on(-w, side * h, -0.01f), on(w, side * h, -0.01f) }, Lit(0xA89880));
    }
    // Charcoal: from, to, and how thick. He with a blade on the left, something bigger on the right, the ground under them.
    static const float s_strokes[][5] = { { -0.52f, -0.27f, -0.05f, -0.30f, 9 }, { -0.12f, -0.29f, 0.53f, -0.25f, 8 }, { -0.33f, 0.16f, -0.27f, 0.21f, 13 }, { -0.27f, 0.21f, -0.22f, 0.15f, 13 },
        { -0.22f, 0.15f, -0.27f, 0.10f, 13 }, { -0.27f, 0.10f, -0.33f, 0.16f, 13 }, { -0.28f, 0.09f, -0.31f, -0.09f, 17 }, { -0.25f, 0.08f, -0.24f, -0.08f, 12 }, { -0.31f, -0.09f, -0.40f, -0.27f, 14 },
        { -0.26f, -0.08f, -0.19f, -0.17f, 14 }, { -0.19f, -0.17f, -0.20f, -0.28f, 13 }, { -0.26f, 0.05f, -0.13f, 0.11f, 13 }, { -0.14f, 0.09f, 0.05f, 0.31f, 8 }, { -0.17f, 0.14f, -0.10f, 0.07f, 8 },
        { -0.30f, 0.04f, -0.40f, -0.04f, 12 }, { 0.10f, 0.20f, 0.20f, 0.27f, 15 }, { 0.20f, 0.27f, 0.31f, 0.22f, 15 }, { 0.31f, 0.22f, 0.43f, 0.06f, 18 }, { 0.43f, 0.06f, 0.44f, -0.25f, 17 },
        { 0.10f, 0.20f, 0.08f, 0.10f, 12 }, { 0.08f, 0.10f, 0.18f, 0.06f, 11 }, { 0.18f, 0.06f, 0.20f, -0.10f, 14 }, { 0.20f, -0.10f, 0.14f, -0.27f, 16 }, { 0.21f, 0.03f, 0.05f, -0.06f, 15 },
        { 0.30f, 0.12f, 0.33f, -0.06f, 7 }, { 0.34f, 0.12f, 0.37f, -0.08f, 7 }, { -0.45f, 0.33f, -0.02f, 0.37f, 5 }, { 0.12f, 0.36f, 0.50f, 0.32f, 5 } };
    for (const auto& stroke : s_strokes) {
        const float dx = stroke[2] - stroke[0];
        const float dy = stroke[3] - stroke[1];
        const float half = stroke[4] * 0.0005f / std::max(hypotf(dx, dy), 0.001f);
        const float ox = -dy * half;
        const float oy = dx * half;
        const auto point = [&](float x, float y) { return on(x, y, 0.036f); };
        wood.Quad({ point(stroke[0] + ox, stroke[1] + oy), point(stroke[2] + ox, stroke[3] + oy), point(stroke[0] - ox, stroke[1] - oy), point(stroke[2] - ox, stroke[3] - oy) }, Lit(0x3A332C));
    }
}

// ---------------------------------------------------------------- what the realm says

void AddHanging(const char* text) {
    Hanging one;
    int read = 0;
    unsigned n = 0;
    if (sscanf(text, "%u:%u:%f:%f:%f:%f:%f:%n", &n, &one.id, &one.place.x, &one.place.y, &one.place.z, &one.facing, &one.width, &read) != 7 || !read || !one.id
        || n != s_coming.size() + 1 || n > s_expected || one.width < 0.3f || one.width > 20.0f) {
        return;
    }
    const char* title = strchr(text + read, ':');
    if (!title) {
        return;
    }
    one.name.assign(text + read, title);
    one.title = title + 1;
    for (const Hanging& old : s_wall) {
        if (old.id == one.id) {
            one.asked = old.asked;
            one.tries = old.tries;
        }
    }
    s_coming.push_back(std::move(one));
    if (s_coming.size() == s_expected) {
        s_wall.swap(s_coming);
        s_coming.clear();
    }
}

void AddSketch(const char* text) {
    unsigned id = 0;
    int read = 0;
    if (sscanf(text, "%u:%n", &id, &read) != 1 || !read || !id) {
        return;
    }
    text += read;
    Sketch* sketch = SketchOf(id);
    if (!strncmp(text, "MAP:", 4)) {
        int map = -1;
        unsigned after = 400;
        if (sscanf(text + 4, "%d:%u", &map, &after) != 2) {
            return;
        }
        if (sketch && sketch->whole) {
            return;                         // a picture never changes
        }
        if (!sketch) {
            if (s_sketches.size() >= 40) {
                s_sketches.erase(s_sketches.begin());
            }
            s_sketches.emplace_back();
            sketch = &s_sketches.back();
        }
        *sketch = Sketch();
        sketch->id = id;
        sketch->map = map;
        sketch->after = std::min(after, 5000u);
    } else if (!sketch || sketch->whole) {
        return;
    } else if (!strncmp(text, "LOOK:", 5)) {
        if (sketch->looks.size() < 12) {
            // As the realm tells it of a live fight: the side goes before, the name behind what the stage wants to know.
            const char* from = strchr(text + 5, ':');
            const char* to = from;
            for (int32_t i = 0; to && i < 14; i++) {
                to = strchr(to + 1, ':');
            }
            sketch->looks.push_back(from ? to ? std::string(from + 1, to) : std::string(from + 1) : std::string());
        }
    } else if (!strncmp(text, "STAND:", 6)) {
        sketch->stand = text + 6;
    } else if (!strncmp(text, "DEEDS:", 6)) {
        sketch->deeds = text + 6;
    } else if (!strncmp(text, "MOMENT:", 7)) {
        sketch->moment = text + 7;
    } else if (!strcmp(text, "END")) {
        sketch->whole = !sketch->looks.empty() && !sketch->stand.empty();
    }
}

// ---------------------------------------------------------------- Lua

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only. MadosQAPicture(text): as if the realm had said it, without the PICTURE: in front.
int32_t Script_QaSay(lua_State* L) {
    const std::string text = std::string("PICTURE:") + luaL_checkstring(L, 1);
    lua_pushboolean(L, OnAddonMessage("CCGAME", text.c_str(), ClntObjMgrGetActivePlayer()));
    return 1;
}

// MadosQAPictures() -> how many hang here, how many of them are painted, and the rest as text.
int32_t Script_QaState(lua_State* L) {
    size_t ready = 0;
    uint32_t tries = 0;
    for (const Hanging& one : s_wall) {
        ready += PaintedOf(one.id) != nullptr;
        tries = std::max(tries, one.tries);
    }
    snprintf(s_report, sizeof(s_report), "step %u of picture %u, %zu sketches, tried %u times in vain, the last took %u ms and %u ms of it in one frame, the room %.2f %.2f %.2f, lacks %s; %s", s_studio.step, s_studio.id,
        s_sketches.size(), tries, s_took, s_grabbed, s_room.x, s_room.y, s_room.z, s_studio.step == Studio::SETTING ? ArenaStage::Lacks(true) : "nothing", ArenaStage::Report());
    lua_pushnumber(L, static_cast<double>(s_wall.size()));
    lua_pushnumber(L, static_cast<double>(ready));
    lua_pushstring(L, s_report);
    return 3;
}

const struct {
    const char* name;
    int32_t (*function)(lua_State*);
} s_functions[] = {
    { "MadosQAPicture", &Script_QaSay },
    { "MadosQAPictures", &Script_QaState },
};
#endif
}

void Reset() {
    CloseStudio();
    s_easels.clear();
    s_wall.clear();
    s_coming.clear();
    s_expected = 0;
}

void Leave() {
    Reset();
    s_sketches.clear();
    for (const auto& one : s_painted) {
        Free(one->canvas);
        Free(one->plate);
    }
    s_painted.clear();
    Free(s_white);
    Free(s_bare);
}

bool OnAddonMessage(const char* prefix, const char* message, WOWGUID sender) {
    if (strcmp(prefix, "CCGAME") || strncmp(message, "PICTURE:", 8) || sender.m_guid != ClntObjMgrGetActivePlayer().m_guid) {
        return false;
    }
    const char* text = message + 8;
    if (!strncmp(text, "WALL:", 5)) {
        unsigned count = 0;
        if (sscanf(text + 5, "%u", &count) == 1 && count <= 40) {
            s_expected = count;
            s_coming.clear();
            if (!count) {
                s_wall.clear();
            }
        }
    } else if (!strncmp(text, "HANG:", 5)) {
        AddHanging(text + 5);
    } else if (!strncmp(text, "SKETCH:", 7)) {
        AddSketch(text + 7);
    }
    return true;
}

void Prepare() {
    if (World::s_m2Scene) {
        FindEasels(FrameTime::s_curTimeMs);
    }
    if (s_studio.step == Studio::IDLE && s_wall.empty()) {
        return;
    }
    const uint32_t now = FrameTime::s_curTimeMs;
    if (s_studio.step != Studio::IDLE) {
        Work(now);
    } else if (World::s_m2Scene && !ArenaLive::On() && (!s_show || s_show->m_intValue)) {
        Begin(now);
    }
}

void Render() {
    if ((s_wall.empty() && s_easels.empty()) || !World::s_m2Scene || (s_show && !s_show->m_intValue)) {
        return;
    }
    const uint32_t now = FrameTime::s_curTimeMs;
    const C3Vector eye = CWorldScene::s_activeWorldView;
    bool begun = false;
    const auto begin = [&] {
        if (begun) {
            return;
        }
        begun = true;
        SeeRoom(now);
        g_theGxDevicePtr->RsPush();
        GxXformPush(GxXform_World, C44Matrix());
        GxXformPush(GxXform_Tex0);
        CGxMatrixStack& texStack = g_theGxDevicePtr->m_xforms[GxXform_Tex0];
        texStack.m_dirty = 1;
        texStack.m_flags[texStack.m_level] &= ~CGxMatrixStack::F_Identity;
        texStack.m_mtx[texStack.m_level] = C44Matrix();
        GxRsSet(GxRs_VertexShader, 0);
        GxRsSet(GxRs_PixelShader, 0);
        GxRsSet(GxRs_Culling, 0);
        GxRsSet(GxRs_Fog, 0);
        GxRsSet(GxRs_Lighting, 0);
        GxRsSet(GxRs_ColorOp0, 0);
        GxRsSet(GxRs_AlphaOp0, 0);
        GxRsSet(GxRs_TextureShader0, 1);
        GxRsSet(GxRs_ColorWrite, 15);
        GxRsSet(GxRs_DepthTest, 1);
        GxRsSet(GxRs_DepthWrite, 1);
        GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(GxBlend_Opaque));
        g_theGxDevicePtr->RsSet(GxRs_Texture1, static_cast<CGxTex*>(nullptr));
    };
    for (const Easel& one : s_easels) {
        if (Length(eye - one.place) < kEaselFrom) {
            begin();
            Builder wood;
            Builder canvas;
            Stand(one, eye, wood, canvas);
            canvas.Draw(Bare());
            wood.Draw(White());
        }
    }
    for (const Hanging& one : s_wall) {
        const C3Vector way = eye - one.place;
        if (Length(way) > kSeenFrom || way.x * cosf(one.facing) + way.y * sinf(one.facing) < 0.02f) {
            continue;
        }
        begin();
        Painted* painted = PaintedOf(one.id);
        CGxTex* picture = nullptr;
        CGxTex* letters = nullptr;
        if (painted) {
            painted->seen = now;
            picture = Ready<kCanvas, kCanvas>(painted->canvas, painted->canvasPixels, "InnPicture");
            letters = Ready<kPlateWide, kPlateHigh>(painted->plate, painted->platePixels, "InnPlate");
        }
        Builder frame;
        Builder canvas;
        Builder plate;
        Hang(one, eye, frame, canvas, plate);
        frame.Draw(White());
        canvas.Draw(picture ? picture : Bare());
        plate.Draw(letters);
    }
    if (begun) {
        GxXformPop(GxXform_Tex0);
        GxXformPop(GxXform_World);
        g_theGxDevicePtr->RsPop();
    }
}

void RegisterScriptFunctions() {
    // Anew each time: connecting to a realm deletes the account's settings (CVar::DeleteAccountCVars), and a kept pointer reads freed memory.
    s_show = CVar::Register("innPictures", "Show the painted pictures of players on the walls of inns.", 0x10, "1", nullptr, CATEGORY_GAME, false, nullptr, false);
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    for (const auto& one : s_functions) {
        FrameScript_RegisterFunction(one.name, one.function);
    }
#endif
}

void UnregisterScriptFunctions() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    for (const auto& one : s_functions) {
        FrameScript_UnregisterFunction(one.name);
    }
#endif
}
}
