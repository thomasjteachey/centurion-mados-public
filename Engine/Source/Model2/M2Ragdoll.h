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
};

class CM2Ragdoll {
    public:
    // nullptr: this skeleton cannot be made into a body (too few bones carry the mesh).
    // The model must be loaded; its bones are read as its last Animate left them.
    static CM2Ragdoll* Create(CM2Model* model, const M2RagdollParams& params);
    static uint32_t ActiveCount();

    ~CM2Ragdoll();
    void Step(float dt, const C3Vector& anchor);
    bool Asleep() const;
    uint32_t BoneCount() const;
    const C44Matrix* World() const;

    private:
    struct Particle {
        C3Vector pos;
        C3Vector prev;
        float invMass;
        float radius;
        float groundX;
        float groundY;
        float groundZ;
        bool groundValid;
    };

    struct Link {
        uint16_t a;
        uint16_t b;
        float rest;
        float minRest;      // never closer than this (0: no limit)
        float stiffness;    // 1: rigid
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
    void Solve();
    void WritePose();

    M2RagdollParams m_params;
    std::vector<Particle> m_particles;
    std::vector<Link> m_links;
    std::vector<Body> m_bodies;
    std::vector<uint16_t> m_driver;         // bone -> the body it rides on
    std::vector<C44Matrix> m_bind;          // bind pose -> world at the start
    std::vector<C44Matrix> m_world;         // bind pose -> world now
    C3Vector m_anchor;
    C3Vector m_rootOffset;
    float m_size = 1.0f;
    float m_leash = 0.5f;
    float m_time = 0.0f;
    float m_age = 0.0f;
    uint32_t m_calm = 0;
    uint32_t m_groundCursor = 0;
    bool m_asleep = false;

    static uint32_t s_active;
};

#endif
