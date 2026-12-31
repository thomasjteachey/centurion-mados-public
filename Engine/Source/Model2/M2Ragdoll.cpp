#include "Engine/Source/Model2/M2Ragdoll.h"
#include <algorithm>
#include <cmath>
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Silly.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"

// Claude RAGDOLL: see M2Ragdoll.h.

uint32_t CM2Ragdoll::s_active = 0;
uint32_t CM2Ragdoll::s_frameRays = CM2Ragdoll::kFrameRays;

namespace {

constexpr uint32_t kMaxBodies = 40;
constexpr uint32_t kIterations = 8;
constexpr float kMinShare = 0.004f;        // a bone carrying less of the mesh than this rides on its parent
constexpr float kRootShare = 0.02f;
constexpr float kCarrySpeed = 0.6f;        // yd/s: the anchor moving faster than this carries the body with it
constexpr float kCalmSpeedSq = 0.02f;      // (yd/s)^2
constexpr uint32_t kGroundBudget = 12;     // ground rays a frame for one body, where all of them together leave it so many
constexpr uint32_t kLeastRays = 6;         // and at least this many: fewer, and limbs stretch on a hillside
constexpr float kUnseen = 1.0e4f;          // yd off: "the ground was looked up over there" has it looked up again
constexpr float kMaxSize = 12.0f;          // yd: anything bigger falls by its own animation
constexpr float kLaunchShare = 0.8f;       // a blow sends the whole body off, not only the hips: this much of the unit's speed
constexpr float kSlideSpeed = 6.0f;         // yd/s: a body lands no faster than this, or its limbs outrun the hips
constexpr float kJump = 4.0f;              // yd in one frame: the unit was put somewhere else, not thrown there
constexpr float kLimbShare = 0.03f;        // a part carrying this much of the mesh is a limb or a head, not a finger
constexpr float kTrunkFold = -0.77f;       // cosine of the smallest angle inside the trunk (140 degrees)
constexpr float kHipFold = -0.17f;         // and between the trunk and a leg (100 degrees)
constexpr float kHoldTime = 1.0f;          // s the joints keep their full pull back to the start pose
constexpr float kLabelPull = 8.0f;          // 1/s: how fast the name goes to its place over the body
constexpr float kSlackTime = 1.5f;         // s over which that pull then fades to nothing
constexpr float kShovedAge = 7.0f;         // s: a body at rest that is shoved goes on from this age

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
    float len = Len(a);
    if (!(len > 1.0e-5f)) return false;
    out = a * (1.0f / len);
    return true;
}

bool Finite(const C3Vector& a) {
    return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}

// The shortest distance two ends of a joint may come to: sides a and b, folded to the smallest angle allowed.
float FoldedDistance(float a, float b, float minCos) {
    return sqrtf(std::max(0.0f, a * a + b * b - 2.0f * a * b * minCos));
}

// An orthonormal frame from two directions that are not parallel.
bool MakeFrame(const C3Vector& a, const C3Vector& b, C3Vector* frame) {
    if (!Unit(a, frame[0])) return false;
    if (!Unit(Cross(a, b), frame[2])) return false;
    frame[1] = Cross(frame[2], frame[0]);
    return true;
}

}

C3Vector CM2Ragdoll::Rot::Apply(const C3Vector& v) const {
    return this->r[0] * v.x + this->r[1] * v.y + this->r[2] * v.z;
}

void CM2Ragdoll::SetFrameRays(uint32_t rays) {
    s_frameRays = rays;
}

uint32_t CM2Ragdoll::ActiveCount() {
    return s_active;
}

CM2Ragdoll::~CM2Ragdoll() {
    if (!this->m_asleep && s_active) {
        s_active--;
    }
}

bool CM2Ragdoll::Asleep() const {
    return this->m_asleep;
}

uint32_t CM2Ragdoll::BoneCount() const {
    return static_cast<uint32_t>(this->m_world.size());
}

const C44Matrix* CM2Ragdoll::World() const {
    return this->m_world.data();
}

void CM2Ragdoll::Describe(uint32_t& bodies, uint32_t& particles, float& size, float& age, float& away) const {
    bodies = static_cast<uint32_t>(this->m_bodies.size());
    particles = static_cast<uint32_t>(this->m_particles.size());
    size = this->m_size;
    age = this->m_age;
    const float dx = this->m_particles[0].pos.x - (this->m_anchor.x + this->m_rootOffset.x);
    const float dy = this->m_particles[0].pos.y - (this->m_anchor.y + this->m_rootOffset.y);
    away = sqrtf(dx * dx + dy * dy);
}

// Over the hips, above whatever part of the body is highest; from the anchor.
C3Vector CM2Ragdoll::LabelPlace() const {
    float top = this->m_particles[0].pos.z;

    for (const Particle& particle : this->m_particles) {
        top = std::max(top, particle.pos.z);
    }

    const C3Vector& hips = this->m_particles[0].pos;
    return C3Vector(hips.x, hips.y, top) - this->m_anchor;
}

