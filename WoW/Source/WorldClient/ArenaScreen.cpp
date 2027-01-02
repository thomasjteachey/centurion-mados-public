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
#include "WoW/Source/SoundInterface/SoundInterface2.h"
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
constexpr float kSeam = 0.14f;              // and where two sides meet
constexpr float kGather = 24.0f;             // the ropes from the roof's corners meet this far above it
constexpr float kRope = 0.18f;              // half as thick as they are
constexpr float kCable = 0.42f;             // and the one cable from there into the sky
constexpr float kThinnest = 0.0013f;        // of either, a yard away from the eye: about a pixel, or it would flicker far off
constexpr float kSky = 300.0f;              // as far up as it goes; from the half of it on it is lost in the sky
constexpr float kTalk = 8.0f;                // from where the realm's goblin was spoken to; then the talk is over
constexpr float kFadeMusic = 1000.0f;       // ms
constexpr float kLoudTo = 0.35f;            // of the way to where it cannot be heard any more

struct Item {
    uint32_t id = 0;
    bool mine = false;
    std::string code;           // of a video, or # and the number of a saved arena match, which the realm shows itself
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
bool s_inView = true;                       // of the camera, when the last picture of the world was made
float s_zoom = 1.0f;
float s_seenFrom;
uint32_t s_rules[5];        // longest, most, copper base, copper a minute, percent more for each in front
std::vector<Item> s_items;
size_t s_expected;          // items of the list that is coming in
std::vector<Item> s_coming;
uint32_t s_zero;            // when the first one began
uint32_t s_playing;         // the item the player was told to play, 0 = none
uint32_t s_lastUse;
int32_t s_volume = -1;
float s_music = 1.0f;       // of the game's own music: nothing while a video is on
uint32_t s_musicTime;
Texture s_video;
Texture s_card;
CTexture* s_white;          // what the frame is drawn with
bool s_videoShows;          // it has a picture of the item that is on
C3Vector s_talkedAt;
bool s_talking;             // to the goblin who puts the videos on
bool s_staff;               // with .gm on: pays nothing, needs no goblin, and may change the queue
CVar* s_show;
CVar* s_loudness;

bool Later(uint32_t now, uint32_t time) {
    return static_cast<int32_t>(now - time) >= 0;
}

bool IsReplay(const std::string& code) {
    return code.size() == 11 && code[0] == '#';
}

// What is on comes from the realm (ArenaLive) and not from YouTube.
bool FromRealm() {
    return s_items.empty() || IsReplay(s_items[0].code);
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

// What is on it while there is no video: a dark glass with a golden triangle.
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

void SetMusic(float share) {
    static CVar* s_cvar = CVar::Lookup("Sound_MusicVolume");
    s_music = share;
    if (s_cvar) {
        SI2::SetChannelGroupVolume(1, s_cvar->m_floatValue * share);
        SI2::SetChannelGroupVolume(5, s_cvar->m_floatValue * share);
    }
}

// The game's music makes room for a video that runs, and comes back after it. Set again with every frame: the slider in the
// options and the voice chat set it too.
void Music(uint32_t now) {
    const bool quiet = s_playing && VideoPlayer::GetStatus().state == VideoPlayer::State::Playing;
    const float step = std::min<uint32_t>(now - s_musicTime, 100) / kFadeMusic;
    s_musicTime = now;
    if (quiet || s_music < 1.0f) {
        SetMusic(quiet ? std::max(s_music - step, 0.0f) : std::min(s_music + step, 1.0f));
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
    const bool wanted = s_show->m_intValue && distance <= s_seenFrom && !FromRealm() && elapsed > -kEarly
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

    // A rope, always broadside on to the eye, which makes it look round: dark at its edges and bright a little beside its middle.
    void Rope(const C3Vector& from, const C3Vector& to, float thick, const C3Vector& eye, uint8_t alphaFrom, uint8_t alphaTo) {
        static const struct { float at; uint32_t color; } s_across[] = { { -1.0f, 0x15130F }, { -0.35f, 0x8C8778 }, { 0.2f, 0x4E4A41 }, { 1.0f, 0x0E0D0B } };
        const C3Vector along = to - from;
        const C3Vector look = eye - from;
        C3Vector side(along.y * look.z - along.z * look.y, along.z * look.x - along.x * look.z, along.x * look.y - along.y * look.x);
        const float length = sqrtf(side.SquaredMag());
        if (length < 0.001f) {
            return;
        }
        side = side * (1.0f / length);
        const float half[2] = { std::max(thick, sqrtf(look.SquaredMag()) * kThinnest), std::max(thick, sqrtf((eye - to).SquaredMag()) * kThinnest) };
        const uint16_t first = static_cast<uint16_t>(positions.size());
        for (const auto& one : s_across) {
            for (int32_t end = 0; end < 2; end++) {
                positions.push_back((end ? to : from) + side * (one.at * half[end]));
                coords.push_back(C2Vector(0.5f, 0.5f));
                CImVector c;
                c.a = end ? alphaTo : alphaFrom;
                c.r = static_cast<uint8_t>(one.color >> 16);
                c.g = static_cast<uint8_t>(one.color >> 8);
                c.b = static_cast<uint8_t>(one.color);
                colors.push_back(c);
            }
        }
        for (uint16_t strip = 0; strip < 3; strip++) {
            for (const uint16_t i : { 0, 1, 2, 2, 1, 3 }) {
                indices.push_back(first + strip * 2 + i);
            }
        }
    }

    // Four corners, left to right and then the lower two, as somebody in front of it sees them.
    void Quad(const C3Vector (&at)[4], bool picture, uint32_t color) {
        const uint16_t first = static_cast<uint16_t>(positions.size());
        for (int32_t i = 0; i < 4; i++) {
            positions.push_back(at[i]);
            coords.push_back(picture ? C2Vector(i % 2 ? 1.0f : 0.0f, i / 2 ? 1.0f : 0.0f) : C2Vector(0.5f, 0.5f));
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

// A box with four sides that lean out at the top, around s_place, like the one over the ice of a hockey arena: the pictures
// go all the way to the corners and meet there, so they are a little wider at the top than at the bottom.
void Build(Builder& box, Builder& pictures) {
    constexpr int32_t kRows = 16;
    const float height = s_width * VideoPlayer::SHAPE;
    const float low = -kFrame;
    const float high = height + kFrame;
    const float out = s_width * 0.5f;               // from the middle to a side, at the lower edge of the picture
    C3Vector corners[2][4];
    for (int32_t side = 0; side < 4; side++) {
        const float angle = s_facing + side * 1.57079633f;
        const C3Vector ahead(cosf(angle), sinf(angle), 0.0f);
        const C3Vector left(sinf(angle), -cosf(angle), 0.0f);       // of somebody who looks at it
        // A point on this side: from -1 to 1 between its two corners less `inside` yards, up, and in front of it.
        const auto at = [&](float along, float up, float before, float inside) {
            const float away = out + up * kLean + before;
            C3Vector p = ahead * away - left * (along * (away - inside));
            p.z = up - before * kLean;
            return p;
        };
        const auto sheet = [&](Builder& to, float from, float till, float before, float inside, uint32_t color) {
            to.Quad({ at(-1.0f, till, before, inside), at(1.0f, till, before, inside), at(-1.0f, from, before, inside), at(1.0f, from, before, inside) }, false, color);
        };
        sheet(box, low, high, 0.0f, 0.0f, 0x2A2019);
        sheet(box, -kRim, height + kRim, 0.06f, 0.0f, 0xB08A3C);
        // In rows, or the picture would have a crease where its two triangles meet.
        for (int32_t row = 0; row < kRows; row++) {
            const float v0 = static_cast<float>(row) / kRows;
            const float v1 = static_cast<float>(row + 1) / kRows;
            const size_t first = pictures.coords.size();
            const float up = height * (1.0f - v0);
            const float below = height * (1.0f - v1);
            pictures.Quad({ at(-1.0f, up, 0.12f, kSeam), at(1.0f, up, 0.12f, kSeam), at(-1.0f, below, 0.12f, kSeam), at(1.0f, below, 0.12f, kSeam) }, true, kBright);
            for (int32_t i = 0; i < 4; i++) {
                pictures.coords[first + i].y = i / 2 ? v1 : v0;
            }
        }
        corners[0][side] = at(-1.0f, high, 0.0f, 0.0f);
        corners[1][side] = at(-1.0f, low, 0.0f, 0.0f);
    }
    box.Quad({ corners[0][0], corners[0][1], corners[0][3], corners[0][2] }, false, 0x1C1510);
    box.Quad({ corners[1][0], corners[1][1], corners[1][3], corners[1][2] }, false, 0x14100C);
}

// What it hangs on: a rope from each corner of the roof, and where they meet one cable straight up into the sky.
void Hang(Builder& ropes, Builder& fading) {
    const float roof = s_width * VideoPlayer::SHAPE + kFrame;
    const float corner = (s_width * 0.5f + roof * kLean) * 1.41421356f;
    const C3Vector eye = CWorldScene::s_activeWorldView - s_place;
    const C3Vector knot(0.0f, 0.0f, roof + kGather);
    for (int32_t i = 0; i < 4; i++) {
        const float angle = s_facing + (i + 0.5f) * 1.57079633f;
        ropes.Rope(C3Vector(cosf(angle) * corner, sinf(angle) * corner, roof), knot, kRope, eye, 0xFF, 0xFF);
    }
    const C3Vector half(0.0f, 0.0f, kSky * 0.5f);
    ropes.Rope(knot - C3Vector(0.0f, 0.0f, 0.5f), knot + C3Vector(0.0f, 0.0f, 0.9f), kCable * 1.9f, eye, 0xFF, 0xFF);      // the clamp
    ropes.Rope(knot, half, kCable, eye, 0xFF, 0xFF);
    fading.Rope(half, C3Vector(0.0f, 0.0f, kSky), kCable, eye, 0xFF, 0);
}

// Is it between the camera and the player? Whoever fights under it sees himself and not the box.
bool InTheWay(const C3Vector& eye, const C3Vector& player) {
    const float high = s_width * VideoPlayer::SHAPE + kFrame + 1.0f;
    const float half = s_width * 0.5f + high * kLean + 1.0f;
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
    if (!s_white) {
        CImVector white;
        white.a = white.r = white.g = white.b = 0xFF;
        s_white = TextureCreateSolid(white);
    }
    CGxTex* frame = s_white ? TextureGetGxTex(s_white, 1, nullptr) : nullptr;
    if (!card || !frame) {
        return;
    }

    Builder box;
    Builder pictures;
    Build(box, pictures);
    Builder ropes;
    Builder fading;
    Hang(ropes, fading);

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
    box.Draw(frame);
    ropes.Draw(frame);
    CGxTex* live = FromRealm() ? ArenaLive::Picture() : nullptr;
    pictures.Draw(live ? live : video ? video : card);
    GxRsSet(GxRs_DepthWrite, 0);
    GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(GxBlend_Alpha));
    fading.Draw(frame);
    GxXformPop(GxXform_Tex0);
    GxXformPop(GxXform_World);
    g_theGxDevicePtr->RsPop();
}

// ---------------------------------------------------------------- what the realm says

void Forget() {
    StopVideo();
    if (s_music < 1.0f) {
        SetMusic(1.0f);     // at once: nobody may be there to do it slowly
    }
    s_known = false;
    s_talking = false;
    s_staff = false;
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
    if (sscanf(text, "%u:%u:%u:%11[^:]:%u:%99[^:]:%n", &n, &id, &mine, code, &seconds, who, &read) != 6 || !read || !(VideoPlayer::IsId(code) || IsReplay(code))
        || !id || n != s_coming.size() + 1 || n > s_expected) {
        return;
    }
    s_coming.push_back({ id, mine != 0, code, seconds, who, text + read });
    if (n == s_expected) {
        s_items.swap(s_coming);
        s_coming.clear();
        // A replay may be on already: the realm says itself when something else begins.
        if (!FromRealm()) {
            ArenaLive::Clear();
        }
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
// whether one may put something on (still stands with the goblin who does it, or is staff), and for tests how loud the game's own music is.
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
    lua_pushboolean(L, s_talking || s_staff);
    lua_pushnumber(L, SI2::GetChannelGroupVolume(1));
    return 6;
}

// CenturionArenaScreen_GetLive() -> what fight is on the screen while there is no video, for tests what it takes, and whether it is a
// saved one; nil when there is none.
int32_t Script_GetLive(lua_State* L) {
    if (!FromRealm() || !ArenaLive::On()) {
        return 0;
    }
    lua_pushstring(L, ArenaLive::Title());
    lua_pushstring(L, ArenaLive::Report());
    lua_pushboolean(L, ArenaLive::IsReplay());
    return 3;
}

// CenturionArenaScreen_AskReplays(): the realm answers SAVED and MATCH, which the window reads.
int32_t Script_AskReplays(lua_State*) {
    Send("REPLAYS");
    return 0;
}

// CenturionArenaScreen_AddReplay(its number, copper agreed to)
int32_t Script_AddReplay(lua_State* L) {
    const uint32_t replay = static_cast<uint32_t>(std::clamp(luaL_checknumber(L, 1), 0.0, 4294967295.0));
    const uint32_t copper = static_cast<uint32_t>(std::clamp(luaL_checknumber(L, 2), 0.0, 4294967295.0));
    Send("REPLAY:" + std::to_string(replay) + ":" + std::to_string(copper));
    return 0;
}

// CenturionArenaScreen_GetRules() -> longest video in seconds, most videos, copper base, copper a minute, percent more for each in front.
int32_t Script_GetRules(lua_State* L) {
    for (const uint32_t rule : s_rules) {
        lua_pushnumber(L, rule);
    }
    return 5;
}

// CenturionArenaScreen_IsStaff() -> whether the realm lets this player change the queue.
int32_t Script_IsStaff(lua_State* L) {
    lua_pushboolean(L, s_staff);
    return 1;
}

// CenturionArenaScreen_Move(id, place from 1), CenturionArenaScreen_Remove(id): for staff. The realm answers with the new queue.
int32_t Script_Move(lua_State* L) {
    const uint32_t id = static_cast<uint32_t>(std::clamp(luaL_checknumber(L, 1), 0.0, 4294967295.0));
    const uint32_t place = static_cast<uint32_t>(std::clamp(luaL_checknumber(L, 2), 1.0, 1000.0));
    Send("MOVE:" + std::to_string(id) + ":" + std::to_string(place));
    return 0;
}

int32_t Script_Remove(lua_State* L) {
    Send("REMOVE:" + std::to_string(static_cast<uint32_t>(std::clamp(luaL_checknumber(L, 1), 0.0, 4294967295.0))));
    return 0;
}

// CenturionArenaScreen_GetItem(n) -> seconds, title, who asked for it, whether that was you, whether it is a saved arena match, its id.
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
    lua_pushboolean(L, IsReplay(item.code));
    lua_pushnumber(L, item.id);
    return 6;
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
    { "CenturionArenaScreen_AskReplays", &Script_AskReplays },
    { "CenturionArenaScreen_AddReplay", &Script_AddReplay },
    { "CenturionArenaScreen_IsStaff", &Script_IsStaff },
    { "CenturionArenaScreen_Move", &Script_Move },
    { "CenturionArenaScreen_Remove", &Script_Remove },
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
    if (s_white) {
        HandleClose(reinterpret_cast<HOBJECT>(s_white));
        s_white = nullptr;
    }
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
    } else if (!strncmp(text, "STAFF:", 6)) {
        s_staff = text[6] == '1';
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
        return false;       // OK, NO, SAVED and MATCH: the window answers
    }
    return true;
}

// Before the world is drawn: what ArenaLive shows is a picture of its own.
void Prepare() {
    if (s_known && s_show && s_show->m_intValue && FromRealm() && ClntObjMgrGetMapID() == kMap && World::s_m2Scene) {
        const float away = DistanceTo(CWorldScene::s_activeWorldView);
        if (away < s_seenFrom * 2.0f && s_inView) {
            CRect window;
            g_theGxDevicePtr->CapsWindowSize(window);
            ArenaLive::Draw(FrameTime::s_curTimeMs, s_width / std::max(away - s_width * 0.5f, 1.0f) * s_zoom * (window.maxY - window.minY) * 0.5f);
        }
    }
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
            Send("HI:2");
        }
        return;
    }
    Play(at, now);
    Music(now);
    // Whoever looks elsewhere need not have the next picture of a live fight drawn.
    C44Matrix view;
    GxXformView(view);
    C44Matrix projection;
    GxXformProjection(projection);
    const C3Vector middle = s_place + C3Vector(0.0f, 0.0f, s_width * 0.3f) - CWorldScene::s_activeWorldView;
    const C3Vector seen = middle * view;
    s_zoom = fabsf(projection.b1);
    const float wide = fabsf(seen.z) / std::max(fabsf(projection.a0), 0.01f);
    const float high = fabsf(seen.z) / std::max(s_zoom, 0.01f);
    s_inView = middle.SquaredMag() < s_width * s_width * 2.25f || (seen.z * projection.c3 > 0.0f && fabsf(seen.x) < wide + s_width * 1.5f && fabsf(seen.y) < high + s_width * 1.5f);
    if (s_show->m_intValue && World::s_m2Scene && DistanceTo(CWorldScene::s_activeWorldView) < s_seenFrom * 2.0f
        && !InTheWay(CWorldScene::s_activeWorldView, at)) {
        Draw();
    }
}

void RegisterScriptFunctions() {
    // Anew each time: connecting to a realm deletes the account's settings (CVar::DeleteAccountCVars), and a kept pointer reads freed memory.
    s_show = CVar::Register("arenaScreen", "Show the videos on the screen over the Gurubashi Arena.", 0x10, "1", nullptr, CATEGORY_GAME, false, nullptr, false);
    CVar::Register("contextWindow", "Show the Context Window, which says what is on the big screen nearby.", 0x10, "0", nullptr, CATEGORY_GAME, false, nullptr, false);
    s_loudness = CVar::Register("arenaScreenVolume", "How loud the screen over the Gurubashi Arena is.", 0x10, "0.5", nullptr, CATEGORY_GAME, false, nullptr, false);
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
