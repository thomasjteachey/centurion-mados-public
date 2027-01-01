#include "WoW/Source/WorldClient/ArenaScreen.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/Base/Handle.h"
#include "Engine/Source/BLPFile/Types.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/CGxTexFlags.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/Net/Types.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ChatFrame.h"
#include "WoW/Source/Ui/Types.h"
#include "WoW/Source/WorldClient/ArenaLive.h"
#include "WoW/Source/WorldClient/CWorldSceneRender.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/VideoPlayer.h"
#include "WoW/Source/WorldClient/World.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

namespace ArenaScreen {
namespace {
constexpr uint32_t kMap = 0;
constexpr float kArenaX = -13205.9f;        // about here a realm is asked whether it has a screen
constexpr float kArenaY = 271.8f;
constexpr float kAskWithin = 400.0f;
constexpr uint32_t kAskEvery = 10000;
constexpr int32_t kEarly = 1000;            // a video is loaded this long before it begins
constexpr uint32_t kKeepBrowser = 60000;    // after the last use
constexpr float kLean = 0.12f;              // how much the sides look down, yards a yard
constexpr float kFrame = 0.7f;              // the frame around the picture
constexpr uint32_t kBright = 0xA0A0A0;      // of the picture: the full screen glow adds the rest
constexpr float kRim = 0.18f;               // the gold line in it
constexpr float kTalk = 8.0f;                // from where the realm's goblin was spoken to; then the talk is over
constexpr float kLoudTo = 0.35f;            // of the way to where it cannot be heard any more

struct Item {
    uint32_t id = 0;
    bool mine = false;
    std::string code;
    uint32_t seconds = 0;
    std::string who;
    std::string title;
};

struct Texture {
    CTexture* texture = nullptr;
    std::vector<uint32_t> pixels;
};

bool s_known;               // the realm has said where the screen is
uint32_t s_nextHello;
C3Vector s_place;           // the middle of the lower edge
float s_facing;
float s_width;
float s_seenFrom;
uint32_t s_rules[5];        // longest, most, copper base, copper a minute, percent more for each in front
std::vector<Item> s_items;
size_t s_expected;          // items of the list that is coming in
std::vector<Item> s_coming;
uint32_t s_zero;            // when the first one began
uint32_t s_playing;         // the item the player was told to play, 0 = none
uint32_t s_lastUse;
int32_t s_volume = -1;
Texture s_video;
Texture s_card;
bool s_videoShows;          // it has a picture of the item that is on
C3Vector s_talkedAt;
bool s_talking;             // to the goblin who puts the videos on
CVar* s_show;
CVar* s_loudness;

bool Later(uint32_t now, uint32_t time) {
    return static_cast<int32_t>(now - time) >= 0;
}

int32_t Elapsed() {
    return static_cast<int32_t>(FrameTime::s_curTimeMs - s_zero);
}

void Send(const std::string& text) {
    const char* name = ClientServices::GetCharacterName();
    if (!name || !*name) {
        return;
    }
    const std::string message = "CCGAMEREQ\tSCREEN:" + text;
    CDataStore msg;
    msg.Put(static_cast<uint32_t>(CMSG_MESSAGECHAT));
    msg.Put(static_cast<uint32_t>(CHAT_MSG_WHISPER));
    msg.Put(static_cast<uint32_t>(0xFFFFFFFF));
    msg.PutString(name);
    msg.PutString(message.c_str());
    msg.Finalize();
    ClientServices::Send2(&msg);
}

// ---------------------------------------------------------------- the pictures

void Texels(EGxTexCommand command, uint32_t, uint32_t, uint32_t, uint32_t level, void* userArg, uint32_t& stride, const void*& texels) {
    if (command == GxTex_Latch) {
        uint32_t width;
        uint32_t height;
        const uint32_t at = VideoPlayer::Level(level, width, height);
        const auto& pixels = static_cast<Texture*>(userArg)->pixels;
        stride = width * sizeof(uint32_t);
        texels = at < pixels.size() ? &pixels[at] : nullptr;
    }
}

CGxTex* Upload(Texture& one, bool changed) {
    if (one.pixels.empty()) {
        return nullptr;
    }
    if (!one.texture) {
        one.texture = TextureCreate(VideoPlayer::WIDTH, VideoPlayer::HEIGHT, GxTex_Argb8888, GxTex_Argb8888, CGxTexFlags(GxTex_LinearMipLinear), &one, &Texels, "ArenaScreen", 0);
        changed = false;
    }
    CGxTex* texture = one.texture ? TextureGetGxTex(one.texture, 1, nullptr) : nullptr;
    if (texture && changed) {
        GxTexUpdate(texture, 0, 0, VideoPlayer::WIDTH, VideoPlayer::HEIGHT, 1);
    }
    return texture;
}

void Free(Texture& one) {
    if (one.texture) {
        HandleClose(reinterpret_cast<HOBJECT>(one.texture));
        one.texture = nullptr;
    }
    std::vector<uint32_t>().swap(one.pixels);
}

// What is on it while there is no video: a dark glass with a golden triangle. The upper left corner is white; the frame
// is drawn with it.
void DrawCard() {
    uint32_t w;
    uint32_t h;
    s_card.pixels.resize(VideoPlayer::Level(~0u, w, h));
    for (uint32_t level = 0;; level++) {
        uint32_t* to = &s_card.pixels[VideoPlayer::Level(level, w, h)];
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                const float across = ((x + 0.5f) / w - 0.5f) * 16.0f / 9.0f;
                const float down = (y + 0.5f) / h - 0.5f;
                const float edge = std::clamp(1.0f - (across * across + down * down) * 1.1f, 0.0f, 1.0f);
                const float pixel = 1.5f / h;
                // Outside is above 0: the three sides of the triangle, and the ring around it.
                const float side = std::max(-0.085f - across, (across - 0.12f) * 0.55f + fabsf(down) * 0.835f);
                const float ring = fabsf(sqrtf(across * across + down * down) - 0.24f) - 0.012f;
                const float gold = std::clamp(0.5f - std::min(side, ring) / pixel, 0.0f, 1.0f);
                const float r = 14.0f * edge + (214.0f - 14.0f * edge) * gold;
                const float g = 12.0f * edge + (160.0f - 12.0f * edge) * gold;
                const float b = 16.0f * edge + (60.0f - 16.0f * edge) * gold;
                to[y * w + x] = 0xFF000000 | static_cast<uint32_t>(r) << 16 | static_cast<uint32_t>(g) << 8 | static_cast<uint32_t>(b);
            }
        }
        for (uint32_t y = 0; y < std::max(h / 16, 1u); y++) {
            std::fill_n(to + y * w, std::max(w / 16, 1u), 0xFFFFFFFF);
        }
        if (w == 1 && h == 1) {
            return;
        }
    }
}

