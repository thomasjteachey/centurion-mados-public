#include "WoW/Source/WorldClient/Sprays.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/Base/Handle.h"
#include "Engine/Source/Base/Status.h"
#include "Engine/Source/BLPFile/Types.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Gx/CGxBuf.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/CGxTexFlags.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Model2/M2Light.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/ShaderEffect/ShaderEffect.h"
#include "Engine/Source/ShaderEffect/ShadowCache.h"
#include "Engine/Source/Tempest/C2Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/Tempest/CAaBox.h"
#include "Engine/Source/Tempest/CAaSphere.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/Net/Types.h"
#include "WoW/Source/Object/GameObjectStats.h"
#include "WoW/Source/Object/ObjectClient/GameObject_C.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Camera.h"
#include "WoW/Source/Ui/CGWorldStateInfo.h"
#include "WoW/Source/Ui/ChatFrame.h"
#include "WoW/Source/Ui/Types.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/DayNight__DNInfo.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/Map.h"
#include "WoW/Source/WorldClient/MapLight.h"
#include "WoW/Source/WorldClient/MapObj.h"
#include "WoW/Source/WorldClient/MapObjDef.h"
#include "WoW/Source/WorldClient/MapObjGroup.h"
#include "WoW/Source/WorldClient/World.h"
#include "WoW/Source/WowSvcs/WowSvcsClient/ClientServices.h"

