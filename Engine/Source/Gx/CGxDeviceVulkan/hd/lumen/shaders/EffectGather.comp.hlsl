// Generated Vulkan compute adaptation of Lumenveil 0.1.1. Original equations retained.
[[vk::binding(0,0)]] cbuffer LvUniforms {float4 LvConstants[128];};
[[vk::binding(1,0)]] SamplerState LvPoint;
[[vk::binding(2,0)]] SamplerState LvLinear;
[[vk::binding(3,0)]] SamplerState LvWrap;
[[vk::binding(20,0)]] RWTexture2D<float4> LvOutput;
[[vk::binding(21,0)]] RWTexture2D<float4> LvOutput1;
#define cWorldViewportPx LvConstants[0]
#define cPixelGrid LvConstants[1]
#define cViewToNdc LvConstants[2]
#define cDepthToViewZ LvConstants[3]
#define cViewToWorld float4x4(LvConstants[4],LvConstants[5],LvConstants[6],LvConstants[7])
#define cLowResTarget LvConstants[8]

static const float kSkyMinDepth = 0.99903;

float2 ViewportOrigin()
{
    return cWorldViewportPx.xy;
}

float2 ViewportSize()
{
    return cWorldViewportPx.zw;
}

float2 ViewportLastPixelCentre()
{
    return ViewportOrigin() + ViewportSize() - 0.5;
}

bool OutsideViewport(float2 pixel)
{
    return any(pixel < ViewportOrigin()) || any(pixel > ViewportOrigin() + ViewportSize());
}

float FullPixelsPerLowResTexel()
{
    return cPixelGrid.x;
}

float FrameIndex()
{
    return cPixelGrid.y;
}

float2 DepthTexelSize()
{
    return cPixelGrid.zw;
}

float2 ViewToNdcScale()
{
    return cViewToNdc.xy;
}

float2 ViewToNdcOffset()
{
    return cViewToNdc.zw;
}

float DepthAtInfiniteViewZ()
{
    return cDepthToViewZ.x;
}

float DepthPerInverseViewZ()
{
    return cDepthToViewZ.y;
}

float MaxFogDistance()
{
    return cDepthToViewZ.z;
}

float DeepestWorldDepth()
{
    return cDepthToViewZ.w;
}

float3 CameraPositionWorld()
{
    return cViewToWorld[3].xyz;
}

float3 ViewToWorldDirection(float3 viewDirection)
{
    return mul(viewDirection, (float3x3)cViewToWorld);
}

float2 LowResSize()
{
    return cLowResTarget.xy;
}

float2 LowResTexelSize()
{
    return cLowResTarget.zw;
}

float SampleDepth(Texture2D<float4> depthSampler, float2 pixel)
{
    return depthSampler.SampleLevel(LvPoint,(float4(pixel * DepthTexelSize(), 0, 0)).xy,(float4(pixel * DepthTexelSize(), 0, 0)).w).r;
}

bool BeyondFarClip(float depth)
{
    return depth > DeepestWorldDepth();
}

bool IsSky(float depth)
{
    return depth >= max(DeepestWorldDepth(), kSkyMinDepth);
}

float LinearDepth(float depth)
{
    return BeyondFarClip(depth) ? MaxFogDistance()
                                : min(DepthPerInverseViewZ() / (depth - DepthAtInfiniteViewZ()), MaxFogDistance());
}

static const float kFirstEdgeOccluderViewZ = 8;
static const float kEdgeOccluderViewZRatio = 2.5;

float4 EdgeOccluderViewZs()
{
    return kFirstEdgeOccluderViewZ * float4(1, kEdgeOccluderViewZRatio, kEdgeOccluderViewZRatio * kEdgeOccluderViewZRatio,
                                            kEdgeOccluderViewZRatio * kEdgeOccluderViewZRatio * kEdgeOccluderViewZRatio);
}

float EdgeOccluderLevel(float viewZ)
{
    return log2(viewZ / kFirstEdgeOccluderViewZ) / log2(kEdgeOccluderViewZRatio);
}

float2 LowResTexelToFullPixel(float2 lowResTexel)
{
    float2 pixel = ViewportOrigin() + lowResTexel * FullPixelsPerLowResTexel() +
                   floor(FullPixelsPerLowResTexel() * 0.5) + 0.5;
    return min(pixel, ViewportLastPixelCentre());
}