void CM2Ragdoll::SetLabel(const C3Vector& pos) {
    this->m_label = pos - this->m_anchor;
    this->m_labelSpeed = C3Vector(0.0f, 0.0f, 0.0f);
    this->m_labelGap = std::max(this->m_label.z - this->LabelPlace().z, 0.0f);
}

void CM2Ragdoll::MoveLabel(float dt) {
    if (!(dt > 0.0f)) {
        return;
    }

    // A critically damped spring, solved exactly: the same path at every frame rate, with no overshoot and no kink.
    C3Vector place = this->LabelPlace();
    place.z += this->m_labelGap;
    const C3Vector off = this->m_label - place;
    const C3Vector gain = (this->m_labelSpeed + off * kLabelPull) * dt;
    const float fade = expf(-kLabelPull * dt);
    this->m_label = place + (off + gain) * fade;
    this->m_labelSpeed = (this->m_labelSpeed - gain * kLabelPull) * fade;
}

C3Vector CM2Ragdoll::Label() const {
    return this->m_anchor + this->m_label;
}

CM2Ragdoll* CM2Ragdoll::Create(CM2Model* model, const M2RagdollParams& params) {
    if (!model || !(model->m_fFlags & 1) || (model->m_fFlags & 0x1000) || !model->m_shared || !model->m_scene || !model->m_boneMatrices) {
        return nullptr;
    }

    const M2Data* data = model->m_shared->m_data;
    const uint32_t boneCount = data ? data->m_bones.m_count : 0;

    if (boneCount < 4 || boneCount >= 0x7FFF) {
        return nullptr;
    }

    // The skeleton: parents first.
    std::vector<int32_t> parent(boneCount);
    std::vector<uint32_t> depth(boneCount, 0);

    for (uint32_t b = 0; b < boneCount; b++) {
        uint32_t p = data->m_bones[b].m_parentIndex;
        parent[b] = p < boneCount && p != b ? static_cast<int32_t>(p) : -1;
    }

    for (uint32_t b = 0; b < boneCount; b++) {
        uint32_t steps = 0;

        for (int32_t p = parent[b]; p >= 0; p = parent[p]) {
            if (++steps > boneCount) {
                return nullptr;     // a loop in the parents
            }
        }

        depth[b] = steps;
    }

    std::vector<uint32_t> order(boneCount);

    for (uint32_t b = 0; b < boneCount; b++) {
        order[b] = b;
    }

    std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) { return depth[a] < depth[b]; });

    // How much of the mesh each bone carries, alone and with everything below it.
    std::vector<float> own(boneCount, 0.0f);
    float total = 0.0f;

    // Claude CLOTH: the vertices of the swinging copies come after the model's own, and name no bones of its.
    const uint32_t vertexCount = model->m_shared->m_clothRig ? model->m_shared->m_sourceVertexCount : data->m_vertices.m_count;

    for (uint32_t v = 0; v < vertexCount; v++) {
        const M2Vertex& vertex = data->m_vertices[v];

        for (uint32_t k = 0; k < 4; k++) {
            uint32_t weight = vertex.m_weights[k];
            uint32_t bone = vertex.m_indices[k];

            if (weight && bone < boneCount) {
                own[bone] += static_cast<float>(weight);
                total += static_cast<float>(weight);
            }
        }
    }

    if (!(total > 0.0f)) {
        return nullptr;
    }

    std::vector<float> subtree(own);

    for (uint32_t i = boneCount; i-- > 0;) {
        uint32_t b = order[i];

        if (parent[b] >= 0) {
            subtree[parent[b]] += subtree[b];
        }
    }

    CM2Ragdoll* rag = new CM2Ragdoll();
    rag->m_params = params;
    rag->m_bind.resize(boneCount);
    rag->m_world.resize(boneCount);

    std::vector<C3Vector> pivot(boneCount);
    const C44Matrix& viewInv = model->m_scene->m_viewInv;
    // Claude SILLY: a body falls in its own shape, not in the one jelly has just then.
    const C44Matrix* plain = model->m_silly ? model->m_silly->Plain() : nullptr;
    const C44Matrix* start = plain ? plain : model->m_boneMatrices;

    for (uint32_t b = 0; b < boneCount; b++) {
        rag->m_bind[b] = start[b] * viewInv;
        rag->m_world[b] = rag->m_bind[b];
        pivot[b] = data->m_bones[b].m_pivot * rag->m_bind[b];

        if (!Finite(pivot[b])) {
            delete rag;
            return nullptr;
        }
    }

    // The bone the body hangs from: the first one, going down from the top, that carries mesh itself or
    // splits into several parts that do (the hips of a biped).
    int32_t root = -1;

    for (uint32_t b = 0; b < boneCount; b++) {
        if (parent[b] < 0 && subtree[b] > 0.0f && (root < 0 || subtree[b] > subtree[root])) {
            root = static_cast<int32_t>(b);
        }
    }

    if (root < 0) {
        delete rag;
        return nullptr;
    }

    for (;;) {
        if (own[root] >= total * kRootShare) {
            break;
        }

        int32_t only = -1;
        uint32_t count = 0;

        for (uint32_t c = 0; c < boneCount; c++) {
            if (parent[c] == root && subtree[c] >= total * kRootShare) {
                count++;
                only = static_cast<int32_t>(c);
            }
        }

        if (count != 1) {
            break;
        }

        root = only;
    }

    // A root that carries no mesh itself only joins its parts: its particle sits between them, not at a
    // pivot that may lie on the floor under the model.
    C3Vector center = pivot[root];

    if (own[root] < total * kRootShare) {
        C3Vector sum(0.0f, 0.0f, 0.0f);
        uint32_t count = 0;

        for (uint32_t c = 0; c < boneCount; c++) {
            if (parent[c] == root && subtree[c] >= total * kRootShare) {
                sum += pivot[c];
                count++;
            }
        }

        if (count) {
            center = sum * (1.0f / count);
        }
    }

    std::vector<uint8_t> inRoot(boneCount, 0);
    inRoot[root] = 1;
    float size = 0.0f;

    for (uint32_t i = 0; i < boneCount; i++) {
        uint32_t b = order[i];

        if (parent[b] >= 0 && inRoot[parent[b]]) {
            inRoot[b] = 1;
        }

        if (inRoot[b] && own[b] > 0.0f) {
            size = std::max(size, Len(pivot[b] - center));
        }
    }

    if (!(size > 0.01f && size <= kMaxSize)) {
        delete rag;
        return nullptr;
    }

    // Bones read from a pose computed long ago (a model that was not drawn lately) can lie anywhere: a body
    // that does not start at its unit is not made.
    const C3Vector unit(model->m_worldTransform.d0, model->m_worldTransform.d1, model->m_worldTransform.d2);

    if (Len(center - unit) > 3.0f * size + 2.0f) {
        delete rag;
        return nullptr;
    }

    rag->m_size = size;
    rag->m_leash = params.leash * size;

    // Which bones become bodies: those far enough from the body above them. Too many: ask for longer ones.
    std::vector<int32_t> driverBone(boneCount, root);
    std::vector<uint8_t> simulated(boneCount, 0);
    float minLength = 0.12f * size;
    uint32_t bodyCount = 0;

    for (uint32_t attempt = 0; attempt < 10; attempt++) {
        std::fill(simulated.begin(), simulated.end(), uint8_t(0));
        simulated[root] = 1;
        bodyCount = 1;

        for (uint32_t i = 0; i < boneCount; i++) {
            uint32_t b = order[i];

            if (static_cast<int32_t>(b) == root) {
                driverBone[b] = root;
                continue;
            }

            if (!inRoot[b]) {
                driverBone[b] = root;
                continue;
            }

            int32_t above = driverBone[parent[b]];
            const C3Vector& abovePos = above == root ? center : pivot[above];

            if (subtree[b] >= total * kMinShare && Len(pivot[b] - abovePos) >= minLength) {
                simulated[b] = 1;
                driverBone[b] = static_cast<int32_t>(b);
                bodyCount++;
            } else {
                driverBone[b] = above;
            }
        }

        if (bodyCount <= kMaxBodies) {
            break;
        }

        minLength *= 1.3f;
    }

    if (bodyCount < 3 || bodyCount > kMaxBodies) {
        delete rag;
        return nullptr;
    }

    // Bodies, parents first; one particle each.
    std::vector<int32_t> bodyOf(boneCount, -1);
    rag->m_bodies.reserve(bodyCount);

    for (uint32_t i = 0; i < boneCount; i++) {
        uint32_t b = order[i];

        if (!simulated[b]) {
            continue;
        }

        Body body{};
        body.bone = static_cast<uint16_t>(b);
        body.parent = static_cast<int32_t>(b) == root ? int16_t(-1) : static_cast<int16_t>(bodyOf[driverBone[parent[b]]]);
        body.particle = static_cast<uint16_t>(rag->m_bodies.size());
        body.dirA = -1;
        body.dirB = -1;
        body.pivot0 = static_cast<int32_t>(b) == root ? center : pivot[b];
        body.rot.r[0] = C3Vector(1.0f, 0.0f, 0.0f);
        body.rot.r[1] = C3Vector(0.0f, 1.0f, 0.0f);
        body.rot.r[2] = C3Vector(0.0f, 0.0f, 1.0f);
        bodyOf[b] = static_cast<int32_t>(rag->m_bodies.size());
        rag->m_bodies.push_back(body);
    }

    rag->m_driver.resize(boneCount);
    std::vector<float> bodyWeight(bodyCount, 0.0f);

    for (uint32_t b = 0; b < boneCount; b++) {
        rag->m_driver[b] = static_cast<uint16_t>(bodyOf[driverBone[b]]);
        bodyWeight[rag->m_driver[b]] += own[b];
    }

    const float average = total / bodyCount;
    const float radius = std::clamp(params.radius * size, 0.03f, 0.9f);
    rag->m_particles.reserve(bodyCount * 2);

    for (uint32_t i = 0; i < bodyCount; i++) {
        float mass = std::clamp(bodyWeight[i] / average, 0.35f, 3.0f);
        Particle particle{};
        particle.pos = rag->m_bodies[i].pivot0;
        particle.prev = particle.pos;
        particle.invMass = 1.0f / mass;
        particle.radius = radius;
        rag->m_particles.push_back(particle);
    }

    std::vector<std::vector<uint16_t>> children(bodyCount);

    for (uint32_t i = 1; i < bodyCount; i++) {
        children[rag->m_bodies[i].parent].push_back(static_cast<uint16_t>(i));
    }

    // The trunk: the first body and every one below it that still leads to two limbs or more (spine, chest).
    // It hardly bends; without that a body folds shut like a pocket knife.
    std::vector<uint8_t> trunk(bodyCount, 0);

    for (uint32_t i = bodyCount; i-- > 0;) {
        uint32_t limbs = 0;

        for (uint16_t kid : children[i]) {
            limbs += trunk[kid] ? 2 : subtree[rag->m_bodies[kid].bone] >= total * kLimbShare ? 1 : 0;
        }

        trunk[i] = i == 0 || limbs >= 2;
    }

    auto distance = [&](uint32_t a, uint32_t b) { return Len(rag->m_particles[a].pos - rag->m_particles[b].pos); };
    auto link = [&](uint32_t a, uint32_t b, float minRest, bool soft) {
        Link l{};
        l.a = static_cast<uint16_t>(a);
        l.b = static_cast<uint16_t>(b);
        l.rest = distance(a, b);
        l.minRest = minRest;
        l.soft = soft;
        rag->m_links.push_back(l);
    };

    for (uint32_t i = 0; i < bodyCount; i++) {
        Body& body = rag->m_bodies[i];

        // The stick to the body above, and the angle it makes with that body's own stick.
        if (body.parent >= 0) {
            link(body.parent, i, 0.0f, false);
            const Body& above = rag->m_bodies[body.parent];

            if (above.parent >= 0) {
                float minCos = trunk[i] ? kTrunkFold : params.bendMinCos;
                float folded = FoldedDistance(distance(above.parent, body.parent), distance(body.parent, i), minCos);
                link(above.parent, i, std::min(folded, distance(above.parent, i) * 0.95f), true);
            }
        }

        // The bodies hanging from this one keep their distances to each other (hips, chest).
        const std::vector<uint16_t>& kids = children[i];

        if (kids.size() <= 6) {
            for (size_t a = 0; a < kids.size(); a++) {
                for (size_t b = a + 1; b < kids.size(); b++) {
                    link(kids[a], kids[b], 0.0f, false);
                }
            }
        } else {
            for (size_t a = 0; a < kids.size(); a++) {
                link(kids[a], kids[(a + 1) % kids.size()], 0.0f, false);
                link(kids[a], kids[(a + 2) % kids.size()], 0.0f, false);
            }
        }

        // A body with nothing below it gets a tip, so a hand, a foot or a head can turn on its joint.
        std::vector<uint16_t> ends(kids);

        if (kids.empty() && body.parent >= 0) {
            C3Vector along = rag->m_particles[i].pos - rag->m_particles[body.parent].pos;
            float length = Len(along);
            Particle tip{};
            tip.pos = rag->m_particles[i].pos + along * 0.6f;
            tip.prev = tip.pos;
            tip.invMass = 1.0f / 0.35f;
            tip.radius = radius * 0.8f;
            uint32_t index = static_cast<uint32_t>(rag->m_particles.size());
            rag->m_particles.push_back(tip);
            link(i, index, 0.0f, false);
            link(body.parent, index, std::min(FoldedDistance(length, length * 0.6f, params.bendMinCos), length * 1.6f * 0.95f), true);
            ends.push_back(static_cast<uint16_t>(index));
        }

        // What gives the body its orientation: the two ends that open the widest angle, or its only end.
        const C3Vector& here = rag->m_particles[i].pos;
        float best = 0.2f;

        for (size_t a = 0; a < ends.size(); a++) {
            for (size_t b = a + 1; b < ends.size(); b++) {
                C3Vector da, db;

                if (!Unit(rag->m_particles[ends[a]].pos - here, da) || !Unit(rag->m_particles[ends[b]].pos - here, db)) {
                    continue;
                }

                float open = Len(Cross(da, db));

                if (open > best) {
                    best = open;
                    body.dirA = static_cast<int16_t>(ends[a]);
                    body.dirB = static_cast<int16_t>(ends[b]);
                }
            }
        }

        if (body.dirB >= 0) {
            MakeFrame(rag->m_particles[body.dirA].pos - here, rag->m_particles[body.dirB].pos - here, body.frame0);
        } else {
            float longest = 0.0f;

            for (uint16_t end : ends) {
                float length = Len(rag->m_particles[end].pos - here);

                if (length > longest && Unit(rag->m_particles[end].pos - here, body.dir0)) {
                    longest = length;
                    body.dirA = static_cast<int16_t>(end);
                }
            }
        }
    }

    // The hips: no leg folds up against the far end of the trunk.
    uint32_t top = 0;

    for (uint32_t i = 1; i < bodyCount; i++) {
        if (trunk[i] && distance(0, i) > distance(0, top)) {
            top = i;
        }
    }

    if (top) {
        for (uint32_t hip = 1; hip < bodyCount; hip++) {
            if (rag->m_bodies[hip].parent != 0 || trunk[hip]) {
                continue;
            }

            for (uint16_t knee : children[hip]) {
                float folded = FoldedDistance(distance(hip, top), distance(hip, knee), kHipFold);
                link(knee, top, std::min(folded, distance(knee, top) * 0.95f), true);
            }
        }
    }

    // The start: the push at the top of the body, a little disorder everywhere, and the ground under each particle.
    rag->m_anchor = C3Vector(model->m_worldTransform.d0, model->m_worldTransform.d1, model->m_worldTransform.d2);
    rag->m_rootOffset = center - rag->m_anchor;

    float low = rag->m_particles[0].pos.z;
    float high = low;

    for (const Particle& particle : rag->m_particles) {
        low = std::min(low, particle.pos.z);
        high = std::max(high, particle.pos.z);
    }

    const float step = 1.0f / 60.0f;
    uint32_t seed = params.seed ? params.seed : static_cast<uint32_t>(reinterpret_cast<uintptr_t>(model) >> 4) * 2654435761u + model->m_scene->m_time;
    auto noise = [&]() {
        seed = seed * 1664525u + 1013904223u;
        return (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f) * 0.25f;
    };

    for (Particle& particle : rag->m_particles) {
        float t = high > low ? (particle.pos.z - low) / (high - low) : 0.0f;
        C3Vector velocity = params.push * t + C3Vector(noise(), noise(), 0.0f);
        particle.prev = particle.pos - velocity * step;
        particle.mark = particle.pos;
    }

    rag->m_time = step;
    rag->m_groundCursor = 0;

    // It still stands, on the ground its unit is on: what lies under the rest of it is looked up as it falls, and not
    // for a whole crowd at once.
    for (Particle& particle : rag->m_particles) {
        particle.groundX = particle.pos.x + kUnseen;
        particle.groundY = particle.pos.y;
        particle.groundZ = rag->m_anchor.z;
        particle.groundSlopeX = 0.0f;
        particle.groundSlopeY = 0.0f;
        particle.groundFound = false;
        particle.groundValid = true;
    }

    s_active++;
    return rag;
}

