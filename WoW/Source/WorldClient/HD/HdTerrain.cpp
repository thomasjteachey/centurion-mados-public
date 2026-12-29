#include "WoW/Source/WorldClient/HD/HdDayNightMath.h"
#include "WoW/Source/WorldClient/HD/HdTime.h"
#include "Engine/Source/Gx/CGxDeviceVulkan/hd/lamp/HdLampHooks.h"
#include "WoW/Source/WorldClient/HD/HdTerrain.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <thread>
#include <vector>
#include <windows.h>
#include <d3d9.h>
#include <d3dcompiler.h>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/CGxDevice/CGxShader.h"
#include "Engine/Source/Gx/Types.h"
#include "WoW/Source/WorldClient/HD/HdGxShader.h"
#include "WoW/Source/WorldClient/HD/HdShaderBuild.h" // Claude BLZ1
#include "Engine/Source/Tempest/C3Vector.h" // HD: hdLights
#include "Engine/Source/Tempest/CAaSphere.h" // HD: hdLights
#include "WoW/Source/DB/Rec/LightRec.h"
#include "WoW/Source/WorldClient/DayNight__DNInfo.h"
#include "WoW/Source/WorldClient/HD/HdWorldLightingFrame.h"
#include "WoW/Source/WorldClient/HD/HdLights.h" // HD: hdLights
#include "WoW/Source/WorldClient/MapChunk.h" // Claude B3
#include "WoW/Source/WorldClient/HD/HdLightTrace.h" // Claude LT1

