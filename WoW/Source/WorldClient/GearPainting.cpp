#include "WoW/Source/WorldClient/GearPainting.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "Engine/Source/BLPFile/blp.h"
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/Frame/CSimpleModel.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/CGxTexFlags.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Model2/M2Cloth.h"
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Services/Camera.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "ThirdParty/zlib/zlib.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Common/ComponentCore/GearPaint.h"
#include "WoW/Common/ComponentCore/Types.h"
#include "WoW/Source/DB/Rec/ItemDisplayInfoRec.h"
#include "WoW/Source/Net/Types.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/CharacterModelBase.h"
#include "WoW/Source/Ui/ChatFrame.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

// What travels, as text; <key> is the CRC of a painting's text and stands for the painting:
//   CCGAMEREQ  PAINT:HI:1                                       after every map load
//              PAINT:GET:<player>:<key>                         a painting this client does not have yet
//              PAINT:PUT:<offset>:<length>:<text>               a new one, bought with the last piece
//   CCGAME     PAINT:ON:<version>                               2: takes paintings of helm, shoulders, cape and weapons
//              PAINT:SEE:<player>:<key>                         draw this player so
//              PAINT:HIDE:<player>                              no more
//              PAINT:DATA:<key>:<offset>:<length>:<text>
//              PAINT:OPEN:..., PAINT:SAVED, PAINT:NO:<why>      for the window (CenturionGearPaint.lua)
namespace GearPainting {
namespace {
constexpr size_t kUndo = 20;
constexpr size_t kKept = 60;                // paintings kept after their owners are gone
constexpr size_t kMaxText = GearPaint::kMaxPacked / 3 * 4 + 4;
constexpr uint32_t kItemTexture = 2;        // what a model calls the texture of the item it is, or of the cape it wears
constexpr int32_t kShoulderRight = 5;       // these two have no name among the GEOCOMPONENTLINKS
constexpr int32_t kShoulderLeft = 6;
constexpr float kItemAway = 5.0f;           // the camera from a weapon alone in the window
constexpr float kItemFills = 0.86f;         // of the frame
constexpr uint32_t kSweep = 5000;           // ms
constexpr size_t kPiece = 192;              // a chat line to the realm has room for 255
// The realm mutes who sends 100 addon messages without a pause of a second.
constexpr uint32_t kBurst = 50;
constexpr uint32_t kBetween = 40;           // ms
constexpr uint32_t kPause = 2300;           // ms
constexpr uint32_t kFirstGlow = 3;          // blend modes from here on add light: a shine around a thing, not the thing
constexpr float kSeam = 0.75f;              // cells painted past a triangle's edge, or its seam would show

using Pieces = std::unordered_map<uint32_t, std::shared_ptr<const GearPaint::PieceCanvas>>;

struct Known {
    GearPaint::Painting painting;
    std::shared_ptr<const GearPaint::Canvas> canvas;
    Pieces pieces;
};

struct Session {
    GearPaint::Painting painting;
    std::deque<GearPaint::Painting> undo;
    std::shared_ptr<const GearPaint::Canvas> canvas;
    Pieces pieces;
    bool bodyChanged = true;                // the canvas is older than the painting
    std::unordered_map<uint32_t, GearPaint::Cells> changed;     // so are these pieces, there
};

// A texture's sizes in memory.
struct Image {
    std::vector<C4Pixel> pixels;
    std::vector<C4Pixel*> levels;

    void Make(int32_t width, int32_t height) {
        this->levels.resize(TextureCalcMipCount(width, height));
        std::vector<size_t> starts;
        size_t size = 0;
        for (size_t i = 0; i < this->levels.size(); i++) {
            starts.push_back(size);
            size += static_cast<size_t>(std::max(width >> i, 1)) * std::max(height >> i, 1);
        }
        this->pixels.assign(size, C4Pixel{});
        for (size_t i = 0; i < starts.size(); i++) {
            this->levels[i] = &this->pixels[starts[i]];
        }
    }
    MipBits* Bits() { return reinterpret_cast<MipBits*>(this->levels.data()); }
    void Drop() {
        this->pixels = {};
        this->levels = {};
    }
};

// An item's texture with paint on it. Every model that wears it, and every copy of those models in the interface,
// holds this one texture: painting on shows on all of them at once.
struct Look {
    std::string source;                     // the item's own texture
    uint32_t key = 0;
    std::shared_ptr<const GearPaint::PieceCanvas> canvas;
    bool live = false;                      // being painted: keeps its pixels, and its canvas changes
    CTexture* texture = nullptr;
    int32_t width = 0;
    int32_t height = 0;
    Image plain;
    Image painted;
    GearPaint::Cells todo = GearPaint::Cells::All();
};

struct Incoming {
    std::string text;
    size_t length = 0;
};

CVar* s_showOthers = nullptr;
bool s_said = false;
std::unordered_map<uint32_t, uint32_t> s_shown;                     // player -> key
std::unordered_map<uint32_t, std::shared_ptr<const Known>> s_known; // by key; null: it was no painting
std::unordered_map<uint32_t, Incoming> s_incoming;                  // by key
std::unordered_set<uint32_t> s_painted;                             // players whose gear has paint on it now
std::vector<std::unique_ptr<Look>> s_looks;
std::unordered_map<const CTexture*, Look*> s_byTexture;
bool s_loaded = false;                                              // one more item's texture this frame
uint32_t s_nextSweep = 0;
size_t s_mostPacked = GearPaint::kMaxPackedOld;                     // what the realm takes
std::unique_ptr<Session> s_session;
std::deque<std::string> s_outbox;
uint32_t s_nextSend = 0;
uint32_t s_burst = 0;

// The last picture of the window's model: where the brush finds the body.
const CSimpleModel* s_frame = nullptr;
C44Matrix s_projection;
bool s_drawn = false;
// A weapon alone in the window: turned upright, its middle at the origin.
const CM2Model* s_item = nullptr;
C44Matrix s_upright;
C3Vector s_itemHalf;                    // half its size then
#ifdef MADOS_DEV_CLIENT_AUTOMATION
char s_lastStroke[256];                 // for MadosQAGearPaint
#endif

// ---------------------------------------------------------------- text

constexpr char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string ToText(const std::vector<uint8_t>& data) {
    std::string text;
    text.reserve((data.size() + 2) / 3 * 4);
    for (size_t i = 0; i < data.size(); i += 3) {
        const size_t left = std::min<size_t>(data.size() - i, 3);
        const uint32_t bits = data[i] << 16 | (left > 1 ? data[i + 1] << 8 : 0) | (left > 2 ? data[i + 2] : 0);
        text += kLetters[bits >> 18];
        text += kLetters[bits >> 12 & 63];
        text += left > 1 ? kLetters[bits >> 6 & 63] : '=';
        text += left > 2 ? kLetters[bits & 63] : '=';
    }
    return text;
}

std::vector<uint8_t> FromText(const std::string& text) {
    std::vector<uint8_t> data;
    data.reserve(text.size() / 4 * 3);
    uint32_t bits = 0;
    int32_t count = 0;
    for (const char c : text) {
        const char* at = c ? strchr(kLetters, c) : nullptr;
        if (!at) {
            break;
        }
        bits = bits << 6 | static_cast<uint32_t>(at - kLetters);
        if (++count == 4) {
            data.push_back(static_cast<uint8_t>(bits >> 16));
            data.push_back(static_cast<uint8_t>(bits >> 8));
            data.push_back(static_cast<uint8_t>(bits));
            bits = 0;
            count = 0;
        }
    }
    if (count == 3) {
        data.push_back(static_cast<uint8_t>(bits >> 10));
        data.push_back(static_cast<uint8_t>(bits >> 2));
    } else if (count == 2) {
        data.push_back(static_cast<uint8_t>(bits >> 4));
    }
    return data;
}

uint32_t KeyOf(const std::string& text) {
    return static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(text.data()), static_cast<uInt>(text.size())));
}

