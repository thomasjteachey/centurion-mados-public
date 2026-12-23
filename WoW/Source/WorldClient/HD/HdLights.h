#ifndef WOW_SOURCE_WORLDCLIENT_HD_HDLIGHTS_H
#define WOW_SOURCE_WORLDCLIENT_HD_HDLIGHTS_H

// Waystone HD: lamps, lanterns, braziers and fires light the world around them, like in WoW Forever (not part of
// the original client).
// The lights are the client's own M2 point lights (the M2Light of a lamppost model, animated by CM2Model), the ones
// 3.3.5 already gives the ground per vertex (3 nearest per chunk, clamped, gamma space: barely visible). Forever
// draws each of them into a light buffer, per pixel, with lightbufferomni.bls: colour * N.L / (0.7 d + 0.03 d^2)
// (the same falloff as CM2Light's attenuation 0 / 0.7 / 0.03), and adds that buffer to the ground in linear space:
// albedo * (light^2.2 + buffer)^(1/2.2). Our pixel shaders do the same maths per pixel for the few lights near the
// thing they draw: HD::LightsForSphere picks them from this frame's lights and packs them as pixel constants.
//   hdLights 1 = per-pixel lights (Forever's maths) on the ground, with hdTerrainLight 1 (default)
//            2 = the light path with no light: must look exactly like 0 (proves the wiring changes nothing)
//            3 = test view: the ground shows only the point lights (no texture, no sun, no fog)
//            0 = off: 3.3.5's per-vertex point lights
//   hdLightsRadius  yards where a light ends (faded over its last quarter); 0 = from its colour (default)
//   hdLightsInfo    read only, this frame's lights and the nearest one's values:  /run print(GetCVar("hdLightsInfo"))

#include <cstdint>

class C3Vector;
class CAaSphere;
class CM2Scene;

class CM2Light;

namespace HD {
    // Lights one draw can take (4 pixel constants each).
    // Claude LV40: 16 lights per ground draw under Vulkan (the HdTerrain SPIR-V modules loop over c16.z lights, kit-LV40);
    // the D3D9 HLSL still reads 4 (HdTerrain.cpp clamps the count there). Was 4 (DX9 era): lights cut at chunk edges.
    const int32_t kLightsMax = 16;

    // hdLights (0..3).
    int32_t LightsMode();
    // Use the same falloff cutoff for a held light on terrain and buildings.
    float PointLightRadius(float strength);

    // Up to kLightsMax of this frame's point lights that reach `sphere` (world), strongest first, packed for the
    // pixel shader in out[16 * kLightsMax] (4 float4 per light, layout in HdLights.cpp), positions relative to
    // `camera`. Returns how many. The frame's lights are gathered from `scene` the first time it is called in a frame.
    int32_t LightsForSphere(CM2Scene* scene, const C3Vector& camera, const CAaSphere& sphere, float* out);

    // The same for a piece of ground: `ground` holds `groundCount` points of its surface (world). A light is taken
    // only if it reaches one of them, and the lights are ranked by how much light they give those points, so the
    // ones that really light this ground win (the sphere only bounds the search: a chunk's sphere also holds what
    // stands on it and is much bigger than its ground).
    int32_t LightsForGround(CM2Scene* scene, const C3Vector& camera, const CAaSphere& sphere, const C3Vector* ground, int32_t groundCount, float* out);
    // Claude 2026-11-04 lot T1: false only when this frame's lights are already gathered for this scene and none of them
    // reaches the sphere (the very test LightsForGround makes first): it then picks no light, with or without ground points.
    bool LightsGroundNeeded(CM2Scene* scene, const CAaSphere& sphere);
    // Claude B3: the same test over the lights LightsForGround can pick (the Lumen lamps are none of them).
    bool LightsGroundPossible(CM2Scene* scene, const CAaSphere& sphere);


    // Read-only export of the ALREADY gathered frame cache. Render thread only;
    // does not GatherFrame, register CVars, allocate, repair or change native light.
    // owner is an ephemeral CM2Light identity, NOT a persistent GUID/model id.
    struct CachedLight {
        uint64_t owner=0;
        float position[3]{},colourTimesIntensity[3]{};
        float radius=0,fadeWidth=0;
        uint8_t lastAnimatedState=0;
    };
    struct CachedLightsInfo {uint32_t sceneFrameStamp=0,total=0,visited=0;int32_t nativeMode=0;};
    using CachedLightVisitor=bool(*)(void*,const CachedLight&);
    bool ReadCachedLights(const CM2Scene* expectedScene,uint32_t expectedStamp,
                          CachedLightVisitor,void* user,CachedLightsInfo&);

    // A model's light leaves its scene (detached or freed): forget its last animated state.
    void LightsForget(const CM2Light* light);

    // Claude LV39: a test set by Lumen (HdLumenBridge): true = Lumen lights the ground for the light at this world position
    // itself, with its shadow cube (a lamp of its catalogue). hdLights 1 then leaves that one light out of the ground (no double
    // light, no unshadowed copy over Lumen's shadows) and keeps every other (an NPC's torch, a fire, a lamp Lumen does not
    // know): with hdLights 0 those fell back to 3.3.5's per-vertex light, which lights whole squares of terrain or nothing.
    using LumenLampTest=bool(*)(const float position[3]);
    void SetLumenLampTest(LumenLampTest);
}

#endif