namespace {
    // Terrain vertex shader. Source of truth: the 3.3.5 shader rewritten from its bytecode (Shaders\Vertex\vs_3_0\
    // Terrain.bls), checked numerically against it for all 128 permutations, plus the Forever lighting path.
    const char kVertexShader[] = R"HLSL(
// Waystone HD terrain vertex shader (vs_3_0). Replaces Shaders\Vertex\vs_3_0\Terrain.bls permutation P:
//   P = 64*POINT_LIGHTS + 16*(LAYERS-1) + 8*SPECULAR + 4*VERTEX_COLOR + 2*ENV_LAYER0 + SHADOW
// With c49.z = 0 it computes exactly what the 3.3.5 shader does (TEXCOORD7 = 0).
// With c49.z = 1 it lights the ground like WoW Forever's terrain shader: the ambient comes from a sky / horizon /
// ground hemisphere and is shaded by a soft wrap of the sun (0.7 .. 1.1); the sun itself goes out separately in
// TEXCOORD7 so the pixel shader can cut it fully in shadow instead of darkening everything to 70%.
// HD lights (hdLights): the pixel shader lights the ground with the point lights itself, per pixel (WoW Forever's
// light buffer maths). For that this shader also writes the camera-relative world position and the world normal:
// HD_POS = (position - camera, normal.x), TEXCOORD0.w = normal.y (a ground normal always points up, so the pixel
// shader rebuilds z). To fit in the pixel shader's 10 inputs our pixel shader reads the fog from TEXCOORD7.w, not
// FOG, and the Forever / test-view flags of TEXCOORD7.w move to pixel
// constant c16. With c53.w = 1 the 3.3.5 per-vertex point lights are left out of the Forever ambient (the pixel
// shader does them); with c53.w = 0 nothing else changes.
// HD: no FOG output. vs_3_0 has 11 o# registers besides PSIZE, and SHADOW with LAYERS 3 or 4 needed 12 with it
// (error X5622). A vs_3_0 shader only ever runs with a ps_3_0 one, which never gets fixed-function fog, and our
// pixel shader reads the fog from TEXCOORD7.w, so FOG was read by nobody.
#ifndef LAYERS
#define LAYERS 1
#endif
#ifndef POINT_LIGHTS
#define POINT_LIGHTS 0
#endif
#ifndef SPECULAR
#define SPECULAR 0
#endif
#ifndef VERTEX_COLOR
#define VERTEX_COLOR 0
#endif
#ifndef ENV_LAYER0
#define ENV_LAYER0 0
#endif
#ifndef SHADOW
#define SHADOW 0
#endif
// HD lights: the free output slot for the position (TEXCOORD3 is free with SHADOW, TEXCOORD5 without)
#if SHADOW
#define HD_POS TEXCOORD3
#else
#define HD_POS TEXCOORD5
#endif

float4 cWorldView[4]  : register(c0);   // rows of (translate(-camera) * view)
float4 cProj[4]       : register(c4);   // rows of native projection
float4 cViewT[3]      : register(c8);   // rows of transpose(view); only read when ENV_LAYER0
float4 cFog           : register(c12);  // x = -fogMul/(end-start), y = end/(end-start), z = density exponent
float4 cTexOffset[5]  : register(c13);  // per tex-coord set k (c17 = m_texScale[0], always 0)
float4 cTexScale[5]   : register(c18);  // per tex-coord set k
float4 cChunkPos      : register(c23);  // chunk origin, world
float4 cSunDir        : register(c24);  // view-space direction to the sun
float4 cSunAmbient    : register(c25);
float4 cSunDiffuse    : register(c26);
float4 cSunSpecular   : register(c27);  // w = exponent (20)
float4 cPointLight[9] : register(c28);  // 3 x {pos (world - camera), colour, attenuation (k0,k1,k2)}
float4 cShadowMtx[12] : register(c37);  // 3 rows each: dyn/cascade0, band0, band1, band2
float4 cHdLight       : register(c49);  // z = 1 Forever lighting, w = 1 test view (the pixel shader shows only the sun
                                        // after the shadow); x, y unused
float4 cHdLight2      : register(c50);  // x = ambient strength in Forever lighting (1 = the ambient as it is)
float4 cHdHorizon     : register(c51);  // rgb = Forever's horizon ambient / its sky ambient, per channel
float4 cHdGround      : register(c52);  // rgb = Forever's ground ambient / its sky ambient, per channel
float4 cHdCamera      : register(c53);  // HD lights: xyz = camera world position (the origin of the light positions),
                                        // w = 1 when the point lights are done per pixel (left out here)

// x = term from world X, y = term from world Y. The UV a pixel shader samples with is .yx
float2 LayerTerms(float3 p, int k)
{
    return (p.xy - cChunkPos.xy) * cTexScale[k].xy + cTexOffset[k].xy;
}

float3 PointLight(int i, float3 vp, float3 n)
{
    float3 lp = cPointLight[3 * i].x * cWorldView[0].xyz + cPointLight[3 * i].y * cWorldView[1].xyz + cPointLight[3 * i].z * cWorldView[2].xyz;
    float3 l = lp - vp;
    float dist = length(l);
    float3 att = cPointLight[3 * i + 2].xyz;
    return saturate(dot(l / dist, n)) * cPointLight[3 * i + 1].xyz / (att.x + att.y * dist + att.z * dist * dist);
}

void main(
    float3 iPos : POSITION0,
    float3 iNormal : NORMAL0,
#if VERTEX_COLOR
    float4 iColor : COLOR0,
#endif
    out float4 oPos : POSITION0,
    out float4 oDiffuse : COLOR0,
    out float4 oSpecular : COLOR1,
    out float4 oTex0 : TEXCOORD0,
#if SHADOW
#if LAYERS == 1
    out float2 oTex1 : TEXCOORD1,
#else
    out float4 oTex1 : TEXCOORD1,
#endif
#if LAYERS == 3
    out float2 oTex2 : TEXCOORD2,
#endif
#if LAYERS == 4
    out float4 oTex2 : TEXCOORD2,
#endif
    out float4 oShadow0 : TEXCOORD4,
    out float4 oShadow1 : TEXCOORD5,
    out float4 oShadow2 : TEXCOORD6,
#else
    out float2 oTex1 : TEXCOORD1,
#if LAYERS >= 2
    out float2 oTex2 : TEXCOORD2,
#endif
#if LAYERS >= 3
    out float2 oTex3 : TEXCOORD3,
#endif
#if LAYERS >= 4
    out float2 oTex4 : TEXCOORD4,
#endif
#endif
    out float4 oHdPos : HD_POS,
    out float4 oDirect : TEXCOORD7) // HD: no FOG output (see the top)
{
    float4 vp = iPos.x * cWorldView[0] + iPos.y * cWorldView[1] + iPos.z * cWorldView[2] + cWorldView[3];
    oPos = vp.x * cProj[0] + vp.y * cProj[1] + vp.z * cProj[2] + vp.w * cProj[3];
    float fog = min(pow(max(vp.z * cFog.x + cFog.y, 0.0), cFog.z), 1.0); // HD: goes out in TEXCOORD7.w only

    // normal: worldView 3x3, NOT renormalised
    float3 n = iNormal.x * cWorldView[0].xyz + iNormal.y * cWorldView[1].xyz + iNormal.z * cWorldView[2].xyz;

#if VERTEX_COLOR
    float3 shade = iColor.xyz;
#else
    float3 shade = float3(0.5, 0.5, 0.5);
#endif
    float3 points = float3(0.0, 0.0, 0.0);
#if POINT_LIGHTS
    points = points + PointLight(0, vp.xyz, n);
    points = points + PointLight(1, vp.xyz, n);
    points = points + PointLight(2, vp.xyz, n);
#endif
    // HD lights: camera-relative world position and the unit world normal for the pixel shader
    float3 nw = normalize(iNormal);
    oHdPos = float4(iPos - cHdCamera.xyz, nw.x);
    oDirect = float4(0.0, 0.0, 0.0, fog);
    [branch] if (cHdLight.z > 0.5) {
        // HD: Forever. Ambient: horizon colour for a wall, sky colour for flat ground facing up, ground colour for an
        // overhang; the client's ambient is the sky colour (from the resolved For Ever world catalogue, so horizon and ground
        // are then Forever's own colours). Then a wrap of the sun over it, and the sun on its own.
        float3 nn = normalize(n);
        float up = dot(normalize(cWorldView[2].xyz), nn);
        float nl = dot(cSunDir.xyz, nn);
        float3 sky = cSunAmbient.xyz * cHdLight2.x;
        float3 horizon = sky * cHdHorizon.xyz;
        float3 hemi = horizon + (sky - horizon) * saturate(up) + (sky * cHdGround.xyz - horizon) * saturate(-up);
        float3 ambient = hemi * (nl * 0.2 + 0.9);
        if (cHdCamera.w < 0.5) ambient = ambient + points;
        float3 direct = cSunDiffuse.xyz * saturate(nl);
        // like 3.3.5, a channel never goes over 1 (both parts are scaled down together)
        float3 fit = 1.0 / max(ambient + direct, 1.0);
        oDiffuse = float4(ambient * fit * shade, 1.0);
        oDirect = float4(direct * fit * shade, fog);
    } else {
        float3 light = cSunDiffuse.xyz * saturate(dot(cSunDir.xyz, n)) + cSunAmbient.xyz;
        light = light + points;
        light = min(light, 1.0);
        oDiffuse = float4(light * shade, 1.0);
    }

#if SPECULAR
    float3 h = normalize(normalize(-vp.xyz) + cSunDir.xyz);
    oSpecular = float4(pow(max(dot(h, n), 0.0), cSunSpecular.w) * cSunSpecular.xyz, 1.0);
#else
    oSpecular = float4(0.0, 0.0, 0.0, 0.0);
#endif

#if ENV_LAYER0
    float3 r = vp.xyz - 2.0 * dot(vp.xyz, n) * n;
    oTex0 = float4(r.x * cViewT[0].xzy + r.y * cViewT[1].xzy + r.z * cViewT[2].xzy, nw.y);
#else
    oTex0 = float4(LayerTerms(iPos, 0).yx, 0.0, nw.y);
#endif

#if SHADOW
#if LAYERS == 1
    oTex1 = LayerTerms(iPos, 1).yx;
#else
    oTex1 = float4(LayerTerms(iPos, 1).yx, LayerTerms(iPos, 2));
#endif
#if LAYERS == 3
    oTex2 = LayerTerms(iPos, 3).yx;
#endif
#if LAYERS == 4
    oTex2 = float4(LayerTerms(iPos, 3).yx, LayerTerms(iPos, 4));
#endif
    // HD: TEXCOORD3 (view position) is not written: no terrain pixel shader reads it, and ps_3_0 reads only 10
    // inputs, so its slot holds HD_POS (TEXCOORD7 took the FOG slot's place).
    oShadow0 = float4(dot(vp, cShadowMtx[0]), dot(vp, cShadowMtx[1]), dot(vp, cShadowMtx[2]), dot(vp, cShadowMtx[9]));
    oShadow1 = float4(dot(vp, cShadowMtx[3]), dot(vp, cShadowMtx[4]), dot(vp, cShadowMtx[5]), dot(vp, cShadowMtx[10]));
    oShadow2 = float4(dot(vp, cShadowMtx[6]), dot(vp, cShadowMtx[7]), dot(vp, cShadowMtx[8]), dot(vp, cShadowMtx[11]));
#else
    oTex1 = LayerTerms(iPos, 1).yx;
#if LAYERS >= 2
    oTex2 = LayerTerms(iPos, 2).yx;
#endif
#if LAYERS >= 3
    oTex3 = LayerTerms(iPos, 3).yx;
#endif
#if LAYERS >= 4
    oTex4 = LayerTerms(iPos, 4).yx;
#endif
#endif
}
)HLSL";

    // Terrain pixel shaders Terrain1 (32), Terrain3 and Terrain3_pcf (96 each), same method (224 permutations checked).
    const char kPixelShader[] = R"HLSL(