// ---------------------------------------------------------------- the realm

void Queue(const std::string& text) {
    s_outbox.push_back("CCGAMEREQ\tPAINT:" + text);
}

void SendSome() {
    const uint32_t now = FrameTime::s_curTimeMs;
    if (s_outbox.empty() || static_cast<int32_t>(now - s_nextSend) < 0) {
        return;
    }
    const char* name = ClientServices::GetCharacterName();
    if (!name || !*name) {
        return;
    }
    CDataStore msg;
    msg.Put(static_cast<uint32_t>(CMSG_MESSAGECHAT));
    msg.Put(static_cast<uint32_t>(CHAT_MSG_WHISPER));
    msg.Put(static_cast<uint32_t>(0xFFFFFFFF));
    msg.PutString(name);
    msg.PutString(s_outbox.front().c_str());
    msg.Finalize();
    ClientServices::Send2(&msg);
    s_outbox.pop_front();
    s_nextSend = now + (++s_burst % kBurst ? kBetween : kPause);
}

void Learn(uint32_t key, const std::string& text) {
    auto known = std::make_shared<Known>();
    const std::vector<uint8_t> data = FromText(text);
    if (GearPaint::Unpack(data.data(), data.size(), known->painting)) {
        known->canvas = std::make_shared<const GearPaint::Canvas>(known->painting);
        for (const GearPaint::Piece& piece : known->painting.pieces) {
            known->pieces[piece.key] = std::make_shared<const GearPaint::PieceCanvas>(piece, known->painting.colors);
        }
        s_known[key] = known;
    } else {
        s_known[key] = nullptr;
    }
}

void See(uint32_t player, uint32_t key) {
    if (s_known.size() >= kKept) {
        for (auto one = s_known.begin(); one != s_known.end();) {
            const uint32_t old = one->first;
            const bool used = std::any_of(s_shown.begin(), s_shown.end(), [old](const auto& shown) { return shown.second == old; });
            one = used ? std::next(one) : s_known.erase(one);
        }
    }
    s_shown[player] = key;
    if (!s_known.count(key) && !s_incoming.count(key)) {
        s_incoming[key];
        char text[64];
        snprintf(text, sizeof(text), "GET:%u:%u", player, key);
        Queue(text);
    }
}

void Data(const char* text) {
    unsigned key = 0;
    unsigned offset = 0;
    unsigned length = 0;
    int used = 0;
    if (sscanf(text, "%u:%u:%u:%n", &key, &offset, &length, &used) != 3 || !used || !length || length > kMaxText) {
        return;
    }
    const auto at = s_incoming.find(key);
    if (at == s_incoming.end()) {
        return;
    }
    Incoming& incoming = at->second;
    if (!offset) {
        incoming.text.clear();
        incoming.length = length;
    }
    if (offset != incoming.text.size() || length != incoming.length) {
        return;
    }
    incoming.text += text + used;
    if (incoming.text.size() < incoming.length) {
        return;
    }
    const std::string whole = std::move(incoming.text);
    s_incoming.erase(at);
    if (whole.size() == length && KeyOf(whole) == key) {
        Learn(key, whole);
    } else {
        s_known[key] = nullptr;
    }
}

// ---------------------------------------------------------------- items with paint on them

void Shrink(const C4Pixel* from, int32_t fromWidth, int32_t fromHeight, C4Pixel* to, int32_t width, int32_t height) {
    for (int32_t y = 0; y < height; y++) {
        for (int32_t x = 0; x < width; x++) {
            uint32_t sum[4] = { 2, 2, 2, 2 };
            for (int32_t i = 0; i < 4; i++) {
                const C4Pixel& one = from[std::min(y * 2 + i / 2, fromHeight - 1) * fromWidth + std::min(x * 2 + i % 2, fromWidth - 1)];
                sum[0] += one.m_b;
                sum[1] += one.m_g;
                sum[2] += one.m_r;
                sum[3] += one.m_a;
            }
            to[y * width + x] = { static_cast<uint8_t>(sum[0] / 4), static_cast<uint8_t>(sum[1] / 4), static_cast<uint8_t>(sum[2] / 4), static_cast<uint8_t>(sum[3] / 4) };
        }
    }
}

bool Load(Look& look) {
    char name[260];
    snprintf(name, sizeof(name), "%s", look.source.c_str());
    if (char* dot = strrchr(name, '.')) {
        *dot = '\0';
    }
    strncat(name, ".blp", sizeof(name) - strlen(name) - 1);
    CBLPFile file;
    if (!file.Open(name, 0)) {
        return false;
    }
    uint32_t width = file.m_header.m_width;
    uint32_t height = file.m_header.m_height;
    uint32_t first = 0;
    RequestImageDimensions(&width, &height, &first);
    if (!width || !height || first >= file.m_numLevels) {
        return false;
    }
    look.width = static_cast<int32_t>(width);
    look.height = static_cast<int32_t>(height);
    look.plain.Make(look.width, look.height);
    for (uint32_t level = 0; level < look.plain.levels.size(); level++) {
        const int32_t w = look.width >> level;
        const int32_t h = look.height >> level;
        uint8_t* data = nullptr;
        uint32_t stride = 0;
        // A file may leave out its smallest sizes.
        if (w && h && first + level < file.m_numLevels && file.Lock(PIXEL_ARGB8888, first + level, data, stride) && data) {
            memcpy(look.plain.levels[level], data, static_cast<size_t>(w) * h * sizeof(C4Pixel));
            file.Unlock(first + level);
        } else if (level) {
            Shrink(look.plain.levels[level - 1], std::max(look.width >> (level - 1), 1), std::max(look.height >> (level - 1), 1), look.plain.levels[level], std::max(w, 1), std::max(h, 1));
        } else {
            return false;
        }
    }
    return true;
}

