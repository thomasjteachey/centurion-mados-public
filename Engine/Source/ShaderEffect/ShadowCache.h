#ifndef ENGINE_SOURCE_SHADEREFFECT_SHADOWCACHE_H
#define ENGINE_SOURCE_SHADEREFFECT_SHADOWCACHE_H

#include <cstddef>
#include <cstdint>
#include "Engine/Source/ShaderEffect/Types.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/Tempest/C4Vector.h"
#include "Engine/Source/Tempest/CAaBox.h"
#include "Engine/Source/Tempest/CFrustum.h"

class CGxTex;
class CTexture;
struct CShadowCacheQueryData;

typedef void (*ShadowMatrixCallback)(C3Vector& center, float radius, C44Matrix& matrix, C3Vector& direction, int32_t band, const C3Vector& sun);
typedef void (*ShadowFrustumCallback)(CFrustum& frustum, C44Matrix& matrix, const C3Vector& direction, CShadowCacheQueryData& data, int32_t band, const C3Vector& sun);
typedef int32_t (*ShadowQueryCallback)(CShadowCacheQueryData& data, uint32_t frame);
typedef int32_t (*ShadowRenderCallback)(CShadowCacheQueryData& data, int32_t band, CGxTex* target, CGxTex* colorTarget, C3Vector& direction, const C3Vector& sun);
typedef bool (*ShadowStaticKeyCallback)(int32_t band, uint64_t& key);
// GPT CACHE1b: 0 = layer reused, 1 = rebuilt because the sun moved, 2 = band centre or direction, 3 = list or content, 4 = settings or recreated targets.
typedef void (*ShadowStaticStatsCallback)(int32_t cause);

struct CShadowBand {
    /* 0000 */ CTexture* m_textures[2];
    /* 0008 */ float m_radius;
    /* 000C */ float m_updateDistance;
    /* 0010 */ C3Vector m_lastPos;
    /* 001C */ C3Vector m_pos;
    /* 0028 */ C3Vector m_dir;
    /* 0034 */ uint32_t m_updateCount;
    /* 0038 */ uint32_t m_current;

    CShadowBand();
};

struct CShadowCacheQueryData {
    /* 0000 */ int32_t m_queryFlags[3];
    /* 000C */ int32_t m_active[3];
    /* 0018 */ int32_t m_useCullFrustum[3];
    /* 0024 */ CAaBox m_extents[3];
    /* 006C */ CFrustum m_frustums[3];
    /* 0348 */ CFrustum m_cullFrustums[3];
    /* 0624 */ CFrustum m_bandFrustums[3];
    /* 0900 */ float m_cullRects[3][4];
    /* 0930 */ C3Vector m_pos[3];
    /* 0954 */ uint8_t m_textureIndex[3];
    /* 0958 */ float m_radius[3];
    /* 0964 */ float m_bounds[3][4];
    /* 0994 */ float m_texBounds[3][4];
    /* 09C4 */ C44Matrix m_matrices[3];
    /* 0A84 */ int32_t m_lastBand;
    /* 0A88 */ int32_t m_useFrustum;

    CShadowCacheQueryData();
};

class CShadowCache {
    public:
    static const float s_bandRadius[3];
    static const float s_bandUpdateDistance[3];
    static C4Vector s_cutoffPlane;
    static C4Vector s_cutoffPlaneDefault;
    static float s_debugAspect;
    static int32_t s_debugLevel;
    static CShadowBand s_extDynShadow;
    static float s_extDynShadowCullRect[4];
    static CShadowBand s_extShadowBands[3];
    static uint8_t s_frameCounter;
    static ShadowFrustumCallback s_frustumCallback;
    static CTexture* s_intDynShadow;
    static ShadowMatrixCallback s_matrixCallback;
    static int32_t s_needsRebuild;
    static C4Vector s_pcfOffsets[8];
    static ShadowQueryCallback s_queryCallback;
    static int32_t s_recreateTextures;
    static ShadowRenderCallback s_renderCallback;
    static EShadowMode s_shadowMode;
    static C4Vector s_shadowMatrices[12];
    static float s_shadowScale;
    static uint32_t s_shadowSize;
    static const char* s_shadowModeDescs[NUM_SHADOW_MODES + 1];
    static const uint32_t s_shadowValues[NUM_SHADOW_MODES + 1];
    static C3Vector s_sunDir;
    static C4Vector s_sunDirViewSpace;
    static float s_textureSize[2];
    static int32_t s_failBox[4]; // Claude CACHE1d: texel box (x0, x1, y0, y1) of the last failed proof, for its diagnostic