// Looks up the ground again under the particles that moved away from where it was last looked up.
void CM2Ragdoll::RefreshGround(const C3Vector& anchor) {
    const float reach = std::clamp(0.15f * this->m_size, 0.1f, 0.6f);
    const float up = std::clamp(0.75f * this->m_size, 0.45f, 1.5f);
    const float stepUp = std::clamp(0.12f * this->m_size, 0.15f, 0.4f);
    const uint32_t count = static_cast<uint32_t>(this->m_particles.size());
    uint32_t budget = std::clamp(s_frameRays / std::max(s_active, 1u), kLeastRays, kGroundBudget);

    for (uint32_t i = 0; i < count && budget; i++) {
        Particle& particle = this->m_particles[(this->m_groundCursor + i) % count];
        float dx = particle.pos.x - particle.groundX;
        float dy = particle.pos.y - particle.groundY;

        if (particle.groundValid && dx * dx + dy * dy < reach * reach) {
            continue;
        }

        float height = anchor.z;
        bool found = false;

        if (this->m_params.ground) {
            float hit;

            if (this->m_params.ground(particle.pos, up, 12.0f, &hit) && std::isfinite(hit)) {
                height = hit;
                found = true;
            }
        }

        // The slope, from the sample before this one: without it a body on a hillside lies on steps, and
        // hops each time a particle crosses onto the next one. A rise too steep to be a slope is a ledge.
        float slopeX = 0.0f;
        float slopeY = 0.0f;
        const float run = dx * dx + dy * dy;

        if (found && particle.groundValid && particle.groundFound && run > 1.0e-4f && run < reach * reach * 16.0f) {
            const float rise = height - particle.groundZ;

            if (rise * rise <= 2.25f * run && fabsf(rise) <= 2.0f * stepUp) {
                slopeX = dx * rise / run;
                slopeY = dy * rise / run;
            }
        }

        // A rail, a crate or a beam close by, well above the ground the unit lies on: it does not hold the body up. A hand
        // lifted onto one would find the next above it, and the body would climb the wall and hang there. What is not
        // so steep from where the unit is (45 degrees) may be a hillside, but even that never lifts a part from below.
        const float aside = hypotf(particle.pos.x - anchor.x, particle.pos.y - anchor.y);
        const float highest = anchor.z + stepUp + aside;

        if (found && (height > highest || (height > particle.pos.z + stepUp && height > anchor.z + stepUp))) {
            found = particle.groundValid && particle.groundFound && particle.groundZ <= highest;
            height = found ? particle.groundZ : anchor.z;
            slopeX = 0.0f;
            slopeY = 0.0f;
        }

        particle.groundX = particle.pos.x;
        particle.groundY = particle.pos.y;
        particle.groundZ = height;
        particle.groundSlopeX = slopeX;
        particle.groundSlopeY = slopeY;
        particle.groundFound = found;
        particle.groundValid = true;
        budget--;

        if (!budget) {
            this->m_groundCursor = (this->m_groundCursor + i + 1) % count;
        }
    }
}

