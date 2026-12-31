#include "Engine/Source/Model2/M2Gesture.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include "Engine/Source/Model2/M2Data.h"

// Claude GESTURE: see M2Gesture.h.

namespace {

constexpr uint16_t kNone = 0xFFFF;
constexpr uint32_t kSpineKey = 4, kHeadKey = 6;     // M2Data::m_boneIndicesById
constexpr uint32_t kHandRight = 1, kHandLeft = 2;   // attachments
constexpr uint32_t kFade = 180;                     // ms, when it is cut short
constexpr float kDegree = 0.017453293f;

float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

float Length(const C3Vector& a) {
    return sqrtf(Dot(a, a));
}

C3Vector Cross(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

C3Vector Mix(const C3Vector& a, const C3Vector& b, float t) {
    return a + (b - a) * t;
}

C3Vector Through(const C3Vector& p, const C44Matrix& m) {
    return C3Vector(p.x * m.a0 + p.y * m.b0 + p.z * m.c0 + m.d0, p.x * m.a1 + p.y * m.b1 + p.z * m.c1 + m.d1, p.x * m.a2 + p.y * m.b2 + p.z * m.c2 + m.d2);
}

// Turns about `from` and puts that point down at `to`.
C44Matrix Turn(const C3Vector& from, const C44Matrix& turn, const C3Vector& to) {
    C44Matrix m = turn;
    const C3Vector at = Through(from, turn);
    m.d0 = to.x - at.x;
    m.d1 = to.y - at.y;
    m.d2 = to.z - at.z;
    return m;
}

// The shortest turn from one direction to another.
C44Matrix Between(const C3Vector& from, const C3Vector& to) {
    const C3Vector axis = Cross(from, to);
    const float sine = Length(axis), cosine = Dot(from, to);

    if (sine < 1e-6f * (fabsf(cosine) + 1e-6f)) {
        return C44Matrix(1.0f);
    }

    return C44Matrix::Rotation(atan2f(sine, cosine), axis * (1.0f / sine), true);
}

// Two bones from `a` over `b` to `c` (as they are now) that are to reach from `from` to `to`. `b` goes to the side it is on
// already, and the more `weight` there is, the more towards `side`. At `from` = a, `to` = c, weight 0 nothing moves.
void Reach(const C3Vector& a, const C3Vector& b, const C3Vector& c, const C3Vector& from, C3Vector& to, const C3Vector& side, float weight, C3Vector& middle) {
    const float upper = Length(b - a), lower = Length(c - b);
    C3Vector along = to - from;
    const float wanted = Length(along);
    along = wanted > 1e-6f ? along * (1.0f / wanted) : C3Vector(0.0f, 0.0f, -1.0f);
    const float natural = Length(c - a);
    const float most = std::max(natural, 0.985f * (upper + lower)), least = std::min(natural, fabsf(upper - lower) + 0.01f * (upper + lower));
    const float distance = std::min(std::max(wanted, least), most);

    if (distance != wanted) {
        to = from + along * distance;
    }

    const C3Vector was = (c - a) * (1.0f / std::max(natural, 1e-6f));
    C3Vector out = (b - a) - was * Dot(b - a, was);
    out = out + side * (weight * 0.6f * upper);
    out = out - along * Dot(out, along);
    const float length = Length(out);
    out = length > 1e-6f ? out * (1.0f / length) : Cross(along, C3Vector(0.0f, 1.0f, 0.0f));
    const float reach = (upper * upper - lower * lower + distance * distance) / (2.0f * std::max(distance, 1e-6f));
    middle = from + along * reach + out * sqrtf(std::max(upper * upper - reach * reach, 0.0f));
}

// ------------------------------------------------------------------ the pose over time

struct Pose {
    float drop, back;           // the hips, in leg lengths
    float lean;                 // degrees, from here on: the whole trunk forward
    float tilt;                 // the hips alone, the behind out
    float nod;                  // the head, down
    float look;                 // over the right shoulder
    float tail;
    float knees;                // the hands on them, 0 to 1
    float side, rear;           // the right hand: out beside the hip, and behind it
    float shake, waggle, fan;   // 0 to 1
};

constexpr uint32_t kValues = sizeof(Pose) / sizeof(float);

struct Key {
    uint32_t at;
    Pose pose;
};

const Key kKeys[] = {
    //         drop   back   lean   tilt   nod    look   tail  knees  side  rear  shake waggle fan
    {0,      {0.00f, 0.00f, 0.0f,  0.0f,  0.0f,  0.0f,  0.0f,  0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}},
    {420,    {0.24f, 0.10f, 30.0f, 6.0f,  8.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}},
    {900,    {0.33f, 0.13f, 36.0f, 2.0f,  24.0f, 0.0f,  -8.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f}},
    {1050,   {0.20f, 0.24f, 42.0f, 24.0f, -6.0f, 0.0f,  40.0f, 1.0f, 0.0f, 0.0f, 0.2f, 0.6f, 0.0f}},
    {1250,   {0.22f, 0.24f, 42.0f, 24.0f, -8.0f, 5.0f,  48.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f}},
    {1600,   {0.20f, 0.20f, 36.0f, 20.0f, 0.0f,  60.0f, 40.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.5f, 0.0f}},
    {1850,   {0.14f, 0.12f, 24.0f, 14.0f, 4.0f,  95.0f, 30.0f, 0.4f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f}},
    {2080,   {0.10f, 0.08f, 17.0f, 10.0f, 6.0f,  105.f, 25.0f, 0.0f, 0.3f, 1.0f, 0.0f, 0.0f, 1.0f}},
    {2850,   {0.08f, 0.06f, 15.0f, 8.0f,  6.0f,  105.f, 15.0f, 0.0f, 0.3f, 1.0f, 0.0f, 0.0f, 1.0f}},
    {3120,   {0.03f, 0.02f, 6.0f,  2.0f,  2.0f,  40.0f, 5.0f,  0.0f, 0.6f, 0.0f, 0.0f, 0.0f, 0.0f}},
    {CM2Gesture::kLength, {}},
};

Pose PoseAt(uint32_t time) {
    uint32_t next = 1;

    while (next + 1 < sizeof(kKeys) / sizeof(kKeys[0]) && kKeys[next].at <= time) {
        next++;
    }

    const Key& a = kKeys[next - 1];
    const Key& b = kKeys[next];
    float t = std::min(static_cast<float>(time - a.at) / (b.at - a.at), 1.0f);
    t = t * t * (3.0f - 2.0f * t);
    Pose pose;

    for (uint32_t i = 0; i < kValues; i++) {
        const float from = reinterpret_cast<const float*>(&a.pose)[i];
        reinterpret_cast<float*>(&pose)[i] = from + (reinterpret_cast<const float*>(&b.pose)[i] - from) * t;
    }

    return pose;
}

// ------------------------------------------------------------------ the skeleton

struct Skeleton {
    const M2Data& data;

    uint32_t Count() const { return this->data.m_bones.m_count; }
    const C3Vector& Pivot(uint32_t bone) const { return this->data.m_bones[bone].m_pivot; }
    // The HD models have helper bones at the origin.
    bool Placed(uint32_t bone) const { return Length(this->Pivot(bone)) > 0.02f; }

    uint16_t Parent(uint32_t bone) const {
        const uint16_t parent = this->data.m_bones[bone].m_parentIndex;
        return parent < bone ? parent : kNone;
    }

    uint16_t Key(uint32_t key) const {
        const uint16_t bone = key < this->data.m_boneIndicesById.m_count ? this->data.m_boneIndicesById[key] : kNone;
        return bone < this->Count() ? bone : kNone;
    }

    bool Under(uint32_t bone, uint32_t top) const {
        for (uint16_t at = static_cast<uint16_t>(bone); at != kNone; at = this->Parent(at)) {
            if (at == top) {
                return true;
            }
        }

        return false;
    }

    // From just below `top` down to `bone`: the places on the way, each with the uppermost bone that is there.
    std::vector<uint16_t> Way(uint32_t bone, uint32_t top, float apart) const {
        std::vector<uint16_t> up, way;

        for (uint16_t at = static_cast<uint16_t>(bone); at != kNone && at != top; at = this->Parent(at)) {
            up.push_back(at);
        }

        for (size_t i = up.size(); i--;) {
            if (this->Placed(up[i]) && (way.empty() || Length(this->Pivot(up[i]) - this->Pivot(way.back())) > apart)) {
                way.push_back(up[i]);
            }
        }

        return way;
    }
};

// The bones that carry the longest two pieces of a way, one after the other.
bool Limb(const Skeleton& bones, const std::vector<uint16_t>& way, size_t end, float outside, uint16_t* limb) {
    float best = 0.0f;

    for (size_t middle = 1; middle < end; middle++) {
        const float lower = Length(bones.Pivot(way[end]) - bones.Pivot(way[middle]));

        for (size_t first = middle; first--;) {
            const float upper = Length(bones.Pivot(way[middle]) - bones.Pivot(way[first]));

            if (fabsf(bones.Pivot(way[first]).y) < outside) {
                break;
            }

            if (upper >= 0.7f * lower) {
                if (std::min(upper, lower) > best) {
                    best = std::min(upper, lower);
                    limb[0] = way[first];
                    limb[1] = way[middle];
                    limb[2] = way[end];
                }

                break;
            }
        }
    }

    return best > 0.0f;
}

bool FindLeg(const Skeleton& bones, uint16_t root, uint16_t spine, float sign, uint16_t* leg) {
    const float height = bones.Pivot(root).z;
    uint16_t lowest = kNone;

    for (uint32_t b = 0; b < bones.Count(); b++) {
        const C3Vector& at = bones.Pivot(b);

        if (bones.Placed(b) && at.y * sign > 0.04f * height && at.z < 0.3f * height && bones.Under(b, root) && !bones.Under(b, spine)
            && (lowest == kNone || at.z < bones.Pivot(lowest).z)) {
            lowest = static_cast<uint16_t>(b);
        }
    }

    if (lowest == kNone) {
        return false;
    }

    // The hip is where the way leaves the middle, the knee and the ankle the next two bends below it.
    const std::vector<uint16_t> way = bones.Way(lowest, root, 0.01f * height);
    uint32_t found = 0;

    for (size_t i = 0; i < way.size() && found < 3; i++) {
        const C3Vector& at = bones.Pivot(way[i]);

        if (!found ? at.y * sign > 0.04f * height : bones.Pivot(leg[found - 1]).z - at.z > 0.14f * height) {
            leg[found++] = way[i];
        }
    }

    return found == 3;
}

bool FindArm(const Skeleton& bones, uint16_t spine, uint32_t attachment, float height, uint16_t* arm) {
    const M2Data& data = bones.data;
    const uint16_t index = attachment < data.m_attachmentIndicesById.m_count ? data.m_attachmentIndicesById[attachment] : kNone;

    if (index >= data.m_attachments.m_count || data.m_attachments[index].m_bone >= bones.Count()) {
        return false;
    }

    // The wrist is above the bones in the palm that hold a weapon: those are at the attachment's own place.
    const C3Vector& palm = data.m_attachments[index].m_position;
    uint16_t wrist = kNone;

    for (uint16_t at = data.m_attachments[index].m_bone; at != kNone && at != spine; at = bones.Parent(at)) {
        if (bones.Placed(at) && Length(bones.Pivot(at) - palm) > 0.03f * height) {
            wrist = at;
            break;
        }
    }

    if (wrist == kNone) {
        return false;
    }

    const std::vector<uint16_t> way = bones.Way(wrist, spine, 0.04f * height);
    return way.size() >= 3 && Limb(bones, way, way.size() - 1, 0.2f * fabsf(bones.Pivot(wrist).y), arm);
}

}

CM2Gesture* CM2Gesture::Create(const M2Data& data) {
    const Skeleton bones{data};
    const uint16_t spine = bones.Key(kSpineKey), head = bones.Key(kHeadKey);

    if (spine == kNone || head == kNone || !bones.Under(head, spine)) {
        return nullptr;
    }

    const uint16_t trunk = bones.Parent(spine);

    if (trunk == kNone || bones.Pivot(trunk).z < 0.1f || bones.Pivot(head).z < bones.Pivot(trunk).z) {
        return nullptr;
    }

    CM2Gesture found;
    std::fill(found.m_bone, found.m_bone + Joints, kNone);
    found.m_bone[Trunk] = trunk;
    found.m_bone[Spine] = spine;
    found.m_bone[Head] = head;
    const float height = bones.Pivot(trunk).z;

    if (!FindLeg(bones, trunk, spine, 1.0f, &found.m_bone[ThighL]) || !FindLeg(bones, trunk, spine, -1.0f, &found.m_bone[ThighR])
        || !FindArm(bones, spine, kHandLeft, height, &found.m_bone[ArmL]) || !FindArm(bones, spine, kHandRight, height, &found.m_bone[ArmR])) {
        return nullptr;
    }

    // The neck: right below the head, and nothing else hangs from it that the arms do as well.
    const uint16_t neck = bones.Parent(head);

    if (neck != kNone && neck != spine && !bones.Under(found.m_bone[ArmL], neck) && bones.Placed(neck)) {
        found.m_bone[Neck] = neck;
    }

    // A tail goes a long way back from the hips, in more than one piece; a loincloth and a bag do not.
    float farthest = -0.45f * height;

    for (uint32_t b = 0; b < bones.Count(); b++) {
        const C3Vector& at = bones.Pivot(b);

        if (fabsf(at.y) > 0.06f * height || at.x - bones.Pivot(trunk).x > farthest || !bones.Placed(b) || !bones.Under(b, trunk) || bones.Under(b, spine)) {
            continue;
        }

        const std::vector<uint16_t> way = bones.Way(b, trunk, 0.06f * height);

        for (const uint16_t first : way) {
            if (bones.Pivot(first).x - bones.Pivot(trunk).x < -0.06f * height && way.size() >= 3) {
                found.m_bone[Tail] = first;
                farthest = at.x - bones.Pivot(trunk).x;
                break;
            }
        }
    }

    for (uint32_t j = 0; j < Joints; j++) {
        found.m_pivot[j] = found.m_bone[j] == kNone ? C3Vector(0.0f, 0.0f, 0.0f) : bones.Pivot(found.m_bone[j]);
    }

    found.m_hips = Mix(found.m_pivot[ThighL], found.m_pivot[ThighR], 0.5f);
    found.m_leg = 0.5f * (Length(found.m_pivot[ThighL] - found.m_pivot[ShinL]) + Length(found.m_pivot[ShinL] - found.m_pivot[FootL])
        + Length(found.m_pivot[ThighR] - found.m_pivot[ShinR]) + Length(found.m_pivot[ShinR] - found.m_pivot[FootR]));
    found.m_joint.assign(bones.Count(), Joints);

    for (uint32_t b = 0; b < bones.Count(); b++) {
        const uint16_t parent = bones.Parent(b);

        if (parent != kNone) {
            found.m_joint[b] = found.m_joint[parent];
        }

        for (uint32_t j = 0; j < Joints; j++) {
            if (found.m_bone[j] == b) {
                found.m_joint[b] = static_cast<uint8_t>(j);
            }
        }
    }

    return new CM2Gesture(found);
}

void CM2Gesture::Start(uint32_t now) {
    this->m_start = now;
    this->m_started = true;
    this->m_stopped = false;
}

void CM2Gesture::Stop(uint32_t now) {
    if (!this->m_stopped && this->Busy(now)) {
        this->m_stop = now;
        this->m_stopped = true;
    }
}

bool CM2Gesture::Busy(uint32_t now) const {
    return this->m_started && now - this->m_start < kLength && (!this->m_stopped || now - this->m_stop < kFade);
}

C3Vector CM2Gesture::Rear() const {
    return this->m_hips + C3Vector(-0.55f * this->m_leg, 0.0f, 0.0f);
}

void CM2Gesture::Apply(C44Matrix* bones, const C44Matrix& root, uint32_t now) const {
    if (!this->Busy(now)) {
        return;
    }

    const uint32_t time = now - this->m_start;
    const float scale = sqrtf(root.a0 * root.a0 + root.a1 * root.a1 + root.a2 * root.a2);

    if (!(scale > 1e-4f)) {
        return;
    }

    Pose pose = PoseAt(time);

    if (this->m_stopped) {
        const float left = 1.0f - static_cast<float>(now - this->m_stop) / kFade;

        for (uint32_t i = 0; i < kValues; i++) {
            reinterpret_cast<float*>(&pose)[i] *= left;
        }
    }

    const C44Matrix inverse = root.AffineInverse(scale);
    const float leg = this->m_leg, seconds = 0.001f * time;
    C3Vector at[Joints];            // the joints as the animation has them, in the model's space
    C44Matrix move[Joints];         // what the gesture does to each of them, there

    for (uint32_t j = 0; j < Joints; j++) {
        if (this->m_bone[j] != kNone) {
            at[j] = Through(Through(this->m_pivot[j], bones[this->m_bone[j]]), inverse);
        }
    }

    const float shake = pose.shake * sinf(75.0f * seconds), waggle = pose.waggle * sinf(27.0f * seconds);

    // The hips, with everything above them. They waggle and tilt alone: the spine takes it back.
    const C44Matrix hips = C44Matrix::RotationAroundX(waggle * 7.0f * kDegree) * C44Matrix::RotationAroundZ(waggle * 13.0f * kDegree)
        * C44Matrix::RotationAroundY((pose.lean + pose.tilt + 1.1f * shake) * kDegree);
    const C3Vector middle = Mix(at[ThighL], at[ThighR], 0.5f);
    move[Trunk] = Turn(middle, hips, middle + C3Vector(-pose.back * leg, 0.035f * waggle * leg, (-pose.drop + 0.006f * shake) * leg));
    const C44Matrix spine = C44Matrix::RotationAroundZ((-0.8f * waggle * 13.0f - 0.35f * pose.look) * kDegree) * C44Matrix::RotationAroundX(-0.8f * waggle * 7.0f * kDegree)
        * C44Matrix::RotationAroundY(-pose.tilt * kDegree);
    move[Spine] = Turn(at[Spine], spine, at[Spine]) * move[Trunk];

    // The head turns first and then comes up again by most of the lean.
    const bool neck = this->m_bone[Neck] != kNone;
    const float share = neck ? 0.5f : 1.0f;
    const C44Matrix head = C44Matrix::RotationAroundZ(-0.62f * share * pose.look * kDegree)
        * C44Matrix::RotationAroundY((pose.nod - 0.7f * pose.lean + 2.0f * shake) * share * kDegree);
    move[Neck] = neck ? Turn(at[Neck], head, at[Neck]) * move[Spine] : move[Spine];
    move[Head] = Turn(at[Head], head, at[Head]) * move[Neck];
    move[Tail] = Turn(at[Tail], C44Matrix::RotationAroundZ(-1.6f * waggle * 13.0f * kDegree) * C44Matrix::RotationAroundY(pose.tail * kDegree), at[Tail]) * move[Trunk];

    // The legs: the feet stay.
    C3Vector knee[2];
    const float bent = std::min(pose.drop * 5.0f, 1.0f);

    for (uint32_t i = 0; i < 2; i++) {
        const uint32_t thigh = i ? ThighR : ThighL, shin = thigh + 1, foot = thigh + 2;
        const C3Vector from = Through(at[thigh], move[Trunk]);
        C3Vector to = at[foot];
        const C3Vector side(1.0f, (i ? -0.45f : 0.45f), 0.0f);
        Reach(at[thigh], at[shin], at[foot], from, to, side, bent, knee[i]);
        move[thigh] = Turn(at[thigh], Between(at[shin] - at[thigh], knee[i] - from), from);
        move[shin] = Turn(at[shin], Between(at[foot] - at[shin], to - knee[i]), knee[i]);
        move[foot] = Turn(at[foot], C44Matrix(1.0f), to);
    }

    // The arms: both hands on the knees, then the right one out and around, and fanning behind.
    for (uint32_t i = 0; i < 2; i++) {
        const uint32_t arm = i ? ArmR : ArmL, fore = arm + 1, hand = arm + 2;
        const float outward = i ? -1.0f : 1.0f;
        const C3Vector a = Through(at[arm], move[Spine]), b = Through(at[fore], move[Spine]), c = Through(at[hand], move[Spine]);
        const C3Vector back = Through(middle, move[Trunk]);
        const float side = i ? pose.side : 0.0f, rear = i ? pose.rear : 0.0f;
        const float all = pose.knees + side + rear, over = std::max(all, 1.0f);
        const float flap = pose.fan * sinf(24.0f * seconds);
        C3Vector to = c * (1.0f - all / over);
        to = to + (knee[i] + C3Vector(-0.02f, 0.05f * outward, 0.17f) * leg) * (pose.knees / over);
        to = to + (back + C3Vector(-0.05f, 0.85f * outward, 0.12f) * leg) * (side / over);
        to = to + (back + C3Vector(-0.62f, (0.12f + 0.24f * flap) * outward, 0.06f + 0.08f * flap) * leg) * (rear / over);
        const float weight = std::min(all, 1.0f);
        const C3Vector elbow = Mix(C3Vector(-0.35f, outward, 0.1f), C3Vector(-0.4f, outward, 0.0f), rear / over);
        C3Vector bend;
        Reach(a, b, c, a, to, elbow, weight, bend);
        move[arm] = move[Spine] * Turn(a, Between(b - a, bend - a), a);
        move[fore] = move[Spine] * Turn(b, Between(c - b, to - bend), bend);
        move[hand] = move[fore] * Turn(to, C44Matrix::RotationAroundZ(flap * 28.0f * kDegree), to);
    }

    for (uint32_t j = 0; j < Joints; j++) {
        if (this->m_bone[j] != kNone) {
            move[j] = inverse * move[j] * root;
        }
    }

    for (uint32_t b = 0; b < this->m_joint.size(); b++) {
        if (this->m_joint[b] != Joints) {
            bones[b] = bones[b] * move[this->m_joint[b]];
        }
    }
}