namespace Sprays {
namespace {
constexpr int32_t kWorldState = 45120;  // 0 = the realm has none; else 1 + 10 * seconds between two sprays
constexpr float kSize = 2.6f;           // yards across
constexpr float kReach = 10.0f;         // how far ahead of the player a spray goes
constexpr float kOver = 1.6f;           // and how far over the middle of the screen, where the player's own back is
constexpr float kWall = 0.7f;           // |normal z| under this is a wall
constexpr float kWallDepth = 0.5f;      // the paint reaches this far in front of and behind the point
constexpr float kFloorDepth = 1.2f;     // stairs, rocks, a slope
constexpr float kLift = 0.004f;         // off the surface
constexpr float kNearer = 0.9985f;      // drawn this much nearer to the eye: same place on the screen, in front of the wall
constexpr float kFadeFrom = 80.0f;      // distance at which a spray starts to go...
constexpr float kFadeTo = 100.0f;       // ...and is gone
constexpr float kMinCover = 0.35f;      // less wall than this under the picture: not a place to spray
constexpr uint32_t kFadeIn = 250;
constexpr uint32_t kFadeOut = 3000;
constexpr uint32_t kMaxSprays = 96;
constexpr uint32_t kMaxVertices = 6000;
constexpr uint32_t kGetTris = 0x20 | 0x100;     // the faces of buildings that are drawn, and the terrain
constexpr uint32_t kIntersect = 0x100111;       // what the camera and a spell stop at
constexpr uint32_t kSide = 256;                 // an icon's texture
constexpr float kIconFill = 0.80f;              // how much of it the icon fills: ICON_HALF in build_sprays_art.py
const uint32_t kBuildAt[] = { 0, 1500, 5000, 12000, 30000 };    // the world loads piece by piece

struct Vertex {
    double at[3];       // from the spray's point
    float normal[3];
    float color[4];     // b g r a
};

// A part of the mesh with the same light.
struct Piece {
    CMapObjDef* def = nullptr;      // the building, or none for the terrain
    C3Vector defAt;
    int32_t group = 0;
    uint32_t lighting = 1;          // CMapObjGroup::SetLighting
    bool interiorShadow = false;
    bool outsideFog = true;
    bool unified = false;
    uint32_t start = 0;
    uint32_t count = 0;
};

struct Mesh {
    std::vector<CGxVertexPNCT> vertices;
    std::vector<uint16_t> indices;
    std::vector<Piece> pieces;
    float cover = 0.0f;
};

struct Spray {
    uint32_t id = 0;
    bool mine = false;
    uint32_t picture = 0;
    C3Vector at;
    C3Vector normal;
    float turn = 0.0f;
    uint32_t start = 0;
    uint32_t end = 0;
    uint32_t came = 0;
    uint32_t builds = 0;
    Mesh mesh;
};

struct Picture {
    uint32_t number = 0;
    CTexture* texture = nullptr;
    std::vector<std::vector<C4Pixel>> levels;   // an icon's, made here
    uint32_t used = 0;
};

struct Frame {
    C3Vector up;
    C3Vector right;
    C3Vector normal;
};

std::vector<std::unique_ptr<Spray>> s_sprays;
std::vector<std::unique_ptr<Picture>> s_pictures;
std::vector<C4Pixel> s_mask;
std::vector<uint8_t> s_owned;
uint32_t s_ownedCount;
bool s_heard;           // the realm has answered on this map that it knows we have sprays
uint32_t s_nextHello;   // until then it is told again, from this time on: a message can be dropped
uint32_t s_nextSpray;   // not before, or the realm refuses
CVar* s_emblem;
CVar* s_showOthers;

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float Smooth(float from, float to, float value) {
    const float t = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

bool Later(uint32_t now, uint32_t time) {
    return static_cast<int32_t>(now - time) >= 0;
}

bool KnownPicture(uint32_t number) {
    return (number >= 1 && number <= EMBLEMS) || (number >= FIRST_ICON && number - FIRST_ICON < s_iconCount);
}

bool Owned(uint32_t number) {
    if (number >= 1 && number <= EMBLEMS) {
        return true;
    }
    const uint32_t bit = number - FIRST_ICON;
    return KnownPicture(number) && bit / 8 < s_owned.size() && (s_owned[bit / 8] >> (bit % 8)) & 1;
}

void PicturePath(uint32_t number, char* path, size_t size) {
    if (number >= FIRST_ICON) {
        snprintf(path, size, "Interface\\Icons\\%s.blp", s_icons[number - FIRST_ICON]);
    } else {
        snprintf(path, size, "Interface\\Centurion\\Sprays\\Emblem%02u.blp", number);
    }
}

// ---------------------------------------------------------------- the pictures

bool LoadPixels(const char* path, std::vector<C4Pixel>& out, uint32_t& width, uint32_t& height) {
    PIXEL_FORMAT format = PIXEL_ARGB8888;
    MipBits* images = TextureLoadImage(path, &width, &height, &format, nullptr, nullptr, nullptr, 0);
    if (!images) {
        return false;
    }
    const bool good = format == PIXEL_ARGB8888 && width && height && images->m_mip[0];
    if (good) {
        out.assign(images->m_mip[0], images->m_mip[0] + width * height);
    }
    TextureFreeMippedImg(images, format, width, height);
    return good;
}

// Where output pixel n reads the icon: the middle kIconFill of the picture is the icon without its border, and what
// lies outside takes the colour of the icon's edge.
struct Taps {
    uint32_t from[4];
    float weight[4];
};

std::vector<Taps> MakeTaps(uint32_t size) {
    std::vector<Taps> taps(kSide);
    const float border = size * 5.0f / 64.0f;
    for (uint32_t n = 0; n < kSide; n++) {
        const float across = std::clamp((((n + 0.5f) / kSide * 2.0f - 1.0f) / kIconFill + 1.0f) * 0.5f, 0.0f, 1.0f);
        const float at = border + across * (size - 2.0f * border) - 0.5f;
        const float whole = floorf(at);
        const float t = at - whole;
        taps[n].weight[0] = ((-0.5f * t + 1.0f) * t - 0.5f) * t;
        taps[n].weight[1] = (1.5f * t - 2.5f) * t * t + 1.0f;
        taps[n].weight[2] = ((-1.5f * t + 2.0f) * t + 0.5f) * t;
        taps[n].weight[3] = (0.5f * t - 0.5f) * t * t;
        for (int32_t k = 0; k < 4; k++) {
            taps[n].from[k] = static_cast<uint32_t>(std::clamp(static_cast<int32_t>(whole) + k - 1, 0, static_cast<int32_t>(size) - 1));
        }
    }
    return taps;
}

// An icon is a clean little square. Give it the rough edge, the grain and the overspray of the drawn emblems.
bool ComposeIcon(const char* path, std::vector<std::vector<C4Pixel>>& levels) {
    uint32_t width = 0;
    uint32_t height = 0;
    if (s_mask.empty() && (!LoadPixels("Interface\\Centurion\\Sprays\\Mask.blp", s_mask, width, height) || width != kSide || height != kSide)) {
        s_mask.clear();
        return false;
    }
    std::vector<C4Pixel> icon;
    if (!LoadPixels(path, icon, width, height)) {
        return false;
    }

    const std::vector<Taps> across = MakeTaps(width);
    const std::vector<Taps> down = MakeTaps(height);
    std::vector<float> rows(static_cast<size_t>(height) * kSide * 3);
    for (uint32_t y = 0; y < height; y++) {
        for (uint32_t x = 0; x < kSide; x++) {
            float* out = &rows[(static_cast<size_t>(y) * kSide + x) * 3];
            for (int32_t k = 0; k < 4; k++) {
                const C4Pixel& from = icon[static_cast<size_t>(y) * width + across[x].from[k]];
                out[0] += from.m_b * across[x].weight[k];
                out[1] += from.m_g * across[x].weight[k];
                out[2] += from.m_r * across[x].weight[k];
            }
        }
    }

    const float ink[3] = { 18.0f, 15.0f, 18.0f };
    levels.clear();
    levels.emplace_back(kSide * kSide);
    for (uint32_t y = 0; y < kSide; y++) {
        for (uint32_t x = 0; x < kSide; x++) {
            const C4Pixel& mask = s_mask[y * kSide + x];
            uint8_t color[3];
            for (int32_t c = 0; c < 3; c++) {
                float value = 0.0f;
                for (int32_t k = 0; k < 4; k++) {
                    value += rows[(static_cast<size_t>(down[y].from[k]) * kSide + x) * 3 + c] * down[y].weight[k];
                }
                value *= mask.m_r / 127.5f;
                value += (ink[c] - value) * (mask.m_g / 255.0f);
                color[c] = static_cast<uint8_t>(std::clamp(value + 0.5f, 0.0f, 255.0f));
            }
            levels[0][y * kSide + x] = { color[0], color[1], color[2], mask.m_a };
        }
    }

    for (uint32_t side = kSide / 2; side; side /= 2) {
        const std::vector<C4Pixel>& big = levels.back();
        std::vector<C4Pixel> small(side * side);
        for (uint32_t y = 0; y < side; y++) {
            for (uint32_t x = 0; x < side; x++) {
                uint32_t b = 0;
                uint32_t g = 0;
                uint32_t r = 0;
                uint32_t a = 0;
                for (uint32_t k = 0; k < 4; k++) {
                    const C4Pixel& from = big[(y * 2 + k / 2) * side * 2 + x * 2 + k % 2];
                    const uint32_t weight = from.m_a + 1;   // colours by how much paint there is, or the edge goes grey
                    b += from.m_b * weight;
                    g += from.m_g * weight;
                    r += from.m_r * weight;
                    a += weight;
                }
                small[y * side + x] = { static_cast<uint8_t>(b / a), static_cast<uint8_t>(g / a), static_cast<uint8_t>(r / a), static_cast<uint8_t>((a - 2) / 4) };
            }
        }
        levels.push_back(std::move(small));
    }
    return true;
}

void IconTexels(EGxTexCommand command, uint32_t, uint32_t, uint32_t, uint32_t level, void* userArg, uint32_t& stride, const void*& texels) {
    if (command == GxTex_Latch) {
        const auto& levels = static_cast<Picture*>(userArg)->levels;
        level = std::min<uint32_t>(level, static_cast<uint32_t>(levels.size()) - 1);
        stride = (kSide >> level) * sizeof(C4Pixel);
        texels = levels[level].data();
    }
}

void FreePicture(Picture& picture) {
    if (picture.texture) {
        HandleClose(reinterpret_cast<HOBJECT>(picture.texture));
        picture.texture = nullptr;
    }
}

CGxTex* PictureTexture(uint32_t number, uint32_t now) {
    Picture* picture = nullptr;
    for (const auto& one : s_pictures) {
        if (one->number == number) {
            picture = one.get();
        }
    }
    if (!picture) {
        s_pictures.push_back(std::make_unique<Picture>());
        picture = s_pictures.back().get();
        picture->number = number;
        char path[300];
        PicturePath(number, path, sizeof(path));
        if (number < FIRST_ICON) {
            CStatus status;
            picture->texture = TextureCreate(path, CGxTexFlags(), &status, 0);
        } else if (ComposeIcon(path, picture->levels)) {
            picture->texture = TextureCreate(kSide, kSide, GxTex_Argb8888, GxTex_Argb8888, CGxTexFlags(GxTex_LinearMipLinear), picture, IconTexels, "Spray", 0);
        }
    }
    picture->used = now;
    return picture->texture ? TextureGetGxTex(picture->texture, 0, nullptr) : nullptr;
}

void FreeUnusedPictures(uint32_t now) {
    for (size_t i = s_pictures.size(); i--;) {
        if (now - s_pictures[i]->used > 60000) {
            FreePicture(*s_pictures[i]);
            s_pictures.erase(s_pictures.begin() + i);
        }
    }
}

// ---------------------------------------------------------------- the surface

// Everything the two of us must agree on with the other clients: up is the world's up laid on a wall, or its +x on a
// floor or ceiling, turned counterclockwise as somebody sees it who looks at the picture.
Frame MakeFrame(const C3Vector& normal, float turn) {
    Frame frame;
    frame.normal = normal;
    const C3Vector base = fabsf(normal.z) < kWall ? C3Vector(0.0f, 0.0f, 1.0f) : C3Vector(1.0f, 0.0f, 0.0f);
    C3Vector up = base - normal * Dot(base, normal);
    up.Normalize();
    frame.up = up * cosf(turn) + C3Vector::Cross(normal, up) * sinf(turn);
    frame.right = C3Vector::Cross(frame.up, normal);
    return frame;
}

bool LoadTris(const C3Vector& at, float reach) {
    static World::TriData triData;
    World::TriData::statusFlags = 0;
    World::TriData::nBatches = 0;
    World::TriData::faceIndexCursor = 0;
    World::TriData::indexCursor = 0;
    World::TriData::matrixPoolCount = 0;
    const C3Vector half(reach, reach, reach);
    return World::GetTris(CAaBox(at - half, at + half), &triData, kGetTris) && World::TriData::nBatches;
}

// The three corners of a face, from the spray's point. False: the batch has no such thing.
bool FaceCorners(const World::TriData::Batch& batch, uint32_t face, const C3Vector& at, Vertex (&out)[3]) {
    const C44Matrix* m = batch.m_matrix;
    if (!batch.m_vertexList || !batch.m_indices || face * 3 + 2 >= batch.m_indexCount) {
        return false;
    }
    for (uint32_t k = 0; k < 3; k++) {
        const uint16_t index = batch.m_indices[face * 3 + k];
        C3Vector v = batch.m_vertexList[index];
        if (batch.m_heightList) {
            v.z = batch.m_heightList[index];
        }
        if (m) {
            out[k].at[0] = double(v.x) * m->a0 + double(v.y) * m->b0 + double(v.z) * m->c0 + (double(m->d0) - at.x);
            out[k].at[1] = double(v.x) * m->a1 + double(v.y) * m->b1 + double(v.z) * m->c1 + (double(m->d1) - at.y);
            out[k].at[2] = double(v.x) * m->a2 + double(v.y) * m->b2 + double(v.z) * m->c2 + (double(m->d2) - at.z);
        } else {
            out[k].at[0] = double(v.x) - at.x;
            out[k].at[1] = double(v.y) - at.y;
            out[k].at[2] = double(v.z) - at.z;
        }
    }
    return true;
}

// Outwards, as long as twice the face's area.
C3Vector FaceNormal(const Vertex* v) {
    const double a[3] = { v[1].at[0] - v[0].at[0], v[1].at[1] - v[0].at[1], v[1].at[2] - v[0].at[2] };
    const double b[3] = { v[2].at[0] - v[0].at[0], v[2].at[1] - v[0].at[1], v[2].at[2] - v[0].at[2] };
    return C3Vector(static_cast<float>(a[1] * b[2] - a[2] * b[1]), static_cast<float>(a[2] * b[0] - a[0] * b[2]), static_cast<float>(a[0] * b[1] - a[1] * b[0]));
}

// The face the point lies on, seen along dir.
bool SurfaceNormal(const C3Vector& at, const C3Vector& dir, C3Vector& normal) {
    if (!LoadTris(at, 0.15f)) {
        return false;
    }
    float best = 0.08f;
    bool found = false;
    for (uint32_t i = 0; i < World::TriData::nBatches; i++) {
        const World::TriData::Batch& batch = World::TriData::batches[i];
        for (uint32_t face = 0; face < batch.m_indexCount / 3u; face++) {
            Vertex v[3];
            if (!FaceCorners(batch, face, at, v)) {
                continue;
            }
            C3Vector n = FaceNormal(v);
            const float length = sqrtf(Dot(n, n));
            if (length < 1e-6f) {
                continue;
            }
            n *= 1.0f / length;
            const float away = fabsf(static_cast<float>(v[0].at[0] * n.x + v[0].at[1] * n.y + v[0].at[2] * n.z));
            if (away >= best || Dot(n, dir) > -0.02f) {
                continue;
            }
            bool inside = true;
            for (int32_t k = 0; k < 3 && inside; k++) {
                const C3Vector a(static_cast<float>(v[k].at[0]), static_cast<float>(v[k].at[1]), static_cast<float>(v[k].at[2]));
                const Vertex& next = v[(k + 1) % 3];
                const C3Vector edge(static_cast<float>(next.at[0] - v[k].at[0]), static_cast<float>(next.at[1] - v[k].at[1]), static_cast<float>(next.at[2] - v[k].at[2]));
                const float size = sqrtf(Dot(edge, edge));
                inside = Dot(C3Vector::Cross(edge, -a), n) > -0.05f * size;
            }
            if (inside) {
                best = away;
                normal = n;
                found = true;
            }
        }
    }
    return found;
}

// Cuts a polygon at one side of the spray's box (Sutherland and Hodgman): keeps what has dot(axis, p) <= limit.
void Cut(std::vector<Vertex>& polygon, std::vector<Vertex>& scratch, const C3Vector& axis, float limit) {
    scratch.clear();
    for (size_t i = 0; i < polygon.size(); i++) {
        const Vertex& a = polygon[i];
        const Vertex& b = polygon[(i + 1) % polygon.size()];
        const double da = a.at[0] * axis.x + a.at[1] * axis.y + a.at[2] * axis.z - limit;
        const double db = b.at[0] * axis.x + b.at[1] * axis.y + b.at[2] * axis.z - limit;
        if (da <= 0.0) {
            scratch.push_back(a);
        }
        if ((da < 0.0 && db > 0.0) || (da > 0.0 && db < 0.0)) {
            const double t = da / (da - db);
            Vertex cut;
            for (int32_t k = 0; k < 3; k++) {
                cut.at[k] = a.at[k] + (b.at[k] - a.at[k]) * t;
                cut.normal[k] = a.normal[k] + (b.normal[k] - a.normal[k]) * static_cast<float>(t);
            }
            for (int32_t k = 0; k < 4; k++) {
                cut.color[k] = a.color[k] + (b.color[k] - a.color[k]) * static_cast<float>(t);
            }
            scratch.push_back(cut);
        }
    }
    polygon.swap(scratch);
}

void CutToBox(std::vector<Vertex>& polygon, std::vector<Vertex>& scratch, const Frame& frame, float depth) {
    const float half = kSize * 0.5f;
    const std::pair<C3Vector, float> sides[] = {
        { frame.right, half }, { -frame.right, half }, { frame.up, half }, { -frame.up, half }, { frame.normal, depth }, { -frame.normal, depth },
    };
    for (const auto& side : sides) {
        if (polygon.size() < 3) {
            return;
        }
        Cut(polygon, scratch, side.first, side.second);
    }
}

C3Vector PolygonNormal(const std::vector<Vertex>& polygon) {
    C3Vector sum;
    for (size_t i = 2; i < polygon.size(); i++) {
        const Vertex face[3] = { polygon[0], polygon[i - 1], polygon[i] };
        sum += FaceNormal(face);
    }
    return sum;
}

// Which light the game gives this face of a building: the same choices as CMapObj's UnifiedRender, ExteriorRender and
// InteriorRender make for the batch the face is in.
void FaceLight(CMapObjGroup* group, uint32_t face, const Vertex (&v)[3], Piece& piece) {
    CMapObj* owner = group->m_parent;
    piece.unified = (owner->m_header->m_flags & 0x2) != 0;
    int32_t number = -1;
    uint32_t material = 0;
    for (int32_t i = 0; i < group->m_batchListCount; i++) {
        const SMOBatch& batch = group->m_batchList[i];
        if (face * 3 >= batch.m_indexStart && face * 3 < batch.m_indexStart + static_cast<uint32_t>(batch.m_indexCount)) {
            number = i;
            material = owner->m_materialList[batch.m_texture].m_flags;
            break;
        }
    }
    const uint32_t sunlit = (material & 0x20) ? 2 : 1;
    const bool between = number >= 0 && number < group->m_transparencyBatchesCount;     // blends from outside to inside
    const bool outer = between && v[0].color[3] + v[1].color[3] + v[2].color[3] > 3 * 127.0f;
    piece.outsideFog = false;

    if (!group->m_colorVertexList && !piece.unified) {
        piece.lighting = 1;
        piece.interiorShadow = false;
    } else if (piece.unified) {
        if (group->m_flags & 0x48) {
            piece.lighting = 1;
            piece.interiorShadow = false;
            piece.outsideFog = true;
        } else if (outer) {
            piece.lighting = sunlit;
            piece.interiorShadow = false;
            piece.outsideFog = true;
        } else {
            piece.lighting = between || !(material & 0x20) ? 3 : 2;
            piece.interiorShadow = true;
        }
    } else if (outer) {
        piece.lighting = sunlit;
        piece.interiorShadow = false;
        piece.outsideFog = true;
    } else if (between || number < group->m_transparencyBatchesCount + group->m_intBatchCount) {
        piece.lighting = 0;
        piece.interiorShadow = true;
    } else {
        piece.lighting = sunlit;
        piece.interiorShadow = true;
    }
}

CMapObjGroup* FindGroup(CMapObjDef* def, const C3Vector* vertexList, int32_t& number) {
    CMapObj* owner = def->m_owner;
    for (int32_t i = 0; owner && i < owner->m_groupInfoCount; i++) {
        if (owner->IsGroupLoaded(i) && owner->m_mapObjGroupArray[i]->m_vertexList == vertexList) {
            number = i;
            return owner->m_mapObjGroupArray[i];
        }
    }
    return nullptr;
}

// A ship or an elevator would carry the paint away from the place everybody else has it.
bool Moves(CMapObjDef* def) {
    if (!def->m_objectGuid.m_guid) {
        return false;
    }
    const auto* object = static_cast<CGGameObject_C*>(ClntObjMgrObjectPtr(def->m_objectGuid, TYPEMASK_GAMEOBJECT, __FILE__, __LINE__));
    return !object || !object->m_stats || object->m_stats->m_typeID == 11 || object->m_stats->m_typeID == 15;
}

bool SameLight(const Piece& a, const Piece& b) {
    return a.def == b.def && a.group == b.group && a.lighting == b.lighting && a.interiorShadow == b.interiorShadow && a.outsideFog == b.outsideFog && a.unified == b.unified;
}

// Cuts the picture's square out of the triangles of the world. With mesh null it only measures: the share of the
// square that has something behind it, and the mean normal of that.
float CutOut(const C3Vector& at, const Frame& frame, Mesh* mesh, C3Vector* mean) {
    const float depth = fabsf(frame.normal.z) < kWall ? kWallDepth : kFloorDepth;
    const float reach = kSize * 0.5f * 1.4143f + 0.05f;
    if (!LoadTris(at, sqrtf(reach * reach + depth * depth))) {
        return 0.0f;
    }

    struct Part {
        Piece piece;
        std::vector<uint16_t> indices;
    };
    std::vector<Part> parts;
    std::vector<Vertex> polygon;
    std::vector<Vertex> scratch;
    C3Vector sum;
    float area = 0.0f;

    for (uint32_t i = 0; i < World::TriData::nBatches; i++) {
        const World::TriData::Batch& batch = World::TriData::batches[i];
        CMapObjDef* def = batch.m_heightList ? nullptr : batch.m_def;
        CMapObjGroup* group = nullptr;
        int32_t groupNumber = 0;
        if (def) {
            if (Moves(def)) {
                continue;
            }
            group = FindGroup(def, batch.m_vertexList, groupNumber);
            if (!group || !group->m_parent || !group->m_batchList) {
                continue;
            }
        }

        for (uint32_t face = 0; face < batch.m_indexCount / 3u; face++) {
            Vertex v[3];
            if (!FaceCorners(batch, face, at, v)) {
                break;
            }
            C3Vector n = FaceNormal(v);
            const float length = sqrtf(Dot(n, n));
            if (length < 1e-7f) {
                continue;
            }
            n *= 1.0f / length;
            if (Dot(n, frame.normal) < 0.25f) {
                continue;
            }

            for (uint32_t k = 0; k < 3; k++) {
                const uint16_t index = batch.m_indices[face * 3 + k];
                C3Vector normal = n;
                if (batch.m_normalList) {
                    normal = batch.m_normalList[index];
                    if (batch.m_matrix) {
                        normal = TransformDirection(normal, *batch.m_matrix);
                    }
                }
                v[k].normal[0] = normal.x;
                v[k].normal[1] = normal.y;
                v[k].normal[2] = normal.z;
                v[k].color[0] = v[k].color[1] = v[k].color[2] = 127.0f;
                v[k].color[3] = 255.0f;
                if (group && group->m_colorVertexList) {
                    const CImVector& color = group->m_colorVertexList[index];
                    v[k].color[0] = color.b;
                    v[k].color[1] = color.g;
                    v[k].color[2] = color.r;
                    v[k].color[3] = color.a;
                } else if (group && (group->m_parent->m_header->m_flags & 0x2)) {
                    v[k].color[0] = v[k].color[1] = v[k].color[2] = 0.0f;
                }
            }

            polygon.assign(v, v + 3);
            CutToBox(polygon, scratch, frame, depth);
            if (polygon.size() < 3) {
                continue;
            }
            const C3Vector whole = PolygonNormal(polygon);
            area += Dot(whole, frame.normal) * 0.5f;
            sum += whole;

            if (!mesh || mesh->vertices.size() + polygon.size() > kMaxVertices) {
                continue;
            }

            Piece piece;
            piece.def = def;
            piece.group = groupNumber;
            if (def) {
                piece.defAt = def->m_position;
                FaceLight(group, batch.m_faceIndices ? batch.m_faceIndices[face] : 0, v, piece);
            }
            Part* part = nullptr;
            for (Part& one : parts) {
                if (SameLight(one.piece, piece)) {
                    part = &one;
                }
            }
            if (!part) {
                parts.push_back({ piece, {} });
                part = &parts.back();
            }

            const uint16_t first = static_cast<uint16_t>(mesh->vertices.size());
            const bool rgba = g_theGxDevicePtr->Caps().m_colorFormat == GxCF_rgba;
            for (const Vertex& from : polygon) {
                CGxVertexPNCT to;
                to.m_position = C3Vector(static_cast<float>(from.at[0]) + n.x * kLift, static_cast<float>(from.at[1]) + n.y * kLift, static_cast<float>(from.at[2]) + n.z * kLift);
                to.m_normal = C3Vector(from.normal[0], from.normal[1], from.normal[2]);
                to.m_normal.NormalizeSafe();
                to.m_color.b = static_cast<uint8_t>(std::clamp(from.color[rgba ? 2 : 0], 0.0f, 255.0f));
                to.m_color.g = static_cast<uint8_t>(std::clamp(from.color[1], 0.0f, 255.0f));
                to.m_color.r = static_cast<uint8_t>(std::clamp(from.color[rgba ? 0 : 2], 0.0f, 255.0f));
                to.m_color.a = 255;
                const C3Vector p(static_cast<float>(from.at[0]), static_cast<float>(from.at[1]), static_cast<float>(from.at[2]));
                to.m_texture.x = 0.5f + Dot(p, frame.right) / kSize;
                to.m_texture.y = 0.5f - Dot(p, frame.up) / kSize;
                mesh->vertices.push_back(to);
            }
            for (uint16_t k = 2; k < polygon.size(); k++) {
                part->indices.push_back(first);
                part->indices.push_back(first + k - 1);
                part->indices.push_back(first + k);
            }
        }
    }

    const float cover = std::min(area / (kSize * kSize), 1.0f);
    if (mean) {
        *mean = sum;
    }
    if (mesh) {
        mesh->cover = cover;
        for (Part& part : parts) {
            part.piece.start = static_cast<uint32_t>(mesh->indices.size());
            part.piece.count = static_cast<uint32_t>(part.indices.size());
            mesh->indices.insert(mesh->indices.end(), part.indices.begin(), part.indices.end());
            mesh->pieces.push_back(part.piece);
        }
    }
    return cover;
}

// ---------------------------------------------------------------- the sprays of the others and our own

// One a frame. The world around a spray may still be loading when it is told, so it is cut a few times.
void BuildNext(const C3Vector& eye, uint32_t now) {
    for (const auto& spray : s_sprays) {
        const C3Vector away = spray->at - eye;
        const bool due = spray->builds < sizeof(kBuildAt) / sizeof(kBuildAt[0]) && now - spray->came >= kBuildAt[spray->builds];
        if (!due || Dot(away, away) > (kFadeTo + 10.0f) * (kFadeTo + 10.0f)) {
            continue;
        }
        spray->builds++;
        Mesh mesh;
        CutOut(spray->at, MakeFrame(spray->normal, spray->turn), &mesh, nullptr);
        if (!mesh.indices.empty() && mesh.cover + 0.01f >= spray->mesh.cover) {
            spray->mesh = std::move(mesh);
        }
        return;
    }
}

// The building is still the one the piece was cut from.
CMapObjDefGroup* PieceGroup(const Piece& piece) {
    for (CMapObjDef* def = CMap::mapObjDefHash.m_fulllist.Head(); def; def = CMap::mapObjDefHash.Next(def)) {
        if (def != piece.def) {
            continue;
        }
        if (!(def->m_position == piece.defAt) || !def->m_owner || piece.group >= def->m_owner->m_groupInfoCount || !def->m_owner->IsGroupLoaded(piece.group)) {
            return nullptr;
        }
        for (uint32_t i = 0; i < def->m_defGroups.m_count; i++) {
            CMapObjDefGroup* group = def->m_defGroups[i];
            if (group && group->m_groupNum == static_cast<uint32_t>(piece.group)) {
                return group;
            }
        }
        return nullptr;
    }
    return nullptr;
}

void DrawPiece(const Piece& piece, const C3Vector& at, uint32_t vertices) {
    CMapObjDefGroup* defGroup = nullptr;
    CAaSphere sphere;
    sphere.c = at;
    sphere.r = kSize;
    if (piece.def) {
        defGroup = PieceGroup(piece);
        if (!defGroup) {
            return;
        }
        sphere = defGroup->m_sphere;
    }

    CM2Lighting lighting(sphere);
    World::s_m2Scene->SelectLights(&lighting);
    if (defGroup) {
        defGroup->SelectLights(&lighting);
    } else {
        lighting.AddLight(&CMap::s_mapLight->m_light);
    }
    CWorldScene::SetupLighting(&lighting, &CWorldScene::s_activeWorldView);
    CShaderEffect::SetGlobalLighting(&CMap::s_mapLight->m_light);
    CShaderEffect::UpdateProjMatrix();

    CImVector none;
    *reinterpret_cast<uint32_t*>(&none) = 1;    // it leaves out a colour it was given last: make it set the constants
    CMapObj::SetEmissiveColor(none);
    *reinterpret_cast<uint32_t*>(&none) = 0;
    CMapObj::SetEmissiveColor(none);

    CShaderEffect* effect = (piece.unified ? CMapObj::s_unifiedShaders : CMapObj::s_classicShaders)[0];
    effect->SetCurrent();
    CMapObj::s_lightingMode = -1;
    CMapObjGroup::SetLighting(piece.def ? piece.def->m_owner->m_mapObjGroupArray[piece.group] : nullptr, piece.lighting);

    CShadowCache::SetShadowMapGenericInterior(piece.interiorShadow);
    CShaderEffect::s_shadowValue = piece.interiorShadow ? CShadowCache::GetShadowValue() != 0 : CShadowCache::GetShadowValue();

    const DayNight::DNInfo* info = DayNight::GetInfo();
    const bool inside = defGroup && !piece.outsideFog && (defGroup->m_flags & 0x8000);
    const DNFogInfo& fog = inside ? info->m_fogInterior : info->m_fog;
    CShaderEffect::SetFogParams(fog.m_start, fog.m_end, fog.m_density, fog.m_color);
    CShaderEffect::SetFogEnabled(1);

    CShaderEffect::SetAlphaRefDefault();
    CMapObj::SelectWorldShaders();

    CGxBatch batch;
    batch.m_primType = GxPrim_Triangles;
    batch.m_start = piece.start;
    batch.m_count = piece.count;
    batch.m_minIndex = 0;
    batch.m_maxIndex = static_cast<uint16_t>(vertices - 1);
    g_theGxDevicePtr->Draw(&batch, 1);
}

void DrawSpray(const Spray& spray, CGxTex* texture, float alpha) {
    const Mesh& mesh = spray.mesh;
    const uint32_t vertices = static_cast<uint32_t>(mesh.vertices.size());
    const uint32_t indices = static_cast<uint32_t>(mesh.indices.size());

    CGxBuf* vertexBuf = g_theGxDevicePtr->BufStream(GxPoolTarget_Vertex, sizeof(CGxVertexPNCT), vertices);
    auto* vertex = reinterpret_cast<CGxVertexPNCT*>(g_theGxDevicePtr->BufLock(vertexBuf));
    CGxBuf* indexBuf = g_theGxDevicePtr->BufStream(GxPoolTarget_Index, sizeof(uint16_t), indices);
    auto* index = reinterpret_cast<uint16_t*>(g_theGxDevicePtr->BufLock(indexBuf));
    if (vertex && index) {
        memcpy(vertex, mesh.vertices.data(), vertices * sizeof(CGxVertexPNCT));
        for (uint32_t i = 0; i < vertices; i++) {
            vertex[i].m_color.a = static_cast<uint8_t>(alpha * 255.0f + 0.5f);
        }
        memcpy(index, mesh.indices.data(), indices * sizeof(uint16_t));
    }
    g_theGxDevicePtr->BufUnlock(vertexBuf, 0);
    vertexBuf->m_hasData = 1;
    g_theGxDevicePtr->BufUnlock(indexBuf, 0);
    indexBuf->m_hasData = 1;
    if (!vertex || !index) {
        return;
    }

    C44Matrix world;
    world.a0 = world.b1 = world.c2 = kNearer;
    world.d0 = (spray.at.x - CWorldScene::s_activeWorldView.x) * kNearer;
    world.d1 = (spray.at.y - CWorldScene::s_activeWorldView.y) * kNearer;
    world.d2 = (spray.at.z - CWorldScene::s_activeWorldView.z) * kNearer;
    CWorldScene::SetWorldProjection(world);

    GxPrimVertexPtr(vertexBuf, GxVBF_PNCT);
    g_theGxDevicePtr->PrimIndexPtr(indexBuf);
    GxTexSetWrap(texture, GxTex_Clamp, GxTex_Clamp);
    g_theGxDevicePtr->RsSet(GxRs_Texture0, texture);
    g_theGxDevicePtr->RsSet(GxRs_Texture1, static_cast<CGxTex*>(nullptr));
    for (const Piece& piece : mesh.pieces) {
        DrawPiece(piece, spray.at, vertices);
    }
}

void Clear() {
    s_sprays.clear();
    for (const auto& picture : s_pictures) {
        FreePicture(*picture);
    }
    s_pictures.clear();
}

// ---------------------------------------------------------------- talking to the realm

// 0: this realm has no sprays. Else the seconds between two, plus one.
int32_t Switch() {
    const int32_t state = GetWorldState(kWorldState);
    return state > 0 && state % 10 == 1 ? state / 10 + 1 : 0;
}

void Send(const char* text) {
    const char* name = ClientServices::GetCharacterName();
    if (!name || !*name) {
        return;
    }
    char message[250];
    snprintf(message, sizeof(message), "CCGAMEREQ\tSPRAY:%s", text);
    CDataStore msg;
    msg.Put(static_cast<uint32_t>(CMSG_MESSAGECHAT));
    msg.Put(static_cast<uint32_t>(CHAT_MSG_WHISPER));
    msg.Put(static_cast<uint32_t>(0xFFFFFFFF));
    msg.PutString(name);
    msg.PutString(message);
    msg.Finalize();
    ClientServices::Send2(&msg);
}

// True: it is our own, and the Lua side may answer to it.
bool Add(const char* text) {
    unsigned id = 0;
    unsigned mine = 0;
    unsigned picture = 0;
    unsigned age = 0;
    unsigned left = 0;
    C3Vector at;
    C3Vector normal;
    float turn = 0.0f;
    if (sscanf(text, "%u:%u:%u:%f:%f:%f:%f:%f:%f:%f:%u:%u", &id, &mine, &picture, &at.x, &at.y, &at.z, &normal.x, &normal.y, &normal.z, &turn, &age, &left) != 12) {
        return false;
    }
    const float length = sqrtf(Dot(normal, normal));
    if (!KnownPicture(picture) || !(length > 0.5f && length < 2.0f)) {
        return false;
    }
    const uint32_t now = FrameTime::s_curTimeMs;
    s_sprays.erase(std::remove_if(s_sprays.begin(), s_sprays.end(), [&](const auto& one) { return one->id == id; }), s_sprays.end());
    if (s_sprays.size() >= kMaxSprays) {
        s_sprays.erase(s_sprays.begin());
    }
    auto spray = std::make_unique<Spray>();
    spray->id = id;
    spray->mine = mine != 0;
    spray->picture = picture;
    spray->at = at;
    spray->normal = normal * (1.0f / length);
    spray->turn = turn;
    spray->start = now - age;
    spray->end = now + left;
    spray->came = now;
    s_sprays.push_back(std::move(spray));
    if (mine) {
        s_nextSpray = now - age + static_cast<uint32_t>(std::max(Switch() - 1, 0)) * 1000;
    }
    return mine != 0;
}

void Delete(const char* text) {
    unsigned id = 0;
    if (sscanf(text, "%u", &id) != 1) {
        return;
    }
    const uint32_t soon = FrameTime::s_curTimeMs + 300;
    for (const auto& spray : s_sprays) {
        if (spray->id == id && Later(spray->end, soon)) {
            spray->end = soon;
        }
    }
}

void OwnIcons(const char* text) {
    unsigned number = 0;
    int read = 0;
    if (sscanf(text, "%u:%n", &number, &read) != 1 || !read) {
        return;
    }
    const char* hex = text + read;
    if (!number) {
        s_owned.assign((s_iconCount + 7) / 8, 0);
        s_ownedCount = 0;
        sscanf(hex, "%u", &s_ownedCount);
        return;
    }
    for (uint32_t bit = number - FIRST_ICON; number >= FIRST_ICON && hex[0] && hex[1]; hex += 2, bit += 8) {
        unsigned value = 0;
        if (sscanf(hex, "%2x", &value) != 1) {
            return;
        }
        for (uint32_t k = 0; k < 8; k++) {
            if (((value >> k) & 1) && bit + k < s_iconCount && (bit + k) / 8 < s_owned.size()) {
                s_owned[(bit + k) / 8] |= 1 << ((bit + k) % 8);
            }
        }
    }
}

void GotIcon(const char* text) {
    unsigned number = 0;
    unsigned count = 0;
    if (sscanf(text, "%u:%u", &number, &count) == 2 && number >= FIRST_ICON && number - FIRST_ICON < s_iconCount) {
        s_owned.resize((s_iconCount + 7) / 8);
        s_owned[(number - FIRST_ICON) / 8] |= 1 << ((number - FIRST_ICON) % 8);
        s_ownedCount = count;
    }
}

// ---------------------------------------------------------------- finding the place

struct Spot {
    C3Vector at;
    C3Vector normal;
    float turn = 0.0f;
};

bool Look(const C3Vector& from, const C3Vector& to, const C3Vector& ahead, Spot& spot) {
    float t = 1.0f;
    if (!World::Intersect(from, to, &spot.at, &t, kIntersect, nullptr)) {
        return false;
    }
    C3Vector dir = to - from;
    dir.Normalize();
    C3Vector normal;
    if (!SurfaceNormal(spot.at, dir, normal)) {     // a crate, a tree, a door: nothing the paint would stay on
        return false;
    }
    C3Vector mean;
    CutOut(spot.at, MakeFrame(normal, 0.0f), nullptr, &mean);
    if (Dot(mean, mean) > 1e-6f) {
        mean.Normalize();
        if (Dot(mean, normal) > 0.5f) {
            normal = mean;      // uneven ground: along the slope as a whole, not along the one face in the middle
        }
    }
    spot.normal = normal;
    spot.turn = 0.0f;
    if (fabsf(normal.z) >= kWall) {     // upright for the one who sprays
        const Frame base = MakeFrame(normal, 0.0f);
        const C3Vector up = normal.z > 0.0f ? ahead : -ahead;
        spot.turn = atan2f(Dot(up, C3Vector::Cross(normal, base.up)), Dot(up, base.up));
    }
    return CutOut(spot.at, MakeFrame(normal, spot.turn), nullptr, nullptr) >= kMinCover;
}

// The realm asks the same: seen from the player's head, up to just in front of the surface.
bool InView(const C3Vector& head, const Spot& spot) {
    C3Vector hit;
    float t = 1.0f;
    return !World::Intersect(head, spot.at + spot.normal * 0.3f, &hit, &t, kIntersect, nullptr);
}

bool FindSpot(CGPlayer_C* player, Spot& spot) {
    CGCamera* camera = CGWorldFrame::GetActiveCamera();
    if (!camera) {
        return false;
    }
    C3Vector head = player->GetPosition();
    head.z += 1.9f;
    const C3Vector ahead = camera->Forward();
    C3Vector flat(ahead.x, ahead.y, 0.0f);
    if (Dot(flat, flat) < 0.01f) {
        flat = C3Vector(cosf(player->GetFacing()), sinf(player->GetFacing()), 0.0f);
    }
    flat.Normalize();

    // What the player looks at, from beside their head on: the camera behind them may have a pillar in the way. With
    // the camera behind them the middle of the screen is their own back, so aim over it, or they would never see their
    // own spray; under a low ceiling, where that is no use, straight ahead.
    const float back = std::max(Dot(head - camera->m_position, ahead), 0.0f);
    const C3Vector beside = camera->m_position + ahead * back;
    const C3Vector froms[] = { beside + camera->Up() * (kOver * std::min(back / 4.0f, 1.0f)), beside, head };
    C3Vector hit;
    float t = 1.0f;
    for (const C3Vector& from : froms) {
        t = 1.0f;
        if (World::Intersect(head, from, &hit, &t, kIntersect, nullptr)) {
            continue;
        }
        if (Look(from, from + ahead * kReach, flat, spot) && InView(head, spot)) {
            return true;
        }
    }

    // Open country, a crate, the sky: the ground in front of them, first where their own back does not hide it.
    for (const float step : { 8.0f, 5.0f, 3.0f, 1.5f, 0.0f }) {
        const C3Vector over = head + flat * step;
        t = 1.0f;
        if (step > 0.0f && World::Intersect(head, over, &hit, &t, kIntersect, nullptr)) {
            continue;
        }
        if (Look(over, over - C3Vector(0.0f, 0.0f, 7.0f), flat, spot) && InView(head, spot)) {
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------- Lua

// CenturionSprays_IsActive() -> true on a realm that has sprays.
int32_t Script_IsActive(lua_State* L) {
    lua_pushboolean(L, Switch() != 0);
    return 1;
}

// CenturionSprays_Spray() -> nil when it was sent to the realm, else why not: the words of the realm's SPRAY:NO.
int32_t Script_Spray(lua_State* L) {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    const int32_t wait = Switch();
    const uint32_t now = FrameTime::s_curTimeMs;
    const uint32_t picture = static_cast<uint32_t>(std::max(s_emblem->m_intValue, 0));
    const char* why = nullptr;
    Spot spot;

    if (!wait || !player) {
        why = "off";
    } else if (!Owned(picture)) {
        why = "locked";
    } else if (player->IsDeadOrGhost()) {
        why = "dead";
    } else if (!Later(now, s_nextSpray)) {
        why = "soon";
    } else if (player->GetTransportGUID() || !FindSpot(player, spot)) {
        why = "here";
    }
    if (why) {
        lua_pushstring(L, why);
        return 1;
    }

    char text[200];
    snprintf(text, sizeof(text), "PUT:%u:%.3f:%.3f:%.3f:%.4f:%.4f:%.4f:%.3f", picture, spot.at.x, spot.at.y, spot.at.z, spot.normal.x, spot.normal.y, spot.normal.z, spot.turn);
    Send(text);
    s_nextSpray = now + 500;    // the answer sets the real wait
    lua_pushnil(L);
    return 1;
}

// CenturionSprays_GetPicture(number) -> texture path, name of the icon or nil, owned. With the ending: some icons have
// a dot in their name.
int32_t Script_GetPicture(lua_State* L) {
    const uint32_t number = static_cast<uint32_t>(luaL_checknumber(L, 1));
    if (!KnownPicture(number)) {
        return 0;
    }
    char path[300];
    PicturePath(number, path, sizeof(path));
    lua_pushstring(L, path);
    if (number >= FIRST_ICON) {
        lua_pushstring(L, s_icons[number - FIRST_ICON]);
    } else {
        lua_pushnil(L);
    }
    lua_pushboolean(L, Owned(number));
    return 3;
}

// CenturionSprays_GetCounts() -> our own emblems, first icon's number, icons, icons won.
int32_t Script_GetCounts(lua_State* L) {
    lua_pushnumber(L, EMBLEMS);
    lua_pushnumber(L, FIRST_ICON);
    lua_pushnumber(L, s_iconCount);
    lua_pushnumber(L, s_ownedCount);
    return 4;
}

// CenturionSprays_FindIcons(text, onlyWon) -> a table of the numbers of the icons whose name has the text.
int32_t Script_FindIcons(lua_State* L) {
    const char* text = lua_isstring(L, 1) ? lua_tostring(L, 1) : "";
    const bool onlyWon = lua_toboolean(L, 2) != 0;
    char lower[64];
    size_t length = 0;
    for (; text[length] && length < sizeof(lower) - 1; length++) {
        const char c = text[length];
        lower[length] = c == ' ' ? '_' : c >= 'A' && c <= 'Z' ? c + 32 : c;
    }
    lower[length] = 0;

    lua_newtable(L);
    int32_t found = 0;
    for (uint32_t i = 0; i < s_iconCount; i++) {
        if (onlyWon && !Owned(FIRST_ICON + i)) {
            continue;
        }
        if (length) {
            char name[128];
            size_t n = 0;
            for (; s_icons[i][n] && n < sizeof(name) - 1; n++) {
                const char c = s_icons[i][n];
                name[n] = c >= 'A' && c <= 'Z' ? c + 32 : c;
            }
            name[n] = 0;
            if (!strstr(name, lower)) {
                continue;
            }
        }
        lua_pushnumber(L, FIRST_ICON + i);
        lua_rawseti(L, -2, ++found);
    }
    return 1;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only. MadosQASprayRay(yaw, yards) -> x, y, z, nx, ny, nz of what a level ray from the player's
// head meets, the normal only where paint would stay.
int32_t Script_QaRay(lua_State* L) {
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    const float yaw = static_cast<float>(luaL_checknumber(L, 1));
    if (!player) {
        return 0;
    }
    C3Vector head = player->GetPosition();
    head.z += 1.9f;
    const C3Vector dir(cosf(yaw), sinf(yaw), 0.0f);
    C3Vector hit;
    float t = 1.0f;
    if (!World::Intersect(head, head + dir * static_cast<float>(luaL_checknumber(L, 2)), &hit, &t, kIntersect, nullptr)) {
        return 0;
    }
    lua_pushnumber(L, hit.x);
    lua_pushnumber(L, hit.y);
    lua_pushnumber(L, hit.z);
    C3Vector normal;
    if (!SurfaceNormal(hit, dir, normal)) {
        return 3;
    }
    lua_pushnumber(L, normal.x);
    lua_pushnumber(L, normal.y);
    lua_pushnumber(L, normal.z);
    return 6;
}

// MadosQASprayInfo(n) -> what the nth spray here is and what it was cut from, as text; nil after the last.
int32_t Script_QaInfo(lua_State* L) {
    const size_t n = static_cast<size_t>(luaL_checknumber(L, 1));
    if (n < 1 || n > s_sprays.size()) {
        return 0;
    }
    const Spray& spray = *s_sprays[n - 1];
    char text[1000];
    int length = snprintf(text, sizeof(text), "id %u mine %d picture %u at %.2f %.2f %.2f normal %.2f %.2f %.2f turn %.2f left %.1f s cover %.2f, %zu vertices",
        spray.id, spray.mine, spray.picture, spray.at.x, spray.at.y, spray.at.z, spray.normal.x, spray.normal.y, spray.normal.z, spray.turn,
        static_cast<int32_t>(spray.end - FrameTime::s_curTimeMs) / 1000.0f, spray.mesh.cover, spray.mesh.vertices.size());
    for (const Piece& piece : spray.mesh.pieces) {
        if (length < 900) {
            length += snprintf(text + length, sizeof(text) - length, "; %s group %d light %u%s%s%s, %u faces", piece.def ? "building" : "terrain", piece.group, piece.lighting,
                piece.interiorShadow ? " indoor shadow" : "", piece.outsideFog ? "" : " indoor fog", piece.unified ? " unified" : "", piece.count / 3);
        }
    }
    lua_pushstring(L, text);
    return 1;
}

// MadosQASpraySend(text): what a client that does not keep to the rules could send.
int32_t Script_QaSend(lua_State* L) {
    Send(luaL_checkstring(L, 1));
    return 0;
}
#endif

const struct {
    const char* name;
    int32_t (*function)(lua_State*);
} s_functions[] = {
    { "CenturionSprays_IsActive", &Script_IsActive },
    { "CenturionSprays_Spray", &Script_Spray },
    { "CenturionSprays_GetPicture", &Script_GetPicture },
    { "CenturionSprays_GetCounts", &Script_GetCounts },
    { "CenturionSprays_FindIcons", &Script_FindIcons },
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    { "MadosQASprayRay", &Script_QaRay },
    { "MadosQASprayInfo", &Script_QaInfo },
    { "MadosQASpraySend", &Script_QaSend },
#endif
};
}

void Reset() {
    Clear();
    s_heard = false;
    s_nextHello = FrameTime::s_curTimeMs;
    s_nextSpray = 0;
    // The table of world states outlives the map and the realm: until this map says so, it has no sprays.
    CGWorldStateInfo::SetWorldState(kWorldState, 0);
}

bool OnAddonMessage(const char* prefix, const char* message, WOWGUID sender) {
    if (strcmp(prefix, "CCGAME") || strncmp(message, "SPRAY:", 6) || sender.m_guid != ClntObjMgrGetActivePlayer().m_guid) {
        return false;
    }
    const char* text = message + 6;
    if (!strncmp(text, "ADD:", 4)) {
        return !Add(text + 4);
    }
    if (!strncmp(text, "DEL:", 4)) {
        Delete(text + 4);
        return true;
    }
    if (!strncmp(text, "OWN:", 4)) {
        s_heard = true;
        OwnIcons(text + 4);
    } else if (!strncmp(text, "GOT:", 4)) {
        GotIcon(text + 4);
    }
    return false;
}

void Render() {
    const CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    if (!Switch() || !player) {
        if (!s_sprays.empty()) {
            Clear();
        }
        return;
    }
    if (!s_heard && Later(FrameTime::s_curTimeMs, s_nextHello)) {
        s_nextHello = FrameTime::s_curTimeMs + 5000;
        Send("HI:1");
    }
    if (s_sprays.empty()) {
        if (!s_pictures.empty()) {
            FreeUnusedPictures(FrameTime::s_curTimeMs);
        }
        return;
    }

    const uint32_t now = FrameTime::s_curTimeMs;
    s_sprays.erase(std::remove_if(s_sprays.begin(), s_sprays.end(), [&](const auto& one) { return Later(now, one->end); }), s_sprays.end());
    FreeUnusedPictures(now);
    if (!CShaderEffect::s_enableShaders || !World::s_m2Scene || !CMap::s_mapLight) {
        return;
    }
    const C3Vector eye = CWorldScene::s_activeWorldView;
    BuildNext(eye, now);

    bool begun = false;
    const uint32_t shadowValue = CShaderEffect::s_shadowValue;
    const int32_t fogPermute = CWorldScene::s_fogPermute;
    for (const auto& spray : s_sprays) {
        if (spray->mesh.indices.empty() || (!spray->mine && !s_showOthers->m_intValue)) {
            continue;
        }
        const C3Vector away = spray->at - eye;
        const float distance = sqrtf(Dot(away, away));
        const float alpha = std::min(static_cast<float>(now - spray->start) / kFadeIn, 1.0f)
            * std::min(static_cast<float>(spray->end - now) / kFadeOut, 1.0f)
            * (1.0f - Smooth(kFadeFrom, kFadeTo, distance));
        if (alpha < 0.004f) {
            continue;
        }
        CGxTex* texture = PictureTexture(spray->picture, now);
        if (!texture) {
            continue;
        }
        if (!begun) {
            begun = true;
            g_theGxDevicePtr->RsPush();
            GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(GxBlend_Alpha));
            GxRsSet(GxRs_DepthWrite, 0);
            GxRsSet(GxRs_Culling, 1);
            g_theGxDevicePtr->XformPush(GxXform_World);
            CShadowCache::SetShadowMapGenericGlobal();
        }
        DrawSpray(*spray, texture, alpha);
    }
    if (begun) {
        GxXformPop(GxXform_World);
        g_theGxDevicePtr->RsPop();
        CShaderEffect::s_shadowValue = shadowValue;
        CWorldScene::s_fogPermute = fogPermute;
        CMapObj::s_lightingMode = -1;
    }
}

void RegisterScriptFunctions() {
    // Anew each time: connecting to a realm deletes the account's settings (CVar::DeleteAccountCVars), and a kept pointer reads freed memory.
    s_emblem = CVar::Register("sprayEmblem", "Which emblem your spray shows.", 0x10, "1", nullptr, CATEGORY_GAME, false, nullptr, false);
    s_showOthers = CVar::Register("sprayShowOthers", "Show the sprays of other players.", 0x10, "1", nullptr, CATEGORY_GAME, false, nullptr, false);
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