    // HD: cached maps own their render direction; no CShadowBand layout/offset changes.
    static void ConfigureSunCache(bool enabled, float refreshDegrees);
    static C3Vector BandSunDirection(int32_t band);
    // HD: hdShadowTexelSnap, band centres aligned to the shadow map's texel grid in light space.
    static void ConfigureTexelSnap(bool enabled);
    static void ConfigureFarEvery(int32_t every); // Claude 2026-11-04 lot S3: hdShadowFarEvery
    static void ConfigureFarCheck(int32_t mode);
    static bool IsSplitCheckFrame();
    static bool IsDrawingSplitReference();
    // Claude voie B: the query running is the sun bands' (GatherBands, no static layers), and RenderBands is drawing them.
    static bool HdSunQuery();
    static bool HdSunRender();
    // 0: both lists; 1: static layer; 2: dynamic overlay.
    static int32_t ShadowLayerPass();
    static void ConfigureStaticLayers(bool enabled, float degrees, bool check, int32_t mapId,
        ShadowStaticKeyCallback key, ShadowStaticStatsCallback stats, int32_t show = 0, bool keepOnFailure = false); // show: 0 normal, 1 only the static layer, 2 only the dynamic casters (diagnostic)
    static bool IsCollectingStaticLayers();
    static bool IsDrawingStaticLayers();
    // HD diagnostic: where band's centre falls inside a texel (0 = on the grid), u/v in texels.
    static void BandTexelPhase(int32_t band, float* u, float* v);
    static void ClearBandTextures();
    static void Destroy();
    static void GatherBands(CShadowCacheQueryData& data, const C3Vector& pos, CFrustum& frustum, int32_t useCullFrustum);
    static uint32_t GetMaxShadowMode();
    static EShadowMode GetShadowMode();
    static const char* GetShadowModeDesc(uint32_t mode);
    static uint32_t GetShadowValue();
    static void Init();
    static int32_t Initialize();
    static void InitPcfOffsets();
    static void __fastcall NotifyTexturesRecreate();
    static void PostUpdate();
    static void PreUpdate(const C3Vector& sunDir);
    static void RenderBands(CShadowCacheQueryData& data);
    static void SetDebugParams(float aspect, int32_t level);
    static void SetFrustumCallback(ShadowFrustumCallback callback);
    static void SetMatrixCallback(ShadowMatrixCallback callback);
    static void SetQueryCallback(ShadowQueryCallback callback);
    static void SetRenderCallback(ShadowRenderCallback callback);
    static void SetShadowMapDetailDoodad();
    static void SetShadowMapGenericGlobal();
    static void SetShadowMapGenericInterior(int32_t interior);
    static void SetShadowMapTerrain();
    static int32_t SetShadowMode(EShadowMode mode);
    static void SetShadowScale(float scale);
    static int32_t Update(const C3Vector& pos, int32_t useCullFrustum);
    static int32_t ValidateShadowMode(EShadowMode mode);
};

// HD diagnostic (temporary): CShadowQuery::Update frames since the last hdSunDiag line
namespace HDShadowDiag { inline int cullOff = 0, cullOn = 0, inWmo = 0; inline int calls = 0; inline int groups[8]{}, m2[8]{}; inline int tq[3][6]{}; inline float glareMin = 1e30f, glareMax = 0.0f, glareUsed = 0.0f;
    // Claude 2026-11-04 lot S1: timing hooks set by CShadowQuery::Update (hdCataRenderPerf). Null = nothing timed.
    // Phase 0 dynamic part, 1 band gather + query, 2..4 render of band 0..2. Timing only: no effect on the image.
    inline uint64_t (*perfBegin)() = nullptr; inline void (*perfEnd)(int phase, uint64_t start) = nullptr;
    inline uint64_t PerfBegin() { return perfBegin ? perfBegin() : 0; }
    inline void PerfEnd(int phase, uint64_t start) { if (start && perfEnd) perfEnd(phase, start); }
    // Claude GPU0 (mesure) : la bande 0..2 commence ; -1 = les bandes finies (hdGpuZones). Null = rien.
    inline void (*zone)(int band) = nullptr;
    inline void Zone(int band) { if (zone) zone(band); }
}

#endif
