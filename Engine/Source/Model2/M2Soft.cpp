#include "Engine/Source/Model2/M2Soft.h"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <map>
#include <vector>
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Cloth.h"
#include "Engine/Source/Model2/M2Shared.h"

// Claude SOFT: see M2Soft.h.

std::atomic<float> M2SoftSettings::s_jiggle{0.0f};

namespace {

constexpr uint32_t kHeadKeyBone = 6;
constexpr uint32_t kMaxPalette = 75;        // bones a section can have in the vertex shader
constexpr float kLeastWeight = 0.02f;
constexpr float kPause = 0.25f;             // s without a frame: it starts afresh
constexpr float kJump = 8.0f;               // yd in one frame: the unit was put somewhere else
constexpr float kLongestStep = 1.0f / 120.0f;

// How a part grows at the full setting, and how it moves.
struct Feel {
    C3Vector grow;          // of the distance from its middle
    C3Vector shift;         // in body sizes
    float pulse;            // rad/s, the spring's own
    float damping;          // of critical
    float most;             // in body sizes: the farthest it gets from its place
    float sway;             // how much of the movement is shown
};

constexpr uint32_t kEvenPasses = 12;        // how far a chest's shape is evened out along the mesh (EvenShares)
constexpr float kEven = 0.5f;
constexpr float kLeastEven = 0.15f;
constexpr float kHips = 0.15f, kThigh = 0.6f;   // of a vertex, what goes with one leg only: up to where it is hips, from where thigh
constexpr float kLeastBulge = 1.0f;         // body sizes of a human: a dwarf is short, but no less broad
constexpr float kAboveCrotch = 0.09f;       // in body sizes: on such a body it is no higher than this above where the body ends
constexpr float kTurn = 6.2831853f;

// What gives way to a chest, in body sizes.
constexpr float kPush = M2SoftRig::kPush;
constexpr float kFollow = 2.0f;             // of the chest's own movement: what lies on it has about half the weight
constexpr float kCell = 0.006f;             // the grid the chest is measured on
constexpr int32_t kCells = 110;
constexpr float kAside = 0.5f, kDown = 0.35f;   // how fast the push fades away beside and above the chest, and below it
constexpr float kWhole = 0.06f;             // a braid is this thick, and goes with the chest as a whole
constexpr float kAhead = 0.17f;             // what hangs this far in front of the skin stays where it is
constexpr float kBehind = 0.06f;            // and what is this far behind it
constexpr float kClear = 0.005f;            // by how much at least it stays in front, where it was
constexpr uint32_t kClearPasses = 8;
constexpr float kMost = 1.10f;              // of what the foremost place of the chest comes forward: under it is only the belly
constexpr float kNowhere = -1.0e9f;

// How hair settles on a chest, in body sizes.
constexpr float kRest = 0.008f;             // its back comes this close to the skin
constexpr float kBend = 0.5f;               // how fast that changes along the hair, up and to the side
constexpr float kHang = 0.1f;               // and down: from the chest on it hangs, and does not follow the belly
constexpr float kInside = 0.03f;            // what is this far behind the skin is hair of the back
constexpr float kHeld = 0.22f;              // from this far above the chest on it stays as it is
constexpr uint32_t kLeastOver = 60;         // cells of the grid: less of it before the chest is no hair that hangs there
constexpr float kStride = 0.03f;            // how it stands counts for most: a step may take it this much farther in
const Feel kFeel[] = {
    {},
    // Mostly moved forward as a whole: to stretch it takes the foremost place farthest, and it comes to a point. Not far,
    // and down a little: some races stand with the chest tipped up, where it would stick out like a shelf.
    {C3Vector(0.05f, 0.28f, 0.24f), C3Vector(0.034f, 0.0f, -0.014f), 2.5f * kTurn, 0.17f, 0.035f, 1.5f},     // chest
    {C3Vector(0.0f, 0.375f, 0.30f), C3Vector(0.120f, 0.0f, -0.012f), 3.4f * kTurn, 0.34f, 0.014f, 2.25f},     // bulge: slight movement
};

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

C3Vector Add(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.x + b.x, a.y + b.y, a.z + b.z);
}

C3Vector Sub(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.x - b.x, a.y - b.y, a.z - b.z);
}

C3Vector Mul(const C3Vector& a, float s) {
    return C3Vector(a.x * s, a.y * s, a.z * s);
}

float Length(const C3Vector& v) {
    return sqrtf(Dot(v, v));
}

