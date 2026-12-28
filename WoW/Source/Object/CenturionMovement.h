#ifndef WOW_SOURCE_OBJECT_CENTURIONMOVEMENT_H
#define WOW_SOURCE_OBJECT_CENTURIONMOVEMENT_H

#include <cstdint>

class CMovement_C;
class C3Vector;

namespace CenturionMovement {
    inline constexpr int32_t AcrobaticsAura = 94301;
    inline constexpr int32_t WyvernLeapAura = 81541;
    inline constexpr int32_t BurrowAura = 81804;
    inline constexpr int32_t HangingThreadAura = 17330;
    inline constexpr uint32_t WyvernSplineIdMask = 0xC0000000;
    inline constexpr uint32_t WyvernSplineIdPrefix = 0x40000000;

    bool PrepareAirJump(uint32_t mapId, const C3Vector& position);
    bool ClipAirJump(uint32_t mapId, const C3Vector& position, C3Vector& move);
    void ClipUnitMovement(CMovement_C& movement, C3Vector& move);
}

#endif
