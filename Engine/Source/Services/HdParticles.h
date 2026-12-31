#ifndef ENGINE_SOURCE_SERVICES_HDPARTICLES_H
#define ENGINE_SOURCE_SERVICES_HDPARTICLES_H

#include <cstdint>

class CParticleEmitter2;
class CM2Model;

// Claude PARTICLES: the "Particle quality" setting (hdParticles).
//   0  the original particles, drawn by the original code and shaders
//   1  soft edges where a particle meets the world, flipbooks that blend from frame to frame, and the second and third
//      texture of Forever's particles
//   2  and the lights nearby on the particles the sun lights (smoke, dust, steam)
//   3  and hot air over fire spells (Gx/CGxDeviceVulkan/hd/HdVulkanShimmer.cpp)
// From 1 up a batch of particles is built as GxVBF_PNCT2 and drawn with a shader pair of its own (wxl kShaderRows, format
// 6; hd/shaders/particles). What a vertex carries besides the usual: the second and third texture coordinates in
// texCoord1 and normal.yz, and in normal.x a whole number below 2^24: the step to the next flipbook frame, how far the
// blend towards it is and how big the particle is. What a batch carries goes to the shaders in the pixel rows no other
// particle shader reads (g_hdParticleRows, copied into the draw by wxl draw/Reader.cpp).
namespace HD::Particles {
    constexpr uint32_t kLights = 5;
    constexpr uint32_t kRows = 14;          // rows 0 to 13; 2 is the engine's fog colour and stays as it is
    constexpr uint32_t kMaxHeat = 16;
    constexpr uint32_t kBlendAdd = 13;      // one, 1 - alpha: Forever's blend mode 7

    struct Light {
        float position[3];                  // world
        float radius;
        float colour[3];                    // times its intensity
    };

    struct Heat {
        float position[3];                  // world, the middle of the particles
        float radius;                       // across
        float height;                       // half of it
        float strength;                     // 0 to 1
        float swirl;                        // 0 a fire: the air rises; 1 a portal: it turns (unused)
    };

    // hdParticles, kept here by its callback.
    extern int32_t g_quality;
    // The world is being drawn, and the depth of what stands behind the water and the particles is there to read.
    extern bool g_world;
    extern bool g_depth;
    // The strongest lights that reach a box in the world, at most kLights. Set by the game (WorldClient/HD/HdParticleWorld.cpp).
    extern int32_t (*g_pickLights)(const float* low, const float* high, Light* out);
    // The hot air of this frame, gathered while the particles are drawn.
    extern Heat g_heat[kMaxHeat];
    extern uint32_t g_heatCount;

    // What this frame's world drew the new way (hdParticlesInfo).
    struct Drawn {
        uint32_t batches;
        uint32_t soft;
        uint32_t layered;
        uint32_t sunlit;
        uint32_t nearLights;
    };
    extern Drawn g_drawn;

    // Whether the batch about to be drawn takes the new path.
    bool Active();
    // After an emitter of a batch was built: its hot air, if it makes any.
    void NoteHeat(CParticleEmitter2* emitter, const CM2Model* model);
}

#endif