void CM2Ragdoll::Collide(Particle& particle) {
    if (!particle.groundValid) {
        return;
    }

    float floor = particle.groundZ + particle.groundSlopeX * (particle.pos.x - particle.groundX)
        + particle.groundSlopeY * (particle.pos.y - particle.groundY) + particle.radius;

    if (particle.pos.z >= floor) {
        return;
    }

    // On the ground: no bounce, and it drags.
    particle.pos.z = floor;
    particle.prev.z = floor;
    const float keep = 1.0f - std::clamp(this->m_params.friction, 0.0f, 1.0f);
    particle.prev.x = particle.pos.x - (particle.pos.x - particle.prev.x) * keep;
    particle.prev.y = particle.pos.y - (particle.pos.y - particle.prev.y) * keep;
}

// soft < 0: a pass over the rigid sticks and the fold limits. Otherwise the joints are pulled that part of
// the way back to the angles they started with (once a step, so it does not depend on the pass count).
void CM2Ragdoll::Solve(float soft) {
    for (const Link& l : this->m_links) {
        if ((soft >= 0.0f) != l.soft && !(soft < 0.0f && l.minRest > 0.0f)) {
            continue;
        }

        Particle& a = this->m_particles[l.a];
        Particle& b = this->m_particles[l.b];
        C3Vector delta = b.pos - a.pos;
        float length = Len(delta);

        if (!(length > 1.0e-6f)) {
            continue;
        }

        float error;

        if (soft >= 0.0f) {
            error = (length - l.rest) * soft;
        } else if (!l.soft) {
            error = length - l.rest;
        } else if (length < l.minRest) {
            error = length - l.minRest;
        } else {
            continue;
        }

        C3Vector move = delta * (error / (length * (a.invMass + b.invMass)));
        a.pos += move * a.invMass;
        b.pos -= move * b.invMass;
    }
}

