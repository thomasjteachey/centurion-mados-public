#ifndef ENGINE_SOURCE_MODEL2_M2POSEHOLD_H
#define ENGINE_SOURCE_MODEL2_M2POSEHOLD_H

#include <cstdint>

// Claude CRUNCH: a model's drawn pose stands still for a moment and then catches up (UnitCrunch.h).
//
// AnimateMT asks which moment of the running animations to draw. Nothing else does: animation events, the ends of
// sequences, blends that are started and everything the game hangs on them run on the scene's own time, so a pose that
// is held changes no sound, no swing and nothing the server hears of. The pose falls behind while it is held and makes
// the time up afterwards, fastest at first; it never runs backwards and never jumps.
struct M2PoseHold {
    uint32_t m_start = 0;       // scene time, may lie ahead
    uint16_t m_hold = 0;        // ms standing still; 0: never held
    uint16_t m_catchUp = 1;     // ms to make them up in
    bool m_root = true;         // false: the root bone's animation goes on (the legs of a unit that runs)

    // How far behind the scene the pose is, in ms.
    uint32_t Lag(uint32_t now) const {
        const int32_t held = static_cast<int32_t>(now - this->m_start);

        if (!this->m_hold || held <= 0) {
            return 0;
        }

        if (held <= this->m_hold) {
            return static_cast<uint32_t>(held);
        }

        const float left = 1.0f - static_cast<float>(held - this->m_hold) / this->m_catchUp;
        return left > 0.0f ? static_cast<uint32_t>(this->m_hold * left * left) : 0;
    }

    // Held, about to be, or not yet caught up.
    bool Busy(uint32_t now) const {
        return this->m_hold && static_cast<int32_t>(now - this->m_start) < this->m_hold + this->m_catchUp;
    }

    // The moment to draw.
    uint32_t Drawn(uint32_t now, bool root) const {
        return !this->m_hold || (root && !this->m_root) ? now : now - this->Lag(now);
    }

    // The same for an animation that began at `start`: one that began while the pose stood still waits at its first frame.
    uint32_t Drawn(uint32_t now, bool root, uint32_t start) const {
        const uint32_t drawn = this->Drawn(now, root);
        return drawn != now && static_cast<int32_t>(drawn - start) < 0 && static_cast<int32_t>(now - start) >= 0 ? start : drawn;
    }
};

#endif