bool Finite(const C3Vector& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

C3Vector Turn(const C3Vector& v, const C44Matrix& m) {
    return C3Vector(v.x * m.a0 + v.y * m.b0 + v.z * m.c0, v.x * m.a1 + v.y * m.b1 + v.z * m.c1, v.x * m.a2 + v.y * m.b2 + v.z * m.c2);
}

C3Vector Move(const C3Vector& v, const C44Matrix& m) {
    return Add(Turn(v, m), C3Vector(m.d0, m.d1, m.d2));
}

// 1 in the middle of the part, 0 from its edge on, without a crease at either. A bulge has few vertices: more of them go
// all the way, or it comes to a point.
float Share(const M2SoftRig::Part& part, M2SoftRig::Kind kind, const C3Vector& p) {
    // Each side of a chest is its own: nothing moves on the line between them.
    if (kind == M2SoftRig::Chest && p.y * part.middle.y <= 0.0f) {
        return 0.0f;
    }

    // A chest's side ends at the line between the two, without a step.
    const bool inside = kind == M2SoftRig::Chest && fabsf(p.y) < fabsf(part.tip.y);
    const float x = (p.x - part.tip.x) / part.reach.x, y = (p.y - part.tip.y) / (inside ? std::min(part.reach.y, fabsf(part.tip.y)) : part.reach.y);
    float z = (p.z - part.tip.z) / part.reach.z;

    if (kind == M2SoftRig::Chest && z < 0.0f) {
        z /= 1.3f;          // fuller below than above
    }

    if (kind == M2SoftRig::Bulge && z < 0.0f) {
        z *= 1.7f;          // below it are the thighs
    }

    const float t = std::min(std::max((1.0f - sqrtf(x * x + y * y + z * z)) / (kind == M2SoftRig::Bulge ? 0.35f : 0.75f), 0.0f), 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// How much of a bulge's share a vertex takes: none on a thigh. By the bones, for narrow hips have the thighs right beside
// it: what goes with one leg is thigh, what goes with the hips or with both legs alike is not.
float OffThighs(const M2SoftRig& rig, const M2Vertex& vertex) {
    float legs = 0.0f;

    for (uint32_t k = 0; k < 4; k++) {
        if (vertex.m_indices.b[k] < rig.m_legs.size()) {
            legs += rig.m_legs[vertex.m_indices.b[k]] * (vertex.m_weights.b[k] / 255.0f);
        }
    }

    const float t = std::min(std::max((fabsf(legs) - kHips) / (kThigh - kHips), 0.0f), 1.0f);
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

// The bones of each leg: +1 the left, -1 the right.
std::vector<int8_t> Legs(const M2Data& data, float neck, float size) {
    const uint32_t bones = data.m_bones.m_count;
    std::vector<float> lowest(bones);
    std::vector<int8_t> legs(bones, 0);

    for (uint32_t b = 0; b < bones; b++) {
        lowest[b] = data.m_bones[b].m_pivot.z;
    }

    for (uint32_t b = bones; b-- > 0;) {
        const uint16_t parent = data.m_bones[b].m_parentIndex;

        if (parent < b) {
            lowest[parent] = std::min(lowest[parent], lowest[b]);
        }
    }

    for (uint32_t b = 0; b < bones; b++) {
        const uint16_t parent = data.m_bones[b].m_parentIndex;
        const C3Vector& pivot = data.m_bones[b].m_pivot;

        if (parent < b && legs[parent]) {
            legs[b] = legs[parent];
        } else if (parent < b && pivot.z > 0.4f * neck && pivot.z < 0.72f * neck && lowest[b] < 0.2f * neck && fabsf(pivot.y) > 0.02f * size) {
            legs[b] = pivot.y > 0.0f ? 1 : -1;
        }
    }

    return legs;
}

bool Shaped(M2SoftRig::Kind kind, uint32_t geoset) {
    if (geoset == 0) {
        return true;
    }

    // Bare legs, trousers, a doublet's hem, a belt's buckle. Robes, tabards and kilts hide it (m_covers).
    return kind == M2SoftRig::Bulge && ((geoset > 1000 && geoset < 1200) || geoset == 1301 || (geoset > 1800 && geoset < 1900));
}

// What can hang in front of a chest: hair, braids, horns and jewels, a cape's clasp.
bool Hangs(uint32_t geoset) {
    return (geoset > 0 && geoset < 400) || (geoset > 1501 && geoset < 1600);
}

// What of it lies on a chest where it can. Horns do not bend.
bool Lies(uint32_t geoset) {
    return geoset > 0 && geoset < 100;
}

// The bones a part hangs on, as one matrix.
C44Matrix Blend(const M2SoftRig::Part& part, const C44Matrix* bones) {
    C44Matrix blend;
    float* sum = &blend.a0;

    for (uint32_t n = 0; n < 16; n++) {
        sum[n] = 0.0f;

        for (uint32_t k = 0; k < 4; k++) {
            sum[n] += (&bones[part.bone[k]].a0)[n] * part.weight[k];
        }
    }

    return blend;
}

// A track's key at a time of a sequence. nullptr: it has none.
template <class T>
const T* KeyAt(const M2Track<T>& track, uint32_t sequence, float time) {
    const uint32_t lists = std::min(track.m_sequenceKeys.m_count, track.m_sequenceTimes.m_count);

    if (!lists || (sequence >= lists && track.m_loopIndex == 0xFFFF)) {
        return nullptr;
    }

    const M2Array<T>& keys = track.m_sequenceKeys[sequence < lists ? sequence : 0];
    const M2Array<uint32_t>& times = track.m_sequenceTimes[sequence < lists ? sequence : 0];
    const uint32_t count = std::min(keys.m_count, times.m_count);
    uint32_t key = 0;

    while (key + 1 < count && static_cast<float>(times[key + 1]) <= time) {
        key++;
    }

    return count ? &keys[key] : nullptr;
}

// The foremost place of a surface, seen from the front: a grid over y and z.
struct Relief {
    float left, bottom, cell;
    std::vector<float> x;

    Relief(float z, float size) : left(-0.5f * kCells * kCell * size), bottom(z - 0.5f * kCells * kCell * size), cell(kCell * size), x(kCells * kCells, kNowhere) {}

    void Add(const C3Vector& a, const C3Vector& b, const C3Vector& c) {
        const float area = (b.y - a.y) * (c.z - a.z) - (c.y - a.y) * (b.z - a.z);

        if (fabsf(area) < 1.0e-10f) {
            return;
        }

        auto range = [&](float p, float q, float r, float from, int32_t& first, int32_t& last) {
            first = static_cast<int32_t>(std::min(std::max((std::min(std::min(p, q), r) - from) / this->cell - 0.5f, 0.0f), float(kCells)));
            last = static_cast<int32_t>(std::min(std::max((std::max(std::max(p, q), r) - from) / this->cell + 0.5f, -1.0f), float(kCells - 1)));
        };

        int32_t y0, y1, z0, z1;
        range(a.y, b.y, c.y, this->left, y0, y1);
        range(a.z, b.z, c.z, this->bottom, z0, z1);

        for (int32_t row = z0; row <= z1; row++) {
            for (int32_t column = y0; column <= y1; column++) {
                const float y = this->left + (column + 0.5f) * this->cell, z = this->bottom + (row + 0.5f) * this->cell;
                const float u = ((b.y - y) * (c.z - z) - (c.y - y) * (b.z - z)) / area, v = ((c.y - y) * (a.z - z) - (a.y - y) * (c.z - z)) / area;

                if (u >= -0.001f && v >= -0.001f && u + v <= 1.001f) {
                    float& here = this->x[row * kCells + column];
                    here = std::max(here, u * a.x + v * b.x + (1.0f - u - v) * c.x);
                }
            }
        }
    }

    bool Around(float y, float z, uint32_t at[4], float share[4]) const {
        return Around(y - this->left, z - this->bottom, this->cell, at, share);
    }

    // Between the four cells around a place, from the grid's corner. false: it is off the grid.
    static bool Around(float y, float z, float cell, uint32_t at[4], float share[4]) {
        const float column = y / cell - 0.5f, row = z / cell - 0.5f;

        if (!(column >= 0.0f && row >= 0.0f && column < kCells - 1 && row < kCells - 1)) {
            return false;
        }

        const uint32_t c = static_cast<uint32_t>(column), r = static_cast<uint32_t>(row);
        const float u = column - c, v = row - r;

        for (uint32_t k = 0; k < 4; k++) {
            at[k] = (r + (k >> 1)) * kCells + c + (k & 1);
            share[k] = (k & 1 ? u : 1.0f - u) * (k >> 1 ? v : 1.0f - v);
        }

        return true;
    }
};

// The share of every vertex of a chest, evened out along the mesh: the middle of the part falls on one vertex and between
// others, and that one alone would come out as a point. Vertices in the same place are one, or the mesh would open there.
// Not for a bulge: bodies in two pieces at the waist do not quite meet, and each piece evened out by itself leaves a step.
std::vector<float> EvenShares(const M2SoftRig& rig, const M2Data& data, const M2SkinProfile& skin) {
    std::vector<float> shares(data.m_vertices.m_count, 0.0f);
    std::vector<uint32_t> corners;          // three to a triangle: a place each
    std::vector<uint32_t> placeOf(data.m_vertices.m_count, UINT32_MAX);
    std::map<std::array<float, 3>, uint32_t> places;
    std::vector<float> raw;
    std::vector<uint8_t> side;

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];

        if (!Shaped(rig.m_kind, section.m_skinSectionId) || uint32_t(section.IndexStart()) + section.m_indexCount > skin.m_indices.m_count) {
            continue;
        }

        for (uint32_t t = section.IndexStart(); t + 2 < uint32_t(section.IndexStart()) + section.m_indexCount; t += 3) {
            uint32_t at[3];
            bool good = true;

            for (uint32_t k = 0; k < 3 && good; k++) {
                const uint32_t j = skin.m_indices[t + k];
                const uint32_t v = j < skin.m_vertices.m_count ? skin.m_vertices[j] : UINT32_MAX;
                good = v < data.m_vertices.m_count;

                if (good && placeOf[v] == UINT32_MAX) {
                    const C3Vector& p = data.m_vertices[v].m_position;
                    const auto found = places.insert({{p.x, p.y, p.z}, static_cast<uint32_t>(raw.size())});

                    if (found.second) {
                        float most = 0.0f;
                        uint8_t of = 0;

                        for (uint32_t part = 0; part < rig.m_count; part++) {
                            const float share = Share(rig.m_parts[part], rig.m_kind, p);

                            if (share > most) {
                                most = share;
                                of = static_cast<uint8_t>(1 + part);
                            }
                        }

                        raw.push_back(most);
                        side.push_back(of);
                    }

                    placeOf[v] = found.first->second;
                }

                at[k] = good ? placeOf[v] : 0;
            }

            if (good && (raw[at[0]] > 0.0f || raw[at[1]] > 0.0f || raw[at[2]] > 0.0f)) {
                corners.insert(corners.end(), at, at + 3);
            }
        }
    }

    std::vector<float> even = raw;

    for (uint32_t pass = 0; pass < kEvenPasses; pass++) {
        std::vector<float> sum(raw.size(), 0.0f), count(raw.size(), 0.0f);

        for (size_t t = 0; t + 2 < corners.size(); t += 3) {
            for (uint32_t k = 0; k < 3; k++) {
                sum[corners[t + k]] += even[corners[t + (k + 1) % 3]] + even[corners[t + (k + 2) % 3]];
                count[corners[t + k]] += 2.0f;
            }
        }

        for (size_t place = 0; place < even.size(); place++) {
            // Where there was nothing there stays nothing: arms, neck, the line between the two.
            if (raw[place] > 0.0f && count[place] > 0.0f) {
                even[place] += kEven * (sum[place] / count[place] - even[place]);
            }
        }
    }

    // As large as before, on each side.
    float most[1 + M2SoftRig::kMaxParts] = {};

    for (size_t place = 0; place < even.size(); place++) {
        most[side[place]] = std::max(most[side[place]], even[place]);
    }

    for (uint32_t v = 0; v < data.m_vertices.m_count; v++) {
        if (placeOf[v] != UINT32_MAX && side[placeOf[v]]) {
            shares[v] = even[placeOf[v]] / std::max(most[side[placeOf[v]]], kLeastEven);
        }
    }

    return shares;
}


// Where the body's surface crosses its middle plane.
struct Cut {
    float x[2], z[2];
};

std::vector<Cut> MiddleLine(const M2Data& data, const M2SkinProfile& skin) {
    std::vector<Cut> cuts;

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];

        if ((section.m_skinSectionId != 0 && section.m_skinSectionId != 1301 && section.m_skinSectionId != 1101)
            || uint32_t(section.IndexStart()) + section.m_indexCount > skin.m_indices.m_count) {
            continue;
        }

        for (uint32_t t = section.IndexStart(); t + 2 < uint32_t(section.IndexStart()) + section.m_indexCount; t += 3) {
            Cut cut;
            uint32_t found = 0;

            for (uint32_t k = 0; k < 3; k++) {
                const uint32_t from = skin.m_indices[t + k], to = skin.m_indices[t + (k + 1) % 3];

                if (from >= skin.m_vertices.m_count || to >= skin.m_vertices.m_count) {
                    break;
                }

                const C3Vector& a = data.m_vertices[skin.m_vertices[from]].m_position;
                const C3Vector& b = data.m_vertices[skin.m_vertices[to]].m_position;

                // A corner on the plane belongs to the left: each triangle is cut in two places or in none.
                if ((a.y >= 0.0f) != (b.y >= 0.0f) && found < 2) {
                    const float at = a.y / (a.y - b.y);
                    cut.x[found] = a.x + (b.x - a.x) * at;
                    cut.z[found++] = a.z + (b.z - a.z) * at;
                }
            }

            if (found == 2) {
                cuts.push_back(cut);
            }
        }
    }

    return cuts;
}