// Claude LOOSE
void CM2Ragdoll::Shove(const C3Vector& from, float speed) {
    if (!Finite(from) || !(speed > 0.0f)) {
        return;
    }

    if (this->m_asleep) {
        this->m_asleep = false;
        s_active++;
        this->m_age = kShovedAge;       // slack joints, and a few seconds to come to rest again
    }

    // Awake and nearly out of time: the same few seconds, or it is put to rest while it is in the air.
    this->m_age = std::min(this->m_age, kShovedAge);

    this->m_calm = 0;
    this->m_still = 0;
    this->m_window = 0.0f;
    const C3Vector& hips = this->m_particles[0].pos;
    C3Vector away(hips.x - from.x, hips.y - from.y, 0.0f);

    if (!Unit(away, away)) {
        away = C3Vector(0.0f, 0.0f, 0.0f);      // right under it: straight up
    }

    const float distance = hypotf(hips.x - from.x, hips.y - from.y);

    for (Particle& particle : this->m_particles) {
        // The side towards the explosion gets the most, so the body turns over.
        const float share = std::clamp(1.0f + 0.35f * (distance - hypotf(particle.pos.x - from.x, particle.pos.y - from.y)) / this->m_size, 0.65f, 1.35f);
        particle.prev -= (away * 0.6f + C3Vector(0.0f, 0.0f, 0.75f)) * (speed * share * this->m_time);
        particle.mark = particle.pos;
    }
}