float2 FullPixelToLowResTexel(float2 pixel)
{
    return (pixel - ViewportOrigin() - floor(FullPixelsPerLowResTexel() * 0.5) - 0.5) / FullPixelsPerLowResTexel();
}

float2 LowResTexelToUv(float2 lowResTexel)
{
    return (lowResTexel + 0.5) * LowResTexelSize();
}

float2 PixelToNdc(float2 pixel)
{
    return float2((pixel.x - ViewportOrigin().x) / ViewportSize().x * 2 - 1,
                  1 - (pixel.y - ViewportOrigin().y) / ViewportSize().y * 2);
}

float2 NdcToPixel(float2 ndc)
{
    return ViewportOrigin() + float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5) * ViewportSize();
}

float3 ViewRayAtUnitDepth(float2 pixel)
{
    float2 ndc = PixelToNdc(pixel);
    return float3((ndc.x - ViewToNdcOffset().x) / ViewToNdcScale().x,
                  (ndc.y - ViewToNdcOffset().y) / ViewToNdcScale().y, 1);
}

bool InsideBody(float3 position, float4 bodyBase, float4 bodyUp)
{
    float3 fromBase = position - bodyBase.xyz;
    float along = dot(fromBase, bodyUp.xyz);
    float3 across = fromBase - bodyUp.xyz * along;
    return along > 0 && along < bodyUp.w && dot(across, across) < bodyBase.w * bodyBase.w;
}

float2 ViewToPixel(float3 viewPosition)
{
    float2 ndc = float2(viewPosition.x / viewPosition.z * ViewToNdcScale().x + ViewToNdcOffset().x,
                        viewPosition.y / viewPosition.z * ViewToNdcScale().y + ViewToNdcOffset().y);
    return NdcToPixel(ndc);
}

static const float kSkyRatioFloor = 1e-3;
static const float kSkyRatioFloorShare = 0.05;
static const float kSkyRatioMax = 64;

float3 SkyRatioBase(float3 target)
{
    return max(target, max(kSkyRatioFloor, kSkyRatioFloorShare * max(target.r, max(target.g, target.b))));
}

float InterleavedGradientNoise(float2 pixel)
{
    return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}


#define cEffectGather LvConstants[9]
#define cEffectScene LvConstants[10]

[[vk::binding(4,0)]] Texture2D<float4> sSceneNow;
[[vk::binding(5,0)]] Texture2D<float4> sSceneBefore;
[[vk::binding(6,0)]] Texture2D<float4> sDepthBefore;
[[vk::binding(7,0)]] Texture2D<float4> sDepthNow;

static const int kCellPixels = 8;
static const float3 kLuminanceWeights = float3(0.2126, 0.7152, 0.0722);

struct EffectSums
{
    float4 light : COLOR0;
    float4 place : COLOR1;
};

float Threshold()
{
    return cEffectGather.x;
}

float NearestYards()
{
    return cEffectGather.y;
}

float FarthestYards()
{
    return cEffectGather.z;
}

float DepthChange()
{
    return cEffectGather.w;
}

float2 SceneTexelSize()
{
    return cEffectScene.xy;
}

float SumScale()
{
    return cEffectScene.z;
}

EffectSums LvPixel(float2 texel)
{
    float4 light = 0;
    float4 place = 0;
    float2 corner = texel * kCellPixels;
    [loop] for (int y = 0; y < kCellPixels; y++)
    {
        [loop] for (int x = 0; x < kCellPixels; x++)
        {
            float2 local = corner + float2(x, y) + 0.5;
            float2 uv = local * SceneTexelSize();
            float3 now = sSceneNow.SampleLevel(LvPoint,(float4(uv, 0, 0)).xy,(float4(uv, 0, 0)).w).rgb;
            float3 before = sSceneBefore.SampleLevel(LvPoint,(float4(uv, 0, 0)).xy,(float4(uv, 0, 0)).w).rgb;
            if(LvConstants[11].x>0.5){now=now.bgr;before=before.bgr;}
            float3 added = max(now - before, 0);
            float gained = dot(added, kLuminanceWeights);
            float energy = all(uv < 1) ? max(gained - Threshold(), 0) : 0;
            [branch] if (energy > 0)
            {
                float2 pixel = ViewportOrigin() + local;
                float depthBefore = SampleDepth(sDepthBefore, pixel);
                float depthNow = SampleDepth(sDepthNow, pixel);
                float viewZ = LinearDepth(depthBefore);
                bool counted = abs(depthNow - depthBefore) <= DepthChange() && !BeyondFarClip(depthBefore) &&
                               viewZ <= FarthestYards();
                [branch] if (counted)
                {
                    float inverseDepth = 1 / max(viewZ, NearestYards());
                    light += float4(added * (energy / gained), energy * inverseDepth);
                    place += float4(energy * uv, 1, 0);
                    place.w = max(place.w, inverseDepth);
                }
            }
        }
    }
    EffectSums sums;
    sums.light = light * SumScale();
    sums.place = float4(place.xyz * SumScale(), place.w);
    return sums;
}

