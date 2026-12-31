#ifndef ENGINE_SOURCE_MODEL2_M2SILLY_H
#define ENGINE_SOURCE_MODEL2_M2SILLY_H

#include <cstdint>
#include <memory>
#include <vector>
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"

class CM2Gesture;
class M2Data;

// Claude SILLY: a body that moves like a clown's, on top of what its animation computed. Only what is drawn: where a unit
// stands, how fast it is and what it hits stay as they are.
//
// Wobble: the body is jelly. It stays behind when its feet set off, swings on when they stop, is squashed by a landing and
// rings after a blow; the arms trail like noodles.
// Flail: whoever runs does it in one of four silly ways, a new one each time they set off. Whoever fights bobs from foot to
// foot and throws the whole body into every swing.
//
// A body on two legs with two arms (M2Gesture finds its joints) has all of it; any other wobbles, hops along and spins as
// one piece.
class CM2Silly {
    public:
    struct Params {
        C3Vector place{0.0f, 0.0f, 0.0f};     // where the unit is, in the world
        float dt = 0.0f;            // s
        bool wobble = false;
        bool flail = false;
        bool still = false;         // sits, sleeps, swims or lies dead: it only wobbles
        bool air = false;           // jumps or falls
        bool fight = false;
        bool cast = false;
        bool rides = false;         // the arms alone
        bool carried = false;       // by a ship: its way through the world is not its own
    };

    enum Style : uint8_t { Overhead, Ninja, Goose, Chicken, Styles };
    enum Blow : uint8_t { Whirl, Windmill, Bump, Hop, Blows };

    static CM2Silly* Create(const M2Data& data, uint32_t seed);
    ~CM2Silly();

    // Main thread only, never while the scene animates.
    void Prepare(const Params& params);
    void Shove(const C3Vector& speed);          // yd/s, in the world: a blow that landed
    void Swing(uint32_t now);                   // `now` is the scene's time
    bool Rests() const { return this->m_wobble < 0.01f && this->m_flail < 0.01f; }      // back in the animation
    // The unit's place for its name, as the animation alone has it, in the model's space.
    bool Label(C3Vector& label) const { label = this->m_label; return this->m_labelled; }
    void SetLabel(const C3Vector& pivot, uint16_t bone) { this->m_labelPivot = pivot; this->m_labelBone = bone; }
    // The bones before Apply changed them.
    const C44Matrix* Plain() const { return this->m_plain.empty() ? nullptr : this->m_plain.data(); }
    bool Body() const { return this->m_body != nullptr; }
    float Lean() const { return this->m_lean; }         // how far the top is from where it belongs, in body heights
    float Run() const { return this->m_run; }
    uint32_t Swings() const { return this->m_swings; }
    uint32_t Shoves() const { return this->m_shoves; }
    Style Way() const { return static_cast<Style>(this->m_style); }
    void SetWay(uint32_t style) { this->m_style = static_cast<uint8_t>(style % Styles); }
    void SetBlow(uint32_t blow) { this->m_blow = static_cast<uint8_t>(blow % Blows); }

    // From the model's own Animate, on whatever thread. `bones`: bind pose -> view; `root`: the model's own place in the
    // view; `place`: the same in the world, from numbers that do not change while the camera turns.
    void Apply(C44Matrix* bones, const C44Matrix& root, const C44Matrix& view, const C44Matrix& viewInv, const C3Vector& place, uint32_t now);

    private:
    // Something heavy on a spring, seen from where it belongs.
    struct Mass {
        C3Vector target{0.0f, 0.0f, 0.0f}, pace{0.0f, 0.0f, 0.0f}, away{0.0f, 0.0f, 0.0f}, drift{0.0f, 0.0f, 0.0f};

        void Step(const C3Vector& to, const C3Vector& moved, float dt, float hertz, float damping, bool fresh);
    };

    CM2Silly() = default;
    void Pose(C44Matrix* bones, const C44Matrix& root, const C44Matrix& inverse, const C44Matrix& view, const C44Matrix& viewInv, const C3Vector& moved, float dt, bool fresh, uint32_t now);
    void Whole(C44Matrix* bones, const C44Matrix& root, const C44Matrix& inverse, uint32_t now) const;
    void Jelly(C44Matrix* bones, const C44Matrix& root, const C44Matrix& inverse, const C44Matrix& view, const C44Matrix& viewInv, const C3Vector& moved, float dt, bool fresh);
    float Blown(uint32_t now) const;            // how far the swing is, 0 to 1; negative: none

    std::unique_ptr<CM2Gesture> m_body;
    std::vector<C3Vector> m_pivots;             // each bone's, a helper bone's being its parent's
    std::vector<uint16_t> m_holder;             // whose matrix that pivot goes with
    std::vector<C44Matrix> m_plain, m_bends;
    float m_height = 1.0f;                      // yd, in the model's space
    uint32_t m_seed = 0;

    // What Prepare asks for, and how much of it there is by now.
    Params m_params;
    C3Vector m_last{0.0f, 0.0f, 0.0f};
    bool m_placed = false;
    float m_speed = 0.0f;
    float m_wobble = 0.0f, m_flail = 0.0f, m_run = 0.0f, m_air = 0.0f, m_fight = 0.0f, m_cast = 0.0f, m_ride = 0.0f;
    float m_phase = 0.0f;                       // of a body without legs to go by
    float m_beat = 0.0f, m_going = 0.0f;        // the step, -1 to 1
    uint8_t m_style = 0, m_blow = 0;
    uint32_t m_turn = 0;                        // how often it chose
    uint32_t m_swing = 0;
    bool m_swinging = false;
    uint32_t m_swings = 0, m_shoves = 0;
    C3Vector m_shove{0.0f, 0.0f, 0.0f};

    // The jelly. World axes, yd.
    uint32_t m_time = 0;
    C3Vector m_place{0.0f, 0.0f, 0.0f};
    bool m_started = false;
    Mass m_mid, m_tip, m_hand[2];
    float m_lean = 0.0f;

    C3Vector m_label{0.0f, 0.0f, 0.0f}, m_labelPivot{0.0f, 0.0f, 0.0f};
    uint16_t m_labelBone = 0xFFFF;
    bool m_labelled = false;
};

#endif
