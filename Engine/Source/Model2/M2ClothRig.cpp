#include "Engine/Source/Model2/M2Cloth.h"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <map>
#include <queue>
#include <set>
#include <utility>

// Claude CLOTH: see M2Cloth.h. The rig: which parts of a character model swing, and the nodes they swing on. Worked out
// from the mesh alone, so it does for the stock models and the HD ones alike.

namespace {

constexpr uint32_t kHeadKeyBone = 6;
constexpr uint32_t kMaxPalette = 75;        // bones a section can have in the vertex shader
constexpr uint32_t kMaxNodes[M2ClothRig::Kinds] = {48, 64, 32, 32};
constexpr float kSpacing[M2ClothRig::Kinds] = {0.055f, 0.055f, 0.05f, 0.05f};     // in body sizes: no two nodes closer
constexpr float kFixed[M2ClothRig::Kinds] = {0.14f, 0.16f, 0.14f, 0.0f};          // the part of a sheet's height sewn on
constexpr float kLeastReach = 0.09f;        // in body sizes: hair hanging less than this stays as it is
constexpr float kBridge = 0.035f;           // in body sizes: separate strands this close hang together
constexpr float kApart = 0.2f;             // in body sizes: how far apart a wholly different set of bones puts two points
constexpr float kFar = FLT_MAX;

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

C3Vector Cross(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

float Length(const C3Vector& v) {
    return sqrtf(Dot(v, v));
}

C3Vector Unit(const C3Vector& v, const C3Vector& otherwise) {
    const float length = Length(v);
    return length > 1.0e-6f ? v * (1.0f / length) : otherwise;
}

struct Body {
    float size;             // 1 for a human man
    C3Vector head;          // the skull's middle and half extents
    C3Vector skull;
    float neck;             // the head joint's height
    float axis;             // x of the body's upright axis
};

// How differently two vertices follow the bones, 0 (alike) to 1.
float Unlike(const M2Vertex& a, const M2Vertex& b) {
    int32_t shared = 0;

    for (uint32_t i = 0; i < 4; i++) {
        for (uint32_t k = 0; k < 4 && a.m_weights.b[i]; k++) {
            if (b.m_weights.b[k] && a.m_indices.b[i] == b.m_indices.b[k]) {
                shared += std::min(a.m_weights.b[i], b.m_weights.b[k]);
                break;
            }
        }
    }

    return 1.0f - std::min(shared, 255) / 255.0f;
}

struct Edge {
    uint32_t to;
    float length;
};

// The mesh of one geoset, with the vertices that lie on the same spot joined.
struct Sheet {
    std::vector<C3Vector> spot;
    std::vector<uint32_t> source;                   // a vertex of the model's that lies there
    std::vector<uint32_t> spotOf;                   // by corner, in the order the sections list them
    std::vector<std::array<uint32_t, 3>> faces;
    std::vector<std::vector<Edge>> edges;
    std::vector<uint8_t> fixed;
};

uint64_t Cell(int32_t x, int32_t y, int32_t z) {
    return (static_cast<uint64_t>(static_cast<uint32_t>(x) & 0x1FFFFF) << 42)
        | (static_cast<uint64_t>(static_cast<uint32_t>(y) & 0x1FFFFF) << 21)
        | (static_cast<uint32_t>(z) & 0x1FFFFF);
}

int32_t Grid(float v, float size) {
    return static_cast<int32_t>(floorf(v / size));
}

// Points by the cell of a grid they are in; ones in the same cell are chained.
struct Cells {
    explicit Cells(size_t count) : head(64), next() {
        size_t size = 64;

        while (size < count * 2) {
            size *= 2;
        }

        this->head.assign(size, 0xFFFFFFFF);
        this->next.reserve(count);
    }

    size_t Slot(int32_t x, int32_t y, int32_t z) const {
        uint64_t h = Cell(x, y, z) * 0x9E3779B97F4A7C15ull;
        return static_cast<size_t>(h >> 32) & (this->head.size() - 1);
    }

    // The point's number is how many came before it. Cells may share a chain: whoever reads it looks at the distance.
    void Add(int32_t x, int32_t y, int32_t z) {
        uint32_t& first = this->head[this->Slot(x, y, z)];
        this->next.push_back(first);
        first = static_cast<uint32_t>(this->next.size() - 1);
    }

    uint32_t First(int32_t x, int32_t y, int32_t z) const {
        return this->head[this->Slot(x, y, z)];
    }

    std::vector<uint32_t> head, next;
};

Sheet MakeSheet(const M2Data& data, const M2SkinProfile& skin, const std::vector<uint16_t>& sections, float size) {
    Sheet sheet;
    std::vector<uint32_t> corner(skin.m_vertices.m_count, 0xFFFFFFFF);      // skin vertex -> spot
    const float weld = 0.0015f * size, cell = weld * 8.0f;
    size_t total = 0;

    for (uint16_t index : sections) {
        total += skin.m_skinSections[index].m_vertexCount;
    }

    Cells cells(total);

    for (uint16_t index : sections) {
        const M2SkinSection& section = skin.m_skinSections[index];

        for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
            const uint32_t vertex = skin.m_vertices[j];
            const C3Vector& p = data.m_vertices[vertex].m_position;
            uint32_t found = 0xFFFFFFFF;

            for (int32_t x = Grid(p.x - weld, cell); x <= Grid(p.x + weld, cell) && found == 0xFFFFFFFF; x++) {
                for (int32_t y = Grid(p.y - weld, cell); y <= Grid(p.y + weld, cell) && found == 0xFFFFFFFF; y++) {
                    for (int32_t z = Grid(p.z - weld, cell); z <= Grid(p.z + weld, cell) && found == 0xFFFFFFFF; z++) {
                        for (uint32_t spot = cells.First(x, y, z); spot != 0xFFFFFFFF; spot = cells.next[spot]) {
                            const C3Vector d = sheet.spot[spot] - p;

                            if (Dot(d, d) < weld * weld) {
                                found = spot;
                                break;
                            }
                        }
                    }
                }
            }

            if (found == 0xFFFFFFFF) {
                found = static_cast<uint32_t>(sheet.spot.size());
                sheet.spot.push_back(p);
                sheet.source.push_back(vertex);
                cells.Add(Grid(p.x, cell), Grid(p.y, cell), Grid(p.z, cell));
            }

            corner[j] = found;
            sheet.spotOf.push_back(found);
        }
    }

    sheet.edges.resize(sheet.spot.size());

    for (std::vector<Edge>& edges : sheet.edges) {
        edges.reserve(8);
    }

    auto join = [&](uint32_t a, uint32_t b) {
        if (a == b) {
            return;
        }

        for (const Edge& edge : sheet.edges[a]) {
            if (edge.to == b) {
                return;
            }
        }

        const float length = Length(sheet.spot[a] - sheet.spot[b]);
        sheet.edges[a].push_back({b, length});
        sheet.edges[b].push_back({a, length});
    };

    for (uint16_t index : sections) {
        const M2SkinSection& section = skin.m_skinSections[index];

        for (uint32_t i = 0; i + 2 < section.m_indexCount; i += 3) {
            uint32_t at[3];
            bool known = true;

            for (uint32_t k = 0; k < 3; k++) {
                const uint32_t j = skin.m_indices[section.IndexStart() + i + k];
                at[k] = j < corner.size() ? corner[j] : 0xFFFFFFFF;
                known = known && at[k] != 0xFFFFFFFF;
            }

            if (!known || at[0] == at[1] || at[1] == at[2] || at[0] == at[2]) {
                continue;
            }

            sheet.faces.push_back({at[0], at[1], at[2]});
            join(at[0], at[1]);
            join(at[1], at[2]);
            join(at[2], at[0]);
        }
    }

    // Strands that are not one mesh but lie together hang together (hair is made of many separate cards).
    std::vector<uint32_t> part(sheet.spot.size(), 0xFFFFFFFF);
    uint32_t parts = 0;

    for (uint32_t s = 0; s < sheet.spot.size(); s++) {
        if (part[s] != 0xFFFFFFFF) {
            continue;
        }

        std::vector<uint32_t> open{s};
        part[s] = parts;

        while (!open.empty()) {
            const uint32_t at = open.back();
            open.pop_back();

            for (const Edge& edge : sheet.edges[at]) {
                if (part[edge.to] == 0xFFFFFFFF) {
                    part[edge.to] = parts;
                    open.push_back(edge.to);
                }
            }
        }

        parts++;
    }

    if (parts > 1) {
        const float bridge = kBridge * size;
        Cells around(sheet.spot.size());

        for (const C3Vector& p : sheet.spot) {
            around.Add(Grid(p.x, bridge), Grid(p.y, bridge), Grid(p.z, bridge));
        }

        struct Bridge {
            uint32_t part;
            float length;
            uint32_t to;
        };

        std::vector<Bridge> best;

        for (uint32_t s = 0; s < sheet.spot.size(); s++) {
            const C3Vector p = sheet.spot[s];
            // One bridge to each other part, the shortest: a dense hairdo must not turn into a solid graph.
            best.clear();

            for (int32_t dx = -1; dx <= 1; dx++) {
                for (int32_t dy = -1; dy <= 1; dy++) {
                    for (int32_t dz = -1; dz <= 1; dz++) {
                        for (uint32_t other = around.First(Grid(p.x, bridge) + dx, Grid(p.y, bridge) + dy, Grid(p.z, bridge) + dz); other != 0xFFFFFFFF; other = around.next[other]) {
                            if (part[other] >= part[s]) {
                                continue;
                            }

                            const C3Vector d = sheet.spot[other] - p;
                            const float square = Dot(d, d);

                            if (square >= bridge * bridge) {
                                continue;
                            }

                            const auto have = std::find_if(best.begin(), best.end(), [&](const Bridge& bridge) { return bridge.part == part[other]; });

                            if (have == best.end()) {
                                best.push_back({part[other], square, other});
                            } else if (square < have->length) {
                                *have = {part[other], square, other};
                            }
                        }
                    }
                }
            }

            for (const Bridge& bridge : best) {
                join(s, bridge.to);
            }
        }
    }

    return sheet;
}

// Distance along the edges from the nearest start, and which start that is.
void Walk(const std::vector<std::vector<Edge>>& edges, const std::vector<uint32_t>& starts, std::vector<float>& distance,
          std::vector<uint32_t>& from, std::vector<uint32_t>* previous = nullptr) {
    using Entry = std::pair<float, uint32_t>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
    distance.assign(edges.size(), kFar);
    from.assign(edges.size(), 0xFFFFFFFF);

    if (previous) {
        previous->assign(edges.size(), 0xFFFFFFFF);
    }

    for (uint32_t i = 0; i < starts.size(); i++) {
        distance[starts[i]] = 0.0f;
        from[starts[i]] = i;
        open.push({0.0f, starts[i]});
    }

    while (!open.empty()) {
        const Entry at = open.top();
        open.pop();

        if (at.first > distance[at.second]) {
            continue;
        }

        for (const Edge& edge : edges[at.second]) {
            const float length = at.first + edge.length;

            if (length < distance[edge.to]) {
                distance[edge.to] = length;
                from[edge.to] = from[at.second];

                if (previous) {
                    (*previous)[edge.to] = at.second;
                }

                open.push({length, edge.to});
            }
        }
    }
}

bool FixedHair(const Body& body, const C3Vector& p) {
    const C3Vector d = p - body.head;
    const float x = d.x / body.skull.x, y = d.y / body.skull.y, z = d.z / body.skull.z;
    const float round = sqrtf(x * x + y * y + z * z);

    // What lies above the cheekbones is hairdo; below that, and what stands well clear of the back of the head, hangs.
    return z > -0.25f ? round < 1.9f || z > 0.35f : round < 0.95f;
}

// Tauren use the hair geosets for horns. Their mane is in the extra skin texture (8)
// on geoset zero. The stock tail and hooves can use the same texture below the waist.
bool ManeSection(const M2Data& data, const M2SkinProfile& skin, uint32_t index, const Body& body) {
    const M2SkinSection& section = skin.m_skinSections[index];
    if (section.m_skinSectionId != 0) {
        return false;
    }

    for (uint32_t i = 0; i < skin.m_batches.m_count; i++) {
        const M2Batch& batch = skin.m_batches[i];
        if (batch.m_skinSectionIndex != index || !batch.m_textureCount || batch.m_textureComboIndex >= data.m_textureCombos.m_count) {
            continue;
        }
        const uint16_t texture = data.m_textureCombos[batch.m_textureComboIndex];
        if (texture >= data.m_textures.m_count || data.m_textures[texture].m_type != 8) {
            continue;
        }
        for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
            if (data.m_vertices[skin.m_vertices[j]].m_position.z > body.neck) {
                return true;
            }
        }
    }
    return false;
}