float Foremost(const std::vector<Cut>& cuts, float z) {
    float x = -FLT_MAX;

    for (const Cut& cut : cuts) {
        const float from = cut.z[0], to = cut.z[1];

        if (z >= std::min(from, to) && z <= std::max(from, to)) {
            const float at = from == to ? 0.0f : (z - from) / (to - from);
            x = std::max(x, from == to ? std::max(cut.x[0], cut.x[1]) : cut.x[0] + (cut.x[1] - cut.x[0]) * at);
        }
    }

    return x;
}

bool SamePart(const char*& at, const char* word) {
    const char* p = at;

    for (; *word; word++, p++) {
        const char c = *p >= 'A' && *p <= 'Z' ? static_cast<char>(*p + 32) : *p == '/' ? '\\' : *p;

        if (c != *word) {
            return false;
        }
    }

    at = p;
    return true;
}

}

M2SoftRig::Kind M2SoftRig::KindOf(const char* fileName) {
    // By name, one by one: no child, creature or costume ever gets here. Gnomes are left as they are.
    static const char* const kRaces[] = {"human\\", "orc\\", "dwarf\\", "nightelf\\", "scourge\\", "tauren\\", "troll\\", "bloodelf\\", "draenei\\"};

    if (!SamePart(fileName, "character\\")) {
        return None;
    }

    for (const char* race : kRaces) {
        if (SamePart(fileName, race)) {
            return SamePart(fileName, "female\\") ? Chest : SamePart(fileName, "male\\") ? Bulge : None;
        }
    }

    return None;
}

bool M2SoftRig::Find(Kind kind, const M2Data& data, const M2SkinProfile& skin) {
    this->m_count = 0;
    this->m_kind = kind;
    this->m_covers.clear();
    this->m_push.clear();
    this->m_skin.clear();
    this->m_grown.clear();
    const uint32_t bones = data.m_bones.m_count;

    // A vertex names its bones in a byte: the parts have to fit in behind them.
    if (kind == None || bones < 2 || bones + kMaxParts > 256 || kHeadKeyBone >= data.m_boneIndicesById.m_count) {
        return false;
    }

    const uint16_t head = data.m_boneIndicesById[kHeadKeyBone];

    if (head >= bones || !(data.m_bones[head].m_pivot.z > 0.2f) || data.m_bones[head].m_pivot.z > 20.0f) {
        return false;
    }

    const float neck = data.m_bones[head].m_pivot.z;
    const float size = this->m_size = neck / 1.84f;
    const float bulk = this->m_bulk = kind == Bulge ? std::max(size, kLeastBulge) : size;
    const bool squat = bulk > size;
    this->m_legs = kind == Bulge ? Legs(data, neck, size) : std::vector<int8_t>();
    std::vector<uint8_t> below(bones, 0);

    for (uint32_t b = 0; b < bones; b++) {
        const uint16_t parent = data.m_bones[b].m_parentIndex;
        below[b] = b == head || (parent < b && below[parent]);
    }

    // The foremost place of the body, by side, at the height the part is at.
    const float low = (kind == Chest ? 0.765f : 0.38f) * neck, high = (kind == Chest ? 0.885f : 0.62f) * neck;
    C3Vector tip[2];
    float front[2] = {-FLT_MAX, -FLT_MAX};
    std::vector<uint32_t> body;

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];
        const uint32_t geoset = section.m_skinSectionId;

        if (kind == Bulge && (geoset == 1102 || (geoset > 1201 && geoset < 1300) || (geoset > 1301 && geoset < 1400))) {
            this->m_covers.push_back(static_cast<uint16_t>(i));
        }

        // Bare legs and close trousers say where the body is, a hem or a belt does not.
        if ((geoset != 0 && !(kind == Bulge && (geoset == 1301 || geoset == 1101))) || uint32_t(section.m_vertexStart) + section.m_vertexCount > skin.m_vertices.m_count) {
            continue;
        }

        for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
            const uint32_t v = skin.m_vertices[j];
            const M2Vertex& vertex = data.m_vertices[v];
            const C3Vector& p = vertex.m_position;
            bool skull = false;

            for (uint32_t k = 0; k < 4; k++) {
                skull = skull || (vertex.m_weights.b[k] && vertex.m_indices.b[k] < bones && below[vertex.m_indices.b[k]]);
            }

            if (skull || p.z < low || p.z > high || fabsf(p.y) > (kind == Chest ? 0.19f : 0.12f) * size) {
                continue;
            }

            body.push_back(v);

            if (kind == Chest && fabsf(p.y) < 0.03f * size) {
                continue;
            }

            const uint32_t side = kind == Chest && p.y < 0.0f ? 1 : 0;

            if (p.x > front[side]) {
                front[side] = p.x;
                tip[side] = p;
            }
        }
    }

    if (body.size() < 4 || front[0] == -FLT_MAX || (kind == Chest && front[1] == -FLT_MAX)) {
        return false;
    }

    this->m_count = kind == Chest ? 2 : 1;

    if (kind == Chest) {
        // The same on both sides, whatever the mesh's own asymmetries.
        const float x = 0.5f * (tip[0].x + tip[1].x), z = 0.5f * (tip[0].z + tip[1].z);
        const float y = std::min(std::max(0.5f * (tip[0].y - tip[1].y), 0.065f * size), 0.115f * size);
        tip[0] = C3Vector(x, y, z);
        tip[1] = C3Vector(x, -y, z);
    } else {
        // Down the front of the body, on its middle line, to where it turns under between the legs. Its vertices alone do
        // not tell: on some models the thighs meet that line a long way further down.
        const std::vector<Cut> front = MiddleLine(data, skin);
        const float step = 0.01f * size, reach = 0.04f * size;
        float height = 0.0f, ahead = -FLT_MAX;

        for (float z = high; z > low; z -= step) {
            const float here = Foremost(front, z);
            float under = -FLT_MAX;

            // It stays back from there on: at a waist, where some models are in two pieces, it comes forward again.
            for (float down = reach; down < 0.35f * size; down += step) {
                under = std::max(under, Foremost(front, z - down));
            }

            if (here != -FLT_MAX && here - under > reach) {
                height = z + 0.01f * size;
                ahead = Foremost(front, height);
                ahead = ahead == -FLT_MAX ? here : ahead;
                break;
            }
        }

        if (ahead == -FLT_MAX) {
            this->m_count = 0;
            return false;
        }

        // A dwarf's front turns under little by little and is left too early, up at the waist: go by where it ends instead.
        float end = height;

        while (squat && end > low && Foremost(front, end - 0.5f * step) > ahead - 0.25f * size) {
            end -= 0.5f * step;
        }

        if (squat && height > end + kAboveCrotch * size) {
            height = end + kAboveCrotch * size;
            ahead = std::max(Foremost(front, height), ahead - reach);
        }

        tip[0] = C3Vector(ahead, 0.0f, height);
    }

    for (uint32_t i = 0; i < this->m_count; i++) {
        Part& part = this->m_parts[i];
        part.tip = tip[i];
        // On a squat body it takes in the waist seam too: with the one row of vertices below it alone, it is a low edge that hangs.
        part.reach = kind == Chest ? C3Vector(0.17f * size, 0.125f * size, 0.135f * size) : C3Vector(0.15f * bulk, 0.10f * bulk, (squat ? 0.15f : 0.16f) * bulk);
        part.middle = C3Vector(tip[i].x - (kind == Chest ? 0.09f * size : 0.05f * bulk), tip[i].y, tip[i].z);

        // The bones it hangs on: those of the body there.
        std::vector<float> carried(bones, 0.0f);

        for (uint32_t v : body) {
            const M2Vertex& vertex = data.m_vertices[v];
            const float share = Share(part, kind, vertex.m_position) * OffThighs(*this, vertex);

            for (uint32_t k = 0; k < 4; k++) {
                if (vertex.m_indices.b[k] < bones) {
                    carried[vertex.m_indices.b[k]] += share * vertex.m_weights.b[k];
                }
            }
        }

        float total = 0.0f;

        for (uint32_t k = 0; k < 4; k++) {
            const auto most = std::max_element(carried.begin(), carried.end());
            part.bone[k] = static_cast<uint16_t>(most - carried.begin());
            part.weight[k] = *most;
            total += *most;
            *most = 0.0f;
        }

        if (!(total > 0.0f)) {
            this->m_count = 0;
            return false;
        }

        for (float& weight : part.weight) {
            weight /= total;
        }
    }

    return true;
}

