// Lumenveil 0.1.1 native x64 adaptation. GPL-2.0; see NOTICES.md and upstream manifest.
#pragma once

#include "relief_classes.h"

#include <cstdint>
#include <string>
#include <vector>

namespace HD::Lumen::Source {

constexpr float kEngineFarClipMin = 183.333f;
constexpr float kEngineFarClipMax = 1583.33f;
constexpr float kFarClipMaxKeepsClientCap = 0.0f;
constexpr int kMaxLampCount = 256; // Claude LV41: was 128 (hdLvLampCount up to 256)
constexpr float kMinShaftGlare = 0.02f;
constexpr float kMaxShaftGlare = 4.0f;
constexpr float kMaxLightSaturation = 1.5f;
constexpr float kMaxSaturation = 2.0f;
constexpr float kMaxLightBalance = 2.0f;
constexpr float kMinLandBrightness = 0.25f;
constexpr float kMaxLandBrightness = 2.0f;
constexpr float kMaxSkyHazeGlow = 4.0f;
constexpr float kMinSkyHazeZenith = 0.02f;
constexpr float kMinHazeSkyLevel = 0.25f;
constexpr float kMaxHazeSkyLevel = 1.5f;
constexpr float kMaxWhiteBalance = 1.0f;
constexpr float kMinSkyBrightness = 0.25f;
constexpr float kMaxSkyBrightness = 8.0f;

constexpr unsigned kVirtualKeyF3 = 0x72;
constexpr unsigned kVirtualKeyF4 = 0x73;
constexpr unsigned kVirtualKeyF5 = 0x74;
constexpr unsigned kVirtualKeyF6 = 0x75;
constexpr unsigned kVirtualKeyF7 = 0x76;
constexpr unsigned kVirtualKeyF10 = 0x79;
constexpr unsigned kVirtualKeyF12 = 0x7B;

constexpr int kLanternOff = 0;
constexpr int kLanternAuto = 1;
constexpr int kLanternOn = 2;

constexpr int kBanksOff = 0;
constexpr int kBanksEverywhere = 1;
constexpr int kBanksValleysAtDawnAndDusk = 2;
constexpr float kMinBankHeight = 5.0f;
constexpr float kMaxBankHeight = 300.0f;

struct Hotkey
{
    unsigned virtualKey;
    bool ctrl;
    bool shift;
    bool alt;
};

constexpr Hotkey kDefaultOverlayHotkey = {kVirtualKeyF7, true, false, false};
constexpr Hotkey kDefaultDrawLogHotkey = {kVirtualKeyF10, true, true, false};
constexpr Hotkey kDefaultLanternHotkey = {kVirtualKeyF6, true, false, false};
constexpr Hotkey kDefaultSpotHotkey = {kVirtualKeyF5, true, false, false};
constexpr Hotkey kDefaultReliefHotkey = {kVirtualKeyF4, true, false, false};
constexpr Hotkey kDefaultRegionHotkey = {kVirtualKeyF3, true, false, false};
constexpr Hotkey kDefaultToggleHotkey = {kVirtualKeyF12, true, false, false};

bool ParseHotkey(const char* text, Hotkey& out);
std::string HotkeyName(const Hotkey& key);

constexpr int kMaxConstantRanges = 16;
constexpr unsigned kVertexShaderConstantRegisters = 256;
constexpr unsigned kPixelShaderConstantRegisters = 224;

struct ConstantRanges
{
    int count;
    unsigned short first[kMaxConstantRanges];
    unsigned short last[kMaxConstantRanges];
};

constexpr ConstantRanges kDefaultDrawLogVertexConstants = {5, {0, 14, 31, 37, 224}, {7, 16, 33, 48, 235}};
constexpr ConstantRanges kDefaultDrawLogPixelConstants = {1, {0}, {12}};

bool ParseConstantRanges(const char* text, unsigned registers, ConstantRanges& out);
std::string ConstantRangesText(const ConstantRanges& ranges);
bool ConstantRangesInclude(const ConstantRanges& ranges, unsigned reg);

constexpr int kMaxZoneListZones = 64; // Claude 2026-11-13 lot LV5-SH1 (was 48): + Turtle green zones
constexpr int kMaxZoneId = 65535;

struct ZoneList
{
    int count;
    unsigned short ids[kMaxZoneListZones];
};

// Claude LV1 2026-11-13: brouillard = CoAVolFog.ini livre avec Lumenveil 0.1.1 (package), valeurs recopiees telles quelles.
// Avant LV1 : Dry {12, {14, 17, 1637, 405, 400, 440, 1377, 3, 51, 46, 4, 40}} ; Green {9, {215, 1638, 12, 44, 38, 45, 267, 47, 11}}
constexpr ZoneList kDefaultDryZones = {15, {14, 17, 1637, 405, 400, 440, 1377, 3, 51, 46, 4, 40, 3483, 3522, 3520}};
// Claude 2026-11-13 lot LV5-SH1: + zones Turtle vertes 5179 Gilneas, 5581 Northwind, 5561 Balor, 5602 Grim Reaches, 5121 Tel'Abim,
// 5642 Moonwhisper Coast, 408 Gillijim's Isle, 409 Lapidis Isle, et 616 Hyjal (43 -> 52)
constexpr ZoneList kDefaultGreenZones = {52, {215, 1638, 12, 44, 38, 45, 267, 47, 11, 1, 15, 148, 490, 493, 85, 130, 28, 139, 36, 1519, 1657, 3430, 3433, 3487, 4080, 3524, 3525, 3521, 3519, 3518, 3703, 3537, 495, 65, 394, 66, 3711, 2817, 4395, 67, 210, 4197, 4742, 5179, 5581, 5561, 5602, 5121, 5642, 408, 409, 616}};

bool ParseZoneList(const char* text, ZoneList& out);
std::string ZoneListText(const ZoneList& zones);
bool ZoneListIncludes(const ZoneList& zones, int zoneId);
bool ZoneListAdd(ZoneList& zones, int zoneId);
void ZoneListRemove(ZoneList& zones, int zoneId);
bool SameZoneList(const ZoneList& a, const ZoneList& b);

constexpr int kMaxZoneFactors = 128;
constexpr float kMinZoneFactor = 0.0f;
constexpr float kMaxZoneFactor = 4.0f;

struct ZoneFactors
{
    int count;
    unsigned short ids[kMaxZoneFactors];
    float factors[kMaxZoneFactors];
    float otherZones = 1.0f;
};

// Claude LV1 2026-11-13: ZoneDensity du CoAVolFog.ini livre avec Lumenveil 0.1.1, meme ordre (76 zones, autres zones x1). Avant LV1 : aucune.
// Claude 2026-11-13 lot LV5-SH1: + 14 zones apres les 76 d'origine : Turtle 5179 Gilneas, 5581 Northwind, 5561 Balor,
// 5602 Grim Reaches, 5121 Tel'Abim, 5642 Moonwhisper Coast, 408 Gillijim's Isle, 409 Lapidis Isle (x0.2), 616 Hyjal (x0.21),
// mers 5027 North Sea, 214 The Great Sea, 308 The Forbidding Sea, 332 The Great Sea (Kalimdor), 457 The Veiled Sea (x0.2).
// Claude 2026-11-13 lot LV7: autres zones exterieures non listees : x0.2 (avant x1 comme Lumenveil 0.1.1, soit 5 fois plus de brume).
// Concerne les 29 zones de l'AreaTable du client (parent 0, cartes 0/1/530/571) absentes de la liste : Thandol Span, Dun Algaz,
// Thoradin's Wall, Lordamere Lake, Southfury River, Blackrock Mountain, Caverns of Time, Gates of AQ, Auchindoun, Twisting Nether,
// Vordrassil's Tears, mers d'Outreterre et de Norfendre... ; instances non listees : Config::instanceZoneDensity (inchange).
constexpr ZoneFactors kDefaultZoneDensity = {90,
    {1, 38, 11, 45, 267, 1537, 2257, 1519, 331, 406, 1337, 3, 36, 4, 46, 41, 10, 139, 12, 3430, 3433, 4080, 44, 51, 3487, 130, 33, 8, 47, 85, 1497, 28, 40, 16, 3524, 3525, 148, 1657, 405, 14, 15, 361, 357, 493, 215, 1637, 1377, 440, 141, 17, 3557, 400, 1638, 490, 618, 3522, 3483, 3518, 3523, 3520, 3703, 3519, 3521, 3537, 2817, 4395, 65, 394, 495, 4742, 210, 3711, 67, 4197, 66, 4298,
     5179, 5581, 5561, 5602, 5121, 5642, 408, 409, 616, 5027, 214, 308, 332, 457},
    {0.09f, 0.33f, 0.1f, 0.11f, 0.21f, 0.16f, 0.19f, 0.15f, 0.21f, 0.24f, 0.37f, 0.12f, 0.2f, 0.2f, 0.2f, 0.2f, 0.09f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f,
     0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.21f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f},
    0.2f}; // Claude LV7 : autres zones x0.2 (avant 1.0f)

bool ParseZoneFactors(const char* text, ZoneFactors& out);
std::string ZoneFactorsText(const ZoneFactors& zones);
float ZoneFactorOf(const ZoneFactors& zones, int zoneId);
bool SetZoneFactor(ZoneFactors& zones, int zoneId, float factor);
bool SameZoneFactors(const ZoneFactors& a, const ZoneFactors& b);

constexpr float kMaxFogCeiling = 300.0f;

struct Config
{
    float nativeLanternColour[3] = {1.0f,0.55f,0.2f}; // Native palette input, not a global grade.
    bool enable = true;
    bool hooks = true;
    bool overlay = true;
    Hotkey overlayKey = kDefaultOverlayHotkey;
    Hotkey toggleKey = kDefaultToggleHotkey;
    int quality = 2;
    float density = 0.37f; // Claude LV1 (avant 1.0f)
    ZoneFactors zoneDensity = kDefaultZoneDensity; // Claude LV1 (avant {})
    float fogCeiling = 40.0f;
    float haze = 1.19f; // Claude LV1 (avant 1.0f)
    float groundFog = 1.86f; // Claude LV1 (avant 0.6f)
    float farFog = 0.71f; // Claude LV1 (avant 1.0f)
    float farFogStretch = 1.0f;
    float aerialPerspective = 1.0f;
    int stockFog = 1;
    int dataMode = 1;
    int colorSpace = 1;
    float sunScatter = 1.0f;
    float ambient = 1.0f;
    float exposure = 1.0f;
    float lightSaturation = 1.0f;
    float hazeSaturation = 1.0f;
    float saturation = 1.0f;
    float skySaturation = 1.0f;
    float temperature = 0.0f;
    float tint = 0.0f;
    float skyTemperature = 0.0f;
    float skyTint = 0.0f;
    float skyBrightness = 1.0f;
    float lightBalance = 0.0f;
    float landBrightness = 1.0f;
    float skyHaze = 0.0f;
    float skyHazeGlow = 1.0f;
    // Claude L15: sun light in the fog by time of day (multipliers, 1 = unchanged) and anti-glare (0 = off)
    float scatterNight = 1.0f;
    float scatterDawn = 1.0f;
    float scatterDay = 1.0f;
    float scatterDusk = 1.0f;
    float antiGlare = 0.0f;
    float viewLight = 0.0f; // Claude L14: 1 = fog light follows the camera angle to the sun (kit), 0 = same light from every angle
    float skyHazeZenith = 1.0f;
    float skyHazeGlowGrade = 1.0f;
    float hazeFromSky = 1.0f;
    float hazeSkyLevel = 0.85f;
    float classicExposure = 1.0f;
    bool lightShafts = true;
    bool terrainShadows = true;
    float surfaceShadows = 0.7f;
    // Claude 2026-11-13 lot LV2: true = la brume garde seulement les couleurs For Ever (pas de teinte poussiere/humide,
    // pas de teinte poussiere des bancs, pas de teinte bleue du crepuscule ; densites et meteo inchangees).
    // false = comportement d'avant LV2. Recopie a chaque image depuis la CVar hdLvForeverColors (LvClient.cpp).
    bool foreverColors = true;
    // Claude 2026-11-13 lot LV5-SH1: carte courante = instance/donjon (Map.dbc m_instanceType != 0), mis a jour a chaque
    // image par HdLumenBridge.cpp ; une zone d'instance absente de ZoneDensity prend instanceZoneDensity au lieu de x1.
    bool instanceMap = false;
    // Claude 2026-11-13 lot LV5-SH1b: true = le brouillard lointain « terrain ouvert » (zones vertes/seches) prend la couleur du
    // brouillard For Ever (m_fogInterior + INT1, comme le reste de la brume) au lieu de la couleur du ciel ; densite, debut et
    // montee inchanges. false = couleur du ciel (avant). Recopie a chaque image depuis la CVar hdLvHorizonFogColor (LvClient.cpp).
    bool horizonFogFogColor = true;
    float instanceZoneDensity = 0.2f;
    float lowSunLight = 1.0f;
    float shafts = 1.0f;
    float lowSunShafts = 1.0f;
    float shaftGlare = 0.15f;
    float shaftFocus = 0.7f;
    float moonShafts = 2.0f;
    float moonShaftFocus = 0.5f;
    float shaftHaze = 1.0f;
    float shaftRange = 200.0f;
    float shaftLength = 250.0f;
    float shaftDepth = 1.5f;
    bool shaftMemory = true;
    float drift = 0.6f;
    float driftSize = 60.0f;
    float driftDetail = 0.65f;
    float driftSwirl = 1.0f;
    int banks = kBanksEverywhere;
    float bankCover = 0.55f;
    float bankHeight = 60.0f;
    float bankPool = 1.0f;
    float bankShadow = 1.0f;
    float windSpeed = 2.0f;
    float stormWind = 7.0f;
    float windDirection = 60.0f;
    float morningMist = 2.0f;
    float mistHeight = 12.0f;
    float eveningHaze = 0.4f;
    float weatherFog = 0.25f; // Claude LV1 (avant 1.0f)
    float weatherShafts = 0.35f;
    float weatherTint = 1.0f;
    float weatherSky = 1.0f;
    float rainInFront = 1.0f;
    bool skyboxMoons = false;
    float sunAndMoon = 1.0f;
    float twilight = 1.0f;
    float dustHaze = 1.0f;
    float humidHaze = 1.0f;
    float horizonFog = 1.0f;
    float cloudShadows = 0.6f;
    float cloudCover = 1.0f;
    float cloudSize = 400.0f;
    ZoneList dryZones = kDefaultDryZones;
    ZoneList greenZones = kDefaultGreenZones;
    float farLights = 1.0f;
    float lightGlow = 1.0f;
    float glowThreshold = 0.4f;
    float lampFog = 1.0f; // Claude LV26 2026-11-15: back to Lumenveil's own halo strength (LV1 had 0.17f), max's choice
    int lampCount = 16;
    float lampFlicker = 1.0f;
    float fireStrength = 1.0f;
    float lampIndoors = 1.0f;
    float lampLight = 2.0f;
    float lampDayLight = 0.0f; // Claude J1 2026-11-05: outdoor catalogue lamps off by day (was 0.35 for every lamp); indoor lamps always on
    float lampShadows = 1.0f;
    float carriedShadows = 0.0f;
    float nightDarkness = 0.7f;
    float windowLight = 2.0f;
    float effectLight = 1.0f;
    float corpseLight = 1.0f;
    int lanternMode = kLanternAuto;
    float lanternLight = 1.0f;
    float lanternHalo = 0.3f;
    float lanternSwing = 1.0f;
    Hotkey lanternKey = kDefaultLanternHotkey;
    Hotkey spotKey = kDefaultSpotHotkey;
    bool relief = true;
    bool reliefModels = true;
    float reliefDepth = 0.25f;
    float reliefLight = 1.0f;
    float reliefShadows = 1.0f;
    float reliefDistance = 40.0f;
    float reliefRoads = reliefclass::kInfo[reliefclass::kRoads].share;
    float reliefRock = reliefclass::kInfo[reliefclass::kRock].share;
    float reliefDirt = reliefclass::kInfo[reliefclass::kDirt].share;
    float reliefSand = reliefclass::kInfo[reliefclass::kSand].share;
    float reliefSnow = reliefclass::kInfo[reliefclass::kSnow].share;
    float reliefGrass = reliefclass::kInfo[reliefclass::kGrass].share;
    float reliefWalls = reliefclass::kInfo[reliefclass::kWalls].share;
    float reliefRoofs = reliefclass::kInfo[reliefclass::kRoofs].share;
    float reliefWood = reliefclass::kInfo[reliefclass::kWood].share;
    float reliefMetal = reliefclass::kInfo[reliefclass::kMetal].share;
    float reliefBark = reliefclass::kInfo[reliefclass::kBark].share;
    float reliefLeaves = reliefclass::kInfo[reliefclass::kLeaves].share;
    float reliefCreatures = reliefclass::kInfo[reliefclass::kCreatures].share;
    float reliefCharacters = reliefclass::kInfo[reliefclass::kCharacters].share;
    float reliefArmour = reliefclass::kInfo[reliefclass::kArmour].share;
    float reliefProps = reliefclass::kInfo[reliefclass::kProps].share;
    Hotkey reliefKey = kDefaultReliefHotkey;
    Hotkey regionKey = kDefaultRegionHotkey;
    float godRays = 0.0f;
    bool glowCompensation = true;
    float farClipMax = kFarClipMaxKeepsClientCap;
    float maxDistance = 5000.0f;
    float temporal = 0.85f;
    bool underwater = false;
    bool liquidDepth = true;
    float waterReflect = 1.0f;
    float waterGlitter = 1.0f;
    float waterClarity = 0.6f;
    float waterWaves = 1.0f;
    float waterRain = 1.0f;
    bool waterMemory = true;
    float surfaceSheen = 1.0f;
    float wetSurfaces = 1.0f;
    float puddles = 1.0f;
    bool terrainMaterials = true;
    int debugView = 0;
    bool sunMarker = false;
    int logLevel = 1;
    int drawLog = 0;
    int perfLog = 0;
    Hotkey drawLogKey = kDefaultDrawLogHotkey;
    ConstantRanges drawLogVertexConstants = kDefaultDrawLogVertexConstants;
    ConstantRanges drawLogPixelConstants = kDefaultDrawLogPixelConstants;
    bool clientShadowMaps = false;
    bool plainGame = false;
};

constexpr const char* kPlainGameSkip = "the plain game";

float ReliefClassShare(const Config& c, uint8_t reliefClass);
float* ReliefClassShareField(Config& c, uint8_t reliefClass);
float ReliefLayerDepth(const Config& c, float flatness, uint8_t reliefClass);
std::string ReliefClassSharesText(const Config& c);

Config PlainGameLook(const Config& look);

constexpr int kDebugViewClientShadowReceivers = 7;
constexpr int kDebugViewClientShadowCasters = 8;

bool ClientShadowMapsWanted(const Config& c);

bool SameLiveSettings(const Config& a, const Config& b);
std::string LookSettingsText(const Config& c);

enum class SettingKind
{
    Int,
    Float,
    Bool,
};

struct LiveSettingInfo
{
    const char* key;
    SettingKind kind;
    float lo;
    float hi;
    bool regional;
};

int LiveSettingCount();
const LiveSettingInfo& LiveSettingAt(int index);
int FindLiveSetting(const std::string& key);
float LiveSettingValue(const Config& c, int index);
void SetLiveSettingValue(Config& c, int index, float value);
float LiveSettingStored(int index, float value);
std::string LiveSettingText(int index, float value);

struct LookLayer
{
    std::vector<float> weight;
    std::vector<float> sum;
};

LookLayer EmptyLookLayer();
bool LookLayerEmpty(const LookLayer& layer);
Config ComposeLook(const Config& global, const LookLayer& layer);

class ConfigStore
{
public:
    void Load(const std::string& path);
    bool ReloadIfChanged();
    void Override(const Config& config)
    {
        m_config = config;
        m_config.plainGame = false;
        ++m_generation;
        Recompose();
    }
    void Apply(const Config& edited);
    bool Save();
    bool SaveLanternMode(int mode);
    bool SaveRelief(bool on);
    void Revert();
    void SetLookLayer(const LookLayer& layer);
    void SetPlainGame(bool on);
    bool PlainGame() const { return m_plainGame; }
    bool HasUnsavedChanges() const { return !SameLiveSettings(m_config, m_saved); }
    const Config& Get() const { return m_look; }
    const Config& Global() const { return m_config; }
    const LookLayer& Layer() const { return m_layer; }
    const std::string& Path() const { return m_path; }
    unsigned Generation() const { return m_generation; }

private:
    void Read();
    Config ReadFile() const;
    void ReadKeepingStartupSwitches();
    void Recompose();

    std::string m_path;
    unsigned long long m_stamp = 0;
    Config m_config;
    Config m_saved;
    Config m_look;
    LookLayer m_layer;
    bool m_plainGame = false;
    unsigned m_generation = 0;
};

ConfigStore& GlobalConfig();

}
