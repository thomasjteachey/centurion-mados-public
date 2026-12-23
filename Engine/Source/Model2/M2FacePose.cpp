#include "Engine/Source/Model2/M2FacePose.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include "Engine/Source/Tempest/C44Matrix.h"

namespace {

struct FacePoseHeader {
    char magic[4];
    uint16_t bones;
    uint16_t mappings;
    uint16_t poses;
    uint16_t reserved;
    uint32_t vertices;
};

static_assert(sizeof(FacePoseHeader) == 16 && sizeof(M2FacePoseBone) == 52);

}

M2FacePosePack M2FacePosePack::Parse(const uint8_t* bytes, size_t size) {
    auto read = [&](void* output, size_t count) {
        if (count > size) {
            return false;
        }
        std::memcpy(output, bytes, count);
        bytes += count;
        size -= count;
        return true;
    };

    FacePoseHeader header{};
    if (!read(&header, sizeof(header)) || std::memcmp(header.magic, "FSP1", 4) ||
        header.reserved || !header.vertices || !header.bones || header.bones > 1024 ||
        !header.mappings || header.mappings > 4096 || !header.poses || header.poses > 256) {
        return {};
    }

    M2FacePosePack pack;
    static_assert(sizeof(Mapping) == 4);
    pack.m_mapping.resize(header.mappings);
    if (!read(pack.m_mapping.data(), pack.m_mapping.size() * sizeof(Mapping))) {
        return {};
    }
    for (size_t i = 0; i < pack.m_mapping.size(); ++i) {
        const auto& entry = pack.m_mapping[i];
        if (entry.pose >= header.poses || (i && entry.appearance <= pack.m_mapping[i - 1].appearance)) {
            return {};
        }
    }

    pack.m_poses.reserve(header.poses);
    for (uint16_t i = 0; i < header.poses; ++i) {
        uint16_t count[2]{};
        if (!read(count, sizeof(count)) || count[1] || !count[0] || count[0] > header.bones) {
            return {};
        }
        M2FacePose pose{header.bones, header.vertices, std::vector<M2FacePoseBone>(count[0])};
        if (!read(pose.bones.data(), pose.bones.size() * sizeof(M2FacePoseBone))) {
            return {};
        }
        for (size_t j = 0; j < pose.bones.size(); ++j) {
            const auto& bone = pose.bones[j];
            if (bone.reserved || bone.index >= header.bones || (j && bone.index <= pose.bones[j - 1].index)) {
                return {};
            }
            for (const auto& row : bone.transform) {
                for (float value : row) {
                    if (!std::isfinite(value)) {
                        return {};
                    }
                }
            }
        }
        pack.m_poses.push_back(std::move(pose));
    }
    if (size) {
        return {};
    }
    return pack;
}

const M2FacePose* M2FacePosePack::Find(uint32_t skin, uint32_t face) const {
    if (skin > 255 || face > 255) {
        return nullptr;
    }
    const auto key = static_cast<uint16_t>((skin << 8) | face);
    const auto found = std::lower_bound(m_mapping.begin(), m_mapping.end(), key,
        [](const Mapping& entry, uint16_t key) { return entry.appearance < key; });
    return found != m_mapping.end() && found->appearance == key ? &m_poses[found->pose] : nullptr;
}

void M2FacePose::Apply(C44Matrix* palette) const {
    for (const auto& bone : this->bones) {
        const auto& m = bone.transform;
        const C44Matrix correction(
            m[0][0], m[0][1], m[0][2], 0.0f,
            m[1][0], m[1][1], m[1][2], 0.0f,
            m[2][0], m[2][1], m[2][2], 0.0f,
            m[3][0], m[3][1], m[3][2], 1.0f);
        // The correction reshapes the bind pose before the animated transform.
        palette[bone.index] = correction * palette[bone.index];
    }
}
