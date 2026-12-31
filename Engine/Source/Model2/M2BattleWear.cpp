#include "Engine/Source/Model2/M2BattleWear.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Storm/H/storm.h"

// Claude WEAR: see M2BattleWear.h.

// Read by the renderer while a worn batch is drawn (wxl draw/Reader.cpp); set round the draw in CM2SceneRender::DrawBatch.
thread_local const float* g_hdM2Wear = nullptr;

bool M2BattleWear::s_any = false;

namespace {

constexpr uint32_t kHeadKeyBone = 6;

enum { KIND_BODY = 0, KIND_ARMOR = 1, KIND_HELD = 2, KIND_NONE = 3 };

uint32_t KindOf(const CM2Model* item) {
    // Items only: spell effects hang on the same points.
    if (!item->m_shared || SStrCmpI(item->m_shared->m_fileName, "Item\\", 5)) {
        return KIND_NONE;
    }

    switch (item->m_attachmentId) {
        case 5:         // the shoulders
        case 6:
        case 11:        // the helm
            return KIND_ARMOR;
        case 0:         // the shield
        case 1:         // the hands
        case 2:
            return KIND_HELD;
        default:        // sheathed on the back or the hip
            return item->m_attachmentId >= 26 && item->m_attachmentId <= 33 ? KIND_HELD : KIND_NONE;
    }
}

uint32_t Most(uint32_t marks) {
    return std::max({marks >> 18, marks >> 12 & 63, marks >> 6 & 63, marks & 63});
}

// The same everywhere on an item: a weapon in the hand has all there is, the rest what the body has about there.
uint32_t MarksOfItem(const CM2Model* item, const M2BattleWear& wear, uint32_t kind) {
    const bool weapon = kind == KIND_HELD && (item->m_attachmentId == 1 || item->m_attachmentId == 2);
    const uint32_t most = weapon ? 63 : kind == KIND_HELD ? Most(wear.m_marks[1]) : std::max(Most(wear.m_marks[1]), Most(wear.m_marks[2]));
    return most * (1u << 18 | 1u << 12 | 1u << 6 | 1u);
}

}

const float* M2BattleWear::Row(const CM2Model* model, float alpha, const M2Material& material) {
    if (!s_any || !model || material.m_blendMode > 1 || (material.m_flags & 1)) {
        return nullptr;
    }

    // See-through by itself. One that only fades with its whole model is fine: the unit answers for that (the player's
    // own character when the camera is close).
    if (!(alpha >= 1.0f) && !(alpha >= model->m_alpha * 0.98f)) {
        return nullptr;
    }

    const CM2Model* owner = model;
    uint32_t kind = KIND_BODY;

    if (!owner->m_battleWear.m_amounts) {
        owner = model->m_attachParent;

        if (!owner || !owner->m_battleWear.m_amounts) {
            return nullptr;
        }

        kind = KindOf(model);

        if (kind == KIND_NONE) {
            return nullptr;
        }
    }

    // What each kind can take at all: no mud on what is worn high or held, no snow on what is held.
    static const uint32_t takes[3] = {0xFFFFFF, 0xFF00FF, 0xFF0000};
    const M2BattleWear& wear = owner->m_battleWear;
    const uint32_t amounts = wear.m_amounts & takes[kind];

    if (!amounts) {
        return nullptr;
    }

    static thread_local float row[8];
    const float skull = std::min(floorf(wear.m_skull * 100.0f + 0.5f), 255.0f);
    row[0] = static_cast<float>(amounts);
    row[1] = static_cast<float>((wear.m_seed & 63) + 64 * kind) + 256.0f * std::max(skull, 1.0f) + 65536.0f * static_cast<float>(wear.m_tint >> 24);
    row[2] = wear.m_headX;
    row[3] = wear.m_headZ;
    const uint32_t same = kind == KIND_BODY ? 0 : MarksOfItem(model, wear, kind);
    row[4] = static_cast<float>(kind == KIND_BODY ? wear.m_marks[0] : same);
    row[5] = static_cast<float>(kind == KIND_BODY ? wear.m_marks[1] : same);
    row[6] = static_cast<float>(wear.m_tint & 0xFFFFFF);
    row[7] = static_cast<float>(kind == KIND_BODY ? wear.m_marks[2] : same);
    return row;
}

bool M2BattleWear::MeasureHead(const CM2Shared& shared, float& skull, float& x, float& z) {
    if (!shared.m_data || !shared.m_skinData || kHeadKeyBone >= shared.m_data->m_boneIndicesById.m_count) {
        return false;
    }

    const M2Data& data = *shared.m_data;
    const M2SkinProfile& skin = *shared.m_skinData;
    const uint16_t head = data.m_boneIndicesById[kHeadKeyBone];

    if (head >= data.m_bones.m_count) {
        return false;
    }

    std::vector<uint8_t> below(data.m_bones.m_count, 0);

    for (uint32_t b = 0; b < data.m_bones.m_count; b++) {
        const uint16_t parent = data.m_bones[b].m_parentIndex;
        below[b] = b == head || (parent < b && below[parent]);
    }

    C3Vector low(FLT_MAX, FLT_MAX, FLT_MAX), high(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    uint32_t count = 0;

    for (uint32_t i = 0; i < skin.m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin.m_skinSections[i];

        // The body itself, and the faces of the models that keep those apart. No hair, no ears.
        if (section.m_skinSectionId != 0 && section.m_skinSectionId / 100 != 32) {
            continue;
        }

        for (uint32_t j = section.m_vertexStart; j < uint32_t(section.m_vertexStart) + section.m_vertexCount && j < skin.m_vertices.m_count; j++) {
            if (skin.m_vertices[j] >= data.m_vertices.m_count) {
                continue;
            }

            const M2Vertex& vertex = data.m_vertices[skin.m_vertices[j]];
            uint32_t weight = 0;

            for (uint32_t k = 0; k < 4; k++) {
                weight += vertex.m_indices.b[k] < below.size() && below[vertex.m_indices.b[k]] ? vertex.m_weights.b[k] : 0;
            }

            if (weight > 200) {
                low.Minimize(vertex.m_position);
                high.Maximize(vertex.m_position);
                count++;
            }
        }
    }

    if (count < 12) {
        return false;
    }

    x = 0.5f * (low.x + high.x);
    z = 0.5f * (low.z + high.z);
    skull = std::max(0.5f * (high.z - low.z), 0.45f * (high.x - low.x));
    return std::isfinite(x) && z > 0.2f && z < 20.0f && skull > 0.02f && skull < z;
}