std::vector<C44Matrix> M2SoftRig::Pose(const M2Data& data, uint16_t animation, float at) {
    const uint32_t bones = data.m_bones.m_count;
    std::vector<C44Matrix> pose;
    uint32_t sequence = 0;

    while (sequence < data.m_sequences.m_count && (data.m_sequences[sequence].m_id != animation || data.m_sequences[sequence].m_variationIndex)) {
        sequence++;
    }

    // One whose keys are in a file of their own has not been read yet.
    if (sequence == data.m_sequences.m_count || !(data.m_sequences[sequence].m_flags & 0x20)) {
        return pose;
    }

    const float time = at * data.m_sequences[sequence].m_duration;
    pose.resize(bones);

    for (uint32_t b = 0; b < bones; b++) {
        const M2CompBone& bone = data.m_bones[b];
        const M2CompQuat* turned = KeyAt(bone.m_rotationTrack, sequence, time);
        const C3Vector* scaled = KeyAt(bone.m_scaleTrack, sequence, time);
        const C3Vector* moved = KeyAt(bone.m_translationTrack, sequence, time);
        C44Matrix& m = pose[b];
        m.Identity();

        if (turned) {
            C4Quaternion q;
            q.x = turned->m_values[0] * 0.000030518044f - 1.0f;
            q.y = turned->m_values[1] * 0.000030518044f - 1.0f;
            q.z = turned->m_values[2] * 0.000030518044f - 1.0f;
            q.w = turned->m_values[3] * 0.000030518044f - 1.0f;
            m = C44Matrix(q);
        }

        if (scaled) {
            m.Scale(*scaled);
        }

        const C3Vector to = moved ? Add(bone.m_pivot, *moved) : bone.m_pivot;
        m.d0 = to.x;
        m.d1 = to.y;
        m.d2 = to.z;
        m.Translate(C3Vector(-bone.m_pivot.x, -bone.m_pivot.y, -bone.m_pivot.z));

        if (bone.m_parentIndex < b) {
            m = m * pose[bone.m_parentIndex];
        }
    }

    return pose;
}

std::vector<std::vector<C44Matrix>> M2SoftRig::Poses(const M2Data& data) {
    return {Pose(data, 0, 0.0f), Pose(data, 4, 0.0f), Pose(data, 4, 0.5f), Pose(data, 5, 0.0f), Pose(data, 5, 0.5f)};
}

uint32_t M2SoftRig::MakeRoom(ubyte4& weights) {
    uint32_t at = 0;

    while (at < 4 && weights.b[at]) {
        at++;
    }

    if (at < 4) {
        return at ? at : 4;
    }

    at = 0;

    for (uint32_t k = 1; k < 4; k++) {
        at = weights.b[k] < weights.b[at] ? k : at;
    }

    const uint32_t gone = weights.b[at], kept = weights.b[0] + weights.b[1] + weights.b[2] + weights.b[3] - gone;
    uint32_t sum = 0, heaviest = at ? 0 : 1;

    for (uint32_t k = 0; k < 4; k++) {
        if (k != at) {
            weights.b[k] = static_cast<uint8_t>((weights.b[k] * (kept + gone) + kept / 2) / kept);
            sum += weights.b[k];
            heaviest = weights.b[k] > weights.b[heaviest] ? k : heaviest;
        }
    }

    weights.b[heaviest] = static_cast<uint8_t>(weights.b[heaviest] + int32_t(kept + gone) - int32_t(sum));
    return at;
}

C44Matrix M2SoftRig::ChestBone(const C44Matrix* bones) const {
    C44Matrix middle;

    for (uint32_t n = 0; n < 16; n++) {
        (&middle.a0)[n] = 0.0f;
    }

    for (uint32_t i = 0; i < this->m_count; i++) {
        const C44Matrix blend = Blend(this->m_parts[i], bones);

        for (uint32_t n = 0; n < 16; n++) {
            (&middle.a0)[n] += (&blend.a0)[n] / this->m_count;
        }
    }

    return middle;
}

bool M2SoftRig::Front(const C3Vector& place, float grown, float& x) const {
    const float half = 0.5f * kCells * kCell * this->m_size;
    uint32_t at[4];
    float share[4], sum = 0.0f;
    x = 0.0f;

    if (this->m_skin.empty() || !Relief::Around(place.y + half, place.z - this->m_parts[0].tip.z + half, kCell * this->m_size, at, share)) {
        return false;
    }

    for (uint32_t k = 0; k < 4; k++) {
        if (this->m_skin[at[k]] > kNowhere && this->m_grown[at[k]] > kNowhere) {
            x += share[k] * (this->m_skin[at[k]] + grown * (this->m_grown[at[k]] - this->m_skin[at[k]]));
            sum += share[k];
        }
    }

    x = sum > 0.0f ? x / sum : 0.0f;
    return sum > 0.0f;
}