// ---------------------------------------------------------------- playing

float DistanceTo(const C3Vector& at) {
    const float x = at.x - s_place.x;
    const float y = at.y - s_place.y;
    return sqrtf(x * x + y * y);
}

bool InFront() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

// Its own slider, under the client's master volume, and quieter the further away one is.
void Loudness(float distance) {
    static CVar* s_all = CVar::Lookup("Sound_EnableAllSound");
    static CVar* s_master = CVar::Lookup("Sound_MasterVolume");
    static CVar* s_background = CVar::Lookup("Sound_EnableSoundWhenGameIsInBG");
    float loud = std::clamp(s_loudness->m_floatValue, 0.0f, 1.0f) * (s_master ? std::clamp(s_master->m_floatValue, 0.0f, 1.0f) : 1.0f);
    const float near_ = s_seenFrom * kLoudTo;
    const float fade = std::clamp((s_seenFrom - distance) / std::max(s_seenFrom - near_, 1.0f), 0.0f, 1.0f);
    loud *= fade * fade;
    if ((s_all && !s_all->m_intValue) || (s_background && !s_background->m_intValue && !InFront())) {
        loud = 0.0f;
    }
    const int32_t percent = static_cast<int32_t>(loud * 100.0f + 0.5f);
    if (percent != s_volume) {
        s_volume = percent;
        VideoPlayer::SetVolume(percent);
    }
}

