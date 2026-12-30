#include "Engine/Source/Model2/M2LooseItem.h"
#include <algorithm>
#include <cmath>
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Shared.h"

// Claude LOOSE: see M2LooseItem.h.

uint32_t CM2LooseItem::s_active = 0;
uint32_t CM2LooseItem::s_count = 0;

namespace {

constexpr float kStep = 1.0f / 120.0f;
constexpr uint32_t kIterations = 8;
constexpr uint32_t kGroundBudget = 6;       // ground rays a frame once it is on its way
constexpr float kSampleReach = 0.12f;       // yd: a point this far from where its ground was looked up looks again,
constexpr float kSlowReach = 0.03f;         // or this far as it comes to rest
constexpr float kStepUp = 0.3f;             // yd: higher than this above a point and the unit, it is a rail or a beam, not the ground
constexpr float kMinHalf = 0.05f;           // yd: the box is never thinner than this for its inertia (a blade would spin like a drill)
constexpr float kMaxSize = 8.0f;            // yd: half the longest side
constexpr float kSlop = 0.004f;             // yd it may sink in before it is lifted out
constexpr float kLiftSpeed = 3.0f;          // yd/s: how fast it is lifted out of the ground
constexpr float kCarrySpeed = 0.6f;         // yd/s: the anchor moving faster than this takes the item along
constexpr float kSlideSpeed = 4.0f;         // yd/s: as its unit lands it goes on no faster than this
constexpr float kFlightSlack = 1.5f;        // yd past its reach while the unit flies
constexpr float kPullSpeed = 3.0f;          // yd/s back towards the unit from a place it may not lie at
constexpr float kNudgeSpeed = 1.5f;         // and from the very edge of a ledge
constexpr float kJump = 4.0f;               // yd in one frame: the unit was put somewhere else
constexpr float kMaxSpeed = 25.0f;
constexpr float kMaxSpin = 14.0f;           // rad/s
constexpr float kMaxAge = 6.0f;             // s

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

}