void FixSheet(Sheet& sheet, M2ClothRig::Kind kind, const Body& body, bool mane) {
    float top = -FLT_MAX, bottom = FLT_MAX;

    for (const C3Vector& p : sheet.spot) {
        top = std::max(top, p.z);
        bottom = std::min(bottom, p.z);
    }

    const float height = top - bottom;
    sheet.fixed.resize(sheet.spot.size());

    for (uint32_t s = 0; s < sheet.spot.size(); s++) {
        const C3Vector& p = sheet.spot[s];

        if (mane) {
            // Keep the crest and face on their bones. The HD tail shares this very section.
            sheet.fixed[s] = p.z >= top - 0.17f * body.size || p.x >= -0.12f * body.size || p.z <= 1.34f * body.size;
        } else if (kind == M2ClothRig::Hair) {
            sheet.fixed[s] = FixedHair(body, p);
        } else {
            sheet.fixed[s] = p.z > top - kFixed[kind] * height
                // A cape's clasp and collar, around the front of the shoulders.
                || (kind == M2ClothRig::Cape && p.x > body.axis && p.z > top - 0.35f * height);
        }
    }
}

bool MeasureBody(const M2Data& data, const M2SkinProfile& skin, Body& body) {
    if (kHeadKeyBone >= data.m_boneIndicesById.m_count) {
        return false;
    }

    const uint16_t head = data.m_boneIndicesById[kHeadKeyBone];

    if (head >= data.m_bones.m_count) {
        return false;
    }

    const C3Vector& pivot = data.m_bones[head].m_pivot;

    if (!(pivot.z > 0.2f) || pivot.z > 20.0f) {
        return false;
    }

    body.size = pivot.z / 1.84f;
    body.neck = pivot.z;
    std::vector<uint8_t> below(data.m_bones.m_count, 0);

    for (uint32_t b = 0; b < data.m_bones.m_count; b++) {
        const uint16_t parent = data.m_bones[b].m_parentIndex;
        below[b] = b == head || (parent < b && below[parent]);
    }

    C3Vector low(FLT_MAX, FLT_MAX, FLT_MAX), high(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    uint32_t count = 0;

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];

        if (section.m_skinSectionId != 0) {
            continue;
        }

        for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
            const M2Vertex& vertex = data.m_vertices[skin.m_vertices[j]];
            uint32_t weight = 0;

            for (uint32_t k = 0; k < 4; k++) {
                weight += vertex.m_indices.b[k] < below.size() && below[vertex.m_indices.b[k]] ? vertex.m_weights.b[k] : 0;
            }

            if (weight > 200) {
                low.Minimize(vertex.m_position);
                high.Maximize(vertex.m_position);
                count++;
            }
        }
    }

    if (count < 12) {
        return false;
    }

    // The face reaches further forward than the skull, a nose or a beard further down.
    body.skull = C3Vector(0.5f * (high.x - low.x), std::min(0.5f * (high.y - low.y), 0.16f * body.size), 0.5f * (high.z - low.z));
    body.skull.Maximize(C3Vector(0.06f * body.size, 0.06f * body.size, 0.08f * body.size));
    body.head = C3Vector(0.5f * (high.x + low.x), 0.0f, 0.5f * (high.z + low.z));
    body.axis = pivot.x;
    return true;
}

