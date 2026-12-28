#ifndef ENGINE_SOURCE_MODEL2_M2SOFT_H
#define ENGINE_SOURCE_MODEL2_M2SOFT_H

#include <atomic>
#include <cstdint>
#include <vector>
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"

class CM2Model;

// Claude SOFT: the body shape a character was made with, for the playable races' adult models, and the soft parts' own small
// movement. Women: the chest, a side each. Men: the front of the trousers. The size is the model's (CM2Model::m_bodyShape,
// 0 to 1), 0 for everything but a player's own character.
//
// Each part is one more matrix behind the model's bones. The vertices of the part name it as a further influence, on top
// of weights that already add up to one, so it holds no place: it holds what is ADDED to the animated place. All zeros
// adds nothing, and that is what it is while the size is 0. Everything that skins a vertex sums its influences,
// so shadows, motion vectors, the selection outline and clicks need nothing of their own.
//
// What hangs in front of a chest (hair, braids, horns, a cape's clasp) is no part of it, but gives way to it: a side of the
// chest has a second matrix, which only pushes forward, and those vertices name it by as much as the chest under them comes
// forward (Drape).

struct M2SoftSettings {
    // 0..1, written by the main thread: how much the parts move by themselves.
    static std::atomic<float> s_jiggle;
};

struct M2SoftEdits {
    struct Vertex { uint32_t index; ubyte4 weights; ubyte4 bones; };
    struct Corner { uint32_t index; ubyte4 bones; };
    struct Section { uint16_t index; uint16_t comboIndex; uint16_t boneCount; uint16_t influences; };

    std::vector<Vertex> vertices;
    std::vector<Corner> corners;            // the skin profile's bone indices
    std::vector<Section> sections;
    std::vector<uint16_t> boneCombos;       // go behind the ones that are there
};

class M2SoftRig {
    public:
    enum Kind : uint8_t { None, Chest, Bulge };
    static constexpr uint32_t kMaxParts = 2;
    static constexpr uint32_t kMaxSlots = 2 * kMaxParts;
    static constexpr float kPush = 0.09f;       // in body sizes: the most a chest pushes what lies on it, a weight of 1
    static constexpr uint32_t kSteps = 4;   // the sizes a character can be made with, besides none

    struct Part {
        C3Vector middle;                    // bind pose: what it grows away from
        C3Vector reach;                     // bind pose: half extents of what moves with it
        C3Vector tip;
        uint16_t bone[4];                   // the bones it hangs on
        float weight[4];
    };

    // How much of a part's push a vertex takes, of 255.
    struct Push {
        uint8_t part;
        uint8_t weight;
    };

    // By the model's file name: which part of it the size is for. None: anything but a playable race's adult.
    static Kind KindOf(const char* fileName);
    // Finds the parts. false: this model has none.
    bool Find(Kind kind, const M2Data& data, const M2SkinProfile& skin);
    // Lays hair that hangs down the front onto the chest: the models hold it a hand's breadth in front of it. Moves the
    // vertices themselves, so it is the same at every size; before anything else looks at them.
    void Settle(M2Data& data, const M2SkinProfile& skin, const std::vector<std::vector<C44Matrix>>& poses) const;
    // Works out what gives way to a chest, and by how much: where it lies in any of the poses (bind pose -> model, a matrix a
    // bone), the first of which is how the character stands. Models are not always made the way they stand: hair that hangs
    // down the front of one that does can be far from it in the bind pose.
    void Drape(const M2Data& data, const M2SkinProfile& skin, const std::vector<std::vector<C44Matrix>>& poses);
    // The bones at a time of one of the model's own animations, 0 to 1 of its length. Empty: it is not in the model's file.
    static std::vector<C44Matrix> Pose(const M2Data& data, uint16_t animation, float at);
    // The ones Drape goes by: standing, walking, running.
    static std::vector<std::vector<C44Matrix>> Poses(const M2Data& data);
    // Of a vertex's four influences the one to give away. Where all are taken the lightest gives way, and the others take
    // over what it carried. 4: it has none at all.
    static uint32_t MakeRoom(ubyte4& weights);
    // The matrices behind the bones: the parts', then what their push takes.
    uint32_t Slots() const { return this->m_push.empty() ? this->m_count : 2 * this->m_count; }
    // The bones the chest hangs on, as one matrix: its bind pose -> where the bones are.
    C44Matrix ChestBone(const C44Matrix* bones) const;
    // How far forward the chest is at a place's height and side (all in its bind pose), at a size. false: it is not there.
    bool Front(const C3Vector& place, float grown, float& x) const;
    // The changes to the mesh. firstCombo: where the added bone combos will start.
    void Skin(const M2Data& data, const M2SkinProfile& skin, uint32_t firstCombo, M2SoftEdits& edits) const;

    Kind m_kind = None;
    uint32_t m_count = 0;                   // parts
    float m_size = 1.0f;                    // the body's, 1 for a human man
    float m_bulk = 1.0f;                    // the size a part goes by: a bulge on a short, broad body is not smaller for it
    Part m_parts[kMaxParts];
    std::vector<int8_t> m_legs;           // of a man, by bone: which leg it is of
    std::vector<uint16_t> m_covers;         // sections of a robe or a tabard, which hang over the bulge
    std::vector<Push> m_push;               // by vertex; empty: nothing hangs in front of the chest
    std::vector<float> m_skin, m_grown;     // the chest from the front, as it is and at its largest (Front)
};

// One model's soft parts in motion. Lives in the model; only the thread that animates it touches it.
class CM2Soft {
    public:
    // From the model's own Animate, once its bones are done: writes the parts' matrices.
    void Apply(const CM2Model* model, const M2SoftRig& rig, C44Matrix* bones, const C44Matrix& root, const C44Matrix& view, const C44Matrix& viewInv);

    // Self-test harness: how far a part is from where the body holds it (yd).
    float Away(uint32_t part) const;

    private:
    struct Motion {
        C3Vector pos;                       // seen from the model's root, along the world's axes
        C3Vector speed;                     // yd/s, in the world
        C3Vector target;                    // the last frame's
    };

    Motion m_motion[M2SoftRig::kMaxParts];
    C3Vector m_place;
    uint32_t m_time = 0;                    // ms, the scene's
    bool m_started = false;
    bool m_settled = false;                 // the parts' speed is known
};

#endif