void M2SoftRig::Settle(M2Data& data, const M2SkinProfile& skin, const std::vector<std::vector<C44Matrix>>& poses) const {
    const uint32_t bones = data.m_bones.m_count, vertexCount = data.m_vertices.m_count;

    if (this->m_kind != Chest || !this->m_count) {
        return;
    }

    auto usable = [&](const M2SkinSection& section) {
        return uint32_t(section.m_vertexStart) + section.m_vertexCount <= skin.m_vertices.m_count
            && uint32_t(section.IndexStart()) + section.m_indexCount <= skin.m_indices.m_count;
    };

    // One pose, seen from the chest: every vertex where the pose has it, in the chest's bind pose, and the skin from the front.
    struct View {
        C44Matrix chest;
        std::vector<C3Vector> at;
        std::vector<float> body;
        float spare;                        // how much less it keeps from the skin than standing
    };

    const float size = this->m_size, middle = this->m_parts[0].tip.z;
    std::vector<View> views;

    for (const std::vector<C44Matrix>& pose : poses) {
        if (pose.size() != bones) {
            continue;
        }

        View view;
        view.chest = this->ChestBone(pose.data());
        const C44Matrix home = view.chest.Inverse(view.chest.Determinant());
        view.at.resize(vertexCount);
        view.spare = views.empty() ? 0.0f : kStride * size;

        for (uint32_t v = 0; v < vertexCount; v++) {
            const M2Vertex& vertex = data.m_vertices[v];
            C3Vector p;

            for (uint32_t k = 0; k < 4; k++) {
                if (vertex.m_weights.b[k] && vertex.m_indices.b[k] < bones) {
                    p = Add(p, Mul(Move(vertex.m_position, pose[vertex.m_indices.b[k]]), vertex.m_weights.b[k] / 255.0f));
                }
            }

            view.at[v] = Move(p, home);
        }

        Relief relief(middle, size);

        for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
            const M2SkinSection& section = skin.m_skinSections[i];

            for (uint32_t t = section.IndexStart(); !section.m_skinSectionId && usable(section) && t + 2 < uint32_t(section.IndexStart()) + section.m_indexCount; t += 3) {
                const uint32_t a = skin.m_vertices[skin.m_indices[t]], b = skin.m_vertices[skin.m_indices[t + 1]], c = skin.m_vertices[skin.m_indices[t + 2]];

                if (a < vertexCount && b < vertexCount && c < vertexCount) {
                    relief.Add(view.at[a], view.at[b], view.at[c]);
                }
            }
        }

        view.body = std::move(relief.x);
        views.push_back(std::move(view));
    }

    if (views.empty()) {
        return;
    }

    // The part that grows, standing.
    const std::vector<float> even = EvenShares(*this, data, skin);
    Relief chest(middle, size);

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];

        for (uint32_t t = section.IndexStart(); Shaped(Chest, section.m_skinSectionId) && usable(section) && t + 2 < uint32_t(section.IndexStart()) + section.m_indexCount; t += 3) {
            const uint32_t a = skin.m_vertices[skin.m_indices[t]], b = skin.m_vertices[skin.m_indices[t + 1]], c = skin.m_vertices[skin.m_indices[t + 2]];

            if (std::max(std::max(a, b), c) < vertexCount && std::max(std::max(even[a], even[b]), even[c]) >= kLeastWeight) {
                chest.Add(views[0].at[a], views[0].at[b], views[0].at[c]);
            }
        }
    }

    std::vector<uint32_t> looks;            // a hairdo each

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const uint32_t look = skin.m_skinSections[i].m_skinSectionId;

        if (Lies(look) && usable(skin.m_skinSections[i]) && std::find(looks.begin(), looks.end(), look) == looks.end()) {
            looks.push_back(look);
        }
    }

    std::vector<uint8_t> done(vertexCount, 0);
    const Relief grid(middle, size);

    for (const uint32_t look : looks) {
        // How far each place of it can go back: to where the hindmost of what hangs there comes to the skin.
        constexpr float kFree = 1.0e9f;
        std::vector<float> room(kCells * kCells, kFree);
        uint32_t over = 0;

        for (const View& view : views) {
            Relief back(middle, size);      // the hindmost, so with its sign turned

            for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
                const M2SkinSection& section = skin.m_skinSections[i];

                for (uint32_t t = section.IndexStart(); section.m_skinSectionId == look && usable(section) && t + 2 < uint32_t(section.IndexStart()) + section.m_indexCount; t += 3) {
                    C3Vector p[3];
                    bool front = false;

                    for (uint32_t k = 0; k < 3; k++) {
                        const uint32_t v = skin.m_vertices[skin.m_indices[t + k]];
                        uint32_t at[4];
                        float share[4];

                        if (v < vertexCount) {
                            p[k] = view.at[v];
                        }

                        for (uint32_t c = 0; c < 4 && !front && grid.Around(p[k].y, p[k].z, at, share); c++) {
                            front = view.body[at[c]] > kNowhere && p[k].x > view.body[at[c]] - kInside * size;
                        }

                        p[k].x = -p[k].x;
                    }

                    if (front) {
                        back.Add(p[0], p[1], p[2]);
                    }
                }
            }

            for (size_t at = 0; at < room.size(); at++) {
                if (back.x[at] > kNowhere && view.body[at] > kNowhere) {
                    over += &view == &views[0] && chest.x[at] > kNowhere && -back.x[at] > chest.x[at];
                    room[at] = std::min(room[at], std::max(-back.x[at] - view.body[at] - kRest * size + view.spare, 0.0f));
                }
            }
        }

        if (over < kLeastOver) {
            continue;
        }

        // It is held at the shoulders, and bends only so much from there on.
        std::fill(room.begin() + (kCells / 2 + static_cast<int32_t>(kHeld / kCell)) * kCells, room.end(), 0.0f);
        const float cell = kCell * size;

        auto spread = [&](int32_t row, int32_t column, int32_t fromRow, int32_t fromColumn) {
            if (fromRow >= 0 && fromColumn >= 0 && fromRow < kCells && fromColumn < kCells) {
                const float length = (fromRow != row && fromColumn != column ? 1.4142f : 1.0f) * cell;
                float& here = room[row * kCells + column];
                here = std::min(here, room[fromRow * kCells + fromColumn] + length * (fromRow > row && row < kCells / 2 ? kHang : kBend));
            }
        };

        for (uint32_t pass = 0; pass < 2; pass++) {
            for (int32_t row = 0; row < kCells; row++) {
                for (int32_t column = 0; column < kCells; column++) {
                    spread(row, column, row, column - 1);
                    spread(row, column, row - 1, column - 1);
                    spread(row, column, row - 1, column);
                    spread(row, column, row - 1, column + 1);
                }
            }

            for (int32_t row = kCells; row-- > 0;) {
                for (int32_t column = kCells; column-- > 0;) {
                    spread(row, column, row, column + 1);
                    spread(row, column, row + 1, column + 1);
                    spread(row, column, row + 1, column);
                    spread(row, column, row + 1, column - 1);
                }
            }
        }

        const View& stood = views[0];
        std::vector<float> far(vertexCount, 0.0f);
        std::map<std::array<float, 3>, uint32_t> places;    // vertices in the same place are one, or strands would open
        std::vector<uint32_t> same(vertexCount, UINT32_MAX);

        for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
            const M2SkinSection& section = skin.m_skinSections[i];

            for (uint32_t j = section.m_vertexStart; section.m_skinSectionId == look && usable(section) && j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
                const uint32_t v = skin.m_vertices[j];
                uint32_t at[4];
                float share[4], surface = 0.0f, sum = 0.0f;

                if (v >= vertexCount || done[v] || same[v] != UINT32_MAX) {
                    continue;
                }

                const C3Vector& bind = data.m_vertices[v].m_position;
                same[v] = places.insert({{bind.x, bind.y, bind.z}, v}).first->second;
                const C3Vector& p = stood.at[v];

                if (same[v] != v || p.z >= grid.bottom + (kCells - 1) * cell || !grid.Around(p.y, std::max(p.z, grid.bottom + cell), at, share)) {
                    continue;
                }

                for (uint32_t k = 0; k < 4; k++) {
                    far[v] += share[k] * room[at[k]];

                    if (stood.body[at[k]] > kNowhere) {
                        surface += share[k] * stood.body[at[k]];
                        sum += share[k];
                    }
                }

                const float ahead = sum > 0.0f ? (p.x - surface / sum) / size : 1.0f;
                far[v] = far[v] < kFree ? far[v] * std::min(std::max(1.0f + ahead / kInside, 0.0f), 1.0f) : 0.0f;
            }
        }

        // Between the corners of a triangle the skin can still come through: not so far back where it would.
        bool missed = true;

        for (uint32_t pass = 0; missed && pass < kClearPasses; pass++) {
            missed = false;

            for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
                const M2SkinSection& section = skin.m_skinSections[i];

                for (uint32_t t = section.IndexStart(); section.m_skinSectionId == look && usable(section) && t + 2 < uint32_t(section.IndexStart()) + section.m_indexCount; t += 3) {
                    const uint32_t v[3] = {skin.m_vertices[skin.m_indices[t]], skin.m_vertices[skin.m_indices[t + 1]], skin.m_vertices[skin.m_indices[t + 2]]};

                    if (std::max(std::max(v[0], v[1]), v[2]) >= vertexCount || same[v[0]] == UINT32_MAX || same[v[1]] == UINT32_MAX || same[v[2]] == UINT32_MAX) {
                        continue;
                    }

                    float* const back[3] = {&far[same[v[0]]], &far[same[v[1]]], &far[same[v[2]]]};

                    for (const View& view : views) {
                        constexpr int32_t parts = 6;

                        for (int32_t a = 0; a <= parts && *back[0] + *back[1] + *back[2] > 0.0f; a++) {
                            for (int32_t b = 0; a + b <= parts; b++) {
                                const float w[3] = {a / float(parts), b / float(parts), (parts - a - b) / float(parts)};
                                const C3Vector p = Add(Add(Mul(view.at[v[0]], w[0]), Mul(view.at[v[1]], w[1])), Mul(view.at[v[2]], w[2]));
                                uint32_t at[4];
                                float share[4], body = kNowhere;

                                if (!grid.Around(p.y, p.z, at, share)) {
                                    continue;
                                }

                                for (uint32_t k : at) {
                                    body = std::max(body, view.body[k]);
                                }

                                const float gone = w[0] * *back[0] + w[1] * *back[1] + w[2] * *back[2];
                                const float missing = std::min(gone, body + 0.5f * kRest * size - view.spare - p.x + gone);

                                if (p.x > body && missing > 0.0001f * size) {
                                    const float whole = w[0] * w[0] + w[1] * w[1] + w[2] * w[2];
                                    missed = true;

                                    for (uint32_t k = 0; k < 3; k++) {
                                        *back[k] = std::max(*back[k] - missing * w[k] / whole, 0.0f);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        const std::vector<C44Matrix>& pose = *std::find_if(poses.begin(), poses.end(), [&](const std::vector<C44Matrix>& p) { return p.size() == bones; });

        for (uint32_t v = 0; v < vertexCount; v++) {
            if (same[v] == UINT32_MAX) {
                continue;
            }

            done[v] = 1;

            // From the chest to where the vertex is in its own bind pose.
            M2Vertex& vertex = data.m_vertices[v];
            C44Matrix blend;

            for (uint32_t n = 0; n < 16; n++) {
                (&blend.a0)[n] = 0.0f;

                for (uint32_t k = 0; k < 4; k++) {
                    if (vertex.m_weights.b[k] && vertex.m_indices.b[k] < bones) {
                        (&blend.a0)[n] += (&pose[vertex.m_indices.b[k]].a0)[n] * (vertex.m_weights.b[k] / 255.0f);
                    }
                }
            }

            const float volume = blend.Determinant();

            if (far[same[v]] > 0.0f && fabsf(volume) > 0.1f) {
                vertex.m_position = Add(vertex.m_position, Turn(Turn(C3Vector(-far[same[v]], 0.0f, 0.0f), stood.chest), blend.Inverse(volume)));
            }
        }
    }
}

void M2SoftRig::Drape(const M2Data& data, const M2SkinProfile& skin, const std::vector<std::vector<C44Matrix>>& poses) {
    this->m_push.clear();
    const uint32_t bones = data.m_bones.m_count, vertexCount = data.m_vertices.m_count;

    if (this->m_kind != Chest || !this->m_count || bones + kMaxSlots > 256) {
        return;
    }

    auto usable = [&](const M2SkinSection& section) {
        return uint32_t(section.m_vertexStart) + section.m_vertexCount <= skin.m_vertices.m_count
            && uint32_t(section.IndexStart()) + section.m_indexCount <= skin.m_indices.m_count;
    };

    // A place in a pose, seen from the chest: where the pose has it, in the chest's bind pose.
    auto home = [&](const std::vector<C44Matrix>& pose) {
        const C44Matrix chest = this->ChestBone(pose.data());
        return chest.Inverse(chest.Determinant());
    };

    auto place = [&](const std::vector<C44Matrix>& pose, const C44Matrix& to, uint32_t v) {
        const M2Vertex& vertex = data.m_vertices[v];
        C3Vector p;

        for (uint32_t k = 0; k < 4; k++) {
            if (vertex.m_weights.b[k] && vertex.m_indices.b[k] < bones) {
                p = Add(p, Mul(Move(vertex.m_position, pose[vertex.m_indices.b[k]]), vertex.m_weights.b[k] / 255.0f));
            }
        }

        return Move(p, to);
    };

    std::vector<std::vector<C44Matrix>> known;

    for (const std::vector<C44Matrix>& pose : poses) {
        if (pose.size() == bones) {
            known.push_back(pose);
        }
    }

    if (known.empty()) {
        known.resize(1);
        known[0].resize(bones);

        for (C44Matrix& m : known[0]) {
            m.Identity();
        }
    }

    // The chest as it is and as it is at its largest, from the front.
    const Feel& feel = kFeel[Chest];
    const std::vector<float> even = EvenShares(*this, data, skin);
    const C44Matrix stood = home(known[0]);
    const float size = this->m_size, middle = this->m_parts[0].tip.z;
    Relief without(middle, size), with(middle, size);

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];

        if (!Shaped(Chest, section.m_skinSectionId) || !usable(section)) {
            continue;
        }

        for (uint32_t t = section.IndexStart(); t + 2 < uint32_t(section.IndexStart()) + section.m_indexCount; t += 3) {
            C3Vector was[3], is[3];
            bool grows = false, good = true;

            for (uint32_t k = 0; k < 3 && good; k++) {
                const uint32_t j = skin.m_indices[t + k], v = j < skin.m_vertices.m_count ? skin.m_vertices[j] : vertexCount;
                good = v < vertexCount;
                grows = grows || (good && even[v] >= kLeastWeight);
            }

            for (uint32_t k = 0; k < 3 && good && grows; k++) {
                const uint32_t v = skin.m_vertices[skin.m_indices[t + k]];
                const C3Vector& p = data.m_vertices[v].m_position;
                const Part& part = this->m_parts[p.y < 0.0f ? 1 : 0];
                was[k] = is[k] = place(known[0], stood, v);

                if (even[v] >= kLeastWeight) {
                    is[k].x += even[v] * (feel.grow.x * (p.x - part.middle.x) + feel.shift.x * size);
                    is[k].y += even[v] * (feel.grow.y * (p.y - part.middle.y) + feel.shift.y * size);
                    is[k].z += even[v] * (feel.grow.z * (p.z - part.middle.z) + feel.shift.z * size);
                }
            }

            if (good && grows) {
                without.Add(was[0], was[1], was[2]);
                with.Add(is[0], is[1], is[2]);
            }
        }
    }

    // How far it comes forward, place by place, and from there on less and less: nothing hangs from an edge in a step.
    std::vector<float> need(kCells * kCells, 0.0f);
    const float most = kMost * std::max(*std::max_element(with.x.begin(), with.x.end()) - *std::max_element(without.x.begin(), without.x.end()), 0.0f);
    std::vector<float>& skinAt = without.x;
    const std::vector<float> bare = without.x;

    for (size_t at = 0; at < need.size(); at++) {
        if (skinAt[at] > kNowhere && with.x[at] > kNowhere) {
            need[at] = std::min(std::max(with.x[at] - skinAt[at], 0.0f), std::min(most, kPush * size));
        }
    }

    auto spread = [&](int32_t row, int32_t column, int32_t fromRow, int32_t fromColumn) {
        if (fromRow < 0 || fromColumn < 0 || fromRow >= kCells || fromColumn >= kCells) {
            return;
        }

        const size_t at = row * kCells + column, from = fromRow * kCells + fromColumn;
        const float length = (fromRow != row && fromColumn != column ? 1.4142f : 1.0f) * without.cell;
        const float left = need[from] - length * (fromRow > row ? kDown : kAside);

        if (left > need[at]) {
            need[at] = left;

            // Beside the part that grows, the skin is where it was at the part's edge.
            if (skinAt[at] == kNowhere) {
                skinAt[at] = skinAt[from];
            }
        }
    };

    for (uint32_t pass = 0; pass < 2; pass++) {
        for (int32_t row = 0; row < kCells; row++) {
            for (int32_t column = 0; column < kCells; column++) {
                spread(row, column, row, column - 1);
                spread(row, column, row - 1, column - 1);
                spread(row, column, row - 1, column);
                spread(row, column, row - 1, column + 1);
            }
        }

        for (int32_t row = kCells; row-- > 0;) {
            for (int32_t column = kCells; column-- > 0;) {
                spread(row, column, row, column + 1);
                spread(row, column, row + 1, column + 1);
                spread(row, column, row + 1, column);
                spread(row, column, row + 1, column - 1);
            }
        }
    }

    // And what lies there, in any of the poses, goes with it.
    std::vector<C44Matrix> homes;

    for (const std::vector<C44Matrix>& pose : known) {
        homes.push_back(home(pose));
    }

    struct Spot {
        float push = 0.0f, side = 0.0f;
    };

    std::vector<Push> pushes(vertexCount, Push{0, 0});
    std::vector<uint32_t> spotOf(vertexCount, UINT32_MAX);      // vertices in the same place are one, or strands would open
    std::map<std::array<float, 3>, uint32_t> places;
    std::vector<Spot> spots;
    bool any = false;

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];

        if (!Hangs(section.m_skinSectionId) || !usable(section)) {
            continue;
        }

        for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
            const uint32_t v = skin.m_vertices[j];

            if (v >= vertexCount || spotOf[v] != UINT32_MAX) {
                continue;
            }

            const C3Vector& bind = data.m_vertices[v].m_position;
            const auto found = places.insert({{bind.x, bind.y, bind.z}, static_cast<uint32_t>(spots.size())});

            if (found.second) {
                spots.push_back(Spot());
            }

            spotOf[v] = found.first->second;
            float most = 0.0f, side = 0.0f;

            for (size_t n = 0; n < known.size(); n++) {
                const C3Vector p = place(known[n], homes[n], v);
                uint32_t at[4];
                float share[4], push = 0.0f, surface = 0.0f, sum = 0.0f;

                if (!without.Around(p.y, p.z, at, share)) {
                    continue;
                }

                for (uint32_t k = 0; k < 4; k++) {
                    if (skinAt[at[k]] > kNowhere) {
                        push += share[k] * need[at[k]];
                        surface += share[k] * skinAt[at[k]];
                        sum += share[k];
                    }
                }

                if (!(sum > 0.0f) || !(push > 0.0f)) {
                    continue;
                }

                // Farther out less and less, but never so much less that layers change their order.
                const float ahead = (p.x - surface / sum) / size;
                push *= std::max(0.0f, ahead > 0.0f ? std::min(1.0f, (kAhead - ahead) / (kAhead - kWhole)) : 1.0f + ahead / kBehind);

                if (push > most) {
                    most = push;
                    side = p.y;
                }
            }

            Spot& spot = spots[spotOf[v]];

            if (most > spot.push) {
                spot.push = most;
                spot.side = side;
            }
        }
    }

    // Between the corners of a triangle the chest can still come through: up with them where it would.
    struct Corner {
        uint32_t spot[3];
        C3Vector p[3];
    };

    std::vector<Corner> corners;

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];

        for (uint32_t t = section.IndexStart(); Hangs(section.m_skinSectionId) && usable(section) && t + 2 < uint32_t(section.IndexStart()) + section.m_indexCount; t += 3) {
            uint32_t v[3];
            Corner corner;
            bool near = false;

            for (uint32_t k = 0; k < 3; k++) {
                const uint32_t j = skin.m_indices[t + k];
                v[k] = j < skin.m_vertices.m_count ? skin.m_vertices[j] : vertexCount;
                corner.spot[k] = v[k] < vertexCount ? spotOf[v[k]] : UINT32_MAX;
                near = near || (corner.spot[k] != UINT32_MAX && spots[corner.spot[k]].push > 0.0f);
            }

            if (!near || corner.spot[0] == UINT32_MAX || corner.spot[1] == UINT32_MAX || corner.spot[2] == UINT32_MAX) {
                continue;
            }

            for (size_t n = 0; n < known.size(); n++) {
                bool before = false;

                for (uint32_t k = 0; k < 3; k++) {
                    uint32_t at[4];
                    float share[4];
                    corner.p[k] = place(known[n], homes[n], v[k]);

                    for (uint32_t c = 0; c < 4 && !before && without.Around(corner.p[k].y, corner.p[k].z, at, share); c++) {
                        before = skinAt[at[c]] > kNowhere && corner.p[k].x > skinAt[at[c]];
                    }
                }

                if (before) {
                    corners.push_back(corner);
                }
            }
        }
    }

    bool missed = true;

    for (uint32_t pass = 0; missed && pass < kClearPasses; pass++) {
        missed = false;

        for (const Corner& corner : corners) {
            constexpr int32_t parts = 4;

            for (int32_t a = 0; a <= parts; a++) {
                for (int32_t b = 0; a + b <= parts; b++) {
                    const float w[3] = {a / float(parts), b / float(parts), (parts - a - b) / float(parts)};
                    const C3Vector p = Add(Add(Mul(corner.p[0], w[0]), Mul(corner.p[1], w[1])), Mul(corner.p[2], w[2]));
                    uint32_t at[4];
                    float share[4], before = kNowhere, now = kNowhere, push = 0.0f;

                    if (!without.Around(p.y, p.z, at, share)) {
                        continue;
                    }

                    for (uint32_t k : at) {
                        before = std::max(before, skinAt[k]);
                        now = std::max(now, with.x[k]);
                    }

                    if (now == kNowhere || p.x < before) {
                        continue;
                    }

                    for (uint32_t k = 0; k < 3; k++) {
                        push += w[k] * spots[corner.spot[k]].push;
                    }

                    const float missing = now + std::min(p.x - before, kClear * size) - p.x - push;

                    if (missing > 0.0f) {
                        missed = true;
                        const float whole = w[0] * w[0] + w[1] * w[1] + w[2] * w[2];

                        for (uint32_t k = 0; k < 3; k++) {
                            Spot& spot = spots[corner.spot[k]];
                            spot.push = std::min(spot.push + missing * w[k] / whole, kPush * size);
                            spot.side = spot.side == 0.0f ? p.y : spot.side;
                        }
                    }
                }
            }
        }
    }

    for (uint32_t v = 0; v < vertexCount; v++) {
        const float weight = spotOf[v] == UINT32_MAX ? 0.0f : spots[spotOf[v]].push / (kPush * size) * 255.0f + 0.5f;

        if (weight >= kLeastWeight * 255.0f) {
            pushes[v] = {static_cast<uint8_t>(spots[spotOf[v]].side < 0.0f ? 1 : 0), static_cast<uint8_t>(std::min(weight, 255.0f))};
            any = true;
        }
    }

    if (any) {
        this->m_push = std::move(pushes);
        this->m_skin = bare;
        this->m_grown = std::move(with.x);
    }
}

