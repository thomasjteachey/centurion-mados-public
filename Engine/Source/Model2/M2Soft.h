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
    static constexpr uint32_t kSteps = 4;   // the sizes a character can be made with, besides none

    struct Part {
        C3Vector middle;                    // bind pose: what it grows away from
        C3Vector reach;                     // bind pose: half extents of what moves with it
        C3Vector tip;
        uint16_t bone[4];                   // the bones it hangs on
        float weight[4];
    };

    // By the model's file name: which part of it the size is for. None: anything but a playable race's adult.
    static Kind KindOf(const char* fileName);
    // Finds the parts. false: this model has none.
    bool Find(Kind kind, const M2Data& data, const M2SkinProfile& skin);
    // The changes to the mesh. firstCombo: where the added bone combos will start.
    void Skin(const M2Data& data, const M2SkinProfile& skin, uint32_t firstCombo, M2SoftEdits& edits) const;

    Kind m_kind = None;
    uint32_t m_count = 0;                   // parts, and matrices behind the bones
    float m_size = 1.0f;                    // the body's, 1 for a human man
    float m_bulk = 1.0f;                    // the size a part goes by: a bulge on a short, broad body is not smaller for it
    Part m_parts[kMaxParts];
    std::vector<int8_t> m_legs;           // of a man, by bone: which leg it is of
    std::vector<uint16_t> m_covers;         // sections of a robe or a tabard, which hang over the bulge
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
