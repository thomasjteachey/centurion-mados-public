#include "Engine/Source/Model2/M2Silly.h"
#include <algorithm>
#include <cmath>
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Gesture.h"
#include "Engine/Source/Model2/M2Pose.h"

// Claude SILLY: see M2Silly.h.

using namespace M2Pose;
using G = CM2Gesture;

namespace {

constexpr uint16_t kNone = 0xFFFF;
constexpr float kPi = 3.14159265f;
constexpr float kDegree = 0.017453293f;
constexpr uint32_t kSwingMs = 620;
constexpr float kLongestStep = 1.0f / 120.0f;       // s
constexpr float kPause = 0.4f;                      // s without a picture: it starts anew
constexpr float kJump = 6.0f;                       // yd in one picture: it was put there

// The jelly: how often it swings a second, on a body two yards tall, and how soon that dies down.
constexpr float kTipHertz = 1.55f, kTipDamping = 0.13f;
constexpr float kMidHertz = 2.3f, kMidDamping = 0.15f;
constexpr float kHandHertz = 2.1f, kHandDamping = 0.2f;
constexpr float kGain = 1.7f;                        // for the eye
constexpr float kMost = 0.62f;                      // body heights the top gets away, at the very most
constexpr float kSquash = 0.9f;                     // how much of the way down is squashing
constexpr float kFeet = 0.3f;                       // body heights from the ground: where the jelly begins
constexpr float kHandMost = 0.8f;                   // arm lengths

float Clamp(float value, float least, float most) {
    return std::min(std::max(value, least), most);
}

bool Finite(const C3Vector& a) {
    return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}

// A direction, or a way: without the place.
C3Vector Along(const C3Vector& v, const C44Matrix& m) {
    return C3Vector(v.x * m.a0 + v.y * m.b0 + v.z * m.c0, v.x * m.a1 + v.y * m.b1 + v.z * m.c1, v.x * m.a2 + v.y * m.b2 + v.z * m.c2);
}

float Smooth(float t) {
    t = Clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Towards `to`, most of the way in `seconds`.
void Ease(float& value, float to, float dt, float seconds) {
    value += (to - value) * (1.0f - expf(-dt / seconds));

    if (fabsf(value - to) < 0.002f) {
        value = to;
    }
}

uint32_t Scramble(uint32_t value) {
    value ^= value >> 16;
    value *= 0x7FEB352Du;
    value ^= value >> 15;
    value *= 0x846CA68Bu;
    return value ^ (value >> 16);
}

C44Matrix X(float degrees) { return C44Matrix::RotationAroundX(degrees * kDegree); }
C44Matrix Y(float degrees) { return C44Matrix::RotationAroundY(degrees * kDegree); }
C44Matrix Z(float degrees) { return C44Matrix::RotationAroundZ(degrees * kDegree); }

// A yard at most of `most`, however far it is: gently, so that nothing stops dead.
C3Vector Within(const C3Vector& a, float most) {
    return a * (1.0f / (1.0f + Length(a) / std::max(most, 1e-4f)));
}

}

CM2Silly::~CM2Silly() = default;

CM2Silly* CM2Silly::Create(const M2Data& data, uint32_t seed) {
    const uint32_t count = data.m_bones.m_count;

    if (!count) {
        return nullptr;
    }

    CM2Silly* silly = new CM2Silly();
    silly->m_body.reset(CM2Gesture::Create(data));
    silly->m_seed = Scramble(seed + 1);
    silly->m_style = static_cast<uint8_t>(silly->m_seed % Styles);
    silly->m_pivots.resize(count);
    silly->m_holder.resize(count);
    silly->m_bends.resize(count);
    float top = 0.0f;

    for (uint32_t b = 0; b < count; b++) {
        const C3Vector& pivot = data.m_bones[b].m_pivot;
        const uint16_t parent = data.m_bones[b].m_parentIndex;
        silly->m_pivots[b] = pivot;
        silly->m_holder[b] = static_cast<uint16_t>(b);

        // The HD models have helper bones at the origin: those are wherever the bone above them is.
        if (Length(pivot) <= 0.02f && parent < b) {
            silly->m_pivots[b] = silly->m_pivots[parent];
            silly->m_holder[b] = silly->m_holder[parent];
        }

        top = std::max(top, pivot.z);
    }

    // The bones of an effect can be anywhere; the body is no taller than its box.
    const float box = data.m_bounds.m_extent.t.z;
    silly->m_height = silly->m_body ? 1.12f * silly->m_body->m_pivot[G::Head].z : (box > 0.05f ? std::min(1.1f * top, box) : 1.1f * top);

    if (!(silly->m_height > 0.05f)) {
        silly->m_height = box > 0.05f ? box : 1.0f;
    }

    return silly;
}

void CM2Silly::Prepare(const Params& params) {
    const C3Vector moved = params.place - this->m_last;
    this->m_last = params.place;

    if (this->m_placed && params.dt > 1e-4f && Length(moved) < kJump) {
        const float speed = sqrtf(moved.x * moved.x + moved.y * moved.y) / params.dt;
        this->m_speed += (std::min(speed, 20.0f) - this->m_speed) * (1.0f - expf(-params.dt / 0.08f));
    } else if (params.dt > 1e-4f || !this->m_placed) {
        this->m_speed = 0.0f;
    }

    this->m_placed = true;
    this->m_params = params;
}

void CM2Silly::Shove(const C3Vector& speed) {
    this->m_shove = this->m_shove + speed;
    this->m_shoves++;
}

void CM2Silly::Swing(uint32_t now) {
    if (this->Blown(now) >= 0.0f) {
        return;                     // two weapons, or a whirlwind: one at a time
    }

    this->m_swing = now;
    this->m_swinging = true;
    this->m_swings++;
    this->m_blow = static_cast<uint8_t>(Scramble(this->m_seed + 7919u * this->m_swings) % Blows);
}

float CM2Silly::Blown(uint32_t now) const {
    const uint32_t since = now - this->m_swing;
    return this->m_swinging && since < kSwingMs ? static_cast<float>(since) / kSwingMs : -1.0f;
}

void CM2Silly::Mass::Step(const C3Vector& to, const C3Vector& moved, float dt, float hertz, float damping, bool fresh) {
    if (fresh || !(dt > 0.0f)) {
        if (fresh) {
            this->pace = this->away = this->drift = C3Vector(0.0f, 0.0f, 0.0f);
            this->target = to;
        }

        return;
    }

    // What carries it changes its pace; the mass does not, until the spring takes it along.
    const C3Vector now = (moved + to - this->target) * (1.0f / dt);
    this->drift = this->drift - (now - this->pace);
    this->pace = now;
    this->target = to;
    const uint32_t steps = std::min(std::max(1u, static_cast<uint32_t>(ceilf(dt / kLongestStep - 0.01f))), 60u);
    const float h = dt / steps, pulse = 2.0f * kPi * hertz, k = pulse * pulse, c = 2.0f * damping * pulse;

    for (uint32_t step = 0; step < steps; step++) {
        this->drift = (this->drift - this->away * (k * h)) * (1.0f / (1.0f + c * h + k * h * h));       // implicit: stable
        this->away = this->away + this->drift * h;
    }

    if (!Finite(this->away) || !Finite(this->drift)) {
        this->away = this->drift = C3Vector(0.0f, 0.0f, 0.0f);
    }
}

void CM2Silly::Apply(C44Matrix* bones, const C44Matrix& root, const C44Matrix& view, const C44Matrix& viewInv, const C3Vector& place, uint32_t now) {
    const uint32_t count = static_cast<uint32_t>(this->m_pivots.size());
    const float size = Length(C3Vector(root.a0, root.a1, root.a2));
    const float volume = root.Determinant();

    if (!(size > 1e-4f) || !(fabsf(volume) > 1e-12f)) {
        return;
    }

    const float passed = static_cast<float>(now - this->m_time) * 0.001f;           // a clock set back: a very long pause
    const C3Vector moved = place - this->m_place;
    const bool fresh = !this->m_started || passed > kPause || !Finite(moved) || Length(moved) > kJump;
    const float dt = fresh ? 0.0f : passed;
    this->m_time = now;
    this->m_place = place;
    this->m_started = true;
    this->m_plain.assign(bones, bones + count);
    const C44Matrix inverse = root.Inverse(volume);

    if (this->m_labelBone < count) {
        this->m_label = Through(Through(this->m_labelPivot, bones[this->m_labelBone]), inverse);
        this->m_labelled = Finite(this->m_label);
    }

    // How much of each there is by now.
    const Params& want = this->m_params;
    const bool moves = want.flail && !want.still;
    const float running = moves && !want.air && !want.carried ? Clamp((this->m_speed - 1.2f) / 3.5f, 0.0f, 1.0f) : 0.0f;

    if (this->m_run < 0.05f && running > 0.0f && this->m_turn != 0xFFFFFFFF) {
        this->m_style = static_cast<uint8_t>((this->m_style + 1 + Scramble(this->m_seed + ++this->m_turn) % (Styles - 1)) % Styles);
        this->m_run = 0.05f;
    }

    Ease(this->m_wobble, want.wobble ? 1.0f : 0.0f, dt, 0.25f);
    Ease(this->m_flail, want.flail ? 1.0f : 0.0f, dt, 0.25f);
    Ease(this->m_run, running, dt, 0.14f);
    Ease(this->m_air, moves && want.air && !want.rides ? 1.0f : 0.0f, dt, 0.1f);
    Ease(this->m_fight, moves && want.fight && !want.air && !want.rides ? 1.0f : 0.0f, dt, 0.3f);
    Ease(this->m_cast, moves && want.cast && !want.air && !want.rides ? 1.0f : 0.0f, dt, 0.2f);
    Ease(this->m_ride, want.rides ? 1.0f : 0.0f, dt, 0.2f);
    this->m_phase = fmodf(this->m_phase + dt * (5.0f + 0.9f * this->m_speed) / sqrtf(std::max(0.5f * this->m_height * size, 0.25f)), 2.0f * kPi);

    if (this->m_body) {
        this->Pose(bones, root, inverse, view, viewInv, moved, dt, fresh, now);
    } else {
        this->m_beat = sinf(this->m_phase);
        this->Whole(bones, root, inverse, now);
    }

    this->Jelly(bones, root, inverse, view, viewInv, moved, dt, fresh);

    for (uint32_t b = 0; b < count; b++) {
        if (!std::isfinite(bones[b].a0 + bones[b].b1 + bones[b].c2 + bones[b].d0 + bones[b].d1 + bones[b].d2)) {
            std::copy(this->m_plain.begin(), this->m_plain.end(), bones);           // never a hole in the picture
            this->m_started = false;
            return;
        }
    }
}

// ------------------------------------------------------------------ on two legs

void CM2Silly::Pose(C44Matrix* bones, const C44Matrix& root, const C44Matrix& inverse, const C44Matrix& view, const C44Matrix& viewInv, const C3Vector& moved, float dt, bool fresh, uint32_t now) {
    const CM2Gesture& body = *this->m_body;
    const float leg = body.m_leg;
    const float seconds = 0.001f * static_cast<float>((now + this->m_seed % 100000u) % 1000000u);
    const float own = static_cast<float>(this->m_seed % 100u) * 0.01f * 2.0f * kPi;         // nobody keeps step with the next
    C3Vector at[G::Joints];         // the joints as the animation has them, in the model's space
    C44Matrix move[G::Joints];      // what happens to each of them, there

    for (uint32_t j = 0; j < G::Joints; j++) {
        if (body.m_bone[j] != kNone) {
            at[j] = Through(Through(body.m_pivot[j], bones[body.m_bone[j]]), inverse);
        }
    }

    const C3Vector middle = Mix(at[G::ThighL], at[G::ThighR], 0.5f);
    // The animation's own step sets the beat: 1 when the left foot is in front, -1 when the right one is.
    const float stride = Clamp((at[G::FootL].x - at[G::FootR].x) / (0.9f * leg), -1.0f, 1.0f);
    const float legs = 1.0f - this->m_ride;
    this->m_beat = stride * legs;
    const float run = this->m_run * this->m_flail * legs, air = this->m_air * this->m_flail, cast = this->m_cast * this->m_flail * (1.0f - this->m_run);
    const float fight = this->m_fight * this->m_flail * (1.0f - this->m_run) * (1.0f - 0.7f * this->m_cast);
    const float whoop = std::max(air, this->m_ride * this->m_run * this->m_flail);          // both arms up: falling, or on a horse
    const uint8_t style = this->m_style;
    const float swing = this->m_flail > 0.5f ? this->Blown(now) : -1.0f;
    const float hit = swing < 0.0f ? 0.0f : sinf(kPi * swing);
    const auto Blow = [&](uint32_t kind) { return swing >= 0.0f && this->m_blow == kind; };

    // The hips, with everything above them.
    static const float kLean[Styles] = {-13.0f, 44.0f, -19.0f, 16.0f};
    static const float kBounce[Styles] = {0.17f, 0.06f, 0.12f, 0.2f};
    static const float kSwagger[Styles] = {17.0f, 6.0f, 12.0f, 24.0f};
    const float bob = sinf(7.2f * seconds + own);
    float lean = kLean[style] * run + 5.0f * fight;
    float yaw = kSwagger[style] * stride * run, roll = 0.6f * kSwagger[style] * stride * run + 9.0f * bob * fight;
    float up = kBounce[style] * (1.0f - fabsf(stride)) * run - (0.07f - 0.07f * fabsf(bob)) * fight;
    float forward = 0.0f, aside = 0.17f * bob * fight, turned = 0.0f, hop = 0.0f;

    if (cast > 0.0f) {              // hula
        forward += 0.17f * cosf(8.5f * seconds) * cast;
        aside += 0.17f * sinf(8.5f * seconds) * cast;
        up -= 0.05f * cast;
        roll += 8.0f * sinf(8.5f * seconds) * cast;
    }

    if (Blow(Whirl)) {              // winds up the other way, and once around
        turned = -40.0f * sinf(kPi * Smooth(swing / 0.3f)) + 360.0f * Smooth((swing - 0.15f) / 0.75f);
    } else if (Blow(Windmill)) {
        roll += 10.0f * hit;
        yaw += 22.0f * sinf(2.0f * kPi * swing);
    } else if (Blow(Bump)) {        // the belly goes first
        const float thrust = swing < 0.35f ? -0.5f * sinf(kPi * swing / 0.35f) : sinf(kPi * (swing - 0.35f) / 0.65f);
        forward += 0.42f * thrust;
        lean -= 30.0f * thrust;
        up -= 0.05f * hit;
    } else if (Blow(Hop)) {
        hop = 0.62f * hit;
        lean += 26.0f * sinf(2.0f * kPi * swing);
    }

    lean += -10.0f * air;
    const C44Matrix hips = X(roll) * Z(yaw) * Y(lean);
    move[G::Trunk] = Turn(middle, hips, middle + C3Vector(forward, aside, up + hop) * leg);
    // The chest goes the other way, and further.
    move[G::Spine] = Turn(at[G::Spine], Z(-2.1f * yaw + turned) * X(-1.7f * roll), at[G::Spine]) * move[G::Trunk];

    // The head: up again by most of the lean, and it has its own idea of the beat.
    const bool neck = body.m_bone[G::Neck] != kNone;
    const float share = neck ? 0.5f : 1.0f;
    const float shake = (style == Overhead ? 26.0f * sinf(12.0f * seconds) : 0.0f) * run + 22.0f * sinf(15.0f * seconds) * air;
    const float tilt = (style == Goose || style == Overhead ? 13.0f * stride : 4.0f * stride) * run - 8.0f * bob * fight + 12.0f * sinf(8.5f * seconds) * cast;
    const float peck = style == Chicken ? run * (0.5f + 0.5f * sinf(13.0f * seconds)) : 0.0f;
    const C44Matrix head = Z(share * (shake + 1.1f * yaw)) * X(share * tilt) * Y(share * (-0.8f * lean + 16.0f * peck));
    const C3Vector pecks = C3Vector(0.07f * peck, 0.0f, 0.0f) * leg;
    move[G::Neck] = neck ? Turn(at[G::Neck], head, at[G::Neck] + pecks) * move[G::Spine] : move[G::Spine];
    move[G::Head] = Turn(at[G::Head], head, at[G::Head] + pecks) * move[G::Neck];
    move[G::Tail] = Turn(at[G::Tail], Z(-2.0f * yaw - 30.0f * bob * fight) * Y(25.0f * run + 30.0f * air), at[G::Tail]) * move[G::Trunk];

    for (uint32_t i = 0; i < 2; i++) {
        const uint32_t thigh = i ? G::ThighR : G::ThighL, shin = thigh + 1, foot = thigh + 2;
        const float outward = i ? -1.0f : 1.0f;
        const C3Vector from = Through(at[thigh], move[G::Trunk]);
        C3Vector to = at[foot];

        // The same step, only much more of it.
        const float lifted = std::max(at[foot].z - body.m_pivot[foot].z, 0.0f), ahead = (at[foot].x - middle.x) / leg;
        to.x += 0.3f * ahead * leg * run;
        to.z += 1.0f * lifted * run + hop * leg;

        if (style == Goose) {
            to.z += 0.75f * leg * Smooth(1.6f * ahead) * run;
        } else if (style == Chicken) {
            to.y += 0.16f * outward * leg * run;
            to.z += 0.25f * leg * Smooth(lifted / (0.3f * leg)) * run;
        } else if (style == Overhead) {
            to.y += 0.1f * outward * leg * Smooth(lifted / (0.3f * leg)) * run;
        }

        if (air > 0.0f) {           // running on nothing
            const float round = 15.0f * seconds + own + (i ? kPi : 0.0f);
            to = Mix(to, from + C3Vector(0.12f + 0.5f * cosf(round), 0.06f * outward, -0.7f + 0.24f * sinf(round)) * leg, air);
        }

        const float weight = Clamp(run + fight + air + cast + hit, 0.0f, 1.0f);
        C3Vector knee;
        Reach(at[thigh], at[shin], at[foot], from, to, C3Vector(1.0f, (style == Chicken ? 0.7f : 0.2f) * outward, 0.0f), 0.6f * weight, knee);
        move[thigh] = Turn(at[thigh], Between(at[shin] - at[thigh], knee - from), from);
        move[shin] = Turn(at[shin], Between(at[foot] - at[shin], to - knee), knee);
        move[foot] = Turn(at[foot], Y(-35.0f * Smooth(1.6f * ahead) * (style == Goose ? run : 0.0f)), to);
    }

    for (uint32_t i = 0; i < 2; i++) {
        const uint32_t arm = i ? G::ArmR : G::ArmL, fore = arm + 1, hand = arm + 2;
        const float outward = i ? -1.0f : 1.0f, beat = (i ? kPi : 0.0f) + own;
        const float length = Length(at[fore] - at[arm]) + Length(at[hand] - at[fore]);
        const C44Matrix& chest = move[G::Spine];
        const C3Vector a = Through(at[arm], chest), b = Through(at[fore], chest), c = Through(at[hand], chest);
        C3Vector wish, elbow(-0.4f, outward, 0.0f);         // from the shoulder, in arm lengths, before the chest turns

        switch (style) {
            case Overhead:
                wish = C3Vector(0.32f * sinf(17.0f * seconds + beat), outward * (0.35f + 0.28f * sinf(13.0f * seconds + 2.0f * beat)), 0.85f);
                elbow = C3Vector(0.1f, outward, 0.4f);
                break;
            case Ninja:
                wish = C3Vector(-0.74f, outward * (0.2f + 0.05f * sinf(11.0f * seconds + beat)), -0.52f + 0.08f * sinf(14.0f * seconds + beat));
                elbow = C3Vector(-0.2f, outward, 0.3f);
                break;
            case Goose:
                wish = C3Vector(-0.95f * outward * stride, 0.18f * outward, 0.1f + 0.35f * fabsf(stride));
                elbow = C3Vector(-0.3f, outward, -0.2f);
                break;
            default: {
                const float flap = sinf(19.0f * seconds + own);
                wish = C3Vector(0.24f, 0.1f * outward, -0.16f + 0.1f * flap);
                elbow = C3Vector(-0.35f, outward, 0.9f * flap);
                break;
            }
        }

        float weight = run * (1.0f - whoop);
        C3Vector to = Mix(c, Through(at[arm] + wish * length, chest), weight);

        if (whoop > 0.0f) {
            const C3Vector up(0.4f * sinf(16.0f * seconds + beat), outward * (0.45f + 0.25f * cosf(16.0f * seconds + beat)), 0.8f);
            to = Mix(to, Through(at[arm] + up * length, chest), whoop);
            elbow = Mix(elbow, C3Vector(0.0f, outward, 0.4f), whoop);
            weight = std::max(weight, whoop);
        }

        if (Blow(Whirl) || Blow(Hop)) {         // a propeller
            const float out = Smooth(1.6f * hit);
            to = Mix(to, Through(at[arm] + C3Vector(0.15f, 0.95f * outward, Blow(Hop) ? 0.55f : 0.1f) * length, chest), out);
            weight = std::max(weight, out);
        } else if (Blow(Windmill)) {            // the arm goes around twice before anything comes of it
            const float out = Smooth(1.8f * hit) * (i ? 1.0f : 0.55f), round = 4.0f * kPi * swing + (i ? 0.0f : kPi);
            to = Mix(to, Through(at[arm] + C3Vector(0.92f * sinf(round), 0.25f * outward, -0.92f * cosf(round)) * length, chest), out);
            weight = std::max(weight, out);
        } else if (Blow(Bump)) {                // hands in the sides
            const float out = Smooth(1.8f * hit);
            to = Mix(to, Through(middle + C3Vector(-0.05f, 0.4f * outward, 0.25f) * leg, move[G::Trunk]), out);
            elbow = Mix(elbow, C3Vector(-0.5f, outward, 0.0f), out);
            weight = std::max(weight, out);
        }

        // Noodles: the hand is late for wherever it should be.
        if (this->m_wobble > 0.0f) {
            Mass& mass = this->m_hand[i];
            mass.Step(Along(Along(to, root), viewInv), moved, dt, kHandHertz, kHandDamping, fresh);
            const C3Vector late = Within(Along(Along(mass.away, view), inverse), kHandMost * length) * this->m_wobble;
            to = to + late;
            weight = std::max(weight, Clamp(Length(late) / (0.3f * length), 0.0f, 1.0f) * 0.4f);
        }

        const C3Vector side = Along(elbow, chest);
        C3Vector bend;
        Reach(a, b, c, a, to, side, 1.6f * weight, bend);
        move[arm] = move[G::Spine] * Turn(a, Between(b - a, bend - a), a);
        move[fore] = move[G::Spine] * Turn(b, Between(c - b, to - bend), bend);
        move[hand] = move[fore];
    }

    for (uint32_t j = 0; j < G::Joints; j++) {
        if (body.m_bone[j] != kNone) {
            move[j] = inverse * move[j] * root;
        }
    }

    for (uint32_t b = 0; b < body.m_joint.size(); b++) {
        if (body.m_joint[b] != G::Joints) {
            const uint8_t joint = body.m_joint[b];

            // Somebody in a saddle sits in it.
            if (this->m_ride > 0.5f && (joint == G::Trunk || (joint >= G::ThighL && joint <= G::FootR))) {
                continue;
            }

            bones[b] = bones[b] * move[joint];
        }
    }
}

// ------------------------------------------------------------------ everything else, in one piece

void CM2Silly::Whole(C44Matrix* bones, const C44Matrix& root, const C44Matrix& inverse, uint32_t now) const {
    const float run = this->m_run * this->m_flail, fight = this->m_fight * this->m_flail * (1.0f - this->m_run), air = this->m_air * this->m_flail;
    const float swing = this->m_flail > 0.5f ? this->Blown(now) : -1.0f;

    if (!(run + fight + air > 0.001f) && swing < 0.0f) {
        return;
    }

    const float beat = this->m_beat, high = std::min(this->m_height, 4.0f);
    float hop = 0.16f * fabsf(beat) * run, roll = 11.0f * beat * run + 7.0f * beat * fight, yaw = 9.0f * sinf(this->m_phase + 0.8f) * run;
    float pitch = 6.0f * sinf(2.0f * this->m_phase) * run + 14.0f * sinf(1.7f * this->m_phase) * air, forward = 0.0f;

    if (swing >= 0.0f) {
        const float hit = sinf(kPi * swing);

        switch (this->m_blow) {
            case Whirl:
            case Windmill:
                yaw += 360.0f * Smooth(swing);
                hop += 0.12f * hit;
                break;
            case Bump:
                forward = 0.35f * (swing < 0.35f ? -0.5f * sinf(kPi * swing / 0.35f) : sinf(kPi * (swing - 0.35f) / 0.65f));
                pitch += 16.0f * hit;
                break;
            default:
                hop += 0.4f * hit;
                pitch += 14.0f * sinf(2.0f * kPi * swing);
                break;
        }
    }

    const C44Matrix turn = X(roll) * Y(pitch) * Z(yaw);
    const C3Vector from(0.0f, 0.0f, 0.0f);
    const C44Matrix move = inverse * Turn(from, turn, C3Vector(forward, 0.0f, hop) * high) * root;

    for (uint32_t b = 0; b < this->m_pivots.size(); b++) {
        bones[b] = bones[b] * move;
    }
}

// ------------------------------------------------------------------ the wobble

void CM2Silly::Jelly(C44Matrix* bones, const C44Matrix& root, const C44Matrix& inverse, const C44Matrix& view, const C44Matrix& viewInv, const C3Vector& moved, float dt, bool fresh) {
    if (!(this->m_wobble > 0.0f)) {
        this->m_lean = 0.0f;
        this->m_shove = C3Vector(0.0f, 0.0f, 0.0f);
        return;
    }

    const float size = Length(C3Vector(root.c0, root.c1, root.c2)), high = this->m_height * size;       // yd
    // Something tall swings slowly.
    const float pace = 1.0f / sqrtf(Clamp(0.5f * high, 0.3f, 4.0f));
    C3Vector mid(0.0f, 0.0f, 0.5f * this->m_height), tip(0.0f, 0.0f, this->m_height);

    // On two legs it hangs on the body as it is by now, bouncing and all.
    if (this->m_body) {
        const CM2Gesture& body = *this->m_body;
        mid = Through(Through(body.m_pivot[G::Spine], bones[body.m_bone[G::Spine]]), inverse);
        tip = Through(Through(body.m_pivot[G::Head], bones[body.m_bone[G::Head]]), inverse);
    }

    this->m_mid.Step(Along(Along(mid, root), viewInv), moved, dt, kMidHertz * pace, kMidDamping, fresh);
    this->m_tip.Step(Along(Along(tip, root), viewInv), moved, dt, kTipHertz * pace, kTipDamping, fresh);
    const float push = sqrtf(Clamp(0.5f * high, 0.3f, 4.0f));       // the same part of its height, whatever that is
    this->m_tip.drift = this->m_tip.drift + this->m_shove * push;
    this->m_mid.drift = this->m_mid.drift - this->m_shove * (0.35f * push);     // the belly the other way
    this->m_shove = C3Vector(0.0f, 0.0f, 0.0f);

    // What is far away is brought in for good: a long fall must not be paid back for ten seconds.
    for (Mass* mass : {&this->m_mid, &this->m_tip}) {
        const float most = 1.5f * kMost * high, length = Length(mass->away);

        if (length > most) {
            mass->away = mass->away * (most / length);
            mass->drift = mass->drift * 0.5f;
        }
    }

    // In the model's space, in body heights.
    const float down = 1.0f / this->m_height, idle = 0.018f * sinf(0.0027f * static_cast<float>((this->m_time + this->m_seed % 100000u) % 1000000u));
    C3Vector top = Within(Along(Along(this->m_tip.away, view), inverse) * (down * kGain), kMost) * this->m_wobble;
    C3Vector belly = Within(Along(Along(this->m_mid.away, view), inverse) * (down * kGain), 0.5f * kMost) * this->m_wobble;
    top.y += idle * this->m_wobble;

    // Every step sends it to one side and the belly to the other.
    const float going = this->m_wobble * Clamp((this->m_speed - 0.8f) / 4.0f, 0.0f, 1.0f) * (this->m_params.air || this->m_params.carried ? 0.0f : 1.0f);
    Ease(this->m_going, going, dt, 0.15f);
    top.y += 0.13f * this->m_beat * this->m_going;
    top.z -= 0.16f * (fabsf(this->m_beat) - 0.5f) * this->m_going;
    belly.y -= 0.045f * this->m_beat * this->m_going;
    this->m_lean = Length(top);
    const float tall = 1.0f + Clamp(kSquash * top.z, -0.42f, 0.5f), wide = 1.0f / sqrtf(tall);

    // A curve through where the feet, the belly and the top are; each bone follows the piece of it at its own height.
    const C3Vector slope = belly * 4.0f - top, curve = top * 2.0f - belly * 4.0f;

    for (uint32_t b = 0; b < this->m_pivots.size(); b++) {
        const uint16_t holder = this->m_holder[b];
        const float z = holder == b ? Through(Through(this->m_pivots[b], bones[b]), inverse).z : 0.0f;
        C44Matrix bend(1.0f);

        if (holder == b) {
            const float u = Clamp(z * down, 0.0f, 1.25f);
            const float v = Clamp(u / kFeet, 0.0f, 1.0f), hold = Smooth(v), give = 6.0f * v * (1.0f - v) / kFeet;      // the feet stay
            const float sx = (slope.x + curve.x * u) * u, sy = (slope.y + curve.y * u) * u;
            const float x0 = sx * hold, y0 = sy * hold;
            const float x1 = (slope.x + 2.0f * curve.x * u) * hold + sx * give, y1 = (slope.y + 2.0f * curve.y * u) * hold + sy * give;
            bend.a0 = bend.b1 = 1.0f + (wide - 1.0f) * hold;
            bend.c0 = x1;
            bend.c1 = y1;
            bend.c2 = tall;
            bend.d0 = (x0 - x1 * u) * this->m_height;
            bend.d1 = (y0 - y1 * u) * this->m_height;
            this->m_bends[b] = inverse * bend * root;
        }

        bones[b] = bones[b] * this->m_bends[holder];
    }
}
