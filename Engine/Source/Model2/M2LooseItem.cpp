#include "Engine/Source/Model2/M2LooseItem.h"
#include <algorithm>
#include <cmath>
#include <emmintrin.h>
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Shared.h"

// Claude LOOSE: see M2LooseItem.h.

uint32_t CM2LooseItem::s_active = 0;
uint32_t CM2LooseItem::s_count = 0;
uint32_t CM2LooseItem::s_frameRays = CM2LooseItem::kFrameRays;

namespace {

constexpr float kStep = 1.0f / 120.0f;
constexpr uint32_t kIterations = 8;
constexpr uint32_t kGroundBudget = 6;       // ground rays a frame for one item, where all of them together leave it so many
constexpr float kSampleReach = 0.12f;       // yd: a point this far from where its ground was looked up looks again,
constexpr float kSlowReach = 0.03f;         // or this far as it comes to rest
constexpr float kStepUp = 0.3f;             // yd: higher than this above a point and the unit, it is a rail or a beam, not the ground
constexpr float kDrop = 0.6f;               // yd: lower than this below the unit, and 45 degrees down, is past a ledge
constexpr float kSunkUnit = 0.7f;           // yd: a unit may stand this far inside the floor it is seen on,
constexpr float kRaisedUnit = 1.2f;         // and a thrown one may end up this far over it, on the slant of a wall
constexpr float kWallSide = 0.15f;          // yd aside; ground that falls off by more than kWallDrop there is no place to lie on
constexpr float kWallDrop = 0.33f;          // yd: 65 degrees, and more than a step of a staircase
constexpr uint32_t kWallTries = 8;
constexpr float kFlat = 0.77f;              // a flat thing at rest lies within 40 degrees of flat,
constexpr float kFlatShare = 0.8f;          // and flat is what is thinner than it is wide; a shield bent around the arm can be half as deep
constexpr float kTipSpin = 3.0f;            // rad/s to tip it over,
constexpr float kTipTime = 0.25f;           // s at a time
constexpr uint32_t kTips = 3;
constexpr float kMinHalf = 0.05f;           // yd: the box is never thinner than this for its inertia (a blade would spin like a drill)
constexpr float kMaxSize = 8.0f;            // yd: half the longest side
constexpr float kSlop = 0.004f;             // yd it may sink in before it is lifted out
constexpr float kLiftSpeed = 3.0f;          // yd/s: how fast it is lifted out of the ground
constexpr float kCarrySpeed = 0.6f;         // yd/s: the anchor moving faster than this takes the item along
constexpr float kSlideSpeed = 4.0f;         // yd/s: as its unit lands it goes on no faster than this
constexpr float kFallSpeed = 10.0f;         // and falls no faster
constexpr float kFlightDrag = 2.5f;         // 1/s: how fast it stops drifting off from a unit in flight
constexpr float kTireAge = 1.5f;            // s: from here on it takes less and less to hold it
constexpr float kTireTime = 2.5f;           // s until it is quite tired
constexpr float kFlightSlack = 1.5f;        // yd past its reach while the unit flies
constexpr float kPullSpeed = 3.0f;          // yd/s back towards the unit from a place it may not lie at
constexpr float kNudgeSpeed = 1.5f;         // and from the very edge of a ledge
constexpr float kSlipSpeed = 2.0f;          // yd/s off the side of a wall,
constexpr float kSlipTime = 0.2f;           // s at a time
constexpr float kJump = 4.0f;               // yd in one frame: the unit was put somewhere else
constexpr float kMaxSpeed = 25.0f;
constexpr float kMaxSpin = 14.0f;           // rad/s
constexpr float kSettleSpeed = 2.0f;        // yd/s down to the ground when its time is up
constexpr float kMaxAge = 5.5f;             // s, not counting its unit's flight

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

C3Vector Cross(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

float Len(const C3Vector& a) {
    return sqrtf(Dot(a, a));
}

bool Unit(const C3Vector& a, C3Vector& out) {
    const float len = Len(a);
    if (!(len > 1.0e-6f)) return false;
    out = a * (1.0f / len);
    return true;
}

bool Finite(const C3Vector& a) {
    return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}

C3Vector Limit(const C3Vector& a, float most) {
    const float len = Len(a);
    return len > most ? a * (most / len) : a;
}

// The mesh without its glows: a section that some batch draws solid. All of it where nothing is.
void SolidVertices(const CM2Shared* shared, std::vector<C3Vector>& out) {
    const M2Data* data = shared->m_data;
    const M2SkinProfile* skin = shared->m_skinData;

    if (skin) {
        std::vector<uint8_t> solid(skin->m_skinSections.m_count, 0);

        for (uint32_t i = 0; i < skin->m_batches.m_count; i++) {
            const M2Batch& batch = skin->m_batches[i];

            if (batch.m_skinSectionIndex < solid.size() && batch.m_materialIndex < data->m_materials.m_count
                && data->m_materials[batch.m_materialIndex].m_blendMode <= 1) {
                solid[batch.m_skinSectionIndex] = 1;
            }
        }

        for (uint32_t i = 0; i < solid.size(); i++) {
            const M2SkinSection& section = skin->m_skinSections[i];

            for (uint32_t j = section.m_vertexStart; solid[i] && j < uint32_t(section.m_vertexStart) + section.m_vertexCount && j < skin->m_vertices.m_count; j++) {
                const uint32_t vertex = skin->m_vertices[j];

                if (vertex < data->m_vertices.m_count) {
                    out.push_back(data->m_vertices[vertex].m_position);
                }
            }
        }
    }

    if (out.size() < 4) {
        out.clear();

        for (uint32_t i = 0; i < data->m_vertices.m_count; i++) {
            out.push_back(data->m_vertices[i].m_position);
        }
    }
}

// The vertices told from the item's middle, four at a time: a crowd's weapons are all looked through in one frame.
struct Hull {
    std::vector<__m128> x, y, z;

    void Fill(const std::vector<C3Vector>& mesh, const C3Vector& middle) {
        const size_t count = (mesh.size() + 3) / 4;
        this->x.resize(count);
        this->y.resize(count);
        this->z.resize(count);

        for (size_t i = 0; i < count; i++) {
            alignas(16) float at[3][4];

            for (size_t k = 0; k < 4; k++) {
                const C3Vector& vertex = mesh[std::min(i * 4 + k, mesh.size() - 1)];
                at[0][k] = vertex.x - middle.x;
                at[1][k] = vertex.y - middle.y;
                at[2][k] = vertex.z - middle.z;
            }

            this->x[i] = _mm_load_ps(at[0]);
            this->y[i] = _mm_load_ps(at[1]);
            this->z[i] = _mm_load_ps(at[2]);
        }
    }

    // The farthest one that way.
    C3Vector Farthest(const C3Vector& towards) const {
        const __m128 dx = _mm_set1_ps(towards.x), dy = _mm_set1_ps(towards.y), dz = _mm_set1_ps(towards.z);
        __m128 best = _mm_set1_ps(-1.0e9f);
        __m128i where = _mm_setzero_si128();

        for (size_t i = 0; i < this->x.size(); i++) {
            const __m128 along = _mm_add_ps(_mm_add_ps(_mm_mul_ps(this->x[i], dx), _mm_mul_ps(this->y[i], dy)), _mm_mul_ps(this->z[i], dz));
            const __m128i better = _mm_castps_si128(_mm_cmpgt_ps(along, best));
            best = _mm_max_ps(best, along);
            where = _mm_or_si128(_mm_and_si128(better, _mm_set1_epi32(static_cast<int32_t>(i))), _mm_andnot_si128(better, where));
        }

        alignas(16) float most[4];
        alignas(16) int32_t index[4];
        _mm_store_ps(most, best);
        _mm_store_si128(reinterpret_cast<__m128i*>(index), where);
        const size_t k = std::max_element(most, most + 4) - most;
        alignas(16) float at[3][4];
        _mm_store_ps(at[0], this->x[index[k]]);
        _mm_store_ps(at[1], this->y[index[k]]);
        _mm_store_ps(at[2], this->z[index[k]]);
        return C3Vector(at[0][k], at[1][k], at[2][k]);
    }
};

}

uint32_t CM2LooseItem::ActiveCount() {
    return s_active;
}

void CM2LooseItem::SetFrameRays(uint32_t rays) {
    s_frameRays = rays;
}

uint32_t CM2LooseItem::Count() {
    return s_count;
}

CM2LooseItem::CM2LooseItem() {
    s_count++;
}

CM2LooseItem::~CM2LooseItem() {
    s_count--;

    if (!this->m_asleep && s_active) {
        s_active--;
    }
}

bool CM2LooseItem::Asleep() const {
    return this->m_asleep;
}

const C44Matrix& CM2LooseItem::Hand() const {
    return this->m_hand;
}

C3Vector CM2LooseItem::Center() const {
    return this->m_base + this->m_pos;
}

void CM2LooseItem::Describe(float& age, float& away, float& gap) const {
    age = this->m_age;
    away = hypotf(this->m_pos.x - this->m_anchor.x, this->m_pos.y - this->m_anchor.y);
    gap = this->Gap();
}

void CM2LooseItem::DescribeGround(float& floor, float& low, float& high, float& groundLow, float& groundHigh) const {
    floor = this->m_base.z + this->m_floor;
    low = groundLow = 1.0e9f;
    high = groundHigh = -1.0e9f;

    for (const Point& point : this->m_points) {
        const float z = this->m_base.z + this->m_pos.z + point.offset.z;
        low = std::min(low, z);
        high = std::max(high, z);
        groundLow = std::min(groundLow, this->m_base.z + point.groundZ);
        groundHigh = std::max(groundHigh, this->m_base.z + point.groundZ);
    }
}

CM2LooseItem* CM2LooseItem::Create(const CM2Model* item, const C44Matrix& hand, const C3Vector& anchor, const M2LooseItemParams& params) {
    if (!item || !(item->m_fFlags & 1) || !item->m_shared || !item->m_shared->m_data) {
        return nullptr;
    }

    std::vector<C3Vector> mesh;
    SolidVertices(item->m_shared, mesh);

    if (mesh.size() < 4) {
        return nullptr;     // nothing but particles
    }

    const C44Matrix world = item->m_worldTransform * hand;
    C3Vector axis[3];

    if (!Unit(C3Vector(world.a0, world.a1, world.a2), axis[0]) || !Unit(C3Vector(world.b0, world.b1, world.b2), axis[1])
        || !Unit(C3Vector(world.c0, world.c1, world.c2), axis[2])) {
        return nullptr;
    }

    // The box along the model's own axes, told from the model's own place: the axes of a hand between two poses are not
    // quite square to each other, and 13,000 yards from the middle of the map that put the box's middle yards away.
    float low[3] = {1.0e9f, 1.0e9f, 1.0e9f};
    float high[3] = {-1.0e9f, -1.0e9f, -1.0e9f};

    for (C3Vector& vertex : mesh) {
        const float x = vertex.x, y = vertex.y, z = vertex.z;
        vertex.x = x * world.a0 + y * world.b0 + z * world.c0;
        vertex.y = x * world.a1 + y * world.b1 + z * world.c1;
        vertex.z = x * world.a2 + y * world.b2 + z * world.c2;

        for (uint32_t k = 0; k < 3; k++) {
            const float along = vertex.x * axis[k].x + vertex.y * axis[k].y + vertex.z * axis[k].z;
            low[k] = std::min(low[k], along);
            high[k] = std::max(high[k], along);
        }
    }

    float half[3];
    C3Vector inside(0.0f, 0.0f, 0.0f);

    for (uint32_t k = 0; k < 3; k++) {
        half[k] = (high[k] - low[k]) * 0.5f;
        inside += axis[k] * ((high[k] + low[k]) * 0.5f);
    }

    const C3Vector middle = inside + C3Vector(world.d0, world.d1, world.d2);

    // A bone read long ago (a unit that was not drawn lately) can be anywhere.
    const uint32_t longest = half[0] >= half[1] && half[0] >= half[2] ? 0 : half[1] >= half[2] ? 1 : 2;

    if (!Finite(middle) || !(half[longest] > 0.02f && half[longest] < kMaxSize) || Len(middle - anchor) > 15.0f) {
        return nullptr;
    }

    CM2LooseItem* loose = new CM2LooseItem();
    loose->m_params = params;
    loose->m_base = middle;
    loose->m_start = hand;
    loose->m_start.d0 -= middle.x;
    loose->m_start.d1 -= middle.y;
    loose->m_start.d2 -= middle.z;
    loose->m_hand = hand;
    loose->m_pos = C3Vector(0.0f, 0.0f, 0.0f);
    loose->m_velocity = Limit(params.velocity, kMaxSpeed);
    loose->m_spin = Limit(params.spin, kMaxSpin);
    loose->m_anchor = anchor - middle;
    loose->m_anchorSpeed = C3Vector(0.0f, 0.0f, 0.0f);
    loose->m_drift = C3Vector(0.0f, 0.0f, 0.0f);
    loose->m_length = half[longest];
    loose->m_rot[0] = C3Vector(1.0f, 0.0f, 0.0f);
    loose->m_rot[1] = C3Vector(0.0f, 1.0f, 0.0f);
    loose->m_rot[2] = C3Vector(0.0f, 0.0f, 1.0f);

    for (uint32_t k = 0; k < 3; k++) {
        const float a = std::max(half[(k + 1) % 3], kMinHalf);
        const float b = std::max(half[(k + 2) % 3], kMinHalf);
        loose->m_axisStart[k] = axis[k];
        loose->m_inverseInertia[k] = 3.0f / (a * a + b * b);
    }

    // The points that can touch the ground: the mesh's farthest vertex towards each corner and each side of the box.
    auto add = [&](const C3Vector& offset) {
        for (const Point& point : loose->m_points) {
            const C3Vector apart = point.start - offset;

            if (Dot(apart, apart) < 0.02f * 0.02f) {
                return;
            }
        }

        Point point{};
        point.start = offset;
        point.offset = offset;
        loose->m_points.push_back(point);
    };

    Hull hull;
    hull.Fill(mesh, inside);

    auto support = [&](float x, float y, float z, bool even = false) {
        return hull.Farthest(even ? axis[0] * x + axis[1] * y + axis[2] * z
            : axis[0] * (x / std::max(half[0], 0.01f)) + axis[1] * (y / std::max(half[1], 0.01f)) + axis[2] * (z / std::max(half[2], 0.01f)));
    };

    // Corners in pairs along the longest side, and two points between each pair: a spear across a ledge lies on its
    // shaft.
    for (uint32_t corner = 0; corner < 4; corner++) {
        float sign[3];
        sign[(longest + 1) % 3] = corner & 1 ? 1.0f : -1.0f;
        sign[(longest + 2) % 3] = corner & 2 ? 1.0f : -1.0f;
        sign[longest] = -1.0f;
        const C3Vector tail = support(sign[0], sign[1], sign[2]);
        sign[longest] = 1.0f;
        const C3Vector head = support(sign[0], sign[1], sign[2]);
        add(tail);
        add(head);

        if (half[longest] > 0.35f) {
            add(tail + (head - tail) * (1.0f / 3.0f));
            add(tail + (head - tail) * (2.0f / 3.0f));
        }
    }

    // And 45 degrees off, whatever the box: the near end of an axe's shaft.
    for (uint32_t corner = 0; corner < 8; corner++) {
        add(support(corner & 1 ? 1.0f : -1.0f, corner & 2 ? 1.0f : -1.0f, corner & 4 ? 1.0f : -1.0f, true));
    }

    for (uint32_t k = 0; k < 3; k++) {
        for (float side : {-1.0f, 1.0f}) {
            float sign[3] = {0.0f, 0.0f, 0.0f};
            sign[k] = side;
            add(support(sign[0], sign[1], sign[2]));

            for (float edge : {-1.0f, 1.0f}) {
                sign[(k + 1) % 3] = edge;
                add(support(sign[0], sign[1], sign[2]));
            }
        }
    }

    // The rim of a round shield, on both its faces.
    const uint32_t thin = half[0] <= half[1] && half[0] <= half[2] ? 0 : half[1] <= half[2] ? 1 : 2;
    const float wide = half[0] + half[1] + half[2] - half[thin] - half[longest];
    loose->m_thin = axis[thin];

    if (longest == thin || half[thin] > kFlatShare * wide) {
        loose->m_tips = kTips;      // a staff, a mace: there is no flat side to it
    }

    for (uint32_t i = 0; i < 24; i++) {
        float sign[3];
        sign[thin] = i & 1 ? 0.35f : -0.35f;
        sign[(thin + 1) % 3] = cosf(0.5235988f * static_cast<float>(i / 2));
        sign[(thin + 2) % 3] = sinf(0.5235988f * static_cast<float>(i / 2));
        add(support(sign[0], sign[1], sign[2]));
    }

    loose->m_mark = loose->m_pos;
    loose->m_markTurn[0] = loose->m_rot[0];
    loose->m_markTurn[1] = loose->m_rot[1];
    // The ground is looked up on its way down: it is a yard above it, and there may be more items in this frame.
    float below;
    loose->FindFloor();
    loose->m_lost = loose->Lost(below);
    loose->ForgetGround(loose->m_lost ? loose->m_floor : below);

    if (loose->m_lost) {
        // The unit died against a wall or on a ledge, and the item hangs past it: it comes back in an arc.
        loose->m_velocity.z = std::max(loose->m_velocity.z, 2.5f);
    }

    s_active++;
    return loose;
}

C3Vector CM2LooseItem::InverseInertia(const C3Vector& v) const {
    C3Vector out(0.0f, 0.0f, 0.0f);

    for (uint32_t k = 0; k < 3; k++) {
        const C3Vector& a = this->m_axisStart[k];
        const C3Vector axis = this->m_rot[0] * a.x + this->m_rot[1] * a.y + this->m_rot[2] * a.z;
        out += axis * (Dot(axis, v) * this->m_inverseInertia[k]);
    }

    return out;
}

// The height of the first ground below `from`.
bool CM2LooseItem::Probe(const C3Vector& at, float from, float& height) const {
    float hit;

    if (!this->m_params.ground || !this->m_params.ground(this->m_base + at, from - at.z, 14.0f, &hit) || !std::isfinite(hit)) {
        return false;
    }

    height = hit - this->m_base.z;
    return true;
}

// The ground the unit lies on. Many a creature's own place is up to half a yard inside a building's floor, with other
// ground just below it: its body lies on the floor all the same, and so must what it held. One that was thrown against
// a slanting wall may hang over the floor.
void CM2LooseItem::FindFloor() {
    float height;
    this->m_floorAt = this->m_anchor;
    this->m_floor = this->m_anchor.z;

    if (this->Probe(this->m_anchor, this->m_anchor.z + 1.0f, height) && height > this->m_anchor.z - kRaisedUnit && height <= this->m_anchor.z + kSunkUnit) {
        this->m_floor = height;
    }
}

// Looks up the ground again under the points that moved away from where it was last looked up, those nearest to it first.
// True when there is none left.
bool CM2LooseItem::RefreshGround(uint32_t budget, float reach) {
    while (true) {
        Point* next = nullptr;
        float nearest = 0.0f;

        for (Point& point : this->m_points) {
            const float dx = this->m_pos.x + point.offset.x - point.groundX;
            const float dy = this->m_pos.y + point.offset.y - point.groundY;
            const float over = this->m_pos.z + point.offset.z - point.groundZ;

            if ((!point.known || dx * dx + dy * dy > reach * reach) && (!next || over < nearest)) {
                next = &point;
                nearest = over;
            }
        }

        if (!next || !budget) {
            return !next;
        }

        Point& point = *next;
        const C3Vector at = this->m_pos + point.offset;

        // From a little above the point, or above the highest ground there can be so far from the unit: what is steeper
        // than 45 degrees up from it is a wall, not a hillside. So a point that is in the ground, or was pulled back
        // from below a ledge, still finds the top of it.
        const float aside = this->m_carried ? 0.0f : hypotf(at.x - this->m_anchor.x, at.y - this->m_anchor.y);
        const float low = std::max(at.z, this->m_floor) + kStepUp + 0.05f;
        const float high = std::max(low, this->m_floor + aside + kStepUp + 0.05f);
        const float before = point.groundZ;
        const float along = point.known ? hypotf(at.x - point.groundX, at.y - point.groundY) : hypotf(point.offset.x, point.offset.y);
        float height = before;
        float hit;
        bool found = this->Probe(at, high, hit);

        if (found && !this->m_carried) {
            // Not ground to lie on: a wall's top, or a beam that a point over a rail would climb to from below.
            const bool steep = hit > this->m_floor + kStepUp + aside;
            const bool climbs = hit > std::min(at.z, point.seenFrom) + 0.1f && hit > before + kStepUp + along;

            if (hit > this->m_floor + kStepUp && (steep || climbs || hit > at.z + kStepUp)) {
                // A rail or a beam above the point is not under it (M2Ragdoll.cpp: a body once climbed a wall that
                // way); the ground is what lies below it. With nothing there, the point is inside a hill.
                float below;
                budget -= budget > 1 ? 1 : 0;

                if (high > low && this->Probe(at, low, below) && below <= at.z + kStepUp && below > this->m_floor - kDrop - aside) {
                    hit = below;
                } else {
                    found = !steep && !climbs;
                }
            }
        }

        if (found) {
            height = hit;
        }

        point.groundX = at.x;
        point.groundY = at.y;
        point.groundZ = height;
        point.seenFrom = at.z;
        point.known = true;
        budget--;
    }
}

// Until it is looked up, a point's ground is as high as this.
void CM2LooseItem::ForgetGround(float height) {
    for (Point& point : this->m_points) {
        point.groundZ = height;
        point.seenFrom = this->m_pos.z + point.offset.z;
        point.known = false;
    }
}

// No ground there that belongs to the unit's place: none at all, or more than 45 degrees down from it.
bool CM2LooseItem::Hollow(const C3Vector& at, float& height) const {
    height = this->m_floor;

    if (!this->m_params.ground) {
        return false;
    }

    const float aside = hypotf(at.x - this->m_anchor.x, at.y - this->m_anchor.y);
    return !this->Probe(at, std::max(at.z, this->m_floor) + kStepUp, height) || height < this->m_floor - kDrop - aside;
}

// Its middle is somewhere the unit could not have dropped it: past a ledge, or behind something solid.
bool CM2LooseItem::Lost(float& height) const {
    const C3Vector eye = this->m_base + C3Vector(this->m_anchor.x, this->m_anchor.y, this->m_floor + 0.8f);
    return this->Hollow(this->m_pos, height) || (this->m_params.wall && this->m_params.wall(eye, this->Center() + C3Vector(0.0f, 0.0f, 0.3f)));
}

// Held up by the slant of a wall, the edge of a table or a rail: then `down` is the way off it.
bool CM2LooseItem::OnWall(C3Vector& down) const {
    const Point* held = nullptr;

    for (const Point& point : this->m_points) {
        if (point.groundZ > this->m_floor + kStepUp && this->m_pos.z + point.offset.z < point.groundZ + 0.05f && (!held || point.groundZ > held->groundZ)) {
            held = &point;
        }
    }

    if (!held) {
        return false;
    }

    float lowest = held->groundZ - kWallDrop;
    bool found = false;

    for (const C3Vector& way : {C3Vector(1.0f, 0.0f, 0.0f), C3Vector(-1.0f, 0.0f, 0.0f), C3Vector(0.0f, 1.0f, 0.0f), C3Vector(0.0f, -1.0f, 0.0f)}) {
        float height;

        if (this->Probe(this->m_pos + held->offset + way * kWallSide, held->groundZ + kStepUp, height) && height < lowest) {
            lowest = height;
            down = way;
            found = true;
        }
    }

    return found;
}

void CM2LooseItem::Turn(float h) {
    // Rodrigues, on the three axes; then square them up again.
    const float speed = Len(this->m_spin);
    const float angle = speed * h;

    if (angle > 1.0e-7f) {
        const C3Vector k = this->m_spin * (1.0f / speed);
        const float sine = sinf(angle);
        const float cosine = cosf(angle);

        for (C3Vector& v : this->m_rot) {
            v = v * cosine + Cross(k, v) * sine + k * (Dot(k, v) * (1.0f - cosine));
        }

        C3Vector x, z;

        if (Unit(this->m_rot[0], x) && Unit(Cross(x, this->m_rot[1]), z)) {
            this->m_rot[0] = x;
            this->m_rot[1] = Cross(z, x);
            this->m_rot[2] = z;
        }
    }

    for (Point& point : this->m_points) {
        point.offset = this->m_rot[0] * point.start.x + this->m_rot[1] * point.start.y + this->m_rot[2] * point.start.z;
    }
}

void CM2LooseItem::Substep(float h) {
    this->m_velocity.z -= this->m_params.gravity * h;
    this->m_velocity = Limit(this->m_velocity, kMaxSpeed);
    this->m_spin = Limit(this->m_spin * expf(-0.7f * h), kMaxSpin);
    bool any = false;

    for (Point& point : this->m_points) {
        const C3Vector speed = this->m_velocity + Cross(this->m_spin, point.offset);
        point.touching = this->m_pos.z + point.offset.z + speed.z * h < point.groundZ;
        point.normal = 0.0f;
        point.slideX = 0.0f;
        point.slideY = 0.0f;
        point.target = speed.z < -1.2f ? -speed.z * this->m_params.bounce : 0.0f;
        any |= point.touching;
    }

    // Rocking on an edge, or sliding down a hillside: it catches on something in the end.
    const float tired = std::clamp((this->m_age - kTireAge) / kTireTime, 0.0f, 1.0f);
    const float friction = this->m_params.friction * (1.0f + 2.0f * tired);

    // Impulses, one point after the other, until they agree: no point goes on into the ground, and none slides
    // harder than the ground presses on it.
    for (uint32_t i = 0; any && i < kIterations; i++) {
        for (Point& point : this->m_points) {
            if (!point.touching) {
                continue;
            }

            const C3Vector& r = point.offset;
            const C3Vector up(0.0f, 0.0f, 1.0f);
            const C3Vector turnUp = this->InverseInertia(Cross(r, up));
            C3Vector speed = this->m_velocity + Cross(this->m_spin, r);
            const float normal = std::max(point.normal + (point.target - speed.z) / (1.0f + Cross(turnUp, r).z), 0.0f);
            const float press = normal - point.normal;
            point.normal = normal;
            this->m_velocity.z += press;
            this->m_spin += turnUp * press;

            speed = this->m_velocity + Cross(this->m_spin, r);
            const float slide = hypotf(speed.x, speed.y);

            if (slide > 1.0e-5f) {
                const C3Vector along(speed.x / slide, speed.y / slide, 0.0f);
                const float hold = slide / (1.0f + Dot(Cross(this->InverseInertia(Cross(r, along)), r), along));
                float x = point.slideX - along.x * hold;
                float y = point.slideY - along.y * hold;
                const float most = friction * point.normal;
                const float size = hypotf(x, y);

                if (size > most) {
                    x *= most / size;
                    y *= most / size;
                }

                const C3Vector push(x - point.slideX, y - point.slideY, 0.0f);
                point.slideX = x;
                point.slideY = y;
                this->m_velocity += push;
                this->m_spin += this->InverseInertia(Cross(r, push));
            }
        }
    }

    if (any) {
        // It drags, and rolls no farther than a sword would.
        this->m_spin = this->m_spin * expf(-(3.0f + 9.0f * tired) * h);
        this->m_velocity.x *= expf(-(1.0f + 5.0f * tired) * h);
        this->m_velocity.y *= expf(-(1.0f + 5.0f * tired) * h);
    }

    this->m_pos += this->m_velocity * h;
    this->Turn(h);

    const float sunk = -this->Gap();

    if (sunk > kSlop) {
        this->m_pos.z += std::min((sunk - kSlop) * 0.25f, kLiftSpeed * h);
    }
}

// How high the lowest point is over the ground under it: the smallest of all the points' heights.
float CM2LooseItem::Gap() const {
    float gap = 1.0e9f;

    for (const Point& point : this->m_points) {
        gap = std::min(gap, this->m_pos.z + point.offset.z - point.groundZ);
    }

    return gap;
}

void CM2LooseItem::Sleep() {
    // Whatever ended its fall, it lies on the ground: not above it, not in it.
    this->RefreshGround(static_cast<uint32_t>(this->m_points.size()), 0.002f);
    this->m_pos.z -= this->Gap();
    this->m_velocity = C3Vector(0.0f, 0.0f, 0.0f);
    this->m_spin = this->m_velocity;
    this->m_drift = this->m_velocity;
    this->m_asleep = true;
    s_active -= s_active ? 1 : 0;
}

void CM2LooseItem::Wake() {
    if (this->m_asleep) {
        this->m_asleep = false;
        s_active++;
    }

    this->m_age = 0.0f;
    this->m_window = 0.0f;
    this->m_still = 0;
    this->m_unsettled = 0;
    this->m_wallTries = 0;
    this->m_slipTime = 0.0f;
    this->m_tips = 0;
    this->m_tipTime = 0.0f;
    this->m_settling = false;
    this->m_drift = C3Vector(0.0f, 0.0f, 0.0f);
}

void CM2LooseItem::Shove(const C3Vector& velocity, const C3Vector& spin) {
    if (!Finite(velocity) || !Finite(spin)) {
        return;
    }

    this->Wake();
    this->m_velocity = Limit(this->m_velocity + velocity, kMaxSpeed);
    this->m_spin = Limit(this->m_spin + spin, kMaxSpin);
}

void CM2LooseItem::Step(float dt, const C3Vector& unit) {
    if (!(dt > 0.0f) || !Finite(unit)) {
        return;
    }

    const C3Vector anchor = unit - this->m_base;
    const C3Vector move = anchor - this->m_anchor;
    this->m_anchor = anchor;

    if (this->m_asleep) {
        if (Dot(move, move) > 0.0f) {
            // It goes where the body goes; after more than a nudge it lies on other ground, and has to settle again.
            this->m_pos += move;
            this->m_drift += move;

            for (Point& point : this->m_points) {
                point.groundX += move.x;
                point.groundY += move.y;
                point.groundZ += move.z;
                point.seenFrom += move.z;
            }

            if (Len(this->m_drift) > 0.3f) {
                for (Point& point : this->m_points) {
                    point.known = false;
                }

                this->Wake();
            }

            this->Place();
        }

        return;
    }

    const float distance = Len(move);

    if (distance > kJump) {
        this->m_pos += move;
        this->m_mark += move;
        this->FindFloor();
        this->ForgetGround(this->m_floor);
        this->Place();
        return;
    }

    const float passed = dt;
    dt = std::min(dt, 0.1f);
    this->m_carried = distance > kCarrySpeed * passed;
    bool landed = false;

    if (this->m_carried) {
        // The server throws the unit: the item flies along with it, step by step. Not by the speed it goes at: the
        // unit moves by the clock and a frame may be told a much shorter time, and by such a speed a shield once
        // went through the roof. m_velocity is from here on the speed it drifts away from the unit at.
        const C3Vector speed = Limit(move * (1.0f / passed), kMaxSpeed);

        if (!this->m_flying) {
            // Thrown no harder than its unit is: what does not move the body does not move the item either.
            const float thrown = std::min(hypotf(speed.x, speed.y), kMaxSpeed);
            this->m_velocity += this->m_params.scatter * thrown;
            this->m_spin = Limit(this->m_spin + this->m_params.tumble * thrown, kMaxSpin);
        }

        this->m_anchorSpeed = this->m_flying ? this->m_anchorSpeed + (speed - this->m_anchorSpeed) * (1.0f - expf(-12.0f * dt)) : speed;
        this->m_flying = true;
        this->m_settling = false;
        this->m_pos += move;
        this->m_floor = anchor.z;
    } else if (this->m_flying) {
        this->m_flying = false;
        this->FindFloor();
        this->m_velocity += this->m_anchorSpeed;
        this->m_velocity.z = std::clamp(this->m_velocity.z, -kFallSpeed, 1.0f);
        const float slide = hypotf(this->m_velocity.x, this->m_velocity.y);

        if (slide > kSlideSpeed) {
            this->m_velocity.x *= kSlideSpeed / slide;
            this->m_velocity.y *= kSlideSpeed / slide;
        }

        float below;
        this->m_lost = this->Lost(below);

        for (Point& point : this->m_points) {
            // Looked up somewhere on the way: what lies under its middle is a better guess until its turn comes.
            if (hypotf(this->m_pos.x + point.offset.x - point.groundX, this->m_pos.y + point.offset.y - point.groundY) > 0.25f) {
                point.groundZ = this->m_lost ? this->m_floor : below;
                point.seenFrom = this->m_pos.z + point.offset.z;
                point.known = false;
            }
        }

        landed = true;
    } else if (Len(anchor - this->m_floorAt) > 0.05f) {
        this->FindFloor();
    }

    // Every item steps once a frame, so this is what all of them look up together.
    const uint32_t budget = std::clamp(s_frameRays / std::max(s_active, 1u), 2u, kGroundBudget);

    if ((this->m_settling || this->m_age > kMaxAge) && !this->m_flying) {
        // At rest, or out of time on the edge of something: held as it is until the ground under all of it is known.
        this->m_velocity = C3Vector(0.0f, 0.0f, 0.0f);
        this->m_spin = this->m_velocity;
        this->m_age += passed;

        if (this->RefreshGround(budget, 0.001f)) {
            const float gap = this->Gap();
            const float most = kSettleSpeed * dt;

            if (fabsf(gap) > 0.02f && this->m_unsettled < 4 && this->m_age <= kMaxAge) {
                // The ground is not where it seemed on the way here: it is not at rest yet.
                this->m_unsettled++;
                this->m_still = 0;
                this->m_settling = false;
            } else if (fabsf(gap) <= most) {
                this->Sleep();
            } else {
                // Down on the ground without a jump.
                this->m_pos.z -= std::clamp(gap, -most, most);
            }
        }

        this->Place();
        return;
    }

    const uint32_t steps = std::max(static_cast<uint32_t>(ceilf(dt / kStep)), 1u);
    const C3Vector from = this->m_pos;

    if (this->m_flying) {
        this->m_velocity = Limit(this->m_velocity * expf(-kFlightDrag * dt), kMaxSpeed);
        this->m_spin = Limit(this->m_spin, kMaxSpin);
        this->m_pos += this->m_velocity * dt;
        this->Turn(dt);
        const float sunk = -this->Gap();

        if (sunk > 0.0f) {
            this->m_pos.z += sunk;
            this->m_velocity.z = std::max(this->m_velocity.z, 0.0f);
        }
    } else {
        if (this->m_tipTime > 0.0f) {
            this->m_tipTime -= passed;
            this->m_spin = this->m_tipping;
        }

        for (uint32_t s = 0; s < steps; s++) {
            this->Substep(dt / steps);
        }

        this->m_age += passed;
    }

    if (!Finite(this->m_pos) || !Finite(this->m_velocity) || !Finite(this->m_spin)) {
        // Blown up: back to where it was, and down on the ground.
        this->m_pos = from;
        this->Sleep();
        this->Place();
        return;
    }

    // Where it may not go: through a wall, off a ledge, or away from its unit. A unit in flight went that way itself.
    const float offX = this->m_pos.x - anchor.x;
    const float offY = this->m_pos.y - anchor.y;
    const float away = hypotf(offX, offY);
    const float dx = this->m_pos.x - from.x;
    const float dy = this->m_pos.y - from.y;
    const float gone = hypotf(dx, dy);
    const float reach = this->m_params.reach + (this->m_carried ? kFlightSlack : 0.0f);

    if (this->m_lost && !this->m_carried) {
        float below;
        this->m_lost = away > 0.05f && (landed || this->Lost(below));
        const float speed = this->m_lost ? kPullSpeed / away : 0.0f;
        this->m_velocity.x = -offX * speed;
        this->m_velocity.y = -offY * speed;
    } else if (this->m_slipTime > 0.0f && !this->m_carried && away < reach) {
        this->m_slipTime -= passed;
        this->m_velocity.x = this->m_slip.x;
        this->m_velocity.y = this->m_slip.y;
    } else if (away > reach) {
        // Held at the end of its reach: at once in flight, gently on the ground.
        const float back = this->m_carried ? away - reach : std::min(away - reach, kPullSpeed * dt);
        const float outX = offX / away;
        const float outY = offY / away;
        this->m_pos.x -= outX * back;
        this->m_pos.y -= outY * back;
        const float out = this->m_velocity.x * outX + this->m_velocity.y * outY;

        if (!this->m_carried && out > 0.0f) {
            this->m_velocity.x -= out * outX;
            this->m_velocity.y -= out * outY;
        }
    } else if (!this->m_carried && !landed && gone > 1.0e-4f) {
        float below;
        const float ahead = 0.12f / gone;
        const C3Vector lift = this->m_base + C3Vector(0.0f, 0.0f, 0.15f);

        if (this->Hollow(this->m_pos, below)) {
            // Not only just now, but in a wall for longer: back to its unit.
            this->m_lost = this->Hollow(from, below);
            // Tipping over a ledge: a push back, or it would rock on the edge for ever.
            this->m_pos.x = from.x;
            this->m_pos.y = from.y;
            this->m_velocity.x = -offX / std::max(away, 0.05f) * kNudgeSpeed;
            this->m_velocity.y = -offY / std::max(away, 0.05f) * kNudgeSpeed;
        } else if (this->m_params.wall && this->m_params.wall(lift + from, lift + this->m_pos + C3Vector(dx * ahead, dy * ahead, 0.0f))) {
            this->m_pos.x = from.x;
            this->m_pos.y = from.y;
            this->m_velocity.x *= -0.3f;
            this->m_velocity.y *= -0.3f;
        }
    }

    const bool slow = Len(this->m_velocity) + Len(this->m_spin) * this->m_length < 1.0f;
    this->RefreshGround(budget, slow ? kSlowReach : kSampleReach);
    this->Place();

    // At rest: neither its middle nor its ends went anywhere for half a second.
    this->m_window += passed;

    if (this->m_window >= 0.25f) {
        float moved = Len(this->m_pos - this->m_mark);

        for (uint32_t i = 0; i < 2; i++) {
            moved = std::max(moved, Len(this->m_rot[i] - this->m_markTurn[i]) * this->m_length);
            this->m_markTurn[i] = this->m_rot[i];
        }

        this->m_mark = this->m_pos;
        this->m_window = 0.0f;
        C3Vector down;

        if (!this->m_carried && !this->m_lost && this->m_wallTries < kWallTries && this->OnWall(down)) {
            // It hangs on the side of a wall: off it, and down.
            this->m_wallTries++;
            this->m_slip = down * kSlipSpeed;
            this->m_slipTime = kSlipTime;
            moved = 1.0f;
        }

        this->m_still = !this->m_carried && !this->m_lost && moved < 0.012f + 0.02f * std::clamp((this->m_age - kTireAge) / kTireTime, 0.0f, 1.0f) ? this->m_still + 1 : 0;
    }

    if (this->m_still >= 2 && this->m_tips < kTips) {
        // Swords and shields are flat, and thick enough to balance on the end of a guard or on a rim. None would for long.
        const C3Vector thin = this->m_rot[0] * this->m_thin.x + this->m_rot[1] * this->m_thin.y + this->m_rot[2] * this->m_thin.z;
        C3Vector over;

        if (this->m_tips && fabsf(thin.z) < this->m_tipped + 0.1f) {
            this->m_tips = kTips;       // it fell back: it leans on something
        } else if (fabsf(thin.z) < kFlat && Unit(Cross(thin, C3Vector(0.0f, 0.0f, thin.z < 0.0f ? -1.0f : 1.0f)), over)) {
            this->m_tips++;
            this->m_tipped = fabsf(thin.z);
            this->m_still = 0;
            this->m_tipping = over * kTipSpin;
            this->m_tipTime = kTipTime;
        }
    }

    this->m_settling = this->m_still >= 2;
}

void CM2LooseItem::Suspend() {
    if (!this->m_asleep) {
        this->m_asleep = true;
        this->m_suspended = true;
        s_active -= s_active ? 1 : 0;
    }
}

bool CM2LooseItem::Suspended() const {
    return this->m_suspended;
}

// Where the hand would have to be: turned about the item's middle, and moved with it.
void CM2LooseItem::Place() {
    const C3Vector* r = this->m_rot;
    const C3Vector at = this->Center();
    this->m_hand = this->m_start * C44Matrix(
        r[0].x, r[0].y, r[0].z, 0.0f,
        r[1].x, r[1].y, r[1].z, 0.0f,
        r[2].x, r[2].y, r[2].z, 0.0f,
        at.x, at.y, at.z, 1.0f);
}