void M2SoftRig::Skin(const M2Data& data, const M2SkinProfile& skin, uint32_t firstCombo, M2SoftEdits& edits) const {
    const uint32_t bones = data.m_bones.m_count;
    const uint32_t vertexCount = data.m_vertices.m_count;
    std::vector<uint8_t> wanted(vertexCount, 0);        // 1 + the part, or the parts and which of their pushes
    std::vector<uint8_t> refused(vertexCount, 0);
    std::vector<uint8_t> hair(vertexCount, 0), body(vertexCount, 0);

    const std::vector<float> even = this->m_kind == Chest ? EvenShares(*this, data, skin) : std::vector<float>();

    auto shareOf = [&](uint32_t part, uint32_t v) {
        const float share = Share(this->m_parts[part], this->m_kind, data.m_vertices[v].m_position) * OffThighs(*this, data.m_vertices[v]);
        return even.empty() || share <= 0.0f ? share : even[v];
    };

    auto usable = [&](const M2SkinSection& section) {
        return section.m_vertexCount && uint32_t(section.m_vertexStart) + section.m_vertexCount <= skin.m_vertices.m_count
            && uint32_t(section.m_boneComboIndex) + section.m_boneCount <= data.m_boneCombos.m_count;
    };

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];
        const bool shaped = usable(section) && Shaped(this->m_kind, section.m_skinSectionId) && section.m_boneCount + this->m_count <= kMaxPalette;
        const bool hangs = !this->m_push.empty() && usable(section) && Hangs(section.m_skinSectionId) && section.m_boneCount + this->m_count <= kMaxPalette;

        for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount && j < skin.m_vertices.m_count; j++) {
            const uint32_t v = skin.m_vertices[j];

            if (v >= vertexCount) {
                continue;
            }

            // One the skin draws as well stays skin, and is no hair.
            hair[v] |= hangs;
            body[v] |= !hangs;

            if (hangs) {
                if (this->m_push[v].weight) {
                    wanted[v] = static_cast<uint8_t>(1 + this->m_count + this->m_push[v].part);
                }

                continue;
            }

            if (!shaped) {
                refused[v] = 1;         // a vertex some other section draws too: its palette knows no part
                continue;
            }

            for (uint32_t part = 0; part < this->m_count; part++) {
                if (shareOf(part, v) >= kLeastWeight) {
                    wanted[v] = static_cast<uint8_t>(1 + part);
                }
            }
        }
    }

    // The place among its four a vertex gives to the part.
    std::vector<uint8_t> place(vertexCount, 0);

    for (uint32_t v = 0; v < vertexCount; v++) {
        const bool pushed = wanted[v] > this->m_count;

        if (!wanted[v] || refused[v] || (hair[v] && body[v])) {
            wanted[v] = 0;
            continue;
        }

        const M2Vertex& vertex = data.m_vertices[v];
        ubyte4 weights = vertex.m_weights, indices = vertex.m_indices;
        const uint32_t at = MakeRoom(weights);

        if (at == 4) {
            wanted[v] = 0;
            continue;
        }

        const float share = pushed ? 0.0f : shareOf(wanted[v] - 1, v);
        weights.b[at] = pushed ? this->m_push[v].weight : static_cast<uint8_t>(std::min(255.0f, std::max(1.0f, share * 255.0f + 0.5f)));
        indices.b[at] = static_cast<uint8_t>(bones + wanted[v] - 1);
        place[v] = static_cast<uint8_t>(at);
        edits.vertices.push_back({v, weights, indices});
    }

    std::vector<uint8_t> done(skin.m_vertices.m_count, 0);

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];

        if (!usable(section)) {
            continue;
        }

        // The skin names the parts, what hangs before it their pushes: never one section both.
        const uint32_t first = !this->m_push.empty() && Hangs(section.m_skinSectionId) ? this->m_count : 0;
        uint32_t influences = 0;

        for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
            const uint32_t v = skin.m_vertices[j];

            if (v < vertexCount && wanted[v] && !done[j]) {
                done[j] = 1;
                ubyte4 at = skin.m_bones[j];
                at.b[place[v]] = static_cast<uint8_t>(section.m_boneCount + wanted[v] - 1 - first);
                influences = std::max(influences, uint32_t(place[v]) + 1);
                edits.corners.push_back({j, at});
            }
        }

        if (!influences) {
            continue;
        }

        edits.sections.push_back({static_cast<uint16_t>(i), static_cast<uint16_t>(firstCombo + edits.boneCombos.size()),
            static_cast<uint16_t>(section.m_boneCount + this->m_count), static_cast<uint16_t>(std::max<uint32_t>(influences, section.m_boneInfluences))});

        for (uint32_t k = 0; k < section.m_boneCount; k++) {
            edits.boneCombos.push_back(data.m_boneCombos[section.m_boneComboIndex + k]);
        }

        for (uint32_t part = 0; part < this->m_count; part++) {
            edits.boneCombos.push_back(static_cast<uint16_t>(bones + first + part));
        }
    }
}