uint32_t CM2LooseItem::ActiveCount() {
    return s_active;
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

    // The box along the model's own axes, in the world.
    float low[3] = {1.0e9f, 1.0e9f, 1.0e9f};
    float high[3] = {-1.0e9f, -1.0e9f, -1.0e9f};

    for (C3Vector& vertex : mesh) {
        vertex = vertex * world;

        for (uint32_t k = 0; k < 3; k++) {
            const float along = Dot(vertex, axis[k]);
            low[k] = std::min(low[k], along);
            high[k] = std::max(high[k], along);
        }
    }

    float half[3];
    C3Vector middle(0.0f, 0.0f, 0.0f);

    for (uint32_t k = 0; k < 3; k++) {
        half[k] = (high[k] - low[k]) * 0.5f;
        middle += axis[k] * ((high[k] + low[k]) * 0.5f);
    }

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

    auto support = [&](float x, float y, float z, bool even = false) {
        const C3Vector towards = even ? axis[0] * x + axis[1] * y + axis[2] * z
            : axis[0] * (x / std::max(half[0], 0.01f)) + axis[1] * (y / std::max(half[1], 0.01f)) + axis[2] * (z / std::max(half[2], 0.01f));
        float best = -1.0e9f;
        C3Vector found(0.0f, 0.0f, 0.0f);

        for (const C3Vector& vertex : mesh) {
            const float along = Dot(vertex - middle, towards);

            if (along > best) {
                best = along;
                found = vertex - middle;
            }
        }

        return found;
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

    loose->m_mark = loose->m_pos;
    loose->m_markTurn[0] = loose->m_rot[0];
    loose->m_markTurn[1] = loose->m_rot[1];
    loose->RefreshGround(static_cast<uint32_t>(loose->m_points.size()), 0.0f);
    loose->m_lost = loose->Lost();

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

// Looks up the ground again under the points that moved away from where it was last looked up.
void CM2LooseItem::RefreshGround(uint32_t budget, float reach) {
    const uint32_t count = static_cast<uint32_t>(this->m_points.size());

    for (uint32_t i = 0; i < count && budget; i++) {
        const uint32_t index = (this->m_cursor + i) % count;
        Point& point = this->m_points[index];
        const C3Vector at = this->m_pos + point.offset;
        const float dx = at.x - point.groundX;
        const float dy = at.y - point.groundY;

        if (point.known && dx * dx + dy * dy < reach * reach) {
            continue;
        }

        // From a little above the point, or above the unit's own level where that is higher: a point that is in the
        // ground, or was pulled back from below a ledge, still finds the top of it.
        const float up = std::max(kStepUp + 0.05f, this->m_anchor.z + kStepUp + 0.05f - at.z);
        const float aside = hypotf(at.x - this->m_anchor.x, at.y - this->m_anchor.y);
        float height = this->m_anchor.z;
        float hit;
        bool found = this->m_params.ground && this->m_params.ground(this->m_base + at, up, 14.0f, &hit) && std::isfinite(hit);

        if (found) {
            height = hit - this->m_base.z;
        }

        // A rail or a beam above the point is not under it (M2Ragdoll.cpp: a body once climbed a wall that way), and
        // what is steeper than 45 degrees up from the unit is a wall, not a hillside.
        if (found && !this->m_carried && (height > this->m_anchor.z + kStepUp + aside || (height > at.z + kStepUp && height > this->m_anchor.z + kStepUp))) {
            height = point.known ? point.groundZ : this->m_anchor.z;
        }

        point.groundX = at.x;
        point.groundY = at.y;
        point.groundZ = height;
        point.known = true;
        budget--;

        if (!budget) {
            this->m_cursor = (index + 1) % count;
        }
    }
}

// No ground there that belongs to the unit's place: none at all, or more than 45 degrees down from it.
bool CM2LooseItem::Hollow(const C3Vector& at) const {
    if (!this->m_params.ground) {
        return false;
    }

    const float up = std::max(kStepUp, this->m_anchor.z + kStepUp - at.z);
    const float aside = hypotf(at.x - this->m_anchor.x, at.y - this->m_anchor.y);
    float hit;
    return !this->m_params.ground(this->m_base + at, up, 14.0f, &hit) || hit - this->m_base.z < this->m_anchor.z - 0.6f - aside;
}

// Its middle is somewhere the unit could not have dropped it: past a ledge, or behind something solid.
bool CM2LooseItem::Lost() const {
    const C3Vector eye = this->m_base + this->m_anchor + C3Vector(0.0f, 0.0f, 0.8f);
    return this->Hollow(this->m_pos) || (this->m_params.wall && this->m_params.wall(eye, this->Center() + C3Vector(0.0f, 0.0f, 0.3f)));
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
                const float most = this->m_params.friction * point.normal;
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
        this->m_spin = this->m_spin * expf(-3.0f * h);
        this->m_velocity.x *= expf(-1.0f * h);
        this->m_velocity.y *= expf(-1.0f * h);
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

        for (Point& point : this->m_points) {
            point.known = false;
        }

        this->RefreshGround(static_cast<uint32_t>(this->m_points.size()), 0.0f);
        this->Place();
        return;
    }

    const float passed = dt;
    dt = std::min(dt, 0.1f);
    this->m_carried = distance > kCarrySpeed * passed;

    if (this->m_carried) {
        // The server throws the unit: the item takes off with it, on the same gravity, and is kept beside it.
        const C3Vector speed = move * (1.0f / passed);
        this->m_velocity.x += (speed.x - this->m_anchorSpeed.x) * 0.95f;
        this->m_velocity.y += (speed.y - this->m_anchorSpeed.y) * 0.95f;

        if (speed.z > this->m_launchUp) {
            this->m_velocity.z += speed.z - this->m_launchUp;
            this->m_launchUp = speed.z;
        }

        const float even = 1.0f - expf(-2.0f * dt);
        this->m_velocity.x += (speed.x - this->m_velocity.x) * even;
        this->m_velocity.y += (speed.y - this->m_velocity.y) * even;
        this->m_anchorSpeed = speed;

        if (passed > dt) {
            this->m_pos += move * (1.0f - dt / passed);
        }
    } else if (this->m_anchorSpeed.x != 0.0f || this->m_anchorSpeed.y != 0.0f || this->m_launchUp != 0.0f) {
        const float slide = hypotf(this->m_velocity.x, this->m_velocity.y);

        if (slide > kSlideSpeed) {
            this->m_velocity.x *= kSlideSpeed / slide;
            this->m_velocity.y *= kSlideSpeed / slide;
        }

        this->m_anchorSpeed = C3Vector(0.0f, 0.0f, 0.0f);
        this->m_launchUp = 0.0f;
        this->m_lost = this->Lost();
    }

    const uint32_t steps = std::max(static_cast<uint32_t>(ceilf(dt / kStep)), 1u);
    const C3Vector from = this->m_pos;

    for (uint32_t s = 0; s < steps; s++) {
        this->Substep(dt / steps);
    }

    this->m_age += passed;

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
        this->m_lost = away > 0.05f && this->Lost();
        const float speed = this->m_lost ? kPullSpeed / away : 0.0f;
        this->m_velocity.x = -offX * speed;
        this->m_velocity.y = -offY * speed;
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
    } else if (!this->m_carried && gone > 1.0e-4f) {
        const float ahead = 0.12f / gone;
        const C3Vector lift = this->m_base + C3Vector(0.0f, 0.0f, 0.15f);

        if (this->Hollow(this->m_pos)) {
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
    this->RefreshGround(kGroundBudget, slow ? kSlowReach : kSampleReach);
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
        this->m_still = !this->m_carried && !this->m_lost && moved < 0.012f ? this->m_still + 1 : 0;
    }

    if (this->m_still >= 2 && this->m_unsettled < 4) {
        // Is the ground still where it was looked up on the way here?
        this->RefreshGround(static_cast<uint32_t>(this->m_points.size()), 0.0f);

        if (fabsf(this->Gap()) > 0.02f) {
            this->m_unsettled++;
            this->m_still = 0;
        }
    }

    if (this->m_still >= 2 || (this->m_age > kMaxAge && !this->m_carried)) {
        this->Sleep();
        this->Place();
    }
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
