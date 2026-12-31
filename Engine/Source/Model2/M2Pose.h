#ifndef ENGINE_SOURCE_MODEL2_M2POSE_H
#define ENGINE_SOURCE_MODEL2_M2POSE_H

#include <algorithm>
#include <cmath>
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"

// Claude: what posing a skeleton on top of its animation takes (M2Gesture.cpp, M2Silly.cpp).
namespace M2Pose {

inline float Dot(const C3Vector& a, const C3Vector& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline float Length(const C3Vector& a) {
    return sqrtf(Dot(a, a));
}

inline C3Vector Cross(const C3Vector& a, const C3Vector& b) {
    return C3Vector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

inline C3Vector Mix(const C3Vector& a, const C3Vector& b, float t) {
    return a + (b - a) * t;
}

inline C3Vector Through(const C3Vector& p, const C44Matrix& m) {
    return C3Vector(p.x * m.a0 + p.y * m.b0 + p.z * m.c0 + m.d0, p.x * m.a1 + p.y * m.b1 + p.z * m.c1 + m.d1, p.x * m.a2 + p.y * m.b2 + p.z * m.c2 + m.d2);
}

// Turns about `from` and puts that point down at `to`.
inline C44Matrix Turn(const C3Vector& from, const C44Matrix& turn, const C3Vector& to) {
    C44Matrix m = turn;
    const C3Vector at = Through(from, turn);
    m.d0 = to.x - at.x;
    m.d1 = to.y - at.y;
    m.d2 = to.z - at.z;
    return m;
}

// The shortest turn from one direction to another.
inline C44Matrix Between(const C3Vector& from, const C3Vector& to) {
    const C3Vector axis = Cross(from, to);
    const float sine = Length(axis), cosine = Dot(from, to);

    if (sine < 1e-6f * (fabsf(cosine) + 1e-6f)) {
        return C44Matrix(1.0f);
    }

    return C44Matrix::Rotation(atan2f(sine, cosine), axis * (1.0f / sine), true);
}

// Two bones from `a` over `b` to `c` (as they are now) that are to reach from `from` to `to`. `b` goes to the side it is on
// already, and the more `weight` there is, the more towards `side`. At `from` = a, `to` = c, weight 0 nothing moves.
inline void Reach(const C3Vector& a, const C3Vector& b, const C3Vector& c, const C3Vector& from, C3Vector& to, const C3Vector& side, float weight, C3Vector& middle) {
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

}

#endif
