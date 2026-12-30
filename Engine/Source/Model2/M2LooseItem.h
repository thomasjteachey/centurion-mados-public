#ifndef ENGINE_SOURCE_MODEL2_M2LOOSEITEM_H
#define ENGINE_SOURCE_MODEL2_M2LOOSEITEM_H

#include <cstdint>
#include <vector>
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"

class CM2Model;
class CM2Shared;

// Claude LOOSE: a held item (weapon, shield) that has left the hand of a limp body (M2Ragdoll.h).
//
// The item's model stays attached to the hand it was in, so whatever happens to its unit (fading, hiding, a new
// weapon, leaving the world) happens to it as ever. Only the place it is drawn at changes: CM2Model::AnimateMT takes
// Hand(), a matrix that stands for the hand, in place of the real one, for as long as the model it hangs from has a
// limp body.
//
// It is one rigid box with the inertia of the mesh's size and up to 42 points of the mesh that can touch the ground,
// each with the height of the ground under it. Main thread only (Step, once a frame). Like the body it belongs to, it
// is tied to an anchor, the unit's own position: it flies along when the server throws the unit, and never rests
// farther than `reach` from it, nor down a ledge beside it.
struct M2LooseItemParams {
    // The ground under `pos`, looked for from `up` above it down to `down` below it. false: none there.
    bool (*ground)(const C3Vector& pos, float up, float down, float* height) = nullptr;
    // Something solid between two points.
    bool (*wall)(const C3Vector& from, const C3Vector& to) = nullptr;
    C3Vector velocity;              // yd/s, as it leaves the hand
    C3Vector spin;                  // rad/s, about the world's axes
    C3Vector scatter;               // yd/s away from the unit, and
    C3Vector tumble;                // rad/s, that every yd/s its unit is thrown at adds as the throw begins
    float gravity = 19.29f;
    float reach = 1.8f;             // yd: how far from the anchor its middle may lie, on the ground plane
    float friction = 0.6f;
    float bounce = 0.28f;           // part of the speed it hits the ground with that it leaves with
};

class CM2LooseItem {
    public:
    // hand: the attachment the item hangs from -> world, as last drawn. nullptr: this model has no shape to fall with.
    static CM2LooseItem* Create(const CM2Model* item, const C44Matrix& hand, const C3Vector& anchor, const M2LooseItemParams& params);
    static uint32_t ActiveCount();
    // Looks at the ground that all items on the move share in a frame (an area spell can fell a whole crowd at once);
    // kFrameRays is what they have at first.
    static constexpr uint32_t kFrameRays = 32;
    static void SetFrameRays(uint32_t rays);
    static uint32_t Count();        // those asleep as well

    ~CM2LooseItem();
    CM2LooseItem(const CM2LooseItem&) = delete;
    CM2LooseItem& operator=(const CM2LooseItem&) = delete;
    void Step(float dt, const C3Vector& unit);
    // Kicks it, awake or asleep.
    void Shove(const C3Vector& velocity, const C3Vector& spin);
    bool Asleep() const;
    // Its unit is gone from the world, but may come back: it holds still, and no longer counts as one on the move.
    void Suspend();
    bool Suspended() const;         // it was on the move then, so it may hang in the air
    // Where the hand would have to be for the item to be where it is.
    const C44Matrix& Hand() const;
    C3Vector Center() const;
    // For the self-test harness and the offline test: age (s), how far its middle is from the anchor on the ground
    // plane (yd), and how high its lowest point is above the ground under it (yd, below zero: in the ground).
    void Describe(float& age, float& away, float& gap) const;
    // For the self-test, all heights in the world: the floor under the unit, its own lowest and highest point, and the
    // lowest and highest ground found under it.
    void DescribeGround(float& floor, float& low, float& high, float& groundLow, float& groundHigh) const;

    private:
    struct Point {
        C3Vector start;             // from the middle, as it left the hand
        C3Vector offset;            // from the middle, now
        float groundX;
        float groundY;
        float groundZ;
        float seenFrom;             // the point's own height then
        bool known;                 // the ground above was looked up (groundZ is m_floor if there is none)
        float normal;               // impulses of this step, one unit of mass
        float slideX;
        float slideY;
        float target;               // the speed it is to leave the ground with
        bool touching;
    };

    CM2LooseItem();
    bool Probe(const C3Vector& at, float from, float& height) const;
    void FindFloor();
    bool RefreshGround(uint32_t budget, float reach);
    void ForgetGround(float height);
    bool Hollow(const C3Vector& at, float& height) const;
    bool Lost(float& height) const;
    void Turn(float h);
    void Place();
    void Substep(float h);
    void Sleep();
    bool OnWall(C3Vector& down) const;
    void Wake();
    float Gap() const;
    C3Vector InverseInertia(const C3Vector& v) const;

    M2LooseItemParams m_params;
    std::vector<Point> m_points;
    // Everything below is told from m_base: a float has too few digits left for a slow slide 13,000 yards from the
    // middle of the map.
    C3Vector m_base;                // the item's middle as it left the hand, in the world
    C44Matrix m_start;              // the hand then
    C44Matrix m_hand;
    C3Vector m_axisStart[3];        // the box's axes then
    float m_inverseInertia[3];
    C3Vector m_rot[3];              // where the x, y and z axes went since
    C3Vector m_pos;
    C3Vector m_velocity;            // in the world; while the unit flies, away from the unit
    C3Vector m_spin;
    C3Vector m_anchor;
    C3Vector m_anchorSpeed;         // the unit's in flight, evened out
    C3Vector m_drift;               // how far the anchor moved since the item fell asleep
    C3Vector m_mark;                // the rest check: where its middle and its turn were as the window began
    C3Vector m_markTurn[2];
    C3Vector m_floorAt;             // where the unit was when m_floor was looked up
    float m_floor = 0.0f;           // the height of the ground the unit lies on
    float m_length = 0.0f;          // half the longest side
    float m_age = 0.0f;
    float m_window = 0.0f;
    uint32_t m_still = 0;
    uint32_t m_unsettled = 0;       // times it came to rest over ground that was not where it seemed
    bool m_carried = false;         // the unit moved this frame
    bool m_flying = false;          // and the item with it
    bool m_settling = false;        // it lies still: only the ground under it is still looked up
    bool m_lost = false;            // behind a wall or past a ledge, on its way back
    bool m_asleep = false;
    bool m_suspended = false;
    uint32_t m_wallTries = 0;       // how often it slipped off a wall since it last woke,
    C3Vector m_slip;                // which way it does so,
    float m_slipTime = 0.0f;        // and for how long yet
    C3Vector m_thin;                // across its flat side, as it left the hand
    C3Vector m_tipping;             // the spin that tips it over when it balances on its edge,
    float m_tipTime = 0.0f;         // for how long yet,
    float m_tipped = 0.0f;          // how flat it lay before,
    uint32_t m_tips = 0;            // and how often it was

    static uint32_t s_active;
    static uint32_t s_count;
    static uint32_t s_frameRays;
};

#endif