// Waystone HD terrain pixel shader (ps_3_0). Replaces
//   Terrain1      (SHADOW_MODE 0)    perm = 16*UNLIT_MASK + 8*BIG_ALPHA + 2*(LAYERS-1) + ENV_LAYER0
//   Terrain3[_pcf](SHADOW_MODE 1..3) perm = 48*UNLIT_MASK + 24*BIG_ALPHA + 8*(SHADOW_MODE-1) + 2*(LAYERS-1) + ENV_LAYER0
// PCF = 1 selects the Terrain3_pcf variant (hardware depth compare); 0 the R32F manual compare.
// TEXCOORD7 comes from the HD vertex shader: rgb = the sun's light, w = the fog. With c16.x = 1 (Forever lighting) the sun is
// cut fully by the shadow and the ambient (COLOR0) is left alone. c16.x = 0 (and rgb = 0) gives the 3.3.5 result exactly.
// HD lights (hdLights): with c16.z = n > 0 the pixel shader adds n point lights (c17.., 4 registers each) the way WoW
// Forever's light buffer does (lightbufferomni.bls), per pixel, from HD_POS = (position - camera, normal.x) and
// TEXCOORD0.w = normal.y. Forever adds its light buffer in linear space: colour = albedo * (light^2.2 + buffer)^(1/2.2).
// c16.z = 0 leaves the result exactly as without the lights.
#ifndef LAYERS
#define LAYERS 1
#endif
#ifndef ENV_LAYER0
#define ENV_LAYER0 0
#endif
#ifndef BIG_ALPHA
#define BIG_ALPHA 0
#endif
#ifndef UNLIT_MASK
#define UNLIT_MASK 0
#endif
#ifndef SHADOW_MODE
#define SHADOW_MODE 0
#endif
#ifndef PCF
#define PCF 0
#endif

#define SAMPLE_BLEND (LAYERS > 1 || BIG_ALPHA || SHADOW_MODE < 2)
// HD lights: where the vertex shader puts the position (TEXCOORD3 is free with a shadow, TEXCOORD5 without)
#if SHADOW_MODE >= 1
#define HD_POS TEXCOORD3
#else
#define HD_POS TEXCOORD5
#endif
#define HD_MAX_LIGHTS 4

float4 cLayerLit     : register(c1);  // x,y,z,w = layer 0..3; 0 means layer is unlit (MCLY flag 0x80)
float4 cFogColor     : register(c2);
float4 cPcfOffset[8] : register(c3);  // xy = PCF tap offsets in shadow-map UV (c3..c10)
float4 cHdPs         : register(c16); // HD: x = 1 Forever lighting, y = 1 test view (sun after shadow), z = point light count
                                      // (0..4), w = 1 lights test view (only the point lights)
float4 cHdLight[16]  : register(c17); // HD lights, 4 registers each (HdLights.h):
                                      //  0: xyz = position - camera (world, yards), w = 1 legacy falloff 1/(0.7 d + 0.03 d^2)
                                      //  1: rgb = colour A (near), w = attenuation start         (windowed falloff)
                                      //  2: rgb = colour B (far),  w = 1 / (attenuation end - start)
                                      //  3: x, y = colour blend t = saturate(d * x + y), z = cut radius, w = 1 / cut fade width

#if ENV_LAYER0
samplerCUBE sLayer0  : register(s0);
#else
sampler2D sLayer0    : register(s0);
#endif
#if LAYERS == 1
sampler2D sBlend     : register(s1);
#endif
#if LAYERS >= 2
sampler2D sLayer1    : register(s1);
#endif
#if LAYERS == 2
sampler2D sBlend     : register(s2);
#endif
#if LAYERS >= 3
sampler2D sLayer2    : register(s2);
#endif
#if LAYERS == 3
sampler2D sBlend     : register(s3);
#endif
#if LAYERS >= 4
sampler2D sLayer3    : register(s3);
sampler2D sBlend     : register(s4);
#endif
#if SHADOW_MODE >= 1
sampler2D sShadow0   : register(s5);  // m_extDynShadow (PC/NPC shadow, or near cascade in mode 3)
#endif
#if SHADOW_MODE >= 2
sampler2D sShadow1   : register(s6);  // extShadowBand[0]
sampler2D sShadow2   : register(s7);  // extShadowBand[1]
sampler2D sShadow3   : register(s8);  // extShadowBand[2]
#endif

// one shadow tap at shadow-map UV uv for light-space depth z: 1 = lit, 0 = shadowed
float Tap(sampler2D s, float2 uv, float z)
{
#if PCF
    return tex2Dlod(s, float4(uv, z, 0.0)).x;
#else
    return step(z, tex2Dlod(s, float4(uv, 0.0, 0.0)).x);
#endif
}

// centre + offsets 0,2,4,6 ; returns the SUM (0..5)
float Sum5(sampler2D s, float2 c, float z)
{
    float2 uv = c * 0.5 + 0.5;
    float sum = Tap(s, uv, z);
    sum = sum + Tap(s, uv + cPcfOffset[0].xy, z);
    sum = sum + Tap(s, uv + cPcfOffset[2].xy, z);
    sum = sum + Tap(s, uv + cPcfOffset[4].xy, z);
    sum = sum + Tap(s, uv + cPcfOffset[6].xy, z);
    return sum;
}

// centre + all 8 offsets ; returns the SUM (0..9)
float Sum9(sampler2D s, float2 c, float z)
{
    float2 uv = c * 0.5 + 0.5;
    float sum = Tap(s, uv, z);
    sum = sum + Tap(s, uv + cPcfOffset[0].xy, z);
    sum = sum + Tap(s, uv + cPcfOffset[1].xy, z);
    sum = sum + Tap(s, uv + cPcfOffset[2].xy, z);
    sum = sum + Tap(s, uv + cPcfOffset[3].xy, z);
    sum = sum + Tap(s, uv + cPcfOffset[4].xy, z);
    sum = sum + Tap(s, uv + cPcfOffset[5].xy, z);
    sum = sum + Tap(s, uv + cPcfOffset[6].xy, z);
    sum = sum + Tap(s, uv + cPcfOffset[7].xy, z);
    return sum;
}