// The thighs and shins, for a cape to swing against: bones that carry the body's own mesh below the hips.
void FindLegs(const M2Data& data, const M2SkinProfile& skin, const Body& body, std::vector<M2ClothRig::Limb>& limbs) {
    const uint32_t count = data.m_bones.m_count;
    std::vector<std::vector<uint32_t>> carried(count);

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];
        const uint32_t geoset = section.m_skinSectionId;

        if (geoset != 0 && geoset != 1301 && geoset != 501) {
            continue;
        }

        for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++) {
            const uint32_t v = skin.m_vertices[j];
            const M2Vertex& vertex = data.m_vertices[v];

            for (uint32_t k = 0; k < 4; k++) {
                if (vertex.m_weights.b[k] > 140 && vertex.m_indices.b[k] < count && vertex.m_position.z < 0.62f * body.neck) {
                    carried[vertex.m_indices.b[k]].push_back(v);
                }
            }
        }
    }

    for (uint32_t b = 0; b < count && limbs.size() < 8; b++) {
        if (carried[b].size() < 8) {
            continue;
        }

        const C3Vector& from = data.m_bones[b].m_pivot;
        float low = FLT_MAX;
        C3Vector middle;

        for (uint32_t v : carried[b]) {
            low = std::min(low, data.m_vertices[v].m_position.z);
            middle += data.m_vertices[v].m_position;
        }

        middle = middle * (1.0f / carried[b].size());

        // A leg is off to one side, hangs from its joint and is longer than it is thick; feet and arms are not.
        if (fabsf(middle.y) < 0.03f * body.size || from.z > 0.64f * body.neck || from.z - low < 0.12f * body.neck || middle.z > from.z) {
            continue;
        }

        C3Vector along = Unit(middle - from, C3Vector(0.0f, 0.0f, -1.0f));

        if (along.z > -0.7f) {
            continue;
        }

        const C3Vector to = from + along * ((from.z - low) / -along.z);
        float sum = 0.0f;

        for (uint32_t v : carried[b]) {
            const C3Vector d = data.m_vertices[v].m_position - from;
            sum += Length(d - along * Dot(d, along));
        }

        limbs.push_back({static_cast<uint16_t>(b), from, to, std::min(sum / carried[b].size(), 0.16f * body.size)});
    }
}