void Upload(EGxTexCommand command, uint32_t width, uint32_t, uint32_t, uint32_t level, void* userArg, uint32_t& texelStrideInBytes, const void*& texels) {
    Look& look = *static_cast<Look*>(userArg);
    switch (command) {
        case GxTex_Lock:
            if (look.plain.levels.empty() && !Load(look)) {
                look.plain.Drop();
                break;
            }
            if (look.painted.levels.empty()) {
                look.painted.Make(look.width, look.height);
                look.todo = GearPaint::Cells::All();
            }
            if (!look.todo.Empty()) {
                look.canvas->Blend(look.painted.Bits(), look.plain.Bits(), look.width, look.height, static_cast<uint32_t>(look.painted.levels.size()), look.todo);
                look.todo = GearPaint::Cells();
            }
            break;

        case GxTex_Latch:
            texelStrideInBytes = width * sizeof(C4Pixel);
            texels = level < look.painted.levels.size() ? look.painted.levels[level] : nullptr;
            break;

        case GxTex_Unlock:
            if (!look.live) {               // read and mixed again if the device ever asks
                look.plain.Drop();
                look.painted.Drop();
            }
            break;

        default:
            break;
    }
}

void Refresh(Look& look) {
    int32_t rect[4];
    look.todo.OnTexture(look.width, look.height, rect);
    GxTexUpdate(TextureGetGxTex(look.texture, 1, nullptr), rect[0], rect[1], rect[2], rect[3], 1);
}

const char* SourceOf(CTexture* texture) {
    const auto look = s_byTexture.find(texture);
    return look == s_byTexture.end() ? TextureGetFilename(texture) : look->second->source.c_str();
}

// The item's texture that a model wears now, or nullptr.
CTexture* ItemTexture(const CM2Model* model) {
    if (!model || !(model->m_fFlags & 1) || !model->m_shared || !model->m_textures) {
        return nullptr;
    }
    const M2Data* data = model->m_shared->m_data;
    for (uint32_t i = 0; i < data->m_textures.m_count; i++) {
        if (data->m_textures[i].m_type == kItemTexture && model->m_textures[i]) {
            return model->m_textures[i];
        }
    }
    return nullptr;
}

Look* FindLook(CTexture* original, uint32_t key, const std::shared_ptr<const GearPaint::PieceCanvas>& canvas, bool live) {
    const std::string source = SourceOf(original);
    for (const std::unique_ptr<Look>& look : s_looks) {
        if (look->live == live && look->source == source && (live || look->canvas == canvas)) {
            if (look->canvas != canvas) {   // painted, rubbed out and painted again
                look->canvas = canvas;
                look->todo = GearPaint::Cells::All();
                Refresh(*look);
            }
            return look.get();
        }
    }
    if (s_loaded && !live) {
        return nullptr;                     // the next frame
    }
    s_loaded = true;
    auto look = std::make_unique<Look>();
    look->source = source;
    look->key = key;
    look->canvas = canvas;
    look->live = live;
    if (!Load(*look)) {
        return nullptr;
    }
    CGxTexFlags flags(GxTex_LinearMipNearest, 0, 0, 0, 0, 0, 1);
    TextureGetGxTexFlags(original, &flags);
    look->texture = TextureCreate(static_cast<uint32_t>(look->width), static_cast<uint32_t>(look->height), GxTex_Argb8888, GxTex_Argb8888, flags, look.get(), &Upload, "GearPaintPiece", 0);
    if (!look->texture) {
        return nullptr;
    }
    Refresh(*look);
    s_byTexture[look->texture] = look.get();
    s_looks.push_back(std::move(look));
    return s_looks.back().get();
}

// Puts the paint on one model, or takes it off.
void DressOne(CM2Model* model, const Pieces& pieces, bool live) {
    CTexture* texture = ItemTexture(model);
    if (!texture || !model || (pieces.empty() && !s_byTexture.count(texture))) {
        return;
    }
    const uint32_t key = GearPaint::PieceKey(SourceOf(texture));
    const auto piece = pieces.find(key);
    if (piece != pieces.end()) {
        const Look* look = FindLook(texture, key, piece->second, live);
        if (look && look->texture != texture) {
            model->ReplaceTexture(kItemTexture, look->texture);
        }
        return;
    }
    const auto look = s_byTexture.find(texture);
    if (look == s_byTexture.end()) {
        return;
    }
    CStatus status;
    CGxTexFlags flags(GxTex_LinearMipNearest, 0, 0, 0, 0, 0, 1);
    if (CTexture* plain = TextureCreate(look->second->source.c_str(), flags, &status, 0)) {
        model->ReplaceTexture(kItemTexture, plain);
        HandleClose(reinterpret_cast<HOBJECT>(plain));
    }
}

// Where a character carries what can be painted.
bool CarriesItem(uint32_t link) {
    switch (link) {
        case ATTACH_SHIELD:
        case ATTACH_HANDRIGHT:
        case ATTACH_HANDLEFT:
        case kShoulderRight:
        case kShoulderLeft:
        case ATTACH_HELM:
        case ATTACH_SHEATH_MAINHAND:
        case ATTACH_SHEATH_OFFHAND:
        case ATTACH_SHEATH_SHIELD:
        case ATTACH_BACK:
        case ATTACH_BACK_OFFHAND:
        case ATTACH_HIP:
        case ATTACH_HIP_OFFHAND:
            return true;
        default:
            return false;
    }
}

// A character with its cape and all it carries, or an item alone.
void Dress(CM2Model* model, const Pieces& pieces, bool live) {
    DressOne(model, pieces, live);
    for (CM2Model* item = model ? model->m_attachList : nullptr; item; item = item->m_attachNext) {
        if (CarriesItem(item->m_attachmentId)) {
            DressOne(item, pieces, live);
        }
    }
}

void Sweep() {
    const uint32_t now = FrameTime::s_curTimeMs;
    if (static_cast<int32_t>(now - s_nextSweep) < 0) {
        return;
    }
    s_nextSweep = now + kSweep;
    s_looks.erase(std::remove_if(s_looks.begin(), s_looks.end(), [](const std::unique_ptr<Look>& look) {
        if (look->live || TextureGetRefCnt(look->texture) > 1) {
            return false;
        }
        s_byTexture.erase(look->texture);
        GxTexSetCannotUpdate(TextureGetGxTex(look->texture, 1, nullptr));
        HandleClose(reinterpret_cast<HOBJECT>(look->texture));
        return true;
    }), s_looks.end());
}

// ---------------------------------------------------------------- on the characters

CGPlayer_C* FindPlayer(uint32_t player) {
    return static_cast<CGPlayer_C*>(ClntObjMgrObjectPtr(WOWGUID{ player }, TYPEMASK_PLAYER, __FILE__, __LINE__));
}

uint32_t Self() {
    return static_cast<uint32_t>(ClntObjMgrGetActivePlayer().m_guid);
}