// edge fades: 1 inside, 0 at |coord| >= 0.99 ; dyn fades over 0.70..0.99, band2 over 0.90..0.99
float EdgeFade(float2 c)
{
    return saturate(max(abs(c.x), abs(c.y)) * -3.44827580 + 3.41379309);
}
float EdgeFade2(float2 c)
{
    return saturate(max(abs(c.x), abs(c.y)) * -11.1111107 + 11.0);
}

// One point light at camera-relative world position p, unit normal n: WoW Forever's lightbufferomni.bls maths
// (permutation 1 = legacy falloff, permutation 0 = windowed falloff with a colour gradient), times our cut window.
float3 HdPointLight(float3 p, float3 n, float4 l0, float4 l1, float4 l2, float4 l3)
{
    float3 l = l0.xyz - p;
    float d2 = dot(l, l);
    float inv = rsqrt(d2);
    float d = inv * d2;
    float nl = max(dot(l, n) * inv, 0.0);
    float3 c;
    if (l0.w > 0.5) {
        c = l1.xyz * (nl / ((inv * 0.7 + 0.03) * d2));
    } else {
        float a = 1.0 - saturate((d - l1.w) * l2.w);
        float t = saturate(d * l3.x + l3.y);
        t = t * t * (3.0 - t * 2.0);
        c = (l2.xyz + (l1.xyz - l2.xyz) * t) * (a * a * nl);
    }
    return c * saturate((l3.z - d) * l3.w);
}

// Forever: the light buffer is added in linear space to the light, then back (gamma path of terrain.bls)
float3 HdCombine(float3 light, float3 buffer)
{
    return pow(pow(max(light, 0.0), 2.2) + buffer, 1.0 / 2.2);
}