bool KindOf(uint32_t geoset, M2ClothRig::Kind& kind) {
    if (geoset >= 1502 && geoset < 1600) {
        kind = M2ClothRig::Cape;
    } else if (geoset >= 1302 && geoset < 1400) {
        kind = M2ClothRig::Skirt;
    } else if (geoset >= 1202 && geoset < 1300) {
        kind = M2ClothRig::Tabard;
    } else if (geoset > 0 && geoset < 100) {
        kind = M2ClothRig::Hair;
    } else {
        return false;
    }

    return true;
}

// Spreads the nodes over the sheet: some where it is sewn on, the rest over what hangs, each as far as it gets from
// the ones before. A small mesh gets one on every spot.
template <class Distance>
std::vector<uint32_t> Spread(const Sheet& sheet, const std::vector<float>& reach, uint32_t most, float spacing, Distance distance) {
    std::vector<uint32_t> border, hanging, chosen;

    for (uint32_t s = 0; s < sheet.spot.size(); s++) {
        if (reach[s] == kFar) {
            continue;
        }

        if (!sheet.fixed[s]) {
            hanging.push_back(s);
            continue;
        }

        for (const Edge& edge : sheet.edges[s]) {
            if (!sheet.fixed[edge.to]) {
                border.push_back(s);
                break;
            }
        }
    }

    if (border.empty() || hanging.empty()) {
        return chosen;
    }

    std::vector<float> away(sheet.spot.size(), kFar);

    auto choose = [&](const std::vector<uint32_t>& from, uint32_t limit, float least) {
        while (chosen.size() < limit) {
            uint32_t best = 0xFFFFFFFF;
            float farthest = least;

            for (uint32_t s : from) {
                if (away[s] > farthest) {
                    farthest = away[s];
                    best = s;
                }
            }

            if (best == 0xFFFFFFFF) {
                break;
            }

            chosen.push_back(best);

            for (uint32_t s = 0; s < sheet.spot.size(); s++) {
                away[s] = std::min(away[s], distance(s, best));
            }
        }
    };

    const float least = border.size() + hanging.size() <= most ? 0.0f : spacing;
    choose(border, std::max<uint32_t>(3, std::min<uint32_t>(most / 4, static_cast<uint32_t>(border.size()))), least);
    choose(hanging, most, least);
    return chosen;
}

}

