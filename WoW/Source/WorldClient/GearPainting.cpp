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
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/Frame/CSimpleModel.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Model2/M2Cloth.h"
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "ThirdParty/zlib/zlib.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Common/ComponentCore/GearPaint.h"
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
//   CCGAME     PAINT:SEE:<player>:<key>                         draw this player so
//              PAINT:HIDE:<player>                              no more
//              PAINT:DATA:<key>:<offset>:<length>:<text>
//              PAINT:OPEN:..., PAINT:SAVED, PAINT:NO:<why>      for the window (CenturionGearPaint.lua)
namespace GearPainting {
namespace {
constexpr size_t kUndo = 20;
constexpr size_t kKept = 60;                // paintings kept after their owners are gone
constexpr size_t kMaxText = GearPaint::kMaxPacked / 3 * 4 + 4;
constexpr size_t kPiece = 192;              // a chat line to the realm has room for 255
// The realm mutes who sends 100 addon messages without a pause of a second.
constexpr uint32_t kBurst = 50;
constexpr uint32_t kBetween = 40;           // ms
constexpr uint32_t kPause = 2300;           // ms
constexpr float kSeam = 0.75f;              // cells painted past a triangle's edge, or its seam would show

struct Known {
    GearPaint::Painting painting;
    std::shared_ptr<const GearPaint::Canvas> canvas;
};

struct Session {
    GearPaint::Painting painting;
    std::deque<GearPaint::Painting> undo;
    std::shared_ptr<const GearPaint::Canvas> canvas;
    bool changed = true;                    // the canvas is older than the painting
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
std::unordered_set<uint32_t> s_painted;                             // players whose armor has paint on it now
std::unique_ptr<Session> s_session;
std::deque<std::string> s_outbox;
uint32_t s_nextSend = 0;
uint32_t s_burst = 0;

// The last picture of the window's model: where the brush finds the body.
const CSimpleModel* s_frame = nullptr;
C44Matrix s_projection;
bool s_drawn = false;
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

void Paint(uint32_t player, const std::shared_ptr<const GearPaint::Canvas>& canvas) {
    CGPlayer_C* object = FindPlayer(player);
    if (object && object->m_characterComponent) {
        object->m_characterComponent->SetPaint(canvas);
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
    if (s_session->changed && !component->m_request && !component->m_dirtySections) {
        s_session->canvas = std::make_shared<const GearPaint::Canvas>(s_session->painting);
        s_session->changed = false;
    }
    Paint(Self(), s_session->canvas);
}

// ---------------------------------------------------------------- the brush

struct Point {
    C3Vector view;
    float x, y, w;                          // on the frame, -1 to 1, and how far away
    C2Vector cell;
};

struct Body {
    std::vector<Point> points;
    std::vector<uint32_t> corners;          // three for each triangle
};

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

C3Vector Cross(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

// The parts of the model that wear the body's own texture, as they were last drawn.
bool ReadBody(const CM2Model* model, Body& body) {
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
        if (texture >= data->m_textures.m_count || data->m_textures[texture].m_type != 1) {
            continue;
        }
        taken.insert(index);

        const uint32_t first = static_cast<uint32_t>(body.points.size());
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
            point.cell = C2Vector(vertex.m_texcoord[0].x * GearPaint::kSize, vertex.m_texcoord[0].y * GearPaint::kSize);
            body.points.push_back(point);
        }
        const uint16_t* indices = &skin->m_indices[section.m_indexStart];
        for (uint32_t k = 0; k + 2 < section.m_indexCount; k += 3) {
            for (uint32_t corner = 0; corner < 3; corner++) {
                body.corners.push_back(first + indices[k + corner] - section.m_vertexStart);
            }
        }
    }
    return !body.corners.empty();
}

// The nearest spot of the body under a point of the frame.
bool Find(const Body& body, float x, float y, C3Vector& at, C3Vector& normal, float& away) {
    bool found = false;
    for (size_t i = 0; i < body.corners.size(); i += 3) {
        const Point& a = body.points[body.corners[i]];
        const Point& b = body.points[body.corners[i + 1]];
        const Point& c = body.points[body.corners[i + 2]];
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
        if (!found || w < away) {
            found = true;
            away = w;
            at = (a.view * wa + b.view * wb + c.view * wc) * w;
            normal = Cross(b.view - a.view, c.view - a.view);
        }
    }
    return found;
}

// Paints what lies within `radius` of a spot of the body and faces the same way.
bool Dab(const Body& body, const C3Vector& at, const C3Vector& normal, float radius, uint8_t value) {
    std::array<uint8_t, GearPaint::kSize * GearPaint::kSize>& cells = s_session->painting.cells;
    bool changed = false;
    for (size_t i = 0; i < body.corners.size(); i += 3) {
        const Point* p[] = { &body.points[body.corners[i]], &body.points[body.corners[i + 1]], &body.points[body.corners[i + 2]] };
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
        const int32_t right = std::min(static_cast<int32_t>(ceilf(std::max({ a.x, b.x, c.x }) + kSeam)), GearPaint::kSize);
        const int32_t top = std::max(static_cast<int32_t>(floorf(std::min({ a.y, b.y, c.y }) - kSeam)), 0);
        const int32_t bottom = std::min(static_cast<int32_t>(ceilf(std::max({ a.y, b.y, c.y }) + kSeam)), GearPaint::kSize);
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
                uint8_t& cell = cells[y * GearPaint::kSize + x];
                if (Dot(off, off) <= radius * radius && cell != value) {
                    cell = value;
                    changed = true;
                }
            }
        }
    }
    return changed;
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
    s_session = std::make_unique<Session>();
    if (const Known* known = KnownFor(Self())) {
        s_session->painting = known->painting;
    }
    lua_pushboolean(L, 1);
    return 1;
}

// CenturionPaint_Close(): what was not saved is gone.
int32_t Script_Close(lua_State*) {
    s_session.reset();
    s_frame = nullptr;
    CSimpleModel::s_drawnCallback = nullptr;
    return 0;
}

// CenturionPaint_Bare(model): takes away what hides the body and cannot be painted. After every SetUnit.
int32_t Script_Bare(lua_State* L) {
    const CGCharacterModelBase* frame = Frame(L);
    CM2Model* model = frame ? frame->m_model : nullptr;
    if (!model || !(model->m_fFlags & 1)) {
        return 0;
    }
    for (int32_t link = 0; link < NUM_ATTACH_LINKS; link++) {
        if (link != ATTACH_HELM) {
            CCharacterComponent::RemoveLinkpt(model, static_cast<GEOCOMPONENTLINKS>(link));
        }
    }
    model->SetGeometryVisible(1502, 1599, 0);
    model->SetGeometryVisible(1501, 1501, 1);
    return 0;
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
    Body body;
    if (!s_session || !s_drawn || frame != s_frame || !ReadBody(frame->m_model, body)) {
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
        float away = 0.0f;
        if (Find(body, x1 + (x2 - x1) * part, y1 + (y2 - y1) * part, at, normal, away)) {
            touched = true;
            s_session->changed |= Dab(body, at, normal, size * away / scale, value);
#ifdef MADOS_DEV_CLIENT_AUTOMATION
            snprintf(s_lastStroke, sizeof(s_lastStroke), "size %.4f away %.3f b1 %.3f c3 %.3f d3 %.3f radius %.4f at %.3f %.3f %.3f, %zu triangles", size, away, s_projection.b1,
                s_projection.c3, s_projection.d3, size * away / scale, at.x, at.y, at.z, body.corners.size() / 3);
#endif
        }
    }
    lua_pushboolean(L, touched);
    return 1;
}

// CenturionPaint_Undo(): how many steps are left.
int32_t Script_Undo(lua_State* L) {
    if (s_session && !s_session->undo.empty()) {
        s_session->painting = std::move(s_session->undo.back());
        s_session->undo.pop_back();
        s_session->changed = true;
    }
    lua_pushnumber(L, s_session ? static_cast<lua_Number>(s_session->undo.size()) : 0);
    return 1;
}

int32_t Script_Clear(lua_State*) {
    if (s_session) {
        s_session->painting = GearPaint::Painting();
        s_session->changed = true;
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
        const std::vector<uint8_t> packed = GearPaint::Pack(s_session->painting);
        const Known* known = KnownFor(Self());
        if (packed.empty() || packed.size() > GearPaint::kMaxPacked) {
            why = "big";
        } else if (known && known->painting.cells == s_session->painting.cells && known->painting.colors == s_session->painting.colors) {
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
// paintings are known, the numbers of the last dab.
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
    return 4;
}
#endif

const struct {
    const char* name;
    int32_t (*function)(lua_State*);
} s_functions[] = {
    { "CenturionPaint_Open", &Script_Open },
    { "CenturionPaint_Close", &Script_Close },
    { "CenturionPaint_Bare", &Script_Bare },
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

    // A character that went out of sight and came back has a new body without paint, so this asks every frame;
    // where nothing changed it costs a comparison.
    const uint32_t self = Self();
    for (auto one = s_painted.begin(); one != s_painted.end();) {
        const bool wanted = (s_session && *one == self) || (KnownFor(*one) && (*one == self || s_showOthers->m_intValue));
        if (wanted) {
            ++one;
        } else {
            Paint(*one, nullptr);
            one = s_painted.erase(one);
        }
    }
    for (const auto& [player, key] : s_shown) {
        if ((player != self && s_showOthers->m_intValue) || (player == self && !s_session)) {
            if (const Known* known = KnownFor(player)) {
                Paint(player, known->canvas);
            }
        }
    }
    if (s_session) {
        Preview();
    }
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
