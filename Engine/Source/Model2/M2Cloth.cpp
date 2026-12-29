#include "Engine/Source/Model2/M2Cloth.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"

// Claude CLOTH: see M2Cloth.h. The cloth in motion.
//
// Every node is a little pendulum around the place the animation gives it: the animated cloth is how the cloth hangs
// at rest, and what moves it away from there is its own inertia, the air it is dragged through and the wind. Links
// keep the cloth from stretching, and it never goes further into the body than the animated cloth, which the artists
// kept outside of it. All of it is worked out around the model's root, along the world's axes: world coordinates are
// too coarse for a cloth's small movements.

std::atomic<uint64_t> CM2Cloth::s_nanoseconds{0};
std::atomic<uint32_t> CM2Cloth::s_runs{0};
bool CM2Cloth::s_measure = false;

namespace {

constexpr float kGravity = 14.0f;           // yd/s^2: less than a body falls with, cloth is light
constexpr float kLongestStep = 1.0f / 55.0f;
constexpr uint32_t kMaxSteps = 5;
constexpr uint32_t kIterations = 2;          // and once more, against stretching, after everything else
constexpr float kPause = 0.25f;             // s without a frame: the cloth starts afresh
constexpr float kJump = 8.0f;               // yd in one frame: the unit was put somewhere else
constexpr float kMaxDrive = 20.0f;          // yd/s: faster than this the cloth is carried along
constexpr float kMaxLag = 7.0f;             // rad/s: and turning faster than this
constexpr float kMaxSpeed = 45.0f;
constexpr float kFadeSpeed = 3.5f;          // 1/s
constexpr float kBefore = 0.02f;            // in body sizes: hair this little behind the chest's front hangs before it
constexpr float kSpare = 0.010f;            // it stops this far before the chest at least: between the nodes it is not looked at
constexpr float kThick = 0.06f;             // and this far at most, a thick braid's middle
constexpr float kWide = 0.040f;             // a strand is this wide to either side of its nodes
constexpr float kOut = 0.20f, kPast = 0.02f;    // how deep in it may be to be brought out: what hangs before it, the rest

struct Stuff {
    float stiffness;        // of the pull back to its place, 1: a hanging sheet
    float drag;             // 1/s, across the cloth
    float slip;             // 1/s, along it
    float flutter;
    float damping;          // 1/s
    float give;             // how little it resists being pushed together, 0..1
    float margin;           // yd: how far into the animated cloth it may sink
    float shortest;         // yd: the shortest pendulum
    float most;             // how far from its place it may get, in its reach
    float bend;             // rad: how sharply a strand may bend from one node to the next, 0: as it likes
    float wave;             // how many ripples it has, 1: a cloth's
};

constexpr Stuff kStuff[M2ClothRig::Kinds] = {
    {1.35f, 0.95f, 0.22f, 0.30f, 2.8f, 0.30f, 0.010f, 0.25f, 0.58f, 0.0f, 1.0f},        // cape
    {3.20f, 0.90f, 0.20f, 0.30f, 11.0f, 0.30f, 0.004f, 0.25f, 0.25f, 0.0f, 1.0f},       // skirt
    {1.90f, 0.85f, 0.20f, 0.40f, 2.0f, 0.40f, 0.010f, 0.20f, 0.55f, 0.0f, 1.0f},        // tabard
    {2.00f, 0.60f, 0.35f, 0.18f, 3.5f, 0.30f, 0.012f, 0.16f, 0.55f, 0.20f, 0.3f},       // hair
};

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

C3Vector Cross(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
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

C3Vector Mix(const C3Vector& a, const C3Vector& b, float t) {
    return C3Vector(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

float Length(const C3Vector& v) {
    return sqrtf(Dot(v, v));
}

C3Vector Unit(const C3Vector& v, const C3Vector& otherwise) {
    const float square = Dot(v, v);
    return square > 1.0e-12f ? Mul(v, 1.0f / sqrtf(square)) : otherwise;
}

// A direction through the matrix's rotation and scale (rows, as everywhere in the engine).
C3Vector Turn(const C3Vector& v, const C44Matrix& m) {
    return C3Vector(v.x * m.a0 + v.y * m.b0 + v.z * m.c0, v.x * m.a1 + v.y * m.b1 + v.z * m.c1, v.x * m.a2 + v.y * m.b2 + v.z * m.c2);
}

C3Vector Move(const C3Vector& v, const C44Matrix& m) {
    return C3Vector(v.x * m.a0 + v.y * m.b0 + v.z * m.c0 + m.d0, v.x * m.a1 + v.y * m.b1 + v.z * m.c1 + m.d1, v.x * m.a2 + v.y * m.b2 + v.z * m.c2 + m.d2);
}

bool Finite(const C3Vector& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

struct Rot {
    C3Vector x, y, z;       // where the axes go

    C3Vector Apply(const C3Vector& v) const {
        return C3Vector(v.x * this->x.x + v.y * this->y.x + v.z * this->z.x, v.x * this->x.y + v.y * this->y.y + v.z * this->z.y,
            v.x * this->x.z + v.y * this->y.z + v.z * this->z.z);
    }
};

// The shortest turn that takes one direction to another.
bool Swing(const C3Vector& from, const C3Vector& to, Rot& rot) {
    const float c = Dot(from, to);

    if (c < -0.98f) {
        return false;
    }

    const C3Vector v = Cross(from, to);
    const float k = 1.0f / (1.0f + c);
    rot.x = C3Vector(c + v.x * v.x * k, v.z + v.x * v.y * k, -v.y + v.x * v.z * k);
    rot.y = C3Vector(-v.z + v.x * v.y * k, c + v.y * v.y * k, v.x + v.y * v.z * k);
    rot.z = C3Vector(v.y + v.x * v.z * k, -v.x + v.y * v.z * k, c + v.z * v.z * k);
    return true;
}

// The turn that takes one pair of directions (along the cloth, out of it) to another.
bool Frame(const C3Vector& alongA, const C3Vector& outA, const C3Vector& alongB, const C3Vector& outB, Rot& rot) {
    const C3Vector none;
    const C3Vector nA = Unit(Sub(outA, Mul(alongA, Dot(outA, alongA))), none);
    const C3Vector nB = Unit(Sub(outB, Mul(alongB, Dot(outB, alongB))), none);

    if (Dot(nA, nA) < 0.5f || Dot(nB, nB) < 0.5f) {
        return false;
    }

    const C3Vector sA = Cross(alongA, nA), sB = Cross(alongB, nB);
    rot.x = Add(Add(Mul(alongB, alongA.x), Mul(nB, nA.x)), Mul(sB, sA.x));
    rot.y = Add(Add(Mul(alongB, alongA.y), Mul(nB, nA.y)), Mul(sB, sA.y));
    rot.z = Add(Add(Mul(alongB, alongA.z), Mul(nB, nA.z)), Mul(sB, sA.z));
    return true;
}

void Normals(const M2ClothRig::Piece& piece, const std::vector<C3Vector>& pos, std::vector<C3Vector>& normal) {
    for (size_t i = 0; i < normal.size(); i++) {
        if (piece.nodes[i].faced) {
            normal[i] = C3Vector();
        }
    }

    for (const M2ClothRig::Face& face : piece.faces) {
        const C3Vector n = Cross(Sub(pos[face.b], pos[face.a]), Sub(pos[face.c], pos[face.a]));
        normal[face.a] = Add(normal[face.a], n);
        normal[face.b] = Add(normal[face.b], n);
        normal[face.c] = Add(normal[face.c], n);
    }
}

}

CM2Cloth::CM2Cloth(CM2Model* model) {
    this->m_model = model;
    this->m_rig = model->m_shared->m_clothRig;
}

CM2Cloth::~CM2Cloth() = default;

uint32_t CM2Cloth::NodeCount() const {
    size_t count = 0;

    for (const Moving& cloth : this->m_moving) {
        count += cloth.piece ? cloth.piece->nodes.size() : 0;
    }

    return static_cast<uint32_t>(count);
}

void CM2Cloth::Describe(uint32_t kind, uint32_t& nodes, float& most, float& average) const {
    nodes = 0;
    most = 0.0f;
    average = 0.0f;

    if (kind >= M2ClothRig::Kinds || !this->m_moving[kind].piece || this->m_moving[kind].fresh) {
        return;
    }

    const Moving& cloth = this->m_moving[kind];
    nodes = static_cast<uint32_t>(cloth.shown.size());

    for (size_t i = 0; i < cloth.shown.size(); i++) {
        const float away = Length(Sub(cloth.shown[i], cloth.target[i]));
        most = std::max(most, away);
        average += away / nodes;
    }
}

void CM2Cloth::Fade(float target) {
    this->m_fade = target;
}

bool CM2Cloth::Prepare(const M2ClothParams& params) {
    CM2Model* model = this->m_model;
    uint32_t* visible = model->m_skinSections;
    const M2ClothRig::Piece* wanted[M2ClothRig::Kinds] = {};

    for (const M2ClothRig::Piece& piece : this->m_rig->m_pieces) {
        bool worn = false;

        for (size_t i = 0; i < piece.sections.size(); i++) {
            worn = worn || visible[piece.sections[i]] || visible[piece.copies[i]];
        }

        // One of a kind at a time; the one that is moving already comes first.
        if (worn && (!wanted[piece.kind] || this->m_moving[piece.kind].piece == &piece)) {
            wanted[piece.kind] = &piece;
        }
    }

    bool changes = false;

    for (const M2ClothRig::Piece& piece : this->m_rig->m_pieces) {
        for (size_t i = 0; i < piece.sections.size(); i++) {
            changes = changes || visible[wanted[piece.kind] == &piece ? piece.sections[i] : piece.copies[i]];
        }
    }

    if (changes) {
        const bool optimized = model->m_optGeo != nullptr;
        model->UnoptimizeVisibleGeometry();

        for (const M2ClothRig::Piece& piece : this->m_rig->m_pieces) {
            for (size_t i = 0; i < piece.sections.size(); i++) {
                uint32_t& original = visible[piece.sections[i]];
                uint32_t& copy = visible[piece.copies[i]];
                const uint32_t shown = original || copy;
                const bool moving = wanted[piece.kind] == &piece;
                original = moving ? 0 : shown;
                copy = moving ? shown : 0;
            }
        }

        if (optimized) {
            model->OptimizeVisibleGeometry();
        }
    }

    bool any = false;
    const bool rematch = wanted[M2ClothRig::Cape] != this->m_moving[M2ClothRig::Cape].piece
        || wanted[M2ClothRig::Hair] != this->m_moving[M2ClothRig::Hair].piece;

    for (uint32_t kind = 0; kind < M2ClothRig::Kinds; kind++) {
        Moving& cloth = this->m_moving[kind];
        any = any || wanted[kind];

        if (cloth.piece == wanted[kind]) {
            continue;
        }

        const size_t count = wanted[kind] ? wanted[kind]->nodes.size() : 0;
        cloth.piece = wanted[kind];
        cloth.fresh = true;
        cloth.blend.assign(count, C44Matrix());

        for (std::vector<C3Vector>* list : {&cloth.target, &cloth.before, &cloth.normal, &cloth.tilt, &cloth.pos, &cloth.speed, &cloth.shown}) {
            list->assign(count, C3Vector());
        }

        cloth.rest.assign(wanted[kind] ? wanted[kind]->links.size() : 0, 0.0f);
        cloth.order.resize(count);

        for (size_t n = 0; n < count; n++) {
            cloth.order[n] = static_cast<uint16_t>(n);
        }

        std::sort(cloth.order.begin(), cloth.order.end(), [&](uint16_t a, uint16_t b) { return cloth.piece->nodes[a].reach < cloth.piece->nodes[b].reach; });
        cloth.tether.assign(count, 0.0f);
    }

    if (rematch) {
        this->MatchCape();
    }

    const float pending = this->m_pending + std::max(0.0f, params.dt);
    this->m_params = params;
    this->m_params.strength = std::min(std::max(params.strength, 0.02f), 1.0f);
    this->m_pending = std::min(pending, 10.0f);
    return any;
}

// The neighbours stay the same until the character changes hair or cape. Blending
// three samples keeps a strand from jumping between nodes as the cape ripples.
void CM2Cloth::MatchCape() {
    this->m_contacts.clear();
    const auto* cape = this->m_moving[M2ClothRig::Cape].piece;
    const auto* hair = this->m_moving[M2ClothRig::Hair].piece;
    if (!cape || !hair || cape->nodes.size() < 3) {
        return;
    }

    const float size = this->m_rig->m_size;
    const float range = 0.30f * size;
    const float spacing = 0.05f * size;
    this->m_contacts.reserve(hair->nodes.size());
    std::vector<std::pair<float, uint16_t>> nearNodes(cape->nodes.size());
    for (uint16_t n = 0; n < hair->nodes.size(); n++) {
        const auto& strand = hair->nodes[n];
        if (strand.reach == 0.0f || strand.out.x >= 0.0f) {
            continue;
        }
        for (uint16_t j = 0; j < cape->nodes.size(); j++) {
            const C3Vector d = Sub(strand.bind, cape->nodes[j].bind);
            nearNodes[j] = {Dot(d, d), j};
        }
        std::partial_sort(nearNodes.begin(), nearNodes.begin() + 3, nearNodes.end());
        if (nearNodes[0].first > range * range) {
            continue;
        }
        Contact contact{};
        contact.strand = n;
        float total = 0.0f;
        for (int i = 0; i < 3; i++) {
            contact.cape[i] = nearNodes[i].second;
            contact.weight[i] = 1.0f / (nearNodes[i].first + spacing * spacing);
            total += contact.weight[i];
        }
        for (float& weight : contact.weight) {
            weight /= total;
        }
        this->m_contacts.push_back(contact);
    }
}

void CM2Cloth::SeparateHair(float scale) {
    const Moving& cape = this->m_moving[M2ClothRig::Cape];
    Moving& hair = this->m_moving[M2ClothRig::Hair];
    const float size = this->m_rig->m_size * scale;
    const float clearance = 0.035f * size;
    const float radius = 0.20f * size;
    if (!(radius > 1.0e-6f)) {
        return;
    }
    const float inverseRadiusSq = 1.0f / (radius * radius);
    for (const Contact& contact : this->m_contacts) {
        C3Vector surface, rest, out;
        for (int i = 0; i < 3; i++) {
            const uint16_t j = contact.cape[i];
            const float w = contact.weight[i];
            surface = Add(surface, Mul(cape.pos[j], w));
            rest = Add(rest, Mul(cape.target[j], w));
            out = Add(out, Mul(cape.normal[j], w));
        }
        // Use the animated outside even if a fold turns the simulated cloth inside out.
        out = Unit(out, C3Vector());
        const uint16_t n = contact.strand;
        const C3Vector& target = hair.target[n];
        const float gap = Dot(Sub(target, rest), out);
        if (gap < -0.10f * size) {
            continue;   // some braids hang in front in the animation, despite their bind pose
        }
        C3Vector& p = hair.pos[n];
        const C3Vector d = Sub(p, surface);
        const float depth = Dot(d, out);
        const float lateral = (Dot(d, d) - depth * depth) * inverseRadiusSq;
        if (depth < clearance && lateral < 1.0f) {
            // Taper off at the sides and near the roots. Bound the total displacement,
            // so a wind-blown hem cannot drag a strand away from its head.
            const float fade = std::min(1.0f, 2.0f * (1.0f - lateral));
            const float limit = fade * std::min(0.16f * size, 0.40f * hair.piece->nodes[n].reach * scale);
            const float room = limit - Dot(Sub(p, target), out);
            const float push = std::min(clearance - depth, room);
            if (push > 0.0f) {
                p = Add(p, Mul(out, push * fade));
            }
        }
    }
}

void CM2Cloth::Restore() {
    CM2Model* model = this->m_model;
    uint32_t* visible = model->m_skinSections;
    bool changes = false;

    for (const M2ClothRig::Piece& piece : this->m_rig->m_pieces) {
        for (uint16_t copy : piece.copies) {
            changes = changes || visible[copy];
        }
    }

    if (changes) {
        const bool optimized = model->m_optGeo != nullptr;
        model->UnoptimizeVisibleGeometry();

        for (const M2ClothRig::Piece& piece : this->m_rig->m_pieces) {
            for (size_t i = 0; i < piece.sections.size(); i++) {
                if (visible[piece.copies[i]]) {
                    visible[piece.sections[i]] = visible[piece.copies[i]];
                    visible[piece.copies[i]] = 0;
                }
            }
        }

        if (optimized) {
            model->OptimizeVisibleGeometry();
        }
    }
}

void CM2Cloth::Apply(C44Matrix* bones, const C44Matrix& root, const C44Matrix& view, const C44Matrix& viewInv) {
    std::chrono::steady_clock::time_point begin;

    if (CM2Cloth::s_measure) {
        begin = std::chrono::steady_clock::now();
    }

    const float dt = this->m_pending;
    this->m_pending = 0.0f;

    // The root's place in the world, from numbers that do not change while the camera turns.
    const CM2Model* top = this->m_model;

    while (top->m_attachParent) {
        top = top->m_attachParent;
    }

    const C3Vector home(root.d0, root.d1, root.d2);
    C3Vector place(top->m_worldTransform.d0, top->m_worldTransform.d1, top->m_worldTransform.d2);

    if (top != this->m_model) {
        place = Add(place, Turn(Sub(home, C3Vector(top->m_matrixF4.d0, top->m_matrixF4.d1, top->m_matrixF4.d2)), viewInv));
    }

    const C3Vector ahead = Turn(C3Vector(root.a0, root.a1, root.a2), viewInv);
    const float facing = atan2f(ahead.y, ahead.x);
    const float scale = Length(ahead);
    C3Vector moved = Sub(place, this->m_place);
    float turned = facing - this->m_facing;
    turned -= 6.2831853f * floorf(turned / 6.2831853f + 0.5f);
    const bool lost = !this->m_placed || dt > kPause || Dot(moved, moved) > kJump * kJump || !Finite(moved);

    // The first frame does not know how fast the unit goes; the second does, and the cloth starts at that speed.
    const bool first = lost && (!this->m_placed || dt > kPause);
    const bool start = lost || (this->m_starting && dt > 0.0f);
    this->m_starting = first || (this->m_starting && dt <= 0.0f);

    if (dt > 0.0f || lost) {
        // Across a teleport it goes on at the speed it had.
        if (!lost && dt > 1.0e-4f) {
            this->m_velocity = Mul(moved, 1.0f / dt);
        } else if (!this->m_placed || dt > kPause) {
            this->m_velocity = C3Vector();
        }

        this->m_place = place;
        this->m_facing = facing;
        this->m_placed = true;
    }

    if (dt > 0.0f) {
        this->m_time = fmodf(this->m_time + std::min(dt, kPause), 1000.0f);
        const float step = kFadeSpeed * dt;
        this->m_blend += std::min(std::max(this->m_fade - this->m_blend, -step), step);
    }

    const size_t limbs = this->m_rig->m_limbs.size();
    this->m_limbsBefore = this->m_limbs;
    this->m_limbs.resize(limbs * 2);

    for (size_t i = 0; i < limbs; i++) {
        const M2ClothRig::Limb& limb = this->m_rig->m_limbs[i];
        this->m_limbs[2 * i] = Turn(Sub(Move(limb.a, bones[limb.bone]), home), viewInv);
        this->m_limbs[2 * i + 1] = Turn(Sub(Move(limb.b, bones[limb.bone]), home), viewInv);
    }

    if (this->m_limbsBefore.size() != this->m_limbs.size()) {
        this->m_limbsBefore = this->m_limbs;
    }

    // Claude SOFT: the chest is in the way of her hair, whatever size the character was made with.
    this->m_grown = this->m_rig->m_soft.m_push.empty() ? -1.0f : this->m_model->m_bodyShape.load(std::memory_order_relaxed);

    if (this->m_grown >= 0.0f) {
        const C44Matrix chest = this->m_rig->m_soft.ChestBone(bones);
        const C3Vector a = Turn(C3Vector(chest.a0, chest.a1, chest.a2), viewInv), b = Turn(C3Vector(chest.b0, chest.b1, chest.b2), viewInv);
        const C3Vector c = Turn(C3Vector(chest.c0, chest.c1, chest.c2), viewInv), d = Turn(Sub(C3Vector(chest.d0, chest.d1, chest.d2), home), viewInv);
        C44Matrix& m = this->m_chest;
        m.a0 = a.x; m.a1 = a.y; m.a2 = a.z; m.a3 = 0.0f;
        m.b0 = b.x; m.b1 = b.y; m.b2 = b.z; m.b3 = 0.0f;
        m.c0 = c.x; m.c1 = c.y; m.c2 = c.z; m.c3 = 0.0f;
        m.d0 = d.x; m.d1 = d.y; m.d2 = d.z; m.d3 = 1.0f;
        const float size = m.Determinant();
        this->m_grown = fabsf(size) > 1.0e-9f ? this->m_grown : -1.0f;

        if (this->m_grown >= 0.0f) {
            this->m_chestInv = m.Inverse(size);
        }
    }

    for (uint32_t kind = 0; kind < M2ClothRig::Kinds; kind++) {
        Moving& cloth = this->m_moving[kind];

        if (!cloth.piece) {
            continue;
        }

        const size_t count = cloth.piece->nodes.size();

        for (size_t n = 0; n < count; n++) {
            const M2ClothRig::Node& node = cloth.piece->nodes[n];
            C44Matrix& blend = cloth.blend[n];
            float* sum = &blend.a0;

            for (uint32_t i = 0; i < 16; i++) {
                sum[i] = 0.0f;
            }

            for (uint32_t k = 0; k < 4; k++) {
                if (node.weight[k] > 0.0f) {
                    const float* bone = &bones[node.bone[k]].a0;

                    for (uint32_t i = 0; i < 16; i++) {
                        sum[i] += bone[i] * node.weight[k];
                    }
                }
            }

            if (!cloth.fresh && dt > 0.0f) {
                cloth.before[n] = cloth.target[n];
            }

            cloth.target[n] = Turn(Sub(Move(node.bind, blend), home), viewInv);

            if (!node.faced) {
                cloth.normal[n] = Turn(Turn(node.out, blend), viewInv);
            }

            // How the cloth hung in the model's rest pose against how it hangs now: the difference is what gravity still
            // has to do, on a bent head or a swimmer's back.
            const C3Vector down = Unit(Turn(Turn(C3Vector(0.0f, 0.0f, -1.0f), blend), viewInv), C3Vector(0.0f, 0.0f, -1.0f));
            cloth.tilt[n] = Mul(Sub(C3Vector(0.0f, 0.0f, -1.0f), down), 0.5f * kGravity);
        }

        Normals(*cloth.piece, cloth.target, cloth.normal);

        for (C3Vector& normal : cloth.normal) {
            normal = Unit(normal, C3Vector());
        }

        if (start || cloth.fresh) {
            cloth.before = cloth.target;
            cloth.pos = cloth.target;
            cloth.speed.assign(count, this->m_velocity);
            cloth.fresh = false;
        } else if (dt > 0.0f) {
            this->Simulate(cloth, dt, moved, turned, scale);
        }

        this->Write(cloth, bones + this->m_rig->m_firstSlot + this->m_rig->m_slot[kind], root, view, viewInv);
    }

    if (CM2Cloth::s_measure) {
        s_nanoseconds += std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - begin).count();
        s_runs++;
    }
}

void CM2Cloth::Simulate(Moving& cloth, float dt, const C3Vector& movedAll, float turned, float scale) {
    const M2ClothRig::Piece& piece = *cloth.piece;
    const Stuff& stuff = kStuff[piece.kind];
    const size_t count = piece.nodes.size();
    const float strength = this->m_params.strength;
    const float span = std::min(dt, kMaxSteps * kLongestStep);
    const uint32_t steps = std::min(kMaxSteps, static_cast<uint32_t>(ceilf(span / kLongestStep - 0.01f)) + (span <= 0.0f ? 1u : 0u));
    const float h = span / std::max(1u, steps);

    if (!(h > 1.0e-6f)) {
        return;
    }

    // Of the unit's own movement the cloth feels no more than a gallop, and no more than the time it is given.
    C3Vector moved = Mul(movedAll, span / dt);
    const float distance = Length(moved);

    if (distance > kMaxDrive * span) {
        moved = Mul(moved, kMaxDrive * span / distance);
    }

    const C3Vector shift = Mul(moved, 1.0f / steps);

    // A turn leaves it behind only so far; a character spun around in one frame takes its cape along.
    const float lag = std::min(std::max(0.55f * turned, -kMaxLag * span), kMaxLag * span);
    const float carry = turned - lag;

    if (fabsf(carry) > 1.0e-5f) {
        const float c = cosf(carry), s = sinf(carry);

        for (size_t n = 0; n < count; n++) {
            C3Vector& p = cloth.pos[n];
            p = C3Vector(p.x * c - p.y * s, p.x * s + p.y * c, p.z);
            C3Vector& v = cloth.speed[n];
            const C3Vector own = Sub(v, this->m_velocity);
            v = Add(this->m_velocity, C3Vector(own.x * c - own.y * s, own.x * s + own.y * c, own.z));
        }
    }

    for (size_t i = 0; i < piece.links.size(); i++) {
        cloth.rest[i] = Length(Sub(cloth.target[piece.links[i].a], cloth.target[piece.links[i].b]));
    }

    for (size_t n = 0; n < count; n++) {
        const M2ClothRig::Node& node = piece.nodes[n];
        cloth.tether[n] = std::max(1.02f * node.reach * scale, Length(Sub(cloth.target[n], cloth.target[node.anchor])));
    }

    const float water = this->m_params.swimming ? 3.0f : 1.0f;
    const float weight = this->m_params.swimming ? 0.15f : 1.0f;
    const float drag = stuff.drag * water;
    const float slip = stuff.slip * water;
    const float floor = this->m_params.grounded ? 0.03f : -1.0e9f;
    const bool legs = (piece.kind == M2ClothRig::Cape || piece.kind == M2ClothRig::Tabard) && !this->m_limbs.empty();
    const C3Vector& wind = this->m_params.wind;
    const uint32_t limbs = static_cast<uint32_t>(this->m_limbs.size() / 2);
    const bool hair = piece.kind == M2ClothRig::Hair;
    const bool limitCorrections = hair || piece.kind == M2ClothRig::Cape;
    auto animatedVelocity = [&](size_t n) {
        return Add(this->m_velocity, Mul(Sub(cloth.target[n], cloth.before[n]), 1.0f / dt));
    };

    for (uint32_t step = 0; step < steps; step++) {
        const float at = static_cast<float>(step + 1) / steps;
        const float time = this->m_time - span + (step + 1) * h;
        std::vector<C3Vector>& old = cloth.shown;       // borrowed: Write fills it

        for (size_t n = 0; n < count; n++) {
            const M2ClothRig::Node& node = piece.nodes[n];
            const C3Vector target = Mix(cloth.before[n], cloth.target[n], at);
            old[n] = cloth.pos[n];

            if (node.reach == 0.0f) {
                cloth.pos[n] = target;
                continue;
            }

            C3Vector v = cloth.speed[n];
            C3Vector air = Sub(wind, v);
            air.z *= 0.6f;
            const float across = Dot(air, cloth.normal[n]);
            const float speed = std::min(Length(air), 14.0f);
            const float ripple = stuff.flutter * drag * speed
                * (sinf(time * (5.0f + 0.7f * speed) - stuff.wave * (node.reach * 6.5f - node.bind.y * 2.0f)) + 0.5f * sinf(time * (8.3f + 0.9f * speed) - stuff.wave * (node.reach * 9.0f + node.bind.y * 5.0f)));
            C3Vector push = Add(Mul(air, slip), Mul(cloth.normal[n], drag * across + ripple));
            push = Add(push, Mul(cloth.tilt[n], weight));
            push = Add(push, Mul(Sub(animatedVelocity(n), v), stuff.damping));
            v = Add(v, Mul(push, h));

            const float spring = stuff.stiffness * weight * kGravity / (std::max(node.reach * scale, stuff.shortest) * strength);
            const C3Vector way = Add(Sub(target, cloth.pos[n]), shift);
            v = Mul(Add(v, Mul(way, spring * h)), 1.0f / (1.0f + spring * h * h));
            cloth.pos[n] = Sub(Add(cloth.pos[n], Mul(v, h)), shift);

            if (limitCorrections) {
                cloth.speed[n] = v;   // velocity before bend and contact corrections
            }
        }

        auto pull = [&](bool last) {
            for (size_t i = 0; i < piece.links.size(); i++) {
                const M2ClothRig::Link& link = piece.links[i];
                const float wa = piece.nodes[link.a].reach > 0.0f ? 1.0f : 0.0f;
                const float wb = piece.nodes[link.b].reach > 0.0f ? 1.0f : 0.0f;
                const C3Vector d = Sub(cloth.pos[link.b], cloth.pos[link.a]);
                const float length = Length(d);

                if (length < 1.0e-6f) {
                    continue;
                }

                float off = length - cloth.rest[i];

                if (last) {
                    off = link.bend ? 0.0f : std::max(0.0f, length - 1.03f * cloth.rest[i]);
                } else if (link.bend) {
                    // Only against folding over; a cloth bends.
                    off = length < 0.8f * cloth.rest[i] ? 0.25f * (length - 0.8f * cloth.rest[i]) : 0.0f;
                } else if (off < 0.0f) {
                    off *= 1.0f - stuff.give;
                }

                if (off == 0.0f) {
                    continue;
                }

                const C3Vector fix = Mul(d, off / (length * (wa + wb)));
                cloth.pos[link.a] = Add(cloth.pos[link.a], Mul(fix, wa));
                cloth.pos[link.b] = Sub(cloth.pos[link.b], Mul(fix, wb));
            }
        };

        for (uint32_t iteration = 0; iteration < kIterations; iteration++) {
            pull(false);
        }

        // A strand curves, it has no creases: from the root on, each part goes on much the way the one before it does.
        if (stuff.bend > 0.0f) {
            const float c = cosf(stuff.bend), s = sinf(stuff.bend);

            for (const uint16_t n : cloth.order) {
                const uint32_t up = piece.nodes[n].up, root = piece.nodes[up].up;
                Rot rot;

                if (piece.nodes[n].reach == 0.0f || root == up || !Swing(Unit(Sub(cloth.target[up], cloth.target[root]), C3Vector(0.0f, 0.0f, -1.0f)),
                        Unit(Sub(cloth.pos[up], cloth.pos[root]), C3Vector(0.0f, 0.0f, -1.0f)), rot)) {
                    continue;
                }

                const C3Vector straight = Unit(rot.Apply(Sub(cloth.target[n], cloth.target[up])), C3Vector(0.0f, 0.0f, -1.0f));
                const C3Vector way = Sub(cloth.pos[n], cloth.pos[up]);
                const float length = Length(way);
                const float along = Dot(way, straight);

                if (along < c * length) {
                    const C3Vector side = Unit(Sub(way, Mul(straight, along)), cloth.normal[n]);
                    cloth.pos[n] = Add(cloth.pos[up], Mul(Add(Mul(straight, c), Mul(side, s)), length));
                }
            }
        }

        for (size_t n = 0; n < count; n++) {
            const M2ClothRig::Node& node = piece.nodes[n];

            if (node.reach == 0.0f) {
                continue;
            }

            C3Vector& p = cloth.pos[n];
            const C3Vector target = Mix(cloth.before[n], cloth.target[n], at);

            // The body: behind the animated cloth.
            const C3Vector& normal = cloth.normal[n];
            const float depth = Dot(Sub(p, target), normal) + stuff.margin * scale;

            if (depth < 0.0f) {
                p = Sub(p, Mul(normal, depth));
            }

            if (legs) {
                for (uint32_t i = 0; i < limbs; i++) {
                    const C3Vector a = Mix(this->m_limbsBefore[2 * i], this->m_limbs[2 * i], at);
                    const C3Vector b = Mix(this->m_limbsBefore[2 * i + 1], this->m_limbs[2 * i + 1], at);
                    const C3Vector along = Sub(b, a);
                    const float whole = std::max(Dot(along, along), 1.0e-6f);
                    const float radius = (this->m_rig->m_limbs[i].radius + 0.02f) * scale;
                    const C3Vector out = Sub(p, Add(a, Mul(along, std::min(std::max(Dot(Sub(p, a), along) / whole, 0.0f), 1.0f))));
                    const float square = Dot(out, out);

                    if (square >= radius * radius) {
                        continue;
                    }

                    // Where the animation itself lets the cloth touch the leg, that is as far out as it needs to be.
                    const C3Vector rest = Sub(target, Add(a, Mul(along, std::min(std::max(Dot(Sub(target, a), along) / whole, 0.0f), 1.0f))));
                    const float clear = std::min(radius * radius, Dot(rest, rest));

                    if (square < clear) {
                        // Out the cloth's own side, whichever side of the leg's middle it got to.
                        const float ahead = Dot(out, normal);
                        const float side = std::max(0.0f, square - ahead * ahead);
                        p = Add(p, Mul(normal, std::max(0.0f, sqrtf(std::max(0.0f, clear - side)) - ahead)));
                    }
                }
            }

            // No further from its place than the setting allows, nor from where it hangs than it is long.
            const float most = std::max(node.reach * scale * (0.02f + stuff.most * strength), 0.01f);
            C3Vector away = Sub(p, target);
            float length = Length(away);

            if (length > most) {
                p = Add(target, Mul(away, most / length));
            }

            const C3Vector& anchor = cloth.pos[node.anchor];
            away = Sub(p, anchor);
            length = Length(away);

            if (length > cloth.tether[n]) {
                p = Add(anchor, Mul(away, cloth.tether[n] / length));
            }

            // In front of the chest, not in it. What it gives way anyhow comes on top of where the node is (M2SoftRig::Drape).
            if (this->m_grown >= 0.0f && hair) {
                const M2SoftRig& soft = this->m_rig->m_soft;
                const float push = node.push * M2SoftRig::kPush * soft.m_size * this->m_grown;
                const C3Vector q = Move(p, this->m_chestInv);
                float front = -1.0e9f, own, here;

                for (const float aside : {0.0f, -kWide, kWide}) {
                    if (soft.Front(C3Vector(q.x, q.y + aside * soft.m_size, q.z), this->m_grown, here)) {
                        front = std::max(front, here);
                    }
                }

                if (q.x + push < front + kThick * soft.m_size) {
                    // As far before it as the animation holds it before the chest it was made for: a braid is thick.
                    const C3Vector t = Move(target, this->m_chestInv);
                    const float clear = soft.Front(t, 0.0f, own) ? t.x - own : -1.0f;
                    const bool before = clear > -kBefore * soft.m_size;
                    const float in = front + std::min(std::max(clear, kSpare * soft.m_size), kThick * soft.m_size) - q.x - push;

                    if (in > 0.0f && in < (before ? kOut : kPast) * soft.m_size) {
                        p = Add(p, Turn(C3Vector(in, 0.0f, 0.0f), this->m_chest));
                    }
                }
            }

            if (p.z < floor) {
                p.z = std::max(p.z, std::min(floor, target.z));
            }

        }

        // Apply visits the cape first. It is already at the end of the frame,
        // so only match it on the last substep, before limiting strand stretch.
        if (hair && step + 1 == steps && !this->m_contacts.empty()) {
            this->SeparateHair(scale);
        }
        pull(true);

        for (size_t n = 0; n < count; n++) {
            if (piece.nodes[n].reach == 0.0f) {
                cloth.speed[n] = this->m_velocity;
                continue;
            }

            C3Vector& p = cloth.pos[n];
            C3Vector v = Mul(Add(Sub(p, old[n]), shift), 1.0f / h);

            if (limitCorrections) {
                // A position correction divided by a short step can launch the cloth back the other way.
                // Keep the corrected position, but only cancel motion into the constraint relative to
                // the animation. Leave tangential motion alone.
                const C3Vector& freeVelocity = cloth.speed[n];
                const C3Vector correction = Sub(v, freeVelocity);
                const float into = Dot(Sub(animatedVelocity(n), freeVelocity), correction);
                const float fraction = into / std::max(Dot(correction, correction), 1.0e-12f);
                v = Add(freeVelocity, Mul(correction, std::clamp(fraction, 0.0f, 1.0f)));
            }

            const float speed = Length(v);

            if (speed > kMaxSpeed) {
                v = Mul(v, kMaxSpeed / speed);
            }

            if (!Finite(p) || !Finite(v)) {
                p = cloth.target[n];
                v = this->m_velocity;
            }

            cloth.speed[n] = v;
        }
    }
}

void CM2Cloth::Write(Moving& cloth, C44Matrix* out, const C44Matrix& root, const C44Matrix& view, const C44Matrix& viewInv) {
    const M2ClothRig::Piece& piece = *cloth.piece;
    const size_t count = piece.nodes.size();
    const C3Vector home(root.d0, root.d1, root.d2);
    static thread_local std::vector<C3Vector> normal;

    for (size_t n = 0; n < count; n++) {
        cloth.shown[n] = Mix(cloth.target[n], cloth.pos[n], this->m_blend);
    }

    normal = cloth.normal;
    Normals(piece, cloth.shown, normal);

    for (size_t n = 0; n < count; n++) {
        const M2ClothRig::Node& node = piece.nodes[n];
        const C44Matrix& blend = cloth.blend[n];

        if (node.reach == 0.0f) {
            out[n] = blend;
            continue;
        }

        const C3Vector alongA = Unit(Sub(cloth.target[node.up], cloth.target[n]), C3Vector(0.0f, 0.0f, 1.0f));
        const C3Vector alongB = Unit(Sub(cloth.shown[node.up], cloth.shown[n]), alongA);
        Rot rot;
        const bool turns = (node.faced && Frame(alongA, cloth.normal[n], alongB, normal[n], rot)) || Swing(alongA, alongB, rot);

        auto row = [&](float x, float y, float z) {
            const C3Vector v(x, y, z);
            return turns ? Turn(rot.Apply(Turn(v, viewInv)), view) : v;
        };

        const C3Vector a = row(blend.a0, blend.a1, blend.a2);
        const C3Vector b = row(blend.b0, blend.b1, blend.b2);
        const C3Vector c = row(blend.c0, blend.c1, blend.c2);
        const C3Vector at = Add(Turn(cloth.shown[n], view), home);
        C44Matrix& m = out[n];
        m.a0 = a.x; m.a1 = a.y; m.a2 = a.z; m.a3 = 0.0f;
        m.b0 = b.x; m.b1 = b.y; m.b2 = b.z; m.b3 = 0.0f;
        m.c0 = c.x; m.c1 = c.y; m.c2 = c.z; m.c3 = 0.0f;
        m.d0 = at.x - (node.bind.x * a.x + node.bind.y * b.x + node.bind.z * c.x);
        m.d1 = at.y - (node.bind.x * a.y + node.bind.y * b.y + node.bind.z * c.y);
        m.d2 = at.z - (node.bind.x * a.z + node.bind.y * b.z + node.bind.z * c.z);
        m.d3 = 1.0f;
    }
}