float CM2Soft::Away(uint32_t part) const {
    return part < M2SoftRig::kMaxParts && this->m_started ? Length(Sub(this->m_motion[part].pos, this->m_motion[part].target)) : 0.0f;
}

void CM2Soft::Apply(const CM2Model* model, const M2SoftRig& rig, C44Matrix* bones, const C44Matrix& root, const C44Matrix& view, const C44Matrix& viewInv) {
    const Feel& feel = kFeel[rig.m_kind];
    C44Matrix* out = bones + model->m_shared->m_data->m_bones.m_count;
    float grown = model->m_bodyShape.load(std::memory_order_relaxed);

    if (rig.m_kind == M2SoftRig::Bulge) {
        for (uint16_t cover : rig.m_covers) {
            const uint16_t copy = model->m_shared->m_clothRig->Partner(cover);

            if (model->m_skinSections[cover] || (copy != 0xFFFF && model->m_skinSections[copy])) {
                grown = 0.0f;           // under a robe, a tabard or a kilt: it would only poke through
                break;
            }
        }
    }

    if (!(grown > 0.0f)) {
        memset(static_cast<void*>(out), 0, sizeof(C44Matrix) * rig.Slots());
        this->m_started = false;
        return;
    }

    const float loose = M2SoftSettings::s_jiggle.load(std::memory_order_relaxed) * (0.5f + 0.5f * grown);

    // Where the root is in the world, from numbers that do not change while the camera turns (as CM2Cloth::Apply).
    const CM2Model* top = model;

    while (top->m_attachParent) {
        top = top->m_attachParent;
    }

    const C3Vector home(root.d0, root.d1, root.d2);
    C3Vector place(top->m_worldTransform.d0, top->m_worldTransform.d1, top->m_worldTransform.d2);

    if (top != model) {
        place = Add(place, Turn(Sub(home, C3Vector(top->m_matrixF4.d0, top->m_matrixF4.d1, top->m_matrixF4.d2)), viewInv));
    }

    const float scale = Length(C3Vector(root.a0, root.a1, root.a2)) * rig.m_size;
    const uint32_t now = model->m_scene->m_time;
    const float dt = static_cast<float>(now - this->m_time) * 0.001f;       // a clock set back: a very long pause
    const C3Vector moved = Sub(place, this->m_place);
    const bool fresh = !this->m_started || dt > kPause || !Finite(moved) || Dot(moved, moved) > kJump * kJump;
    this->m_time = now;
    this->m_place = place;
    this->m_started = true;

    if (fresh) {
        this->m_settled = false;
    }

    for (uint32_t i = 0; i < rig.m_count; i++) {
        const M2SoftRig::Part& part = rig.m_parts[i];
        const C44Matrix blend = Blend(part, bones);
        Motion& motion = this->m_motion[i];
        const C3Vector target = Turn(Sub(Move(part.tip, blend), home), viewInv);

        if (fresh) {
            motion.pos = target;
            motion.speed = C3Vector();
        } else if (dt > 0.0f) {
            const uint32_t steps = std::max(1u, static_cast<uint32_t>(ceilf(dt / kLongestStep - 0.01f)));
            const float h = dt / steps, k = feel.pulse * feel.pulse, c = 2.0f * feel.damping * feel.pulse;
            // How fast the body carries it through the world. All that moves it is that this changes.
            const C3Vector pace = Mul(Add(moved, Sub(target, motion.target)), 1.0f / dt);
            C3Vector away = Sub(motion.pos, motion.target);
            C3Vector drift = this->m_settled ? Sub(motion.speed, pace) : C3Vector();

            for (uint32_t step = 0; step < steps; step++) {
                // Implicit: stable at any frame rate.
                drift = Mul(Sub(drift, Mul(away, k * h)), 1.0f / (1.0f + c * h + k * h * h));
                away = Add(away, Mul(drift, h));
            }

            const float most = 2.0f * feel.most * scale, length = Length(away);

            if (length > most) {
                away = Mul(away, most / length);
                drift = Mul(drift, 0.5f);
            }

            motion.speed = Add(pace, drift);
            motion.pos = Add(target, away);
        }

        motion.target = target;

        if (!Finite(motion.pos) || !Finite(motion.speed)) {
            motion.pos = target;
            motion.speed = C3Vector();
        }

        C3Vector sway = Sub(motion.pos, target);
        const float length = Length(sway), most = feel.most * scale;
        sway = Turn(Mul(sway, feel.sway * loose / (1.0f + length / std::max(most, 1.0e-6f))), view);

        const C3Vector grow = Mul(feel.grow, grown);
        const C3Vector fixed = Turn(C3Vector(feel.shift.x * rig.m_bulk * grown - part.middle.x * grow.x, feel.shift.y * rig.m_bulk * grown - part.middle.y * grow.y,
            feel.shift.z * rig.m_bulk * grown - part.middle.z * grow.z), blend);
        C44Matrix& m = out[i];
        m.a0 = blend.a0 * grow.x; m.a1 = blend.a1 * grow.x; m.a2 = blend.a2 * grow.x; m.a3 = 0.0f;
        m.b0 = blend.b0 * grow.y; m.b1 = blend.b1 * grow.y; m.b2 = blend.b2 * grow.y; m.b3 = 0.0f;
        m.c0 = blend.c0 * grow.z; m.c1 = blend.c1 * grow.z; m.c2 = blend.c2 * grow.z; m.c3 = 0.0f;
        m.d0 = fixed.x + sway.x; m.d1 = fixed.y + sway.y; m.d2 = fixed.z + sway.z; m.d3 = 0.0f;

        if (!rig.m_push.empty()) {
            const C3Vector push = Add(Turn(C3Vector(kPush * rig.m_size * grown, 0.0f, 0.0f), blend), Mul(sway, kFollow));
            C44Matrix& p = out[rig.m_count + i];
            memset(static_cast<void*>(&p), 0, sizeof(C44Matrix));
            p.d0 = push.x; p.d1 = push.y; p.d2 = push.z;
        }
    }
    // The first frame does not know how fast the unit goes; the second does, and the parts start at that speed.
    if (!fresh && dt > 0.0f) {
        this->m_settled = true;
    }
}
