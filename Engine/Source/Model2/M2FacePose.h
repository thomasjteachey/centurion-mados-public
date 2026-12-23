#ifndef ENGINE_SOURCE_MODEL2_M2FACEPOSE_H
#define ENGINE_SOURCE_MODEL2_M2FACEPOSE_H

#include <cstddef>
#include <cstdint>
#include <vector>

class C44Matrix;

struct M2FacePoseBone {
    uint16_t index;
    uint16_t reserved;
    float transform[4][3];
};

struct M2FacePose {
    uint32_t boneCount;
    uint32_t vertexCount;
    std::vector<M2FacePoseBone> bones;

    void Apply(C44Matrix* palette) const;
};

class M2FacePosePack {
public:
    static M2FacePosePack Parse(const uint8_t* bytes, size_t size);
    const M2FacePose* Find(uint32_t skin, uint32_t face) const;

private:
    struct Mapping {
        uint16_t appearance;
        uint16_t pose;
    };

    std::vector<Mapping> m_mapping;
    std::vector<M2FacePose> m_poses;
};

#endif