#ifdef HD_GATHER_OPT
// GATHER1 : un groupe par case 8x8, un fil par pixel ; le fil 0 additionne dans le meme ordre y,x.
groupshared float4 gLight[64];
groupshared float4 gPlace[64];
groupshared uint gCounted[2];
[numthreads(8,8,1)] void CSMain(uint3 cell : SV_GroupID, uint3 lid : SV_GroupThreadID, uint index : SV_GroupIndex) {
uint w,h;LvOutput.GetDimensions(w,h);
if (index < 2) gCounted[index] = 0;
GroupMemoryBarrierWithGroupSync();
float2 local = float2(cell.xy) * kCellPixels + float2(lid.xy) + 0.5;
float2 uv = local * SceneTexelSize();
float3 now = sSceneNow.SampleLevel(LvPoint,uv,0).rgb;
float3 before = sSceneBefore.SampleLevel(LvPoint,uv,0).rgb;
if(LvConstants[11].x>0.5){now=now.bgr;before=before.bgr;}
float3 added = max(now - before, 0);
float gained = dot(added, kLuminanceWeights);
float energy = all(uv < 1) ? max(gained - Threshold(), 0) : 0;
[branch] if (energy > 0)
{
    float2 pixel = ViewportOrigin() + local;
    float depthBefore = SampleDepth(sDepthBefore, pixel);
    float depthNow = SampleDepth(sDepthNow, pixel);
    float viewZ = LinearDepth(depthBefore);
    bool counted = abs(depthNow - depthBefore) <= DepthChange() && !BeyondFarClip(depthBefore) &&
                   viewZ <= FarthestYards();
    [branch] if (counted)
    {
        float inverseDepth = 1 / max(viewZ, NearestYards());
        // les facteurs, pas les produits : le fil 0 refait chaque multiplication-addition (mad) comme la boucle d'origine
        gLight[index] = float4(added, energy / gained);
        gPlace[index] = float4(uv, energy, inverseDepth);
        InterlockedOr(gCounted[index >> 5], 1u << (index & 31));
    }
}
GroupMemoryBarrierWithGroupSync();
if (index != 0 || cell.x >= w || cell.y >= h) return;
float4 light = 0;
float4 place = 0;
// seuls les pixels comptes, dans l'ordre croissant (y puis x), comme la boucle d'origine
[loop] for (uint half = 0; half < 2; half++)
{
    uint bits = gCounted[half];
    [loop] while (bits != 0)
    {
        uint i = half * 32 + firstbitlow(bits);
        bits &= bits - 1;
        float4 a = gLight[i];
        float4 p = gPlace[i];
        light.xyz = mad(a.xyz, a.w, light.xyz);
        light.w = mad(p.z, p.w, light.w);
        place.xy = mad(p.z, p.xy, place.xy);
        place.z += 1;
        place.w = max(place.w, p.w);
    }
}
LvOutput[cell.xy] = light * SumScale();
LvOutput1[cell.xy] = float4(place.xyz * SumScale(), place.w);
}
#else
[numthreads(8,8,1)] void CSMain(uint3 id : SV_DispatchThreadID) {
uint w,h;LvOutput.GetDimensions(w,h);if(id.x>=w||id.y>=h)return;
EffectSums sums=LvPixel(float2(id.xy));LvOutput[id.xy]=sums.light;LvOutput1[id.xy]=sums.place;
}
#endif
