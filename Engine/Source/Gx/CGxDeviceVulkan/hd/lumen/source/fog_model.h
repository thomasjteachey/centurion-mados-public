// Lumenveil 0.1.1 native x64 adaptation. GPL-2.0; see NOTICES.md and upstream manifest.
#pragma once

#include "config.h"
#include "engine.h"
#include "fog_data.h"

namespace HD::Lumen::Source {

struct FogLayer
{
    float start;
    float density;
    float g;
    float isotropic;
    float emissive[3];
    float strength;
    float diffuse[3];
    float exponent;
    float upperHeight;
    float upperFalloff;
    float lowerHeight;
    float lowerFalloff;
    float shadowEmissive[3];
    float shadowDensity;
    float shadowed;
    float skyFalloff;
    float endDistance;
    float bankShare;
};

static_assert(sizeof(FogLayer) == 6 * sizeof(float[4]), "FogLayer uploads as a march layer's six float4 registers");

constexpr int kFogLayers = 4;
constexpr int kSceneLayers = 3;
constexpr int kDistanceFogLayer = kSceneLayers;
constexpr float kLateDrawYards = 25.0f;
constexpr float kLateDrawFullWeather = 0.1f;
static_assert(kDistanceFogLayer + 1 == kFogLayers, "the distance fog follows the scene layers");

enum BankGround
{
    kBankLand,
    kBankLake,
    kBankSea,
    kBankGrounds,
};

struct BankShape
{
    float threshold;
    float norm;
    float height;
    float density;
};

struct BankProfile
{
    float cover;
    float height;
    float density;
    float pool;
};

struct FogParams
{
    FogLayer layers[kFogLayers];
    BankShape banks[kBankGrounds];
    float bankStrength;
    float bankSharpness;
    float bankThresholdRise;
    float bankPoolGain;
    float bankLift;
    float bankShade;
    float bankShadeYards;
    float bankShadeNoiseScale;
    float bankValleysOnly;
    float bankDust;
    float lightColor[3];
    float rayColor[3];
    float airShaftScatter[3];
    float lightVisibility;
    float lightAboveHorizon;
    float shadowedLayerLightScale;
    float directLightMatch;
    float shaftStrength;
    float shaftFocus;
    float weather;
    float windSpeed;
    float drift;
    float mistBoost;
    float mistTop;
    float mistFalloff;
    float eveningHaze;
    float twilight;
    float lightGlow;
    float lampHaze;
    float lampLight;
    float lanternGlow;
    float nightDarkness;
    float windowLight;
    float lanternLight;
    float effectLight;
    float corpseLight;
    float farLightCore;
    float overcastSky[3];
    float overcastShare;
    float saturation;
    float skySaturation;
    float whiteBalance[3];
    float skyWhiteBalance[3];
    float lightBalance[3];
    float skyGlow[3];
    float skyHazeZenith;
    float skyHazeGlowGrade;
    float sunAndMoon;
    float hazeFromSky[3];
    float hazeFromSkyShare;
    float hazeSkyShown;
    float hazeSkyNightKept;
    float lateDrawsInFront;
    float lowSunLift[3];
    float cloudShadow;
    float cloudCover;
    float cloudTileYards;
    float cloudHeight;
    float cloudWind[2];
    float openLand;
    float maxDistance;
    float horizonStart;
    float farClip;
    float referenceZ;
    float farLimit;
    bool linear;
    bool authored;
};

struct WaterParams
{
    float reflect;
    float clarity;
    float waves;
    float windSpeed;
    float windDirection;
    float glitter;
    float glitterColor[3];
    float skyHorizon[3];
    float skyZenith[3];
};

struct ZoneClimateWeights
{
    float dry;
    float green;
};

constexpr double kZoneClimateFadeSeconds = 4.0;
constexpr float kZoneClimateSnap = 1.0e-4f;

ZoneClimateWeights ZoneClimateTarget(int zoneId, const Config& cfg);

class ZoneClimate
{
public:
    void Update(FrameInputs& in, const Config& cfg);
    void Reset() { m_seconds = -1.0; }
    int ZoneId() const { return m_zoneId; }
    ZoneClimateWeights Weights() const { return {m_dry, m_green}; }
    float DensityFactor() const { return m_density; }

private:
    int m_zoneId = -1;
    float m_dry = 0.0f;
    float m_green = 0.0f;
    float m_density = 1.0f;
    float m_densityFrom = 1.0f;
    float m_densityFade = 1.0f;
    double m_seconds = -1.0;
};

ZoneClimate& GlobalZoneClimate();
float ZoneDensityTarget(int zoneId, const Config& cfg);

constexpr float kFogCeilingFadeShare = 0.5f;
constexpr float kFogCeilingGateFrom = 1.5f;
constexpr float kFogCeilingGateFull = 3.0f;
constexpr double kFogCeilingGateSeconds = 0.5;

struct FogCeilingConstants
{
    float perYard;
    float strength;
    float groundAtCamera;
};

float FogCeilingGate(float ceiling, float cameraAboveGround);
float FogCeilingShare(float ceiling, float strength, float aboveGround);
float FogCeilingGateStep(float gate, float target, double seconds);
const Config& ZonedLook(const Config& look, float densityFactor, Config& storage);

void UnpackColor(uint32_t argb, float* rgb);
FogParams BuildFogParams(const FrameInputs& in, const Config& cfg, const AuthoredFog* authored);
float BankStrength(const Config& cfg, float dayFraction, float hourly);
BankProfile BankHourProfile(BankGround ground, float dayFraction, float dry);
constexpr float kBankPatchSpread = 0.27f;
constexpr float kBankWispSpread = 0.17f;
constexpr float kBankWispErosion = 0.35f;
float BankNoiseSpread();
float BankThreshold(float cover, float spread);
float BankNorm(float threshold, float spread, float sharpness);
bool WaterWanted(const Config& cfg);
WaterParams BuildWaterParams(const FrameInputs& in, const Config& cfg);
float WaterFresnel(float cosine);

bool MoonLightsTheFog(bool clientMoonHours, float sunElevation, float moonElevation);
float MorningMistWeight(float dayFraction);
float NearGroundFogDensity(const FogParams& p);
float MistGain(float nearGroundDensity, float referenceDensity);
float EveningHazeWeight(float dayFraction);
float TwilightWeight(float sunElevation, float moonElevation);
float LowSunWeight(float sunElevation);
float NightWeight(float sunElevation);
float LampNightWeight(float sunElevation);
float LampDayShare(const Config& cfg, float sunElevation);
// Claude 2026-11-05 lot J2: the lamps follow the clock, not the sun (the HD sun only sets at the 22:10 sun/moon
// handover): 1 until 6:00, off at 7:00, starting at 21:30, full at 22:00 (same hours as HD::ExtraLamps::NightAtDay).
float LampHourWeight(float dayFraction);
float LampDayShareAt(const Config& cfg, float dayFraction);
float LampFogDensityGain(float nearGroundDensity);
float LampNearCameraShare(float cameraYards);
// Claude 2026-11-13 lot LV10 (hdLvDensityAdapt): how foggy this place is at one hour of its day, clear weather, per unit
// of Lumenveil density: For Ever near-ground density (or the 3.3.5 haze + ground fog from the zone fog distance), with
// the fog banks of the hour, the evening haze and the morning mist (same rules as BuildFogParams). 0 = unknown.
float DayFogIndex(const Config& cfg, float authoredNear, float fogDistance, float dayFraction, float dry);
struct AdaptiveDensityInfo
{
    bool valid = false;
    float clearestHour = 0.0f, foggiestHour = 0.0f, ratio = 1.0f, now = 1.0f, multiplier = 1.0f;
};
// The Lumenveil density multiplier for now: userDensity at the clearest moment of this place's day, x1 at its foggiest,
// smooth in between (power law), and never a morning clearer than noon: when the day varies less than userDensity^(4/3),
// the foggiest moment keeps a little more than x1. authored/fogDistance: 48 samples (every 30 game minutes) + now.
float AdaptiveDensity(const Config& cfg, float userDensity, const float* authored, const float* fogDistance,
                      float nowFraction, float dry, AdaptiveDensityInfo* info);
void SceneLight(const FrameInputs& in, float* light);
void AlbedoPerSceneLight(const FrameInputs& in, float* albedoPerLight);
float SelfLitShare(const FrameInputs& in);
void WhiteBalanceGains(float temperature, float tint, float* gains);

struct SunFacing
{
    float toLightView[3];
    float atZero;
    float perFacing;
};

SunFacing DaylightFacing(const FrameInputs& in);
void SurfaceShadowShade(const FrameInputs& in, const Config& cfg, float* shade);
void ShadeAtStrength(const FrameInputs& in, float strength, float* shade);
void CloudShadowShade(const FrameInputs& in, float* shade);

void Mul4x4(const float* a, const float* b, float* out);
bool Invert4x4(const float* m, float* out);
void TransformDirection(const float* v, const float* m, float* out);

}
