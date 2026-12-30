#ifndef ENGINE_SOURCE_MODEL2_M2RAGDOLL_H
#define ENGINE_SOURCE_MODEL2_M2RAGDOLL_H

#include <cstdint>
#include <vector>
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"

class CM2Model;

// Claude RAGDOLL: a limp body for a model, built from its own skeleton (no authored data).
//
// The bones that carry the mesh become particles joined by rigid sticks (Verlet integration, Jakobsen's
// scheme); short bones (fingers, face) ride on the nearest simulated bone above them. The simulation runs
// in world space, on the main thread (CM2Ragdoll::Step, once a frame), and leaves one matrix per bone,
// bind pose -> world. CM2Model::AnimateMT then replaces what the animation computed with those matrices.
//
// The body is tied to an anchor, the model's own world position: it follows the anchor while that moves
// (a unit the server throws) and stays within a short leash of it at rest, so the body always lies where
// the game says the unit is.
struct M2RagdollParams {
    // The ground under `pos`, looked for from `up` above it down to `down` below it. false: none there.
    bool (*ground)(const C3Vector& pos, float up, float down, float* height) = nullptr;
    // Speed (yd/s) given to the top of the body at the start; it fades to nothing at the lowest point.
    C3Vector push;
    float gravity = 19.29f;
    float bendStiffness = 11.0f;    // how fast a joint goes back to the angle it had at the start, 1/s (0: it does not)
    float bendMinCos = 0.342f;      // cosine of the smallest angle a joint folds to (70 degrees)
    float drag = 1.2f;              // air drag, 1/s
    float friction = 0.55f;         // part of its sideways speed a particle on the ground loses each step
    float leash = 0.5f;             // how far the hips may rest from the anchor, in body sizes
    float radius = 0.09f;           // particle radius, in body sizes
    uint32_t seed = 0;              // for the little disorder a body starts with; 0: a different one each time
};

class CM2Ragdoll {
    public:
    // nullptr: this skeleton cannot be made into a body (too few bones carry the mesh).
    // The model must be loaded; its bones are read as its last Animate left them.
    static CM2Ragdoll* Create(CM2Model* model, const M2RagdollParams& params);
    static uint32_t ActiveCount();
    // Looks at the ground that all bodies on the move share in a frame; kFrameRays is what they have at first.
    static constexpr uint32_t kFrameRays = 60;
    static void SetFrameRays(uint32_t rays);

    ~CM2Ragdoll();
    void Step(float dt, const C3Vector& anchor);
    // Claude LOOSE: an explosion at `from`: the body is thrown up and away from it, at `speed` yd/s where it is nearest,
    // and settles again. Its leash holds as ever, so it stays where its unit is. Wakes a body at rest.
    void Shove(const C3Vector& from, float speed);
    bool Asleep() const;
    // Its unit is gone from the world, but may come back: it holds still, and no longer counts as one on the move.
    void Suspend();
    bool Suspended() const;         // it was on the move then, so it may hang in the air
    uint32_t BoneCount() const;
    const C44Matrix* World() const;
    // Where the unit's name goes. Not on a bone: the name's own sits a yard or two off the hips, and would swing
    // and shake with every turn of theirs. It flies with the anchor instead, and is drawn softly to its place over
    // the body. SetLabel says where the name is as the body is made, MoveLabel comes after each frame's Step.
    void SetLabel(const C3Vector& pos);
    void MoveLabel(float dt);
    C3Vector Label() const;
    // For the self-test harness: bodies, particles, size (yd), age (s), and how far the hips are from the
    // place the anchor would hold them (yd, on the ground plane).
    void Describe(uint32_t& bodies, uint32_t& particles, float& size, float& age, float& away) const;

    private:
    struct Particle {
        C3Vector pos;
        C3Vector prev;
        C3Vector mark;          // where it was when the last rest window began
        float invMass;
        float radius;
        float groundX;
        float groundY;
        float groundZ;
        float groundSlopeX;     // the ground's rise per yard around the sample
        float groundSlopeY;
        bool groundFound;       // false: nothing under it, the sample is the anchor's height
        bool groundValid;
    };

    struct Link {
        uint16_t a;
        uint16_t b;
        float rest;
        float minRest;      // never closer than this (0: no limit)
        bool soft;          // false: a rigid stick; true: a joint's pull back to its angle
    };

    struct Rot {
        C3Vector r[3];      // where the x, y and z axes go

        C3Vector Apply(const C3Vector& v) const;
    };

    struct Body {
        uint16_t bone;
        int16_t parent;     // body, -1 for the first
        uint16_t particle;
        int16_t dirA;       // particles that give this body its orientation
        int16_t dirB;       // -1: one direction only (swing, the twist comes from the parent)
        C3Vector pivot0;
        C3Vector dir0;
        C3Vector frame0[3];
        Rot rot;
    };

    CM2Ragdoll() = default;
    void Collide(Particle& particle);
    void RefreshGround(const C3Vector& anchor);
    void Solve(float soft);
    void WritePose();
    C3Vector LabelPlace() const;

    M2RagdollParams m_params;
    std::vector<Particle> m_particles;
    std::vector<Link> m_links;
    std::vector<Body> m_bodies;
    std::vector<uint16_t> m_driver;         // bone -> the body it rides on
    std::vector<C44Matrix> m_bind;          // bind pose -> world at the start
    std::vector<C44Matrix> m_world;         // bind pose -> world now
    C3Vector m_anchor;
    float m_launch = 0.0f;                  // yd/s: the speed along the ground the whole body got as its unit took off
    float m_launchUp = 0.0f;                // and the speed upwards
    C3Vector m_rootOffset;
    C3Vector m_label;                       // the name, from the anchor
    C3Vector m_labelSpeed;                  // yd/s, on top of the anchor's own
    float m_labelGap = 0.0f;                // how far it stays above the top of the body
    float m_size = 1.0f;
    float m_leash = 0.5f;
    float m_time = 0.0f;
    float m_age = 0.0f;
    float m_window = 0.0f;
    uint32_t m_calm = 0;
    uint32_t m_still = 0;
    uint32_t m_groundCursor = 0;
    bool m_asleep = false;
    bool m_suspended = false;

    static uint32_t s_active;
    static uint32_t s_frameRays;
};

#endif
