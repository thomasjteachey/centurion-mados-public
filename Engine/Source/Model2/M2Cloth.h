#ifndef ENGINE_SOURCE_MODEL2_M2CLOTH_H
#define ENGINE_SOURCE_MODEL2_M2CLOTH_H

#include <atomic>
#include <cstdint>
#include <vector>
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Soft.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"

class CM2Model;

// Claude CLOTH: capes, robes, tabards and long hair that swing with the character and the wind.
//
// The character models have next to no bones for them (a stock cape hangs on the chest, the collar bones and the
// arms; most long hair on the head and the chest), so a skeleton cannot make them swing. M2ClothRig::Build runs once
// when a character model loads: it copies those geosets into further sections of the same mesh whose vertices are
// skinned to nodes instead of bones: a few dozen points spread over the cloth. A node's matrix is, at rest, the very
// blend of bones the vertex under it had, so a cloth at rest is the animated one.
//
// CM2Cloth is one character's cloth in motion. While it runs, the copy of a section is drawn instead of the original;
// without it the original sections, bones and draws are exactly what they were. The nodes live in the bone matrices
// after the model's own bones, so whatever draws a section (shadows and motion vectors too) draws the cloth as well.

// A section made by M2ClothRig. The bits below hold the high part of its first index: the copies do not all fit in
// the 65536 indices the original sections share.
constexpr uint32_t kM2ClothSection = 0x80000000u;

// What Build adds to the model's data; the owner puts it behind the arrays that are there (CM2Shared).
struct M2ClothMesh {
    std::vector<M2Vertex> vertices;
    std::vector<uint16_t> skinVertices;
    std::vector<uint16_t> skinIndices;
    std::vector<ubyte4> skinBones;
    std::vector<M2SkinSection> sections;
    std::vector<M2Batch> batches;
    std::vector<uint16_t> boneCombos;
};

class M2ClothRig {
    public:
    enum Kind : uint8_t { Cape, Skirt, Tabard, Hair, Kinds };

    struct Node {
        C3Vector bind;
        C3Vector out;           // away from the body, bind pose
        uint16_t bone[4];
        float weight[4];
        float reach;            // yd along the cloth to the nearest place it is fixed at (0: this node is fixed)
        uint16_t anchor;        // that place
        uint16_t up;            // the neighbour on the way there (itself for a fixed node)
        bool faced;             // it has triangles: its normal is the cloth's
        float push;             // how much of a chest's push its place takes, 0 to 1 (M2SoftRig::Drape)
    };

    struct Link {
        uint16_t a;
        uint16_t b;
        bool bend;              // across a joint: only keeps the cloth from folding over
    };

    struct Face {
        uint16_t a, b, c;       // turned so that the normal leaves the body
    };

    struct Piece {
        Kind kind;
        uint32_t geoset;
        std::vector<uint16_t> sections;     // the originals
        std::vector<uint16_t> copies;       // the same, skinned to the nodes
        std::vector<Node> nodes;
        std::vector<Link> links;
        std::vector<Face> faces;
        float length;                       // yd, the longest reach
    };

    struct Limb {
        uint16_t bone;
        C3Vector a;             // bind pose
        C3Vector b;
        float radius;
    };

    // nullptr: this model has nothing that could swing.
    static M2ClothRig* Build(const M2Data& data, const M2SkinProfile& skin, M2ClothMesh& mesh, const M2SoftRig* soft = nullptr);

    uint32_t SlotCount() const;
    // The copy of a section, or the original of a copy; 0xFFFF: neither.
    uint16_t Partner(uint32_t section) const;

    std::vector<Piece> m_pieces;
    float m_size = 1.0f;                   // body size in the bind pose
    std::vector<Limb> m_limbs;              // the legs
    std::vector<uint16_t> m_partner;
    M2SoftRig m_soft;                       // Claude SOFT: its matrices come first, right behind the bones
    uint32_t m_firstSlot = 0;               // the first node's place in the bone matrices
    uint32_t m_slot[Kinds] = {};            // each kind's first, from there
    uint32_t m_slots[Kinds] = {};
};

struct M2ClothParams {
    float strength = 1.0f;          // above 0, up to 1
    float dt = 0.0f;                // s since the last frame
    C3Vector wind;                  // yd/s
    bool grounded = false;          // the model stands on what is at its own height
    bool swimming = false;
};

class CM2Cloth {
    public:
    explicit CM2Cloth(CM2Model* model);
    ~CM2Cloth();

    // Main thread, once a frame before the scene animates: this frame's circumstances. Puts the copies of the sections
    // the character wears in their originals' place. false: it wears nothing that could swing.
    bool Prepare(const M2ClothParams& params);
    // The end: the originals back in place.
    void Restore();
    // From the model's own Animate, on whatever thread: moves the cloth on and writes the nodes' matrices.
    void Apply(C44Matrix* bones, const C44Matrix& root, const C44Matrix& view, const C44Matrix& viewInv);
    // Fades towards the animated cloth (target 0) or away from it (1).
    void Fade(float target);
    float Faded() const { return this->m_blend; }
    uint32_t NodeCount() const;
    // Self-test harness: how far the cloth's nodes are from their animated places, the most and the average (yd).
    void Describe(uint32_t kind, uint32_t& nodes, float& most, float& average) const;

    // Time spent in Apply since the last read, and how often it ran.
    static std::atomic<uint64_t> s_nanoseconds;
    static std::atomic<uint32_t> s_runs;
    static bool s_measure;

    private:
    friend struct M2ClothTest;

    struct Moving {
        const M2ClothRig::Piece* piece = nullptr;
        bool fresh = true;
        std::vector<C44Matrix> blend;       // bind pose -> view, this frame's animation
        std::vector<C3Vector> target;       // the animated place, seen from the model's root, along the world's axes
        std::vector<C3Vector> before;       // the same, last frame
        std::vector<C3Vector> normal;       // the animated cloth's, away from the body
        std::vector<C3Vector> tilt;         // what the body's lean adds to gravity
        std::vector<C3Vector> pos;
        std::vector<C3Vector> speed;        // yd/s, in the world
        std::vector<C3Vector> shown;
        std::vector<float> rest;            // links
        std::vector<float> tether;
        std::vector<uint16_t> order;        // the nodes, from the roots to the ends
    };

    struct Contact {
        uint16_t strand;
        uint16_t cape[3];
        float weight[3];
    };
    std::vector<Contact> m_contacts;
    void MatchCape();
    void SeparateHair(float scale);
    void Simulate(Moving& cloth, float dt, const C3Vector& moved, float turned, float scale);
    void Write(Moving& cloth, C44Matrix* out, const C44Matrix& root, const C44Matrix& view, const C44Matrix& viewInv);

    CM2Model* m_model;
    const M2ClothRig* m_rig;
    M2ClothParams m_params;
    Moving m_moving[M2ClothRig::Kinds];
    std::vector<C3Vector> m_limbs;          // two ends each, this frame
    std::vector<C3Vector> m_limbsBefore;
    C44Matrix m_chest;                      // Claude SOFT: the chest's bind pose -> seen from the root, this frame
    C44Matrix m_chestInv;
    float m_grown = -1.0f;                  // the chest's size; less than 0: no hair of this model hangs before it
    C3Vector m_place;                       // the root in the world, last frame
    C3Vector m_velocity;
    float m_facing = 0.0f;
    float m_pending = 0.0f;                 // s not simulated yet
    float m_time = 0.0f;
    float m_blend = 0.0f;
    float m_fade = 1.0f;
    bool m_placed = false;
    bool m_starting = true;
};

#endif