void CM2Ragdoll::Step(float dt, const C3Vector& anchor) {
    if (!(dt > 0.0f) || !Finite(anchor)) {
        return;
    }

    const float passed = dt;
    dt = std::min(dt, 0.1f);
    C3Vector from = this->m_anchor;
    C3Vector move = anchor - from;
    this->m_anchor = anchor;

    if (this->m_asleep) {
        // At rest the body is a statue: it only goes where the anchor goes.
        if (Dot(move, move) > 0.0f) {
            for (Particle& particle : this->m_particles) {
                particle.pos += move;
                particle.prev += move;
            }

            this->WritePose();
        }

        return;
    }

    if (Len(move) > kJump) {
        for (Particle& particle : this->m_particles) {
            particle.pos += move;
            particle.prev += move;
            particle.mark += move;
        }

        this->RefreshGround(anchor);
        this->WritePose();
        return;
    }

    const bool carried = Len(move) > kCarrySpeed * passed;
    const float speed = carried ? sqrtf(move.x * move.x + move.y * move.y) / passed : 0.0f;

    const float up = carried ? move.z / passed : 0.0f;

    if (speed > this->m_launch || up > this->m_launchUp) {
        C3Vector launch(0.0f, 0.0f, std::max(up - this->m_launchUp, 0.0f) * kLaunchShare * this->m_time);

        if (speed > this->m_launch) {
            const float gain = kLaunchShare * (speed - this->m_launch) / (speed * passed) * this->m_time;
            launch.x = move.x * gain;
            launch.y = move.y * gain;
        }

        for (Particle& particle : this->m_particles) {
            particle.prev -= launch;
        }

        this->m_launch = std::max(this->m_launch, speed);
        this->m_launchUp = std::max(this->m_launchUp, up);
    } else if (speed < this->m_launch * 0.5f) {
        // Down: in the last frame of a flight the unit may still go a little way.
        if (this->m_launch > kSlideSpeed) {
            const float lost = 1.0f - kSlideSpeed / this->m_launch;

            for (Particle& particle : this->m_particles) {
                particle.prev += (particle.pos - particle.prev) * lost;
            }
        }

        this->m_launch = speed;
        this->m_launchUp = 0.0f;
    }

    const uint32_t steps = std::clamp(static_cast<uint32_t>(ceilf(dt * 60.0f)), 1u, 4u);
    const float h = std::min(dt / steps, 1.0f / 60.0f);
    Particle& root = this->m_particles[0];

    if (carried && passed > h * steps * 1.01f) {
        // A slow frame: the steps below do not make up all of it, and the unit flew on through the rest.
        const C3Vector skipped = move * (1.0f - h * steps / passed);

        for (Particle& particle : this->m_particles) {
            particle.pos += skipped;
            particle.prev += skipped;
        }

        from += skipped;
        move = anchor - from;
    }

    for (uint32_t s = 0; s < steps; s++) {
        const float ratio = h / this->m_time;
        const float keep = expf(-this->m_params.drag * h);
        this->m_time = h;

        for (Particle& particle : this->m_particles) {
            C3Vector velocity = (particle.pos - particle.prev) * (ratio * keep);
            particle.prev = particle.pos;
            particle.pos += velocity;
            particle.pos.z -= this->m_params.gravity * h * h;
        }

        const C3Vector target = from + move * (static_cast<float>(s + 1) / steps) + this->m_rootOffset;

        // The joints hold their angles through the fall, then go slack: a body on the ground has nothing
        // left that moves a hand back to where it was.
        const float hold = this->m_params.bendStiffness * std::clamp(1.0f - (this->m_age - kHoldTime) / kSlackTime, 0.0f, 1.0f);

        if (hold > 0.0f) {
            this->Solve(1.0f - expf(-hold * h));
        }

        for (uint32_t i = 0; i < kIterations; i++) {
            if (carried) {
                // The server is moving the unit: the hips go with it and the rest trails behind.
                root.pos += (target - root.pos) * 0.5f;
            } else {
                // At rest the hips may fall and slide, but only so far from where the unit is.
                float dx = root.pos.x - target.x;
                float dy = root.pos.y - target.y;
                float away = sqrtf(dx * dx + dy * dy);

                if (away > this->m_leash) {
                    float pull = (away - this->m_leash) / away * 0.5f;
                    root.pos.x -= dx * pull;
                    root.pos.y -= dy * pull;
                }
            }

            this->Solve(-1.0f);

            for (Particle& particle : this->m_particles) {
                this->Collide(particle);
            }
        }

        float fastest = 0.0f;

        for (const Particle& particle : this->m_particles) {
            C3Vector step = particle.pos - particle.prev;

            if (!Finite(particle.pos)) {
                // Blown up: stop here, with the last good pose.
                this->m_asleep = true;
                s_active -= s_active ? 1 : 0;
                return;
            }

            fastest = std::max(fastest, Dot(step, step) / (h * h));
        }

        this->m_age += dt / steps;      // real time: a slow frame rate must not keep a body awake longer
        this->m_calm = !carried && fastest < kCalmSpeedSq ? this->m_calm + 1 : 0;
    }

    this->RefreshGround(anchor);
    this->WritePose();

    // The other sign of rest: nothing has gone anywhere for half a second, whatever its speed from step to
    // step (a particle held up by its sticks is never quite still).
    this->m_window += dt;

    if (this->m_window >= 0.25f) {
        const float still = 0.01f + 0.006f * this->m_size;
        float moved = 0.0f;

        for (Particle& particle : this->m_particles) {
            const C3Vector way = particle.pos - particle.mark;
            moved = std::max(moved, Dot(way, way));
            particle.mark = particle.pos;
        }

        this->m_window = 0.0f;
        this->m_still = !carried && moved < still * still ? this->m_still + 1 : 0;
    }

    if ((this->m_age > kHoldTime + kSlackTime * 0.7f && (this->m_calm > 45 || this->m_still >= 2)) || this->m_age > 12.0f) {
        this->m_asleep = true;
        s_active -= s_active ? 1 : 0;
    }
}