void StopVideo() {
    if (s_playing) {
        s_playing = 0;
        s_videoShows = false;
        VideoPlayer::Stop();
    }
}

void Play(const C3Vector& at, uint32_t now) {
    const float distance = DistanceTo(at);
    const int32_t elapsed = Elapsed();
    const bool wanted = s_show->m_intValue && distance <= s_seenFrom && !s_items.empty() && elapsed > -kEarly
        && elapsed < static_cast<int32_t>(s_items[0].seconds * 1000 + 1000);
    if (!wanted) {
        StopVideo();
        if (s_lastUse && now - s_lastUse > kKeepBrowser) {
            s_lastUse = 0;
            VideoPlayer::Close();
        }
        return;
    }
    s_lastUse = std::max(now, 1u);
    Loudness(distance);
    if (s_playing != s_items[0].id) {
        s_playing = s_items[0].id;
        s_videoShows = false;
        VideoPlayer::Play(s_items[0].code, elapsed / 1000.0);
    }
}

// ---------------------------------------------------------------- drawing

struct Builder {
    std::vector<C3Vector> positions;
    std::vector<C2Vector> coords;
    std::vector<CImVector> colors;
    std::vector<uint16_t> indices;

    // Four corners, left to right and then the lower two, as somebody in front of it sees them.
    void Quad(const C3Vector (&at)[4], bool picture, uint32_t color) {
        const uint16_t first = static_cast<uint16_t>(positions.size());
        for (int32_t i = 0; i < 4; i++) {
            positions.push_back(at[i]);
            coords.push_back(picture ? C2Vector(i % 2 ? 1.0f : 0.0f, i / 2 ? 1.0f : 0.0f) : C2Vector(0.02f, 0.02f));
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
        if (indices.empty()) {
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

// A box with four sides that lean out at the top, around s_place.
void Build(Builder& box, Builder& pictures) {
    const float height = s_width * VideoPlayer::SHAPE;
    const float low = -kFrame;
    const float high = height + kFrame;
    const float out = s_width * 0.5f + kFrame;      // from the middle to a side, at the lower edge of the picture
    C3Vector corners[2][4];
    for (int32_t side = 0; side < 4; side++) {
        const float angle = s_facing + side * 1.57079633f;
        const C3Vector ahead(cosf(angle), sinf(angle), 0.0f);
        const C3Vector left(sinf(angle), -cosf(angle), 0.0f);       // of somebody who looks at it
        // A point on this side: along it, up, and in front of it.
        const auto at = [&](float along, float up, float before) {
            C3Vector p = ahead * (out + up * kLean + before) - left * along;
            p.z = up - before * kLean;
            return p;
        };
        const auto rect = [&](Builder& to, float half, float from, float till, float before, bool picture, uint32_t color) {
            to.Quad({ at(-half, till, before), at(half, till, before), at(-half, from, before), at(half, from, before) }, picture, color);
        };
        const float top = out + high * kLean;
        const float bottom = out + low * kLean;
        box.Quad({ at(-top, high, 0.0f), at(top, high, 0.0f), at(-bottom, low, 0.0f), at(bottom, low, 0.0f) }, false, 0x2A2019);
        rect(box, s_width * 0.5f + kRim, -kRim, height + kRim, 0.06f, false, 0xB08A3C);
        rect(pictures, s_width * 0.5f, 0.0f, height, 0.12f, true, kBright);
        corners[0][side] = at(-top, high, 0.0f);
        corners[1][side] = at(-bottom, low, 0.0f);
    }
    box.Quad({ corners[0][0], corners[0][1], corners[0][3], corners[0][2] }, false, 0x1C1510);
    box.Quad({ corners[1][0], corners[1][1], corners[1][3], corners[1][2] }, false, 0x14100C);
}

// The live fights: the same picture on each side the camera sees the front of.
void DrawLive(const C3Vector& eye) {
    const float height = s_width * VideoPlayer::SHAPE;
    const float out = s_width * 0.5f + kFrame;
    const float across = s_width / ArenaLive::WIDE;
    const float down = height / ArenaLive::HIGH;
    static Builder s_builder;
    struct Side {
        C3Vector corner;        // the upper left one of the picture
        C3Vector right;         // one unit of the picture
        C3Vector down;
        C3Vector front;
    };
    Side sides[4];
    uint32_t count = 0;
    for (int32_t i = 0; i < 4; i++) {
        const float angle = s_facing + i * 1.57079633f;
        const C3Vector ahead(cosf(angle), sinf(angle), 0.0f);
        const C3Vector left(sinf(angle), -cosf(angle), 0.0f);
        Side side;
        side.front = C3Vector(ahead.x, ahead.y, -kLean);
        side.corner = ahead * (out + height * kLean) + left * (s_width * 0.5f);
        side.corner.z = height;
        side.right = left * -across;
        side.down = ahead * (-down * kLean);
        side.down.z = -down;
        const C3Vector to = eye - s_place - side.corner;
        if (to.x * side.front.x + to.y * side.front.y + to.z * side.front.z > 0.0f) {
            sides[count++] = side;
        }
    }
    GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(GxBlend_Alpha));
    GxRsSet(GxRs_ColorOp0, 0);
    GxRsSet(GxRs_AlphaOp0, 0);
    for (const ArenaLive::Layer& layer : ArenaLive::Picture(FrameTime::s_curTimeMs)) {
        Builder& b = s_builder;
        b.positions.clear();
        b.coords.clear();
        b.colors.clear();
        b.indices.clear();
        const float before = 0.12f + layer.depth * 0.03f;
        for (uint32_t i = 0; i < count; i++) {
            const Side& side = sides[i];
            const C3Vector corner = side.corner + side.front * before;
            for (const ArenaLive::Quad& quad : layer.quads) {
                if (b.positions.size() + 4 > 0xFFFF) {
                    break;
                }
                const uint16_t first = static_cast<uint16_t>(b.positions.size());
                CImVector c;
                c.a = static_cast<uint8_t>(quad.color >> 24);
                c.r = static_cast<uint8_t>((quad.color >> 16 & 0xFF) * (kBright & 0xFF) / 255);
                c.g = static_cast<uint8_t>((quad.color >> 8 & 0xFF) * (kBright & 0xFF) / 255);
                c.b = static_cast<uint8_t>((quad.color & 0xFF) * (kBright & 0xFF) / 255);
                for (int32_t k = 0; k < 4; k++) {
                    b.positions.push_back(corner + side.right * quad.at[k].x + side.down * quad.at[k].y);
                    b.coords.push_back(quad.uv[k]);
                    b.colors.push_back(c);
                }
                for (const uint16_t k : { 0, 1, 2, 2, 1, 3 }) {
                    b.indices.push_back(first + k);
                }
            }
        }
        b.Draw(layer.texture);
    }
}

// Is it between the camera and the player? Whoever fights under it sees himself and not the box.
bool InTheWay(const C3Vector& eye, const C3Vector& player) {
    const float high = s_width * VideoPlayer::SHAPE + kFrame + 1.0f;
    const float half = s_width * 0.5f + kFrame + high * kLean + 1.0f;
    const float c = cosf(s_facing);
    const float s = sinf(s_facing);
    const C3Vector a = eye - s_place;
    const C3Vector b = player - s_place;
    const float from[3] = { a.x * c + a.y * s, a.y * c - a.x * s, a.z };
    const float to[3] = { b.x * c + b.y * s, b.y * c - b.x * s, b.z + 2.0f };
    const float low[3] = { -half, -half, -kFrame - 1.0f };
    const float top[3] = { half, half, high };
    float enter = 0.0f;
    float leave = 1.0f;
    for (int32_t i = 0; i < 3; i++) {
        const float way = to[i] - from[i];
        if (fabsf(way) < 0.0001f) {
            if (from[i] < low[i] || from[i] > top[i]) {
                return false;
            }
            continue;
        }
        const float one = (low[i] - from[i]) / way;
        const float two = (top[i] - from[i]) / way;
        enter = std::max(enter, std::min(one, two));
        leave = std::min(leave, std::max(one, two));
    }
    return enter <= leave;
}

void Draw() {
    if (s_playing) {
        const bool fresh = VideoPlayer::TakePicture(s_video.pixels);
        const VideoPlayer::Status status = VideoPlayer::GetStatus();
        // Its first pictures are of the player still loading.
        s_videoShows = (s_videoShows || (fresh && status.state == VideoPlayer::State::Playing)) && status.state != VideoPlayer::State::Failed
            && status.state != VideoPlayer::State::Unavailable;
        if (fresh) {
            Upload(s_video, true);
        }
    }
    if (s_card.pixels.empty()) {
        DrawCard();
    }
    CGxTex* card = Upload(s_card, false);
    CGxTex* video = s_videoShows ? Upload(s_video, false) : nullptr;
    if (!card) {
        return;
    }

    Builder box;
    Builder pictures;
    Build(box, pictures);

    g_theGxDevicePtr->RsPush();
    C44Matrix world;
    world.Translate(s_place - CWorldScene::s_activeWorldView);
    g_theGxDevicePtr->XformPushAndSet(GxXform_World, world);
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
    box.Draw(card);
    if (s_items.empty() && ArenaLive::On()) {
        DrawLive(CWorldScene::s_activeWorldView);
    } else {
        pictures.Draw(video ? video : card);
    }
    GxXformPop(GxXform_Tex0);
    GxXformPop(GxXform_World);
    g_theGxDevicePtr->RsPop();
}

// ---------------------------------------------------------------- what the realm says

void Forget() {
    StopVideo();
    s_known = false;
    s_talking = false;
    s_items.clear();
    s_coming.clear();
    s_expected = 0;
    ArenaLive::Clear();
}

void Here(const char* text) {
    C3Vector place;
    float facing;
    float width;
    float seenFrom;
    if (sscanf(text, "%f:%f:%f:%f:%f:%f", &place.x, &place.y, &place.z, &facing, &width, &seenFrom) == 6 && width > 1.0f && seenFrom > 1.0f) {
        s_place = place;
        s_facing = facing;
        s_width = width;
        s_seenFrom = seenFrom;
        s_known = true;
    }
}

void List(const char* text) {
    unsigned count = 0;
    int elapsed = 0;
    if (sscanf(text, "%u:%d", &count, &elapsed) == 2 && count <= 100) {
        s_expected = count;
        s_coming.clear();
        s_zero = FrameTime::s_curTimeMs - elapsed;
        if (!count) {
            s_items.clear();
        } else {
            ArenaLive::Clear();
        }
    }
}

void AddItem(const char* text) {
    unsigned n = 0;
    unsigned id = 0;
    unsigned mine = 0;
    unsigned seconds = 0;
    char code[12] = {};
    char who[100] = {};
    int read = 0;
    if (sscanf(text, "%u:%u:%u:%11[^:]:%u:%99[^:]:%n", &n, &id, &mine, code, &seconds, who, &read) != 6 || !read || !VideoPlayer::IsId(code)
        || !id || n != s_coming.size() + 1 || n > s_expected) {
        return;
    }
    s_coming.push_back({ id, mine != 0, code, seconds, who, text + read });
    if (n == s_expected) {
        s_items.swap(s_coming);
        s_coming.clear();
    }
}

// ---------------------------------------------------------------- Lua

const char* StateName() {
    switch (VideoPlayer::GetStatus().state) {
        case VideoPlayer::State::Starting:
        case VideoPlayer::State::Loading:
            return "loading";
        case VideoPlayer::State::Playing:
            return "playing";
        case VideoPlayer::State::Failed:
            return "failed";
        case VideoPlayer::State::Unavailable:
            return "unavailable";
        default:
            return "idle";
    }
}

// CenturionArenaScreen_GetState() -> near enough to see it, videos in the queue, seconds the first has been on, what the player does,
// whether one still stands with the goblin who puts them on.
int32_t Script_GetState(lua_State* L) {
    const CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    lua_pushboolean(L, s_known && player && DistanceTo(player->GetPosition()) <= s_seenFrom);
    lua_pushnumber(L, static_cast<double>(s_items.size()));
    lua_pushnumber(L, s_items.empty() ? 0.0 : Elapsed() / 1000.0);
    lua_pushstring(L, StateName());
    if (s_talking) {
        const C3Vector away = player ? player->GetPosition() - s_talkedAt : C3Vector();
        s_talking = player && away.x * away.x + away.y * away.y + away.z * away.z < kTalk * kTalk;
    }
    lua_pushboolean(L, s_talking);
    return 5;
}

// CenturionArenaScreen_GetLive() -> what fight is on the screen while there is no video; nil when there is none.
int32_t Script_GetLive(lua_State* L) {
    if (!s_items.empty() || !ArenaLive::On()) {
        return 0;
    }
    lua_pushstring(L, ArenaLive::Title());
    return 1;
}

// CenturionArenaScreen_GetRules() -> longest video in seconds, most videos, copper base, copper a minute, percent more for each in front.
int32_t Script_GetRules(lua_State* L) {
    for (const uint32_t rule : s_rules) {
        lua_pushnumber(L, rule);
    }
    return 5;
}

// CenturionArenaScreen_GetItem(n) -> seconds, title, who asked for it, whether that was you.
int32_t Script_GetItem(lua_State* L) {
    const size_t n = static_cast<size_t>(luaL_checknumber(L, 1));
    if (n < 1 || n > s_items.size()) {
        return 0;
    }
    const Item& item = s_items[n - 1];
    lua_pushnumber(L, item.seconds);
    lua_pushstring(L, item.title.c_str());
    lua_pushstring(L, item.who.c_str());
    lua_pushboolean(L, item.mine);
    return 4;
}

// CenturionArenaScreen_Ask(address) -> the video's letters, and looks up its length and title; nil when that is no address of a video.
int32_t Script_Ask(lua_State* L) {
    const std::string id = VideoPlayer::FindId(luaL_checkstring(L, 1));
    if (id.empty()) {
        return 0;
    }
    s_lastUse = std::max(FrameTime::s_curTimeMs, 1u);
    VideoPlayer::Ask(id);
    lua_pushstring(L, id.c_str());
    return 1;
}

// CenturionArenaScreen_TakeAnswer() -> letters, "ok", "live", "embed", "gone", "slow" or "browser", seconds, title; nil while there is none.
int32_t Script_TakeAnswer(lua_State* L) {
    VideoPlayer::Answer answer;
    if (!VideoPlayer::TakeAnswer(answer)) {
        return 0;
    }
    const char* what = answer.error == -2 ? "browser" : answer.error == -1 ? "slow" : answer.error == 101 || answer.error == 150 ? "embed"
        : !answer.good ? "gone" : answer.live || answer.length < 1.0 ? "live" : "ok";
    lua_pushstring(L, answer.id.c_str());
    lua_pushstring(L, what);
    lua_pushnumber(L, floor(answer.length));
    lua_pushstring(L, answer.title.c_str());
    return 4;
}

// CenturionArenaScreen_Add(letters, seconds, copper agreed to, title)
int32_t Script_Add(lua_State* L) {
    const char* code = luaL_checkstring(L, 1);
    const uint32_t seconds = static_cast<uint32_t>(std::max(luaL_checknumber(L, 2), 0.0));
    const uint32_t copper = static_cast<uint32_t>(std::clamp(luaL_checknumber(L, 3), 0.0, 4294967295.0));
    std::string title = luaL_checkstring(L, 4);
    if (!VideoPlayer::IsId(code)) {
        return 0;
    }
    // The realm cuts it too. Not in the middle of a letter.
    if (title.size() > 150) {
        size_t end = 150;
        while (end && (title[end] & 0xC0) == 0x80) {
            end--;
        }
        title.resize(end);
    }
    for (char& c : title) {
        if (static_cast<uint8_t>(c) < 32 || c == '|') {
            c = c == '|' ? '/' : ' ';
        }
    }
    Send("ADD:" + std::string(code) + ":" + std::to_string(seconds) + ":" + std::to_string(copper) + ":" + title);
    return 0;
}

const struct {
    const char* name;
    int32_t (*function)(lua_State*);
} s_functions[] = {
    { "CenturionArenaScreen_GetState", &Script_GetState },
    { "CenturionArenaScreen_GetLive", &Script_GetLive },
    { "CenturionArenaScreen_GetRules", &Script_GetRules },
    { "CenturionArenaScreen_GetItem", &Script_GetItem },
    { "CenturionArenaScreen_Ask", &Script_Ask },
    { "CenturionArenaScreen_TakeAnswer", &Script_TakeAnswer },
    { "CenturionArenaScreen_Add", &Script_Add },
};
}

void Reset() {
    Forget();
    s_nextHello = FrameTime::s_curTimeMs;
}

void Leave() {
    Reset();
    s_lastUse = 0;
    s_volume = -1;
    VideoPlayer::Close();
    Free(s_video);
    Free(s_card);
    ArenaLive::Leave();
}

bool OnAddonMessage(const char* prefix, const char* message, WOWGUID sender) {
    if (strcmp(prefix, "CCGAME") || strncmp(message, "SCREEN:", 7) || sender.m_guid != ClntObjMgrGetActivePlayer().m_guid) {
        return false;
    }
    const char* text = message + 7;
    if (!strncmp(text, "HERE:", 5)) {
        Here(text + 5);
    } else if (!strncmp(text, "RULES:", 6)) {
        uint32_t* r = s_rules;
        sscanf(text + 6, "%u:%u:%u:%u:%u", &r[0], &r[1], &r[2], &r[3], &r[4]);
    } else if (!strncmp(text, "LIST:", 5)) {
        List(text + 5);
    } else if (!strncmp(text, "ITEM:", 5)) {
        AddItem(text + 5);
    } else if (!strcmp(text, "OPEN")) {
        if (const CGPlayer_C* player = ClntObjMgrGetActivePlayerObj()) {
            s_talkedAt = player->GetPosition();
            s_talking = s_known;
        }
        return false;       // the window opens
    } else if (ArenaLive::OnMessage(text)) {
        return true;
    } else if (!strcmp(text, "OFF")) {
        Forget();
        s_nextHello = FrameTime::s_curTimeMs + kAskEvery;
    } else {
        return false;       // OK and NO: the window answers
    }
    return true;
}

void Render() {
    const CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    if (!player || !s_show || ClntObjMgrGetMapID() != kMap) {
        return;
    }
    const uint32_t now = FrameTime::s_curTimeMs;
    const C3Vector at = player->GetPosition();
    if (!s_known) {
        const float x = at.x - kArenaX;
        const float y = at.y - kArenaY;
        if (x * x + y * y < kAskWithin * kAskWithin && Later(now, s_nextHello)) {
            s_nextHello = now + kAskEvery;
            Send("HI:1");
        }
        return;
    }
    Play(at, now);
    if (s_show->m_intValue && World::s_m2Scene && DistanceTo(CWorldScene::s_activeWorldView) < s_seenFrom * 2.0f
        && !InTheWay(CWorldScene::s_activeWorldView, at)) {
        Draw();
    }
}

void RegisterScriptFunctions() {
    if (!s_show) {
        s_show = CVar::Register("arenaScreen", "Show the videos on the screen over the Gurubashi Arena.", 0x10, "1", nullptr, CATEGORY_GAME, false, nullptr, false);
        s_loudness = CVar::Register("arenaScreenVolume", "How loud the screen over the Gurubashi Arena is.", 0x10, "0.5", nullptr, CATEGORY_GAME, false, nullptr, false);
    }
    for (const auto& one : s_functions) {
        FrameScript_RegisterFunction(one.name, one.function);
    }
}

void UnregisterScriptFunctions() {
    for (const auto& one : s_functions) {
        FrameScript_UnregisterFunction(one.name);
    }
}
}
