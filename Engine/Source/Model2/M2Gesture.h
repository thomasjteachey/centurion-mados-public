#ifndef ENGINE_SOURCE_MODEL2_M2GESTURE_H
#define ENGINE_SOURCE_MODEL2_M2GESTURE_H

#include <cstdint>
#include <vector>
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"

class M2Data;

// Claude GESTURE: an emote no model has an animation for, posed on the skeleton of whoever does it.
//
// It lies on top of what the animation computed (a breathing stand), so it begins and ends in it without a seam, and it is
// put together from the model's own joints, so every race has it in its own size, on the stock models and the HD ones.
// The feet stay where they are and the knees bend to the hips; the hands reach for places on the body.
//
// The one there is: /fart. Down on bent knees with both hands on them, a strain that shakes, the release with the behind
// out and a waggle, a look over the shoulder, and a hand that fans the air behind before the body stands up again.
class CM2Gesture {
    public:
    static constexpr uint32_t kLength = 3500;       // ms
    static constexpr uint32_t kRelease = 1050;      // when it happens

    // nullptr: this skeleton is no body on two legs with two arms.
    static CM2Gesture* Create(const M2Data& data);

    // Main thread only, never while the scene animates. `now` is the scene's time.
    void Start(uint32_t now);
    void Stop(uint32_t now);                        // back to the animation at once, in a moment's blend
    bool Busy(uint32_t now) const;
    // From the model's own Animate, on whatever thread. `bones`: bind pose -> view; `root`: the model's own place in the view.
    void Apply(C44Matrix* bones, const C44Matrix& root, uint32_t now) const;
    // Behind the hips as they are in the bind pose, in the model's space, and how high the hips are.
    C3Vector Rear() const;
    float HipHeight() const { return this->m_hips.z; }

    float Leg() const { return this->m_leg; }       // yd, hip to ankle

    enum Joint : uint8_t { Trunk, Spine, Neck, Head, Tail, ThighL, ShinL, FootL, ThighR, ShinR, FootR, ArmL, ForeL, HandL, ArmR, ForeR, HandR, Joints };

    uint16_t Bone(uint32_t joint) const { return this->m_bone[joint]; }     // 0xFFFF: it has none (only a neck and a tail)

    private:
    friend class CM2Silly;                          // borrows the joints

    CM2Gesture() = default;

    uint16_t m_bone[Joints];
    C3Vector m_pivot[Joints];
    C3Vector m_hips;
    float m_leg = 1.0f;                             // yd, hip to ankle: what every distance goes by
    std::vector<uint8_t> m_joint;                   // bone -> the joint it goes with; Joints: none, it stays
    uint32_t m_start = 0;
    uint32_t m_stop = 0;
    bool m_started = false;
    bool m_stopped = false;
};

#endif