const Known* KnownFor(uint32_t player) {
    const auto shown = s_shown.find(player);
    const auto known = shown == s_shown.end() ? s_known.end() : s_known.find(shown->second);
    return known == s_known.end() ? nullptr : known->second.get();
}

void Paint(uint32_t player, const std::shared_ptr<const GearPaint::Canvas>& canvas, const Pieces& pieces, bool live = false) {
    CGPlayer_C* object = FindPlayer(player);
    if (object && object->m_characterComponent) {
        object->m_characterComponent->SetPaint(canvas);
        Dress(object->m_characterComponent->m_data.m_model, pieces, live);
    }
    if (canvas) {
        s_painted.insert(player);
    }
}

void Preview() {
    CGPlayer_C* player = FindPlayer(Self());
    if (!player || !player->m_characterComponent) {
        return;
    }
    // A new picture restarts the work on the last one, so wait for that, or a long stroke would never show.
    const CCharacterComponent* component = player->m_characterComponent;
    if (s_session->bodyChanged && !component->m_request && !component->m_dirtySections) {
        s_session->canvas = std::make_shared<const GearPaint::Canvas>(s_session->painting);
        s_session->bodyChanged = false;
    }
    for (const auto& [key, cells] : s_session->changed) {
        const GearPaint::Piece* piece = s_session->painting.Find(key);
        if (!piece || piece->Empty()) {
            s_session->pieces.erase(key);
            continue;
        }
        const auto canvas = std::make_shared<const GearPaint::PieceCanvas>(*piece, s_session->painting.colors);
        s_session->pieces[key] = canvas;
        for (const std::unique_ptr<Look>& look : s_looks) {
            if (look->live && look->key == key) {
                look->canvas = canvas;
                look->todo.Add(cells);
                Refresh(*look);
            }
        }
    }
    s_session->changed.clear();
    Paint(Self(), s_session->canvas, s_session->pieces, true);
    if (s_frame) {
        Dress(s_frame->m_model, s_session->pieces, true);
    }
}

// After an undo: everything in it may look different.
void AllChanged(const GearPaint::Painting& before) {
    s_session->bodyChanged = true;
    for (const GearPaint::Painting* painting : { &before, static_cast<const GearPaint::Painting*>(&s_session->painting) }) {
        for (const GearPaint::Piece& piece : painting->pieces) {
            s_session->changed[piece.key] = GearPaint::Cells::All();
        }
    }
}

// An item in a hand: 0 the main hand, 1 the other, 2 the ranged one. False: nothing there that can be seen.
bool HandItem(const CGPlayer_C* player, uint32_t hand, std::string& model, std::string& texture) {
    ItemDisplayInfoRec rec;
    const CGUnitVirtualItem* item = player->GetVirtualItem(hand, true);
    if (!item || !player->GetVirtualItemDisplayRec(hand, rec) || !*rec.m_modelName[0] || !*rec.m_modelTexture[0]) {
        return false;
    }
    const std::string folder = item->m_inventoryType == INVTYPE_SHIELD ? "Item\\ObjectComponents\\Shield\\" : "Item\\ObjectComponents\\Weapon\\";
    model = folder + rec.m_modelName[0];
    texture = folder + rec.m_modelTexture[0] + ".blp";
    return true;
}

// The pieces this player wears or carries now.
std::unordered_set<uint32_t> Worn(const CGPlayer_C* player) {
    std::unordered_set<uint32_t> worn = { GearPaint::kCape };
    if (player->m_characterComponent && player->m_characterComponent->m_data.m_model) {
        for (const CM2Model* item = player->m_characterComponent->m_data.m_model->m_attachList; item; item = item->m_attachNext) {
            if (CTexture* texture = CarriesItem(item->m_attachmentId) ? ItemTexture(item) : nullptr) {
                worn.insert(GearPaint::PieceKey(SourceOf(texture)));
            }
        }
    }
    for (uint32_t hand = 0; hand < 3; hand++) {
        std::string model;
        std::string texture;
        if (HandItem(player, hand, model, texture)) {
            worn.insert(GearPaint::PieceKey(texture.c_str()));
        }
    }
    return worn;
}

// A new piece of the open painting. Where there is no room, the oldest paint on something not worn now goes.
GearPaint::Piece& AddPiece(uint32_t key) {
    std::vector<GearPaint::Piece>& pieces = s_session->painting.pieces;
    if (pieces.size() >= GearPaint::kPieces) {
        s_session->painting.DropEmptyPieces();
    }
    if (pieces.size() >= GearPaint::kPieces) {
        const CGPlayer_C* player = FindPlayer(Self());
        const std::unordered_set<uint32_t> worn = player ? Worn(player) : std::unordered_set<uint32_t>();
        auto oldest = std::find_if(pieces.begin(), pieces.end(), [&](const GearPaint::Piece& piece) { return !worn.count(piece.key); });
        if (oldest == pieces.end()) {
            oldest = pieces.begin();
        }
        s_session->changed[oldest->key] = GearPaint::Cells::All();
        pieces.erase(oldest);
    }
    pieces.emplace_back().key = key;
    return pieces.back();
}

// ---------------------------------------------------------------- the brush

struct Point {
    C3Vector view;
    float x, y, w;                          // on the frame, -1 to 1, and how far away
    C2Vector cell;
};

// What wears one texture: the body, the cape or an item.
struct Surface {
    uint32_t key = 0;                       // the piece, 0 for the body
    int32_t size = GearPaint::kSize;        // cells across
    std::vector<Point> points;
    std::vector<uint32_t> corners;          // three for each triangle
};

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