void CM2Ragdoll::Suspend() {
    if (!this->m_asleep) {
        this->m_asleep = true;
        this->m_suspended = true;
        s_active -= s_active ? 1 : 0;
    }
}

bool CM2Ragdoll::Suspended() const {
    return this->m_suspended;
}

void CM2Ragdoll::WritePose() {
    for (Body& body : this->m_bodies) {
        const C3Vector& here = this->m_particles[body.particle].pos;

        if (body.dirA < 0) {
            if (body.parent >= 0) {
                body.rot = this->m_bodies[body.parent].rot;
            }
        } else if (body.dirB < 0) {
            // One end: carried round by the body above, then swung the shortest way onto the end.
            Rot above;

            if (body.parent >= 0) {
                above = this->m_bodies[body.parent].rot;
            } else {
                above.r[0] = C3Vector(1.0f, 0.0f, 0.0f);
                above.r[1] = C3Vector(0.0f, 1.0f, 0.0f);
                above.r[2] = C3Vector(0.0f, 0.0f, 1.0f);
            }

            C3Vector start, now;

            if (!Unit(above.Apply(body.dir0), start) || !Unit(this->m_particles[body.dirA].pos - here, now)) {
                continue;
            }

            C3Vector axis = Cross(start, now);
            float sine = Len(axis);
            float cosine = Dot(start, now);

            if (sine < 1.0e-5f) {
                if (cosine > 0.0f) {
                    body.rot = above;
                    continue;
                }

                // Turned right round: any axis across it will do.
                axis = Cross(start, fabsf(start.x) < 0.9f ? C3Vector(1.0f, 0.0f, 0.0f) : C3Vector(0.0f, 1.0f, 0.0f));
                sine = 0.0f;
                cosine = -1.0f;
            }

            C3Vector k;

            if (!Unit(axis, k)) {
                continue;
            }

            for (uint32_t i = 0; i < 3; i++) {
                const C3Vector& v = above.r[i];
                body.rot.r[i] = v * cosine + Cross(k, v) * sine + k * (Dot(k, v) * (1.0f - cosine));
            }
        } else {
            // Two ends: the frame they make now against the frame they made at the start.
            C3Vector frame[3];

            if (!MakeFrame(this->m_particles[body.dirA].pos - here, this->m_particles[body.dirB].pos - here, frame)) {
                continue;
            }

            const C3Vector* f0 = body.frame0;
            body.rot.r[0] = frame[0] * f0[0].x + frame[1] * f0[1].x + frame[2] * f0[2].x;
            body.rot.r[1] = frame[0] * f0[0].y + frame[1] * f0[1].y + frame[2] * f0[2].y;
            body.rot.r[2] = frame[0] * f0[0].z + frame[1] * f0[1].z + frame[2] * f0[2].z;
        }
    }

    // v' = (v - pivot0) * rot + pos, after the bone's own start matrix.
    const uint32_t boneCount = static_cast<uint32_t>(this->m_world.size());

    for (uint32_t b = 0; b < boneCount; b++) {
        const Body& body = this->m_bodies[this->m_driver[b]];
        const Rot& rot = body.rot;
        const C3Vector t = this->m_particles[body.particle].pos - rot.Apply(body.pivot0);
        const C44Matrix delta(
            rot.r[0].x, rot.r[0].y, rot.r[0].z, 0.0f,
            rot.r[1].x, rot.r[1].y, rot.r[1].z, 0.0f,
            rot.r[2].x, rot.r[2].y, rot.r[2].z, 0.0f,
            t.x, t.y, t.z, 1.0f);
        this->m_world[b] = this->m_bind[b] * delta;
    }
}