uint32_t M2ClothRig::SlotCount() const {
    uint32_t count = this->m_soft.Slots();

    for (uint32_t slots : this->m_slots) {
        count += slots;
    }

    return count;
}

uint16_t M2ClothRig::Partner(uint32_t section) const {
    return section < this->m_partner.size() ? this->m_partner[section] : 0xFFFF;
}

M2ClothRig* M2ClothRig::Build(const M2Data& data, const M2SkinProfile& skin, M2ClothMesh& mesh, const M2SoftRig* soft) {
    Body body;
    const uint32_t sectionCount = skin.m_skinSections.m_count;

    if (data.m_bones.m_count < 2 || data.m_bones.m_count > 0x4000 || !MeasureBody(data, skin, body)) {
        return nullptr;
    }

    const bool tauren = data.m_name.m_count >= 6 && (!std::memcmp(data.m_name.Data(), "Tauren", 6) || !std::memcmp(data.m_name.Data(), "tauren", 6));
    std::map<uint32_t, std::vector<uint16_t>> geosets;

    for (uint32_t i = 0; i < sectionCount; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];
        Kind kind;

        if (!section.m_vertexCount || !section.m_indexCount || uint32_t(section.m_vertexStart) + section.m_vertexCount > skin.m_vertices.m_count) {
            continue;
        }
        if (tauren && section.m_skinSectionId < 100) {
            if (ManeSection(data, skin, i, body)) {
                geosets[0].push_back(static_cast<uint16_t>(i));
            }
        } else if (KindOf(section.m_skinSectionId, kind)) {
            geosets[section.m_skinSectionId].push_back(static_cast<uint16_t>(i));
        }
    }

    M2ClothRig* rig = new M2ClothRig();
    rig->m_size = body.size;

    if (soft) {
        rig->m_soft = *soft;
    }

    rig->m_firstSlot = data.m_bones.m_count + rig->m_soft.Slots();
    rig->m_partner.assign(sectionCount, 0xFFFF);

    // First what each piece looks like; its place among the slots depends on them all.
    struct Draft {
        Piece piece;
        Sheet sheet;
        std::vector<uint32_t> chosen;
        std::vector<uint32_t> cell;         // spot -> node
        std::vector<uint8_t> bound;         // spot: keeps its bones
        std::vector<std::set<uint16_t>> beside;
    };

    std::vector<Draft> drafts;

    for (const auto& geoset : geosets) {
        Draft draft;
        const bool mane = geoset.first == 0;
        if (mane) {
            draft.piece.kind = Hair;
        } else {
            KindOf(geoset.first, draft.piece.kind);
        }
        draft.piece.geoset = geoset.first;
        draft.piece.sections = geoset.second;
        const Kind kind = draft.piece.kind;
        draft.sheet = MakeSheet(data, skin, geoset.second, body.size);
        Sheet& sheet = draft.sheet;
        FixSheet(sheet, kind, body, mane);

        std::vector<uint32_t> fixed;

        for (uint32_t s = 0; s < sheet.spot.size(); s++) {
            if (sheet.fixed[s]) {
                fixed.push_back(s);
            }
        }

        std::vector<float> reach;
        std::vector<uint32_t> from;
        Walk(sheet.edges, fixed, reach, from);
        float longest = 0.0f;

        for (float r : reach) {
            longest = r < kFar ? std::max(longest, r) : longest;
        }

        if (fixed.empty() || longest < kLeastReach * body.size) {
            continue;
        }

        // The fixed vertices keep their bones, and those share the section's palette with the nodes.
        draft.bound.resize(sheet.spot.size());

        for (uint32_t s = 0; s < sheet.spot.size(); s++) {
            draft.bound[s] = sheet.fixed[s] || reach[s] == kFar;
        }

        uint32_t bones = 0;
        uint32_t corner = 0;

        for (uint16_t index : geoset.second) {
            const M2SkinSection& section = skin.m_skinSections[index];
            std::set<uint8_t> used;

            for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++, corner++) {
                if (draft.bound[sheet.spotOf[corner]]) {
                    const M2Vertex& vertex = data.m_vertices[skin.m_vertices[j]];

                    for (uint32_t k = 0; k < 4; k++) {
                        if (vertex.m_weights.b[k]) {
                            used.insert(skin.m_bones[j].b[k]);
                        }
                    }
                }
            }

            bones = std::max<uint32_t>(bones, static_cast<uint32_t>(used.size()));
        }

        bones += rig->m_soft.Slots() - rig->m_soft.m_count;     // the pushes a chest gives what lies on it

        if (bones + 8 > kMaxPalette) {
            continue;
        }

        // Nodes belong where the cloth bends: two points that follow different bones count as far apart, however close.
        auto apart = [&](uint32_t a, uint32_t b) {
            return Length(sheet.spot[a] - sheet.spot[b])
                + kApart * body.size * Unlike(data.m_vertices[sheet.source[a]], data.m_vertices[sheet.source[b]]);
        };

        const uint32_t budget = mane ? 16u : kMaxNodes[kind];
        draft.chosen = Spread(sheet, reach, std::min(budget, kMaxPalette - bones), kSpacing[kind] * body.size, apart);

        if (draft.chosen.size() < 4) {
            continue;
        }

        std::vector<std::vector<Edge>> felt = sheet.edges;

        for (uint32_t s = 0; s < felt.size(); s++) {
            for (Edge& edge : felt[s]) {
                edge.length = apart(s, edge.to);
            }
        }

        std::vector<float> unused;
        Walk(felt, draft.chosen, unused, draft.cell);

        for (uint32_t s = 0; s < sheet.spot.size(); s++) {
            draft.bound[s] |= draft.cell[s] == 0xFFFFFFFF;      // a strand no node lies on
        }

        // The nodes, and which lie side by side: their cells touch.
        Piece& piece = draft.piece;
        piece.nodes.resize(draft.chosen.size());
        draft.beside.resize(draft.chosen.size());
        bool swings = false;

        for (uint32_t n = 0; n < draft.chosen.size(); n++) {
            const uint32_t spot = draft.chosen[n];
            const M2Vertex& vertex = data.m_vertices[sheet.source[spot]];
            Node& node = piece.nodes[n];
            float total = 0.0f;
            node.bind = sheet.spot[spot];
            node.faced = false;
            node.reach = sheet.fixed[spot] ? 0.0f : kFar;
            node.push = rig->m_soft.m_push.empty() ? 0.0f : rig->m_soft.m_push[sheet.source[spot]].weight / 255.0f;

            for (uint32_t k = 0; k < 4; k++) {
                node.bone[k] = vertex.m_indices.b[k] < data.m_bones.m_count ? vertex.m_indices.b[k] : 0;
                node.weight[k] = static_cast<float>(vertex.m_weights.b[k]);
                total += node.weight[k];
            }

            for (float& weight : node.weight) {
                weight = total > 0.0f ? weight / total : 0.25f;
            }

            node.out = C3Vector(node.bind.x - body.axis, node.bind.y, 0.0f);
            node.out = Unit(node.out, C3Vector(-1.0f, 0.0f, 0.0f));
        }

        for (uint32_t s = 0; s < sheet.spot.size(); s++) {
            for (const Edge& edge : sheet.edges[s]) {
                const uint32_t a = draft.cell[s], b = draft.cell[edge.to];

                if (a != b && a != 0xFFFFFFFF && b != 0xFFFFFFFF) {
                    draft.beside[a].insert(static_cast<uint16_t>(b));
                    draft.beside[b].insert(static_cast<uint16_t>(a));
                }
            }
        }

        std::vector<std::vector<Edge>> graph(piece.nodes.size());
        std::vector<uint32_t> anchors;

        for (uint32_t n = 0; n < piece.nodes.size(); n++) {
            for (uint16_t other : draft.beside[n]) {
                graph[n].push_back({other, Length(piece.nodes[n].bind - piece.nodes[other].bind)});
            }

            if (piece.nodes[n].reach == 0.0f) {
                anchors.push_back(n);
            }
        }

        std::vector<float> distance;
        std::vector<uint32_t> anchor, previous;
        Walk(graph, anchors, distance, anchor, &previous);
        piece.length = 0.0f;

        for (uint32_t n = 0; n < piece.nodes.size(); n++) {
            Node& node = piece.nodes[n];

            if (distance[n] == kFar || distance[n] == 0.0f) {
                node.reach = 0.0f;                          // nothing to hang from: it stays where the animation has it
                node.anchor = node.up = static_cast<uint16_t>(n);
            } else {
                node.reach = distance[n];
                node.anchor = static_cast<uint16_t>(anchors[anchor[n]]);
                node.up = static_cast<uint16_t>(previous[n]);
                piece.length = std::max(piece.length, node.reach);
                swings = true;
            }
        }

        if (!swings) {
            continue;
        }

        for (uint32_t n = 0; n < piece.nodes.size(); n++) {
            for (uint16_t other : draft.beside[n]) {
                if (other > n && (piece.nodes[n].reach > 0.0f || piece.nodes[other].reach > 0.0f)) {
                    piece.links.push_back({static_cast<uint16_t>(n), other, false});
                }
            }
        }

        std::set<std::pair<uint16_t, uint16_t>> bends;

        for (uint32_t n = 0; n < piece.nodes.size(); n++) {
            for (uint16_t a : draft.beside[n]) {
                for (uint16_t b : draft.beside[n]) {
                    if (a >= b || draft.beside[a].count(b) || (piece.nodes[a].reach == 0.0f && piece.nodes[b].reach == 0.0f)) {
                        continue;
                    }

                    const C3Vector to = Unit(piece.nodes[a].bind - piece.nodes[n].bind, C3Vector());
                    const C3Vector fro = Unit(piece.nodes[b].bind - piece.nodes[n].bind, C3Vector());

                    if (Dot(to, fro) < -0.86f && bends.insert({a, b}).second) {
                        piece.links.push_back({a, b, true});
                    }
                }
            }
        }

        std::set<std::array<uint16_t, 3>> faces;

        for (const auto& face : sheet.faces) {
            uint16_t a = static_cast<uint16_t>(draft.cell[face[0]]);
            uint16_t b = static_cast<uint16_t>(draft.cell[face[1]]);
            uint16_t c = static_cast<uint16_t>(draft.cell[face[2]]);

            if (a == 0xFFFF || b == 0xFFFF || c == 0xFFFF || a == b || b == c || a == c || kind == Hair) {
                continue;
            }

            std::array<uint16_t, 3> key{a, b, c};
            std::sort(key.begin(), key.end());

            if (!faces.insert(key).second) {
                continue;
            }

            const C3Vector normal = Cross(piece.nodes[b].bind - piece.nodes[a].bind, piece.nodes[c].bind - piece.nodes[a].bind);
            const C3Vector out = piece.nodes[a].out + piece.nodes[b].out + piece.nodes[c].out;
            piece.faces.push_back(Dot(normal, out) >= 0.0f ? Face{a, b, c} : Face{a, c, b});
            piece.nodes[a].faced = piece.nodes[b].faced = piece.nodes[c].faced = true;
        }

        rig->m_slots[kind] = std::max(rig->m_slots[kind], static_cast<uint32_t>(piece.nodes.size()));
        drafts.push_back(std::move(draft));
    }

    if (drafts.empty()) {
        delete rig;
        return nullptr;
    }

    for (uint32_t kind = 1; kind < Kinds; kind++) {
        rig->m_slot[kind] = rig->m_slot[kind - 1] + rig->m_slots[kind - 1];
    }

    FindLegs(data, skin, body, rig->m_limbs);

    // Now the copies.
    const uint32_t firstVertex = data.m_vertices.m_count;
    const uint32_t firstSkinVertex = skin.m_vertices.m_count;
    const uint32_t firstIndex = skin.m_indices.m_count;
    const uint32_t firstCombo = data.m_boneCombos.m_count;

    for (Draft& draft : drafts) {
        Piece& piece = draft.piece;
        const uint32_t slot = rig->m_firstSlot + rig->m_slot[piece.kind];
        uint32_t corner = 0;

        auto apart = [&](uint32_t spot, uint32_t node) {
            return Length(draft.sheet.spot[spot] - piece.nodes[node].bind)
                + kApart * body.size * Unlike(data.m_vertices[draft.sheet.source[spot]], data.m_vertices[draft.sheet.source[draft.chosen[node]]]);
        };

        for (uint16_t index : piece.sections) {
            const M2SkinSection& section = skin.m_skinSections[index];
            M2SkinSection copy = section;
            std::vector<uint16_t> palette;
            const size_t vertexMark = mesh.vertices.size();
            const size_t comboMark = mesh.boneCombos.size();

            if (firstSkinVertex + vertexMark + section.m_vertexCount > 0xFFFF || firstVertex + vertexMark + section.m_vertexCount > 0xFFFF
                || firstCombo + comboMark + kMaxPalette > 0xFFFF || sectionCount + mesh.sections.size() >= 0xFFFF) {
                corner += section.m_vertexCount;
                continue;                   // the mesh is full: this piece stays as it was
            }

            auto entry = [&](uint16_t bone) {
                const auto found = std::find(palette.begin(), palette.end(), bone);

                if (found != palette.end()) {
                    return static_cast<uint8_t>(found - palette.begin());
                }

                palette.push_back(bone);
                return static_cast<uint8_t>(palette.size() - 1);
            };

            uint32_t influences = 1;
            std::vector<std::pair<float, uint32_t>> around;

            for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount; j++, corner++) {
                M2Vertex vertex = data.m_vertices[skin.m_vertices[j]];
                const uint32_t spot = draft.sheet.spotOf[corner];
                ubyte4 at = {};

                if (draft.bound[spot]) {
                    for (uint32_t k = 0; k < 4; k++) {
                        if (vertex.m_weights.b[k]) {
                            at.b[k] = entry(data.m_boneCombos[section.m_boneComboIndex + skin.m_bones[j].b[k]]);
                            influences = std::max(influences, k + 1);
                        }
                    }
                } else {
                    // The nodes around it, the nearer the more; its own alone where one sits on it.
                    const uint32_t own = draft.cell[spot];
                    around.assign(1, {apart(spot, own), own});

                    for (uint16_t other : draft.beside[own]) {
                        around.push_back({apart(spot, other), other});
                    }

                    std::sort(around.begin(), around.end());
                    float share[4] = {1.0f, 0.0f, 0.0f, 0.0f};
                    const uint32_t count = std::min<uint32_t>(4, static_cast<uint32_t>(around.size()));

                    if (around[0].first > 1.0e-4f * body.size && count > 1) {
                        const float edge = around.size() > 4 ? around[4].first : around[count - 1].first * 1.25f;
                        float total = 0.0f;

                        for (uint32_t k = 0; k < count; k++) {
                            const float w = std::max(0.0f, 1.0f / around[k].first - 1.0f / edge);
                            share[k] = w * w;
                            total += share[k];
                        }

                        for (float& w : share) {
                            w = total > 0.0f ? w / total : 0.0f;
                        }

                        if (!(total > 0.0f)) {
                            share[0] = 1.0f;
                        }
                    }

                    int32_t left = 255;

                    for (uint32_t k = 4; k-- > 0;) {
                        const int32_t w = k ? std::min(left, static_cast<int32_t>(share[k] * 255.0f + 0.5f)) : left;
                        vertex.m_weights.b[k] = static_cast<uint8_t>(w);
                        left -= w;

                        if (w) {
                            at.b[k] = entry(static_cast<uint16_t>(slot + around[k].second));
                            influences = std::max(influences, k + 1);
                        }
                    }
                }

                // Claude SOFT: what lies on a chest gives way to it, swinging or not.
                if (!rig->m_soft.m_push.empty() && rig->m_soft.m_push[skin.m_vertices[j]].weight) {
                    const M2SoftRig::Push& push = rig->m_soft.m_push[skin.m_vertices[j]];
                    const uint32_t place = M2SoftRig::MakeRoom(vertex.m_weights);

                    if (place < 4) {
                        vertex.m_weights.b[place] = push.weight;
                        at.b[place] = entry(static_cast<uint16_t>(data.m_bones.m_count + rig->m_soft.m_count + push.part));
                        influences = std::max(influences, place + 1);
                    }
                }

                mesh.skinVertices.push_back(static_cast<uint16_t>(firstVertex + mesh.vertices.size()));
                mesh.skinBones.push_back(at);
                mesh.vertices.push_back(vertex);
            }

            if (palette.empty() || palette.size() > kMaxPalette) {
                mesh.vertices.resize(vertexMark);
                mesh.skinVertices.resize(vertexMark);
                mesh.skinBones.resize(vertexMark);
                continue;
            }

            copy.m_vertexStart = static_cast<uint16_t>(firstSkinVertex + vertexMark);
            copy.m_boneComboIndex = static_cast<uint16_t>(firstCombo + comboMark);
            copy.m_boneCount = static_cast<uint16_t>(palette.size());
            copy.m_boneInfluences = static_cast<uint16_t>(influences);
            copy.m_skinSectionId = kM2ClothSection | (section.m_skinSectionId & 0xFFFF);
            copy.SetIndexStart(firstIndex + static_cast<uint32_t>(mesh.skinIndices.size()));
            mesh.boneCombos.insert(mesh.boneCombos.end(), palette.begin(), palette.end());

            for (uint32_t i = 0; i < section.m_indexCount; i++) {
                mesh.skinIndices.push_back(static_cast<uint16_t>(skin.m_indices[section.IndexStart() + i] - section.m_vertexStart + copy.m_vertexStart));
            }

            const uint16_t place = static_cast<uint16_t>(sectionCount + mesh.sections.size());
            mesh.sections.push_back(copy);
            rig->m_partner.push_back(index);
            rig->m_partner[index] = place;
            piece.copies.push_back(place);

            for (uint32_t b = 0; b < skin.m_batches.m_count; b++) {
                if (skin.m_batches[b].m_skinSectionIndex == index) {
                    M2Batch batch = skin.m_batches[b];
                    batch.m_skinSectionIndex = place;
                    mesh.batches.push_back(batch);
                }
            }
        }

        // A geoset only partly copied would tear.
        if (piece.copies.size() == piece.sections.size()) {
            rig->m_pieces.push_back(std::move(piece));
        }
    }

    if (rig->m_pieces.empty()) {
        delete rig;
        mesh = M2ClothMesh();
        return nullptr;
    }

    return rig;
}