C3Vector Cross(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

// The parts of the model that wear the texture `type`, as they were last drawn.
bool Read(const CM2Model* model, uint32_t type, Surface& surface) {
    if (!model || !(model->m_fFlags & 1) || !model->m_shared || !model->m_boneMatrices) {
        return false;
    }
    const M2SkinProfile* skin = model->m_shared->m_skinData;
    const M2Data* data = model->m_shared->m_data;
    std::unordered_set<uint32_t> taken;

    for (uint32_t i = 0; i < skin->m_batches.m_count; i++) {
        const M2Batch& batch = skin->m_batches[i];
        const uint32_t index = batch.m_skinSectionIndex;
        const M2SkinSection& section = skin->m_skinSections[index];
        // The swinging copies of cloth lie elsewhere in the file; the still one has the same texture.
        if (batch.m_materialLayer || !batch.m_textureCount || section.m_skinSectionId & kM2ClothSection || taken.count(index)) {
            continue;
        }
        const uint16_t cloth = model->m_cloth ? model->m_shared->m_clothRig->Partner(index) : 0xFFFF;
        if (!model->m_skinSections[index] && (cloth == 0xFFFF || !model->m_skinSections[cloth])) {
            continue;
        }
        if (batch.m_textureComboIndex >= data->m_textureCombos.m_count) {
            continue;
        }
        const uint32_t texture = data->m_textureCombos[batch.m_textureComboIndex];
        if (texture >= data->m_textures.m_count || data->m_textures[texture].m_type != type) {
            continue;
        }
        if (data->m_materials[batch.m_materialIndex].m_blendMode >= kFirstGlow) {
            continue;
        }
        taken.insert(index);

        const uint32_t first = static_cast<uint32_t>(surface.points.size());
        for (uint32_t v = section.m_vertexStart; v < static_cast<uint32_t>(section.m_vertexStart) + section.m_vertexCount; v++) {
            const M2Vertex& vertex = data->m_vertices[skin->m_vertices[v]];
            C44Matrix bone;
            M2BlendBoneMatrices(model->m_boneMatrices, vertex.m_weights, vertex.m_indices, &bone);
            Point point;
            point.view = vertex.m_position * bone;
            const C44Matrix& p = s_projection;
            const C3Vector& at = point.view;
            point.w = at.x * p.a3 + at.y * p.b3 + at.z * p.c3 + p.d3;
            const float inverse = fabsf(point.w) > 1e-6f ? 1.0f / point.w : 0.0f;
            point.x = (at.x * p.a0 + at.y * p.b0 + at.z * p.c0 + p.d0) * inverse;
            point.y = (at.x * p.a1 + at.y * p.b1 + at.z * p.c1 + p.d1) * inverse;
            point.cell = C2Vector(vertex.m_texcoord[0].x * surface.size, vertex.m_texcoord[0].y * surface.size);
            surface.points.push_back(point);
        }
        const uint16_t* indices = &skin->m_indices[section.m_indexStart];
        for (uint32_t k = 0; k + 2 < section.m_indexCount; k += 3) {
            for (uint32_t corner = 0; corner < 3; corner++) {
                surface.corners.push_back(first + indices[k + corner] - section.m_vertexStart);
            }
        }
    }
    return !surface.corners.empty();
}

std::vector<Surface> ReadAll(const CM2Model* model) {
    std::vector<Surface> surfaces;
    Surface body;
    if (Read(model, 1, body)) {
        surfaces.push_back(std::move(body));
    }
    const auto add = [&](const CM2Model* item) {
        CTexture* texture = ItemTexture(item);
        Surface surface;
        surface.size = GearPaint::kPieceSize;
        if (texture && Read(item, kItemTexture, surface)) {
            surface.key = GearPaint::PieceKey(SourceOf(texture));
            surfaces.push_back(std::move(surface));
        }
    };
    add(model);
    for (const CM2Model* item = model ? model->m_attachList : nullptr; item; item = item->m_attachNext) {
        if (CarriesItem(item->m_attachmentId)) {
            add(item);
        }
    }
    return surfaces;
}

// The nearest spot of a surface under a point of the frame, if it is nearer than `away`.
bool Find(const Surface& surface, float x, float y, C3Vector& at, C3Vector& normal, float& away) {
    bool found = false;
    for (size_t i = 0; i < surface.corners.size(); i += 3) {
        const Point& a = surface.points[surface.corners[i]];
        const Point& b = surface.points[surface.corners[i + 1]];
        const Point& c = surface.points[surface.corners[i + 2]];
        if (a.w <= 0.0f || b.w <= 0.0f || c.w <= 0.0f) {
            continue;
        }
        const float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (fabsf(area) < 1e-10f) {
            continue;
        }
        const float u = ((x - a.x) * (c.y - a.y) - (c.x - a.x) * (y - a.y)) / area;
        const float v = ((b.x - a.x) * (y - a.y) - (x - a.x) * (b.y - a.y)) / area;
        if (u < 0.0f || v < 0.0f || u + v > 1.0f) {
            continue;
        }
        // Even steps on the screen are not even on the triangle: weigh by the distance.
        const float wa = (1.0f - u - v) / a.w;
        const float wb = u / b.w;
        const float wc = v / c.w;
        const float w = 1.0f / (wa + wb + wc);
        if (w < away) {
            found = true;
            away = w;
            at = (a.view * wa + b.view * wb + c.view * wc) * w;
            normal = Cross(b.view - a.view, c.view - a.view);
        }
    }
    return found;
}

// Paints what lies within `radius` of a spot of the surface and faces the same way. `changed` grows by what it painted.
void Dab(const Surface& surface, uint8_t* cells, const C3Vector& at, const C3Vector& normal, float radius, uint8_t value, GearPaint::Cells& changed) {
    for (size_t i = 0; i < surface.corners.size(); i += 3) {
        const Point* p[] = { &surface.points[surface.corners[i]], &surface.points[surface.corners[i + 1]], &surface.points[surface.corners[i + 2]] };
        const auto apart = [&](float C3Vector::*axis) {
            const float low = std::min({ p[0]->view.*axis, p[1]->view.*axis, p[2]->view.*axis });
            const float high = std::max({ p[0]->view.*axis, p[1]->view.*axis, p[2]->view.*axis });
            return at.*axis < low - radius || at.*axis > high + radius;
        };
        if (apart(&C3Vector::x) || apart(&C3Vector::y) || apart(&C3Vector::z)) {
            continue;
        }
        if (Dot(Cross(p[1]->view - p[0]->view, p[2]->view - p[0]->view), normal) <= 0.0f) {
            continue;
        }
        const C2Vector& a = p[0]->cell;
        const C2Vector& b = p[1]->cell;
        const C2Vector& c = p[2]->cell;
        const float area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (fabsf(area) < 1e-6f) {
            continue;
        }
        // How much of a corner's share kSeam cells are, for each of the three.
        const auto edge = [&](const C2Vector& from, const C2Vector& to) {
            return -kSeam * sqrtf((to.x - from.x) * (to.x - from.x) + (to.y - from.y) * (to.y - from.y)) / fabsf(area);
        };
        const float least[] = { edge(b, c), edge(c, a), edge(a, b) };
        const int32_t left = std::max(static_cast<int32_t>(floorf(std::min({ a.x, b.x, c.x }) - kSeam)), 0);
        const int32_t right = std::min(static_cast<int32_t>(ceilf(std::max({ a.x, b.x, c.x }) + kSeam)), surface.size);
        const int32_t top = std::max(static_cast<int32_t>(floorf(std::min({ a.y, b.y, c.y }) - kSeam)), 0);
        const int32_t bottom = std::min(static_cast<int32_t>(ceilf(std::max({ a.y, b.y, c.y }) + kSeam)), surface.size);
        for (int32_t y = top; y < bottom; y++) {
            for (int32_t x = left; x < right; x++) {
                const float dx = x + 0.5f - a.x;
                const float dy = y + 0.5f - a.y;
                const float u = (dx * (c.y - a.y) - (c.x - a.x) * dy) / area;
                const float v = ((b.x - a.x) * dy - dx * (b.y - a.y)) / area;
                if (1.0f - u - v < least[0] || u < least[1] || v < least[2]) {
                    continue;
                }
                const C3Vector off = p[0]->view * (1.0f - u - v) + p[1]->view * u + p[2]->view * v - at;
                uint8_t& cell = cells[y * surface.size + x];
                if (Dot(off, off) <= radius * radius && cell != value) {
                    cell = value;
                    changed.Add(x, y);
                }
            }
        }
    }
}

// Before the window's model is drawn: a weapon alone stands upright and fills the frame, whatever its size.
void Placed(const CSimpleModel* frame, const C44Matrix& projection) {
    if (frame != s_frame || !s_item || frame->m_model != s_item) {
        return;
    }
    C44Matrix& matrix = frame->m_model->m_worldTransform;
    const float scale = sqrtf(matrix.a0 * matrix.a0 + matrix.a1 * matrix.a1 + matrix.a2 * matrix.a2);
    const float round = sqrtf(s_itemHalf.x * s_itemHalf.x + s_itemHalf.y * s_itemHalf.y);
    const float fit = kItemFills * kItemAway / std::max({ s_itemHalf.z * fabsf(projection.b1), round * fabsf(projection.a0), 1e-4f });
    C44Matrix upright = s_upright;
    upright.a0 *= fit; upright.a1 *= fit; upright.a2 *= fit;
    upright.b0 *= fit; upright.b1 *= fit; upright.b2 *= fit;
    upright.c0 *= fit; upright.c1 *= fit; upright.c2 *= fit;
    upright.d0 *= fit; upright.d1 *= fit; upright.d2 *= fit;
    const float one = scale > 1e-6f ? 1.0f / scale : 1.0f;
    matrix.a0 *= one; matrix.a1 *= one; matrix.a2 *= one;
    matrix.b0 *= one; matrix.b1 *= one; matrix.b2 *= one;
    matrix.c0 *= one; matrix.c1 *= one; matrix.c2 *= one;
    matrix = upright * matrix;
}

void Drawn(const CSimpleModel* frame, const C44Matrix& projection) {
    if (frame == s_frame) {
        s_projection = projection;
        s_drawn = true;
    }
}

// ---------------------------------------------------------------- for the window

CGCharacterModelBase* Frame(lua_State* L) {
    return static_cast<CGCharacterModelBase*>(FrameScript_GetObjectThis(L, CGCharacterModelBase::GetObjectType()));
}

// CenturionPaint_Open(model): begins with the paint that is on. nil when the character does not wear its own body now.
int32_t Script_Open(lua_State* L) {
    const CGCharacterModelBase* frame = Frame(L);
    const CGPlayer_C* player = FindPlayer(Self());
    if (!frame || !player || !player->m_characterComponent || !player->CanEquipItemsInThisForm()) {
        lua_pushnil(L);
        return 1;
    }
    if (s_shown.count(Self()) && !s_known.count(s_shown[Self()])) {
        lua_pushnil(L);
        lua_pushstring(L, "loading");       // or the old painting would be lost
        return 2;
    }
    s_frame = frame;
    s_drawn = false;
    CSimpleModel::s_drawnCallback = &Drawn;
    CSimpleModel::s_placeCallback = &Placed;
    s_item = nullptr;
    s_session = std::make_unique<Session>();
    if (const Known* known = KnownFor(Self())) {
        s_session->painting = known->painting;
        AllChanged(known->painting);
    }
    lua_pushboolean(L, 1);
    return 1;
}

// CenturionPaint_Close(): what was not saved is gone.
int32_t Script_Close(lua_State*) {
    s_session.reset();
    s_frame = nullptr;
    s_item = nullptr;
    CSimpleModel::s_drawnCallback = nullptr;
    CSimpleModel::s_placeCallback = nullptr;
    for (const std::unique_ptr<Look>& look : s_looks) {
        if (look->live) {                   // the window's model may hold it until it is opened again
            look->live = false;
            look->plain.Drop();
            look->painted.Drop();
        }
    }
    return 0;
}

// CenturionPaint_Bare(model, helm, shoulders, cape): of what is worn over the body leaves only these. Weapons have
// their own view. After every SetUnit.
int32_t Script_Bare(lua_State* L) {
    const CGCharacterModelBase* frame = Frame(L);
    CM2Model* model = frame ? frame->m_model : nullptr;
    s_item = nullptr;
    if (!model || !(model->m_fFlags & 1)) {
        return 0;
    }
    const bool helm = lua_toboolean(L, 2);
    const bool shoulders = lua_toboolean(L, 3);
    for (int32_t link = 0; link < NUM_ATTACH_LINKS; link++) {
        if (!(link == ATTACH_HELM && helm) && !((link == kShoulderRight || link == kShoulderLeft) && shoulders)) {
            CCharacterComponent::RemoveLinkpt(model, static_cast<GEOCOMPONENTLINKS>(link));
        }
    }
    if (!lua_toboolean(L, 4)) {
        model->SetGeometryVisible(1502, 1599, 0);
        model->SetGeometryVisible(1501, 1501, 1);
    }
    return 0;
}

// The turn that stands an item on its longest side, with the flat of it to the camera (+x) and its middle at the origin.
bool StandUp(const M2Data* data) {
    if (!data->m_vertices.m_count) {
        return false;
    }
    float low[3] = { 1e9f, 1e9f, 1e9f };
    float high[3] = { -1e9f, -1e9f, -1e9f };
    for (uint32_t i = 0; i < data->m_vertices.m_count; i++) {
        const C3Vector& at = data->m_vertices[i].m_position;
        const float axes[3] = { at.x, at.y, at.z };
        for (int32_t axis = 0; axis < 3; axis++) {
            low[axis] = std::min(low[axis], axes[axis]);
            high[axis] = std::max(high[axis], axes[axis]);
        }
    }
    int32_t order[3] = { 0, 1, 2 };         // thin, wide, long
    std::sort(order, order + 3, [&](int32_t a, int32_t b) { return high[a] - low[a] < high[b] - low[b]; });
    // The end away from the hand is up.
    const float up = high[order[2]] + low[order[2]] < 0.0f ? -1.0f : 1.0f;
    float turn[3][3] = {};
    turn[order[2]][2] = up;
    turn[order[1]][1] = 1.0f;
    const bool even = (order[0] + 1) % 3 == order[1];
    turn[order[0]][0] = (even ? 1.0f : -1.0f) * up;     // no mirror image
    float middle[3] = {};
    for (int32_t to = 0; to < 3; to++) {
        for (int32_t from = 0; from < 3; from++) {
            middle[to] -= (high[from] + low[from]) * 0.5f * turn[from][to];
        }
    }
    s_upright = C44Matrix(turn[0][0], turn[0][1], turn[0][2], 0.0f, turn[1][0], turn[1][1], turn[1][2], 0.0f, turn[2][0], turn[2][1], turn[2][2], 0.0f, middle[0], middle[1], middle[2], 1.0f);
    s_itemHalf = C3Vector((high[order[0]] - low[order[0]]) * 0.5f, (high[order[1]] - low[order[1]]) * 0.5f, (high[order[2]] - low[order[2]]) * 0.5f);
    return true;
}

// CenturionPaint_Item(model, hand): shows a weapon alone; 1 the main hand, 2 the other, 3 the ranged one. nil when
// that hand has none.
int32_t Script_Item(lua_State* L) {
    CGCharacterModelBase* frame = Frame(L);
    const CGPlayer_C* player = FindPlayer(Self());
    const uint32_t hand = static_cast<uint32_t>(luaL_checknumber(L, 2)) - 1;
    std::string path;
    std::string texturePath;
    lua_pushnil(L);
    if (!frame || !player || hand > 2 || !HandItem(player, hand, path, texturePath)) {
        return 1;
    }
    CM2Model* model = frame->GetScene()->CreateModel(path.c_str(), 0);
    if (!model) {
        return 1;
    }
    if (!(model->m_fFlags & 1)) {
        model->WaitForLoad(nullptr);
    }
    CStatus status;
    CGxTexFlags flags(GxTex_LinearMipNearest, 0, 0, 0, 0, 0, 1);
    CTexture* texture = TextureCreate(texturePath.c_str(), flags, &status, 0);
    if (!texture || !(model->m_fFlags & 1) || !StandUp(model->m_shared->m_data)) {
        if (texture) {
            HandleClose(reinterpret_cast<HOBJECT>(texture));
        }
        model->Release();
        return 1;
    }
    model->ReplaceTexture(kItemTexture, texture);
    HandleClose(reinterpret_cast<HOBJECT>(texture));
    s_drawn = false;
    s_item = model;
    frame->SetModel(model);
    CCamera* camera = CameraCreate();
    CameraSetFloat(camera, 4, 0.5f);
    CameraSetCoord(camera, 8, C3Vector(0.0f, 0.0f, 0.0f));
    CameraSetCoord(camera, 7, C3Vector(kItemAway, 0.0f, 0.0f));
    CameraSetFloat(camera, 3, 0.027777778f);
    frame->SetCamera(camera);
    HandleClose(reinterpret_cast<HOBJECT>(camera));
    model->Release();
    lua_pushboolean(L, 1);
    return 1;
}

// CenturionPaint_Hands(): is there something to paint in the main hand, the other, the ranged one?
int32_t Script_Hands(lua_State* L) {
    const CGPlayer_C* player = FindPlayer(Self());
    for (uint32_t hand = 0; hand < 3; hand++) {
        std::string model;
        std::string texture;
        lua_pushboolean(L, player && HandItem(player, hand, model, texture));
    }
    return 3;
}

// CenturionPaint_Begin(): a new step for Undo.
int32_t Script_Begin(lua_State*) {
    if (s_session) {
        s_session->undo.push_back(s_session->painting);
        if (s_session->undo.size() > kUndo) {
            s_session->undo.pop_front();
        }
    }
    return 0;
}

// CenturionPaint_Stroke(model, x1, y1, x2, y2, radius[, color]): from one point of the frame to the next, both
// 0 to 1 from the bottom left; the radius in parts of the frame's height. No color: takes paint off. True when it
// touched the body.
int32_t Script_Stroke(lua_State* L) {
    const CGCharacterModelBase* frame = Frame(L);
    std::vector<Surface> surfaces;
    if (s_session && s_drawn && frame == s_frame) {
        surfaces = ReadAll(frame->m_model);
    }
    if (surfaces.empty()) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const float x1 = static_cast<float>(luaL_checknumber(L, 2)) * 2.0f - 1.0f;
    const float y1 = static_cast<float>(luaL_checknumber(L, 3)) * 2.0f - 1.0f;
    const float x2 = static_cast<float>(luaL_checknumber(L, 4)) * 2.0f - 1.0f;
    const float y2 = static_cast<float>(luaL_checknumber(L, 5)) * 2.0f - 1.0f;
    const float size = std::clamp(static_cast<float>(luaL_checknumber(L, 6)), 0.002f, 0.5f) * 2.0f;
    const uint8_t value = lua_isnumber(L, 7) ? s_session->painting.ColorCell(static_cast<uint32_t>(lua_tonumber(L, 7))) : 0;

    const float length = std::max(fabsf(x2 - x1), fabsf(y2 - y1));
    const int32_t steps = std::clamp(static_cast<int32_t>(ceilf(length / (size * 0.5f))), 1, 40);
    const float scale = std::max(fabsf(s_projection.b1), 1e-4f);
    bool touched = false;
    for (int32_t i = 1; i <= steps; i++) {
        const float part = static_cast<float>(i) / steps;
        C3Vector at;
        C3Vector normal;
        float away = 1e9f;
        const Surface* hit = nullptr;
        for (const Surface& surface : surfaces) {
            if (Find(surface, x1 + (x2 - x1) * part, y1 + (y2 - y1) * part, at, normal, away)) {
                hit = &surface;
            }
        }
        if (!hit) {
            continue;
        }
        touched = true;
        uint8_t* cells = s_session->painting.cells.data();
        if (hit->key) {
            GearPaint::Piece* piece = s_session->painting.Find(hit->key);
            if (!piece && !value) {
                continue;
            }
            cells = (piece ? *piece : AddPiece(hit->key)).cells.data();
        }
        GearPaint::Cells changed;
        Dab(*hit, cells, at, normal, size * away / scale, value, changed);
        if (changed.right) {
            if (hit->key) {
                s_session->changed[hit->key].Add(changed);
            } else {
                s_session->bodyChanged = true;
            }
        }
#ifdef MADOS_DEV_CLIENT_AUTOMATION
        snprintf(s_lastStroke, sizeof(s_lastStroke), "size %.4f away %.3f radius %.4f at %.3f %.3f %.3f, %zu triangles, piece %08X, cells %d,%d to %d,%d", size, away, size * away / scale,
            at.x, at.y, at.z, hit->corners.size() / 3, hit->key, changed.left, changed.top, changed.right, changed.bottom);
#endif
    }
    lua_pushboolean(L, touched);
    return 1;
}

// CenturionPaint_Undo(): how many steps are left.
int32_t Script_Undo(lua_State* L) {
    if (s_session && !s_session->undo.empty()) {
        const GearPaint::Painting before = std::move(s_session->painting);
        s_session->painting = std::move(s_session->undo.back());
        s_session->undo.pop_back();
        AllChanged(before);
    }
    lua_pushnumber(L, s_session ? static_cast<lua_Number>(s_session->undo.size()) : 0);
    return 1;
}

// CenturionPaint_Clear(): takes the paint off all that the window shows now.
int32_t Script_Clear(lua_State*) {
    if (!s_session || !s_frame) {
        return 0;
    }
    for (const Surface& surface : ReadAll(s_frame->m_model)) {
        if (!surface.key) {
            s_session->painting.cells.fill(0);
            s_session->bodyChanged = true;
        } else if (GearPaint::Piece* piece = s_session->painting.Find(surface.key)) {
            piece->cells.fill(0);
            s_session->changed[surface.key] = GearPaint::Cells::All();
        }
    }
    return 0;
}

// CenturionPaint_Save(): sends the painting. nil and why not: "empty", "same", "big", "busy".
int32_t Script_Save(lua_State* L) {
    const char* why = nullptr;
    std::string text;
    if (!s_session || !s_outbox.empty()) {
        why = "busy";
    } else if (s_session->painting.Empty()) {
        why = "empty";
    } else {
        GearPaint::Painting painting = s_session->painting;
        painting.DropEmptyPieces();
        const std::vector<uint8_t> packed = GearPaint::Pack(painting);
        const Known* known = KnownFor(Self());
        if (packed.empty() || packed.size() > s_mostPacked) {
            why = "big";
        } else if (known && known->painting.cells == painting.cells && known->painting.colors == painting.colors && known->painting.pieces == painting.pieces) {
            why = "same";
        } else {
            text = ToText(packed);
        }
    }
    if (why) {
        lua_pushnil(L);
        lua_pushstring(L, why);
        return 2;
    }
    Learn(KeyOf(text), text);
    for (size_t offset = 0; offset < text.size(); offset += kPiece) {
        char head[48];
        snprintf(head, sizeof(head), "PUT:%u:%u:", static_cast<unsigned>(offset), static_cast<unsigned>(text.size()));
        Queue(head + text.substr(offset, kPiece));
    }
    lua_pushboolean(L, 1);
    return 1;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only. MadosQAGearPaint([unit]): is the unit painted, how many cells the open painting has, how many
// paintings are known, the numbers of the last dab, which of the unit's items have paint on them (by where they hang,
// "cape" for that), how many cells the open painting's pieces have, how many painted textures there are.
int32_t Script_Qa(lua_State* L) {
    WOWGUID guid = ClntObjMgrGetActivePlayer();
    if (const char* token = lua_tolstring(L, 1, nullptr)) {
        Script_GetGUIDFromToken(token, guid, false);
    }
    const CGPlayer_C* player = FindPlayer(static_cast<uint32_t>(guid.m_guid));
    lua_pushboolean(L, player && player->m_characterComponent && player->m_characterComponent->m_paint);
    lua_pushnumber(L, s_session ? static_cast<lua_Number>(s_session->painting.cells.size() - std::count(s_session->painting.cells.begin(), s_session->painting.cells.end(), 0)) : -1);
    lua_pushnumber(L, static_cast<lua_Number>(s_known.size()));
    lua_pushstring(L, s_lastStroke);
    std::string items;
    if (player && player->m_characterComponent) {
        const CM2Model* model = player->m_characterComponent->m_data.m_model;
        if (s_byTexture.count(ItemTexture(model))) {
            items = "cape ";
        }
        for (const CM2Model* item = model ? model->m_attachList : nullptr; item; item = item->m_attachNext) {
            if (CarriesItem(item->m_attachmentId) && s_byTexture.count(ItemTexture(item))) {
                items += std::to_string(item->m_attachmentId) + " ";
            }
        }
    }
    lua_pushstring(L, items.c_str());
    size_t cells = 0;
    if (s_session) {
        for (const GearPaint::Piece& piece : s_session->painting.pieces) {
            cells += piece.cells.size() - std::count(piece.cells.begin(), piece.cells.end(), 0);
        }
    }
    lua_pushnumber(L, static_cast<lua_Number>(cells));
    lua_pushnumber(L, static_cast<lua_Number>(s_looks.size()));
    return 7;
}
#endif

const struct {
    const char* name;
    int32_t (*function)(lua_State*);
} s_functions[] = {
    { "CenturionPaint_Open", &Script_Open },
    { "CenturionPaint_Close", &Script_Close },
    { "CenturionPaint_Bare", &Script_Bare },
    { "CenturionPaint_Item", &Script_Item },
    { "CenturionPaint_Hands", &Script_Hands },
    { "CenturionPaint_Begin", &Script_Begin },
    { "CenturionPaint_Stroke", &Script_Stroke },
    { "CenturionPaint_Undo", &Script_Undo },
    { "CenturionPaint_Clear", &Script_Clear },
    { "CenturionPaint_Save", &Script_Save },
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    { "MadosQAGearPaint", &Script_Qa },
#endif
};
}

void Update() {
    if (!ClntObjMgrGetActivePlayerObj()) {
        return;
    }
    if (!s_said) {
        s_said = true;
        Queue("HI:1");
    }
    SendSome();
    s_loaded = false;
    static const Pieces none;

    // A character that went out of sight and came back has a new body without paint, so this asks every frame;
    // where nothing changed it costs a comparison.
    const uint32_t self = Self();
    for (auto one = s_painted.begin(); one != s_painted.end();) {
        const bool wanted = (s_session && *one == self) || (KnownFor(*one) && (*one == self || s_showOthers->m_intValue));
        if (wanted) {
            ++one;
        } else {
            Paint(*one, nullptr, none);
            one = s_painted.erase(one);
        }
    }
    for (const auto& [player, key] : s_shown) {
        if ((player != self && s_showOthers->m_intValue) || (player == self && !s_session)) {
            if (const Known* known = KnownFor(player)) {
                Paint(player, known->canvas, known->pieces);
            }
        }
    }
    if (s_session) {
        Preview();
    }
    Sweep();
}

void Reset() {
    s_said = false;
    s_shown.clear();
    s_incoming.clear();
    s_painted.clear();
    s_outbox.clear();
}

bool OnAddonMessage(const char* prefix, const char* message, WOWGUID sender) {
    if (strcmp(prefix, "CCGAME") || strncmp(message, "PAINT:", 6) || sender.m_guid != ClntObjMgrGetActivePlayer().m_guid) {
        return false;
    }
    const char* text = message + 6;
    unsigned player = 0;
    unsigned key = 0;
    if (sscanf(text, "ON:%u", &key) == 1) {
        s_mostPacked = key >= 2 ? GearPaint::kMaxPacked : GearPaint::kMaxPackedOld;
        return true;
    }
    if (sscanf(text, "SEE:%u:%u", &player, &key) == 2) {
        See(player, key);
        return true;
    }
    if (sscanf(text, "HIDE:%u", &player) == 1) {
        s_shown.erase(player);
        return true;
    }
    if (!strncmp(text, "DATA:", 5)) {
        Data(text + 5);
        return true;
    }
    return false;
}

void RegisterScriptFunctions() {
    if (!s_showOthers) {
        s_showOthers = CVar::Register("gearPaintShowOthers", "Show what other players painted on their armor.", 0x10, "1", nullptr, CATEGORY_GAME, false, nullptr, false);
    }
    for (const auto& one : s_functions) {
        FrameScript_RegisterFunction(one.name, one.function);
    }
}

void UnregisterScriptFunctions() {
    Script_Close(nullptr);
    for (const auto& one : s_functions) {
        FrameScript_UnregisterFunction(one.name);
    }
}
}
