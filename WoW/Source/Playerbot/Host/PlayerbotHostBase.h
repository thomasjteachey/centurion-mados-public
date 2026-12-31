#pragma once
#include "Define.h"
#include <cmath>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

// The plainest things of the server that the bots' decisions name.

class ObjectGuid {
public:
    static ObjectGuid const Empty;

    ObjectGuid() = default;
    explicit ObjectGuid(uint64 value) : _value(value) {}

    bool IsEmpty() const { return !_value; }
    bool IsPlayer() const { return _value && _value < 1000; }
    explicit operator bool() const { return _value != 0; }
    bool operator!() const { return !_value; }
    uint64 GetRawValue() const { return _value; }
    uint32 GetCounter() const { return uint32(_value); }
    std::string ToString() const { return std::to_string(_value); }
    void Clear() { _value = 0; }
    bool operator==(ObjectGuid const& other) const { return _value == other._value; }
    bool operator!=(ObjectGuid const& other) const { return _value != other._value; }
    bool operator<(ObjectGuid const& other) const { return _value < other._value; }

private:
    uint64 _value = 0;
};

inline ObjectGuid const ObjectGuid::Empty;
using GuidVector = std::vector<ObjectGuid>;
using GuidUnorderedSet = std::unordered_set<ObjectGuid>;

struct Position {
    float m_positionX = 0.0f;
    float m_positionY = 0.0f;
    float m_positionZ = 0.0f;
    float m_orientation = 0.0f;

    Position(float x = 0.0f, float y = 0.0f, float z = 0.0f, float o = 0.0f) : m_positionX(x), m_positionY(y), m_positionZ(z), m_orientation(o) {}

    float GetPositionX() const { return m_positionX; }
    float GetPositionY() const { return m_positionY; }
    float GetPositionZ() const { return m_positionZ; }
    float GetOrientation() const { return m_orientation; }
    float GetExactDist2d(float x, float y) const { return std::hypot(m_positionX - x, m_positionY - y); }
    float GetExactDist2d(Position const& p) const { return GetExactDist2d(p.m_positionX, p.m_positionY); }
    float GetExactDist2d(Position const* p) const { return GetExactDist2d(*p); }
    float GetExactDist(Position const& p) const { return std::hypot(GetExactDist2d(p), m_positionZ - p.m_positionZ); }
    float GetExactDist(Position const* p) const { return GetExactDist(*p); }
    float GetExactDistSq(Position const* p) const { return GetExactDist(*p) * GetExactDist(*p); }
    float GetAbsoluteAngle(Position const& p) const { return NormalizeOrientation(std::atan2(p.m_positionY - m_positionY, p.m_positionX - m_positionX)); }
    float GetAbsoluteAngle(Position const* p) const { return GetAbsoluteAngle(*p); }
    float GetRelativeAngle(Position const& p) const { return NormalizeOrientation(GetAbsoluteAngle(p) - m_orientation); }
    float GetRelativeAngle(Position const* p) const { return GetRelativeAngle(*p); }

    bool HasInArc(float arc, Position const* p) const {
        const float angle = std::remainder(GetAbsoluteAngle(*p) - m_orientation, 6.2831853f);
        return p == this || std::fabs(angle) <= arc * 0.5f;
    }

    static float NormalizeOrientation(float o) {
        o = std::fmod(o, 6.2831853f);
        return o < 0.0f ? o + 6.2831853f : o;
    }
};

struct WorldLocation : Position {
    using Position::Position;
};