void main(
    float3 iDiffuse : COLOR0,
    float3 iSpecular : COLOR1,
    float4 iTex0 : TEXCOORD0,
#if SHADOW_MODE >= 1
#if LAYERS == 1
#if SAMPLE_BLEND
    float2 iTex1 : TEXCOORD1,
#endif
#else
    float4 iTex1 : TEXCOORD1,
#endif
#if LAYERS == 3
    float2 iTex2 : TEXCOORD2,
#endif
#if LAYERS == 4
    float4 iTex2 : TEXCOORD2,
#endif
#if SHADOW_MODE == 1
    float3 iShadow0 : TEXCOORD4,
#else
    float4 iShadow0 : TEXCOORD4,
    float4 iShadow1 : TEXCOORD5,
    float4 iShadow2 : TEXCOORD6,
#endif
#else
    float2 iTex1 : TEXCOORD1,
#if LAYERS >= 2
    float2 iTex2 : TEXCOORD2,
#endif
#if LAYERS >= 3
    float2 iTex3 : TEXCOORD3,
#endif
#if LAYERS >= 4
    float2 iTex4 : TEXCOORD4,
#endif
#endif
    float4 iHdPos : HD_POS,
    float4 iDirect : TEXCOORD7,
    out float4 oColor : COLOR0)
{
    // ---- texture coordinate sets (k = 0..LAYERS; set LAYERS is the blend/alpha texture)
#if SHADOW_MODE >= 1
#if SAMPLE_BLEND
    float2 uv1 = iTex1.xy;
#endif
#if LAYERS >= 2
    float2 uv2 = iTex1.wz;
#endif
#if LAYERS >= 3
    float2 uv3 = iTex2.xy;
#endif
#if LAYERS >= 4
    float2 uv4 = iTex2.wz;
#endif
#else
    float2 uv1 = iTex1;
#if LAYERS >= 2
    float2 uv2 = iTex2;
#endif
#if LAYERS >= 3
    float2 uv3 = iTex3;
#endif
#if LAYERS >= 4
    float2 uv4 = iTex4;
#endif
#endif

    // ---- layer textures
#if ENV_LAYER0
    float4 t0 = texCUBE(sLayer0, iTex0.xyz);
#else
    float4 t0 = tex2D(sLayer0, iTex0.xy);
#endif
#if LAYERS >= 2
    float4 t1 = tex2D(sLayer1, uv1);
#endif
#if LAYERS >= 3
    float4 t2 = tex2D(sLayer2, uv2);
#endif
#if LAYERS >= 4
    float4 t3 = tex2D(sLayer3, uv3);
#endif
#if SAMPLE_BLEND
#if LAYERS == 1
    float4 a = tex2D(sBlend, uv1);
#endif
#if LAYERS == 2
    float4 a = tex2D(sBlend, uv2);
#endif
#if LAYERS == 3
    float4 a = tex2D(sBlend, uv3);
#endif
#if LAYERS == 4
    float4 a = tex2D(sBlend, uv4);
#endif
#endif

    // ---- shadow term S (1 = lit)
#if SHADOW_MODE == 0
    float S = a.w;
#endif
#if SHADOW_MODE == 1
    float S = a.w;
    float fade = EdgeFade(iShadow0.xy);
    [branch] if (fade != 0.0) S = min(fade * (Sum5(sShadow0, iShadow0.xy, iShadow0.z) * 0.2 - 1.0) + 1.0, a.w);
#endif
#if SHADOW_MODE == 2
    float dyn = 1.0;
    float fade = EdgeFade(iShadow0.xy);
    [branch] if (fade != 0.0) dyn = fade * (Sum5(sShadow0, iShadow0.xy, iShadow0.z) * 0.2 - 1.0) + 1.0;
    float band;
    [branch] if (max(abs(iShadow1.x), abs(iShadow1.y)) < 1.0) {
        band = Sum5(sShadow1, iShadow1.xy, iShadow1.z) * 0.2;
    } else {
        [branch] if (max(abs(iShadow2.x), abs(iShadow2.y)) < 1.0) {
            band = Sum5(sShadow2, iShadow2.xy, iShadow2.z) * 0.2;
        } else {
            float3 c3 = float3(iShadow0.w, iShadow1.w, iShadow2.w);
            band = EdgeFade2(c3.xy) * (Sum5(sShadow3, c3.xy, c3.z) * 0.2 - 1.0) + 1.0;
        }
    }
    float S = min(band, dyn);
#endif
#if SHADOW_MODE == 3
    float S;
    [branch] if (EdgeFade(iShadow0.xy) != 0.0) {
        S = Sum9(sShadow0, iShadow0.xy, iShadow0.z) * 0.111111112;
    } else {
        [branch] if (max(abs(iShadow1.x), abs(iShadow1.y)) < 1.0) {
            S = Sum5(sShadow1, iShadow1.xy, iShadow1.z) * 0.2;
        } else {
            [branch] if (max(abs(iShadow2.x), abs(iShadow2.y)) < 1.0) {
                S = Sum5(sShadow2, iShadow2.xy, iShadow2.z) * 0.2;
            } else {
                float3 c3 = float3(iShadow0.w, iShadow1.w, iShadow2.w);
                S = EdgeFade2(c3.xy) * (Sum5(sShadow3, c3.xy, c3.z) * 0.2 - 1.0) + 1.0;
            }
        }
    }
#endif

    // ---- HD lights: Forever's light buffer for this pixel
    float3 buffer = float3(0.0, 0.0, 0.0);
    [branch] if (cHdPs.z > 0.5) {
        float3 nw = float3(iHdPos.w, iTex0.w, sqrt(saturate(1.0 - iHdPos.w * iHdPos.w - iTex0.w * iTex0.w)));
        nw = normalize(nw);
        buffer = buffer + HdPointLight(iHdPos.xyz, nw, cHdLight[0], cHdLight[1], cHdLight[2], cHdLight[3]);
        [branch] if (cHdPs.z > 1.5) {
            buffer = buffer + HdPointLight(iHdPos.xyz, nw, cHdLight[4], cHdLight[5], cHdLight[6], cHdLight[7]);
            [branch] if (cHdPs.z > 2.5) {
                buffer = buffer + HdPointLight(iHdPos.xyz, nw, cHdLight[8], cHdLight[9], cHdLight[10], cHdLight[11]);
                [branch] if (cHdPs.z > 3.5) {
                    buffer = buffer + HdPointLight(iHdPos.xyz, nw, cHdLight[12], cHdLight[13], cHdLight[14], cHdLight[15]);
                }
            }
        }
    }

    // ---- per-layer vertex lighting (only in the unlit-mask variants)
#if UNLIT_MASK
    float3 lit2 = (iDiffuse + iDirect.xyz * S) * 2.0;
    [branch] if (cHdPs.z > 0.5) lit2 = HdCombine(lit2, buffer);
    if (cLayerLit.x != 0.0) t0.xyz = t0.xyz * lit2;
#if LAYERS >= 2
    if (cLayerLit.y != 0.0) t1.xyz = t1.xyz * lit2;
#endif
#if LAYERS >= 3
    if (cLayerLit.z != 0.0) t2.xyz = t2.xyz * lit2;
#endif
#if LAYERS >= 4
    if (cLayerLit.w != 0.0) t3.xyz = t3.xyz * lit2;
#endif
#endif

    // ---- layer blend (rgb = albedo, a = specular mask)
#if BIG_ALPHA
    float4 b = t0 * (1.0 - saturate(dot(a.xyz, float3(1.0, 1.0, 1.0))));
#if LAYERS >= 2
    b = b + t1 * a.x;
#endif
#if LAYERS >= 3
    b = b + t2 * a.y;
#endif
#if LAYERS >= 4
    b = b + t3 * a.z;
#endif
#else
    float4 b = t0;
#if LAYERS >= 2
    b = lerp(b, t1, a.x);
#endif
#if LAYERS >= 3
    b = lerp(b, t2, a.y);
#endif
#if LAYERS >= 4
    b = lerp(b, t3, a.z);
#endif
#endif

    // ---- combine. f = what the shadow leaves of COLOR0: 3.3.5 keeps 70% in shadow, Forever keeps the ambient whole.
    float3 spec = b.w * iSpecular;
    float f = lerp(S * 0.3 + 0.7, 1.0, cHdPs.x);
#if UNLIT_MASK
    float3 col = b.xyz * f + S * spec;
#else
    float3 col = b.xyz * (iDiffuse * f + iDirect.xyz * S);
    col = col + col;
    [branch] if (cHdPs.z > 0.5) col = b.xyz * HdCombine((iDiffuse * f + iDirect.xyz * S) * 2.0, buffer);
    col = spec * S + col;
#endif
    float fog = iDirect.w;
    oColor = float4((col - cFogColor.xyz) * fog + cFogColor.xyz, 1.0);
    // HD: test view (hdTerrainLight 3): only the sun after the shadow, no texture, no ambient, no fog
    if (cHdPs.y > 0.5) oColor = float4(iDirect.xyz * S * 2.0, 1.0);
    // HD: lights test view (hdLights 3): only the point lights (gamma encoded), no texture, no fog
    if (cHdPs.w > 0.5) oColor = float4(pow(buffer, 1.0 / 2.2), 1.0);
}
)HLSL";

    // Families of compiled code: 0 = vertex (128), 1 = Terrain1 (32), 2 = Terrain3 (96), 3 = Terrain3_pcf (96)
    const int32_t kFamilyCount[4] = { 128, 32, 96, 96 };
    const int32_t kOursMark = 0x4844544C; // 'HDTL' in CGxShader::unused_0028: the shader holds our code

    enum { StateIdle, StateCompiling, StateReady, StateFailed };

    std::atomic<int32_t> s_state(StateIdle);
    std::vector<uint8_t> s_code[4][128];     // written by the compile thread before s_state = StateReady
    char s_threadInfo[260] = "";             // written by the compile thread before s_state changes to Ready/Failed
    int32_t s_shownState = -1;
    int32_t s_inUse = 0;                     // shaders holding our code right now (shown in hdTerrainInfo)
    char s_errorInfo[300] = "";              // Claude BLZ1: the last shader we could not give our code (Refuse)

    struct Retired { IUnknown* object; ULONGLONG time; };
    std::vector<Retired> s_retired;          // D3D shaders we replaced, released a little later (may still be bound)

    CVar* s_light = nullptr;
    CVar* s_ambient = nullptr;
    CVar* s_info = nullptr;
    CVar* s_sunFix = nullptr;     // HD RM9 (Claude): see hdTerrainSunFix
    CVar* s_sunFixEdge = nullptr;
    CVar* s_linear = nullptr;     // HD lot LIN1: hdTerrainLinear

    void RegisterCVars() {
        static bool registered = false;
        if (registered) return;
        registered = true;
        HD::ShaderCVars(); // HD: hdShaderDump
        s_light = CVar::Register("hdTerrainLight", "Azeroth Remastered: 1 = our ground lighting, 3 = test view (sun after shadow only). No other value (AR1)", 1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
        s_ambient = CVar::Register("hdLightAmbient", "HD: ambient strength on the ground in Forever lighting, 1 = Forever's (test only)", 1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
        s_info = CVar::Register("hdTerrainInfo", "HD: hdTerrainLight status (read only)", 0, "not started", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
        // HD RM9 (Claude, 2026-11-09): the sun on the ground at the foot of slopes (Forever lighting, Vulkan modules
        // only; the D3D9 HLSL above ignores c49.xy). The slope's per-vertex N.L used to spill a grey band onto the flat
        // ground next to it.
        s_sunFix = CVar::Register("hdTerrainSunFix", "HD: sun at the foot of slopes. 0 = as before (per vertex), 1 = triangle normal on flatter triangles, 2 = per pixel only, 3 = smooth (default): the vertices' N.L blended leaning to the lit ones, no spill and no facets", 1, "3", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
        // HD lot LIN1 (Claude, 2026-11-11): WoW For Ever's LINEAR lighting path for the ground (its terrain.bls,
        // cb5[172].y > 0): colours ^2.2, ambient * (0.456263 + 0.777023 * (0.5 N.L + 0.5)), ambient + sun summed in
        // linear light, ^(1/2.2) at the end. 0 = the gamma path used until now (ambient * (0.9 + 0.2 N.L), gamma sum).
        s_linear = CVar::Register("hdTerrainLinear", "HD: 1 = Forever's linear lighting on the ground (darker nights, like Forever), 0 = gamma path (before)", 1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
        s_sunFixEdge = CVar::Register("hdTerrainSunFixSharp", "HD: sharpness of hdTerrainSunFix (1: how fast a flatter triangle takes its own normal; 3: lean to the lit vertices = value / 5). 1 to 200, 40 = default", 1, "40", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }

    float Clamp(float v, float lo, float hi) {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    // One published DayNight composition, no second spatial/zone/weather walk.
    // Revision follows actual publication, including map changes and fixed time.
    uint64_t s_hemiRevision = ~uint64_t(0);
    bool s_hemiValid = false;
    float s_horizonRatio[3] = {1, 1, 1};
    float s_groundRatio[3] = {1, 1, 1};

    void RefreshHemisphere() {
        const uint64_t revision = HD::WorldLightRevision();
        if (s_hemiRevision == revision) return;
        s_hemiValid = HD::CurrentWorldHemisphere(s_horizonRatio, s_groundRatio);
        s_hemiRevision = revision;
    }

    // Claude BLZ1: the defines of one permutation.
    void Decode(int32_t family, int32_t p, HD::ShaderBuild::Job& job) {
        const char* names[6];
        int32_t v[6];
        int32_t n = 6;
        if (family == 0) {
            names[0] = "SHADOW";       v[0] = p & 1;
            names[1] = "ENV_LAYER0";   v[1] = (p >> 1) & 1;
            names[2] = "VERTEX_COLOR"; v[2] = (p >> 2) & 1;
            names[3] = "SPECULAR";     v[3] = (p >> 3) & 1;
            names[4] = "LAYERS";       v[4] = ((p >> 4) & 3) + 1;
            names[5] = "POINT_LIGHTS"; v[5] = (p >> 6) & 1;
        } else if (family == 1) {
            names[0] = "ENV_LAYER0";   v[0] = p & 1;
            names[1] = "LAYERS";       v[1] = ((p >> 1) & 3) + 1;
            names[2] = "BIG_ALPHA";    v[2] = (p >> 3) & 1;
            names[3] = "UNLIT_MASK";   v[3] = (p >> 4) & 1;
            names[4] = "SHADOW_MODE";  v[4] = 0;
            names[5] = "PCF";          v[5] = 0;
        } else {
            names[0] = "ENV_LAYER0";   v[0] = p & 1;
            names[1] = "LAYERS";       v[1] = ((p >> 1) & 3) + 1;
            names[2] = "SHADOW_MODE";  v[2] = (p % 24) / 8 + 1;
            names[3] = "BIG_ALPHA";    v[3] = (p % 48) / 24;
            names[4] = "UNLIT_MASK";   v[4] = p / 48;
            names[5] = "PCF";          v[5] = family == 3;
        }
        for (int32_t i = 0; i < n; i++) job.Define(names[i], v[i]);
    }

    // Compile thread: every permutation, all or nothing (Claude BLZ1: from HD\ShaderCache when it holds them, else on
    // every core; the world load waits for it, HD::TerrainShadersWait).
    void CompileAll() {
        static const char* kFamilyName[4] = { "Terrain (vertex)", "Terrain1", "Terrain3", "Terrain3_pcf" };
        std::vector<HD::ShaderBuild::Job> jobs;
        for (int32_t family = 0; family < 4; family++) {
            for (int32_t p = 0; p < kFamilyCount[family]; p++) {
                HD::ShaderBuild::Job job;
                Decode(family, p, job);
                job.source = family == 0 ? kVertexShader : kPixelShader;
                job.name = family == 0 ? "HdTerrainVS" : "HdTerrainPS";
                job.profile = family == 0 ? "vs_3_0" : "ps_3_0";
                job.out = &s_code[family][p];
                job.what = kFamilyName[family];
                job.index = p;
                jobs.push_back(job);
            }
        }
        if (!HD::ShaderBuild::Build("HdTerrain", jobs, s_threadInfo, sizeof(s_threadInfo))) {
            s_state.store(StateFailed);
            return;
        }
        for (int32_t family = 0; family < 4; family++)
            for (int32_t p = 0; p < kFamilyCount[family]; p++)
                HD::ShaderDump("HdTerrain", family != 0, family, p, &s_code[family][p][0], s_code[family][p].size()); // HD: hdShaderDump
        s_state.store(StateReady);
    }

    void ShowState(int32_t state) {
        s_shownState = state;
        if (!s_info) return;
        char text[300];
        if (s_errorInfo[0]) snprintf(text, sizeof(text), "%s", s_errorInfo); // Claude BLZ1: an error stays shown
        else if (state == StateCompiling) snprintf(text, sizeof(text), "compiling (the world load waits for it)");
        else if (state == StateIdle) snprintf(text, sizeof(text), "not started");
        else if (state == StateReady) snprintf(text, sizeof(text), "%s, %d in use", s_threadInfo, s_inUse);
        else snprintf(text, sizeof(text), "%s", s_threadInfo);
        s_info->Set(text, true, false, false, false);
    }

    void ReleaseRetired(bool all) {
        if (s_retired.empty()) return;
        ULONGLONG now = GetTickCount64();
        size_t kept = 0;
        for (size_t i = 0; i < s_retired.size(); i++) {
            if (all || now - s_retired[i].time > 2000) s_retired[i].object->Release();
            else s_retired[kept++] = s_retired[i];
        }
        s_retired.resize(kept);
    }

    // New code for this shader; its D3D object is made again from it the next time it is bound.
    void SetCode(CGxShader* shader, const uint8_t* data, uint32_t size) {
        if (shader->m_apiSpecific && HD::ShaderObjectOwnedByDevice()) {
            shader->m_apiSpecific = nullptr; // HD: Vulkan: the translator's record, the device's own
        }
        if (shader->m_apiSpecific) {
            // the device may still have it bound for this frame: release it a little later
            Retired retired = { static_cast<IUnknown*>(shader->m_apiSpecific), GetTickCount64() };
            s_retired.push_back(retired);
            shader->m_apiSpecific = nullptr;
        }
        shader->m_loaded = 0;
        shader->m_valid = 0;
        shader->m_code.SetCount(size);
        memcpy(shader->m_code.m_data, data, size);
    }
}

namespace {
    // Claude BLZ1: a terrain shader we could not give our code. It is an ERROR, shown in hdTerrainInfo and the log
    // (once per shader), never a quiet return to Blizzard's look: it has to be fixed, not lived with.
    void Refuse(CGxShader* shader, const char* why) {
        static std::map<CGxShader*, bool> s_refused;
        if (s_refused[shader]) return;
        s_refused[shader] = true;
        char text[300];
        snprintf(text, sizeof(text), "ERROR: %s not ours: %s", shader->m_key.m_str ? shader->m_key.m_str : "(no name)", why);
        snprintf(s_errorInfo, sizeof(s_errorInfo), "%s", text);
        ShowState(s_state.load());
        HD::ShaderBuild::Error(text);
    }
}

void HD::TerrainShadersWait() {
    HD::TerrainShadersStart();
    HD::ShaderBuild::Wait(s_state, StateCompiling);
}

void HD::TerrainShadersStart() {
    RegisterCVars();
    int32_t expected = StateIdle;
    if (!s_state.compare_exchange_strong(expected, StateCompiling)) return;
    std::thread(CompileAll).detach();
}

bool HD::IsTerrainShader(const CGxShader* shader) {
    return shader && shader->unused_0028 == kOursMark;
}

void HD::TerrainShader(CGxShader* shader, int32_t kind, int32_t permutation) {
    if (!shader) return;
    RegisterCVars();
    int32_t state = s_state.load();
    if (state != s_shownState) ShowState(state);

    // Claude BLZ1: once ours, always ours; there is no way back to Blizzard's code. The world load waited for the
    // compile (HD::TerrainShadersWait), so a terrain draw never finds it still compiling.
    if (shader->unused_0028 == kOursMark) return;
    if (state != StateReady) { Refuse(shader, state == StateFailed ? s_threadInfo : "drawn before the compile finished"); return; }

    ReleaseRetired(false);
    if (!HD::ShaderSwapDevice()) { Refuse(shader, "device without shader swap (gxApi must be vulkan)"); return; }

    int32_t family = kind == HD::TerrainVertex ? 0 : (kind == HD::TerrainPixel1 ? 1 : 2);
    if (family == 2 && shader->m_key.m_str && strstr(shader->m_key.m_str, "_pcf")) family = 3;
    if (permutation < 0 || permutation >= kFamilyCount[family]) { Refuse(shader, "unknown permutation"); return; }

    // Only over the shader model 3 code (a ps_2_x or OpenGL device keeps Blizzard's shaders)
    uint32_t version = family == 0 ? 0xFFFE0300u : 0xFFFF0300u;
    if (shader->m_code.Count() < 4 || *reinterpret_cast<const uint32_t*>(shader->m_code.m_data) != version) { Refuse(shader, "not shader model 3"); return; }
    const std::vector<uint8_t>& code = s_code[family][permutation];
    if (code.size() < 4) { Refuse(shader, "no code for this permutation"); return; }
    if (!HD::ShaderKnown(&code[0], code.size())) { Refuse(shader, "no translated Vulkan module (manifest)"); return; }

    SetCode(shader, &code[0], static_cast<uint32_t>(code.size()));
    shader->unused_0028 = kOursMark;
    s_inUse++;
    ShowState(state);
}

// Claude LT1: once per recorded frame, at the first ground draw: the game's own light (DayNight), the For Ever hemisphere
// ratios and the ground settings every chunk of this frame is drawn with.
static void TraceGroundFrame(const C3Vector* camera) {
    if (!HD::LightTrace::Active()) return;
    static uint32_t traced = 0;
    const uint32_t frame = HD::LightTrace::Frame();
    if (frame == traced) return;
    traced = frame;
    RefreshHemisphere();
    const DayNight::DNInfo& info = DayNight::g_dnInfo;
    HD::LightTrace::Set("dn.day", info.m_dayProgression);
    HD::LightTrace::Set("dn.storm", info.m_stormBlend);
    HD::LightTrace::Set("dn.weather", info.m_weatherIntensity);
    HD::LightTrace::Set("dn.flash", static_cast<float>(info.m_flashBlend));
    HD::LightTrace::Set("dn.interiorFog", info.m_interiorFogBlend);
    auto color = [](const char* key, const CImVector& c) {
        const float rgb[3] = {c.r / 255.0f, c.g / 255.0f, c.b / 255.0f};
        HD::LightTrace::SetRgb(key, rgb);
    };
    color("dn.light0.ambient", info.m_light0.m_ambient);
    color("dn.light0.diffuse", info.m_light0.m_diffuse);
    color("dn.light1.ambient", info.m_light1.m_ambient);
    color("dn.light1.diffuse", info.m_light1.m_diffuse);
    color("dn.fog", info.m_fog.m_color);
    HD::LightTrace::Set("dn.fog.start", info.m_fog.m_start);
    HD::LightTrace::Set("dn.fog.end", info.m_fog.m_end);
    const float dir[3] = {info.m_light0.m_dir.x, info.m_light0.m_dir.y, info.m_light0.m_dir.z};
    HD::LightTrace::SetRgb("dn.light0.dir", dir);
    HD::LightTrace::Set("dn.nearLights", static_cast<float>(info.m_nearLightCount));
    char k[48];
    for (uint32_t i = 0; i < info.m_nearLightCount && i < 5; i++) {
        snprintf(k, sizeof(k), "dn.near%u.id", i); HD::LightTrace::Set(k, static_cast<float>(info.m_nearLight[i] ? info.m_nearLight[i]->m_id : -1));
        snprintf(k, sizeof(k), "dn.near%u.blend", i); HD::LightTrace::Set(k, info.m_nearLightBlend[i]);
    }
    const float ref[3] = {info.m_lightRefPos.x, info.m_lightRefPos.y, info.m_lightRefPos.z};
    HD::LightTrace::SetRgb("dn.lightRef", ref);
    if (camera) { const float cam[3] = {camera->x, camera->y, camera->z}; HD::LightTrace::SetRgb("cam", cam); }
    HD::LightTrace::SetRgb("ground.horizonRatio", s_horizonRatio);
    HD::LightTrace::SetRgb("ground.groundRatio", s_groundRatio);
    HD::LightTrace::Set("ground.ambientStrength", HD::LightAmbientStrength());
    HD::LightTrace::Set("ground.mode", static_cast<float>(HD::LightModeOf(s_light)));
    HD::LightTrace::Set("ground.worldCompositionValid", s_hemiValid ? 1.0f : 0.0f);
    HD::LightTrace::Set("ground.linear", s_linear && s_linear->m_intValue != 0 ? 1.0f : 0.0f);
    HD::LightTrace::Set("ground.lightsMode", static_cast<float>(HD::LightsMode()));
}

void HD::TerrainVertexConstants(const CAaSphere* sphere, CM2Scene* scene, const C3Vector* camera, const C3Vector* ground, int32_t groundCount) {
#ifdef WOWDECOMP_VULKAN
    HD::Lamp::Native::SnapshotPixelDraw(0);
#endif
    RegisterCVars();
    if (!g_theGxDevicePtr) return;
    TraceGroundFrame(camera); // Claude LT1
    RefreshHemisphere(); // HD: shared with the buildings (HD::TerrainHemisphere)

    float constants[20];
    // HD RM9: c49.x = hdTerrainSunFix, c49.y = hdTerrainSunFixSharp; read only by the Vulkan terrain modules
    constants[0] = s_sunFix ? static_cast<float>(s_sunFix->m_intValue < 0 ? 0 : (s_sunFix->m_intValue > 3 ? 3 : s_sunFix->m_intValue)) : 0.0f;
    constants[1] = s_sunFixEdge ? Clamp(s_sunFixEdge->m_floatValue, 1.0f, 200.0f) : 40.0f;
    const int32_t mode = HD::LightModeOf(s_light);
    constants[2] = 1.0f;                                 // our lighting, always (AR1)
    constants[3] = mode == 3 ? 1.0f : 0.0f;              // test view
    constants[4] = HD::LightAmbientStrength();
    constants[5] = s_linear && s_linear->m_intValue != 0 ? 1.0f : 0.0f; // HD lot LIN1: c50.y, Vulkan modules only
    constants[6] = 0.0f;
    constants[7] = 0.0f;
    for (int32_t c = 0; c < 3; c++) {
        constants[8 + c] = s_horizonRatio[c];
        constants[12 + c] = s_groundRatio[c];
    }
    constants[11] = 0.0f;
    constants[15] = 0.0f;
    // HD: hdLights, per-pixel point lights only with Forever lighting (the pixel shader then does them, so the vertex
    // shader leaves its 3 per-vertex ones out of the ambient: c53.w = 1); c53.xyz = the origin of the light positions
    int32_t lights = mode == 1 ? HD::LightsMode() : 0;
    bool perPixel = (lights == 1 || lights == 3) && sphere && scene && camera;
    constants[16] = camera ? camera->x : 0.0f;
    constants[17] = camera ? camera->y : 0.0f;
    constants[18] = camera ? camera->z : 0.0f;
    constants[19] = perPixel ? 1.0f : 0.0f;
    g_theGxDevicePtr->ShaderConstantsSet(GxSh_Vertex, 49, constants, 5);

    // HD: pixel c16 = (Forever lighting, test view, point light count, lights test view), c17.. = the lights
    float pixel[4 + 16 * HD::kLightsMax];
    int32_t count = perPixel ? HD::LightsForGround(scene, *camera, *sphere, ground, groundCount, pixel + 4) : 0;
    if (!HD::VulkanDevice() && count > 4) count = 4; // Claude LV40: the D3D9 HLSL reads 4 lights; Vulkan's modules loop over 16
    pixel[0] = constants[2];
    pixel[1] = constants[3];
    pixel[2] = static_cast<float>(count);
    pixel[3] = perPixel && lights == 3 ? 1.0f : 0.0f;
    HD::PixelConstantsSet(16, pixel, 1 + 4 * count); // HD: also the vertex rows the Vulkan modules read
}

// Claude B3: the pixel rows TerrainVertexConstants gives a chunk (v67..: the header and the lamps), without the device.
int32_t HD::TerrainChunkPixelRows(const CAaSphere& sphere, CM2Scene* scene, const C3Vector& camera, CMapChunk* const chunks[2], float* pixel, uint32_t& lampSlots) {
    const int32_t mode = HD::LightModeOf(s_light);
    const int32_t lights = mode == 1 ? HD::LightsMode() : 0;
    const bool perPixel = (lights == 1 || lights == 3) && scene;
    int32_t count = 0;
    lampSlots = 0;
    if (perPixel && HD::LightsGroundPossible(scene, sphere)) {
        C3Vector ground[50];
        int32_t groundCount = 0;
        const bool needed = HD::LightsGroundNeeded(scene, sphere);
        for (int32_t m = 0; m < 2 && needed; m++) {
            CMapChunk* mapChunk = chunks[m];
            if (!mapChunk || !mapChunk->m_height) continue;
            for (int32_t r = 0; r <= 8; r += 2) {
                for (int32_t col = 0; col <= 8; col += 2) mapChunk->GetVertexPosition(r * 17 + col, &ground[groundCount++]);
            }
        }
        count = HD::LightsForGround(scene, camera, sphere, ground, groundCount, pixel + 4);
#ifdef WOWDECOMP_VULKAN
        lampSlots = HD::Lamp::Native::DrawSlots();
#endif
    }
    pixel[0] = 1.0f;
    pixel[1] = mode == 3 ? 1.0f : 0.0f;
    pixel[2] = static_cast<float>(count);
    pixel[3] = perPixel && lights == 3 ? 1.0f : 0.0f;
    return 1 + 4 * count;
}

// HD: the horizon / sky and ground / sky ratios the terrain uses now, for the buildings (HdMapObj.cpp)
void HD::TerrainHemisphere(float* horizon, float* ground) {
    RefreshHemisphere();
    for (int32_t c = 0; c < 3; c++) {
        horizon[c] = s_horizonRatio[c];
        ground[c] = s_groundRatio[c];
    }
}

// AR1: see HdTerrain.h. 3 = test view, every other value = our lighting.
int32_t HD::LightModeOf(const CVar* cvar) {
    return cvar && cvar->m_intValue == 3 ? 3 : 1;
}

// HD: hdLightAmbient (ambient strength in Forever lighting), for the terrain and the buildings
float HD::LightAmbientStrength() {
    RegisterCVars();
    return s_ambient ? Clamp(s_ambient->m_floatValue, 0.0f, 2.0f) : 1.0f;
}
