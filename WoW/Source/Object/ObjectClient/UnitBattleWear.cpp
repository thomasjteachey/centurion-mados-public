#include "WoW/Source/Object/ObjectClient/UnitBattleWear.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <unordered_map>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Model2/M2BattleWear.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/Rec/UnitBloodRec.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/ObjectClient/UnitBloodSpray.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/Object/Unit.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/WorldClient/MapWeather.h"
#include "WoW/Source/WorldClient/World.h"

// Claude WEAR: see UnitBattleWear.h.

namespace {

constexpr float kNear = 45.0f;              // yd from the camera: all of it up to here,
constexpr float kFar = 60.0f;               // none from here on
constexpr float kClose = 8.0f;              // yd between two who splash each other
constexpr uint32_t kForgetMs = 300000;      // out of sight this long: clean
constexpr uint32_t kInCombat = 0x80000;     // UNIT_FLAG_IN_COMBAT
constexpr uint32_t kMirrorImage = 0x10;     // UNIT_FLAG2_MIRROR_IMAGE: a creature that looks like a player
constexpr uint32_t kGhost = 0x10;           // PLAYER_FLAGS_GHOST
constexpr uint32_t kInDeepWater = 0x200000; // CGUnit_C::m_clientFlags (UpdateSwimmingStatus)

// Seconds for all of it to go.
constexpr float kBloodFades = 300.0f;       // out of combat
constexpr float kMudFades = 420.0f;
constexpr float kSnowMelts = 25.0f;         // anywhere it is not cold
constexpr float kWashed = 2.0f;             // in deep water

struct Wear {
    float blood[3][4] = {};                         // 0 to 1: on the legs, the trunk, the head; in front, left, behind, right
    float share = 0.0f;                             // of the blood: the part that is not red
    C3Vector tint;                                  // and the colour of that part
    float mud = 0.0f, snow = 0.0f;                  // 0 to 1
    float cold = 0.0f;                              // on snow or just off it, 0 to 1
    float shown = 0.0f;                             // eases in when a see-through character turns solid
    uint32_t seen = 0;
    C3Vector at;
    bool dead = false;
    bool held = false;                              // self-test: stays as set
    const CM2Model* model = nullptr;                // the one measured
    const CM2Shared* shared = nullptr;
    bool head = false;
    float skull = 0.0f, headX = 0.0f, headZ = 0.0f;

    void Clean() {
        this->mud = this->snow = this->cold = 0.0f;
        this->Blood(0.0f);
    }

    void Blood(float value) {
        for (auto& height : this->blood) {
            std::fill(std::begin(height), std::end(height), value);
        }

        this->share = 0.0f;
    }

    // Where there is most of it.
    float Blood() const {
        float most = 0.0f;

        for (const auto& height : this->blood) {
            most = std::max(most, *std::max_element(std::begin(height), std::end(height)));
        }

        return most;
    }

    void Dry(float step) {
        for (auto& height : this->blood) {
            for (float& value : height) {
                value = std::max(value - step, 0.0f);
            }
        }
    }

    // More of one kind, before it is added.
    void Mix(float amount, uint32_t kind);
};

CVar* s_battleWear;
std::unordered_map<uint64_t, Wear> s_wear;
uint32_t s_swept = 0;
uint32_t s_frame = 0;
bool s_someone = false, s_someoneBefore = false;    // any worn this frame, the frame before
bool s_everybody = false;                           // self-test: citizens too, for a crowd

float Strength() {
    const float value = s_battleWear ? s_battleWear->m_floatValue : 0.0f;
    return value > 0.0f ? std::min(value, 1.0f) : 0.0f;       // not a number: off
}

float Clamp01(float value) {
    return std::min(std::max(value, 0.0f), 1.0f);
}

float Towards(float value, float goal, float step) {
    return value < goal ? std::min(value + step, goal) : std::max(value - step, goal);
}

bool Player(const CGUnit_C* unit) {
    return (unit->m_obj->m_type & TYPEMASK_PLAYER) != 0;
}

// Players, bots among them, and what copies a player.
bool Wears(const CGUnit_C* unit) {
    return Player(unit) || (unit->m_unit->m_unitFieldFlags2 & kMirrorImage) != 0 || s_everybody;
}

bool Dead(const CGUnit_C* unit) {
    return unit->m_unit->m_unitFieldHealth <= 0
        || (Player(unit) && (static_cast<const CGPlayer_C*>(unit)->m_player->m_playerFlags & kGhost) != 0);
}

// The stain a kind of blood leaves, when it is not red. UnitBlood.dbc: 1 red, 2 green (the undead, spiders), 3 dark (demons, much else), 4 blue (draenei).
bool TintOf(uint32_t kind, C3Vector& tint) {
    switch (kind) {
        case 2:
            tint = C3Vector(0.085f, 0.150f, 0.018f);
            return true;
        case 3:
            tint = C3Vector(0.046f, 0.027f, 0.022f);
            return true;
        case 4:
            tint = C3Vector(0.020f, 0.050f, 0.165f);
            return true;
        default:
            return false;
    }
}

void Wear::Mix(float amount, uint32_t kind) {
    float mass = 0.0f;

    for (const auto& height : this->blood) {
        for (const float value : height) {
            mass += value;
        }
    }

    C3Vector tint;
    const float other = mass * this->share + (TintOf(kind, tint) ? amount : 0.0f);

    if (mass + amount <= 0.0f) {
        return;
    }

    if (TintOf(kind, tint)) {
        const float fresh = amount / other;
        this->tint.x += (tint.x - this->tint.x) * fresh;
        this->tint.y += (tint.y - this->tint.y) * fresh;
        this->tint.z += (tint.z - this->tint.z) * fresh;
    }

    this->share = other / (mass + amount);
}

// Without blood that flies, all of it is red and the dark kind counts as such; green blood, the kind low violence
// settings show, stains nobody then. With it every kind keeps its colour. 0: this one does not bleed.
uint32_t BloodOf(CGUnit_C* unit) {
    if (UnitBloodSpray::On()) {
        return UnitBloodSpray::KindOf(unit);
    }

    const UnitBloodRec* blood = unit->GetBloodRecord();
    return blood && (blood->m_id == 1 || blood->m_id == 3) ? 1 : 0;
}

// How strong the weather of one kind is, 0 to 1.
float Falling(uint32_t type) {
    const Weather* weather = World::s_weather;

    if (!weather || weather->GetType() != type || !std::isfinite(weather->m_intensity)) {
        return 0.0f;
    }

    return Clamp01(weather->m_intensity * 1.4f);
}

struct Soil {
    float rate, most;       // of the mud: per yard, and as far as it goes
};

Soil Between(const Soil& dry, const Soil& wet, float rain) {
    return Soil{dry.rate + (wet.rate - dry.rate) * rain, dry.most + (wet.most - dry.most) * rain};
}

// TerrainType.dbc
Soil SoilOf(int32_t ground, float rain) {
    const Soil none{0.0f, 0.0f}, wet{1.0f / 250.0f, 1.0f};

    switch (ground) {
        case 0:         // dirt
            return Between(Soil{1.0f / 700.0f, 0.3f}, wet, rain);
        case 5:         // grass
        case 6:         // leaves
            return Between(none, Soil{1.0f / 350.0f, 0.8f}, rain);
        case 7:         // sand
            return Between(none, Soil{1.0f / 500.0f, 0.4f}, rain);
        case 8:         // soggy
            return wet;
        case 9:         // dusty grass
            return Between(Soil{1.0f / 900.0f, 0.15f}, Soil{1.0f / 350.0f, 0.8f}, rain);
        default:
            return none;
    }
}

void Age(Wear& wear, CGUnit_C* unit, float seconds, const C3Vector& at) {
    const uint32_t flags = unit->m_movement ? unit->m_movement->m_flags : 0;
    const bool outdoors = unit->IsOutdoors();
    const bool deep = (unit->m_clientFlags & kInDeepWater) || (flags & MOVEMENTFLAG_SWIMMING);
    const float tall = std::max(unit->m_movementData.m_collisionHeight, 0.5f);
    const float depth = deep ? 1.0f : unit->m_swimDepth / tall;

    if (!(unit->m_unit->m_unitFieldFlags & kInCombat)) {
        wear.Dry(seconds / kBloodFades);
        wear.mud = Towards(wear.mud, 0.0f, seconds / kMudFades);
    }

    int32_t ground = -1;

    if (!unit->m_worldObject || !World::QueryGroundType(unit->m_worldObject, &ground)) {
        ground = -1;
    }

    // Mud, by the yard and on foot.
    const bool onFoot = !unit->m_mountModel && !unit->GetTransportGUID() && depth < 0.12f
        && !(flags & (MOVEMENTFLAG_FALLING | MOVEMENTFLAG_FALLING_FAR | MOVEMENTFLAG_FLYING));
    const float dx = at.x - wear.at.x, dy = at.y - wear.at.y;
    const float yards = sqrtf(dx * dx + dy * dy);

    if (onFoot && yards > 0.0f && yards < 40.0f * seconds + 0.5f) {
        const Soil soil = SoilOf(ground, outdoors ? Falling(1) : 0.0f);

        if (wear.mud < soil.most) {
            wear.mud = std::min(wear.mud + yards * soil.rate, soil.most);
        }
    }

    // Snow, falling or lying about.
    const float snowfall = outdoors ? Falling(2) : 0.0f;
    const bool onSnow = outdoors && ground == 3;
    wear.cold = !outdoors ? 0.0f : Towards(wear.cold, onSnow ? 1.0f : 0.0f, seconds / (onSnow ? 5.0f : 40.0f));

    if (snowfall > 0.05f) {
        const float most = 0.45f + 0.55f * snowfall;

        if (wear.snow < most) {
            wear.snow = std::min(wear.snow + seconds * snowfall / 45.0f, most);
        }
    } else if (wear.cold > 0.0f) {
        wear.snow = Towards(wear.snow, 0.3f, seconds / 120.0f);
    } else {
        wear.snow = Towards(wear.snow, 0.0f, seconds / kSnowMelts);
    }

    // Water: over the waist it takes everything, about the feet only mud, and that slowly.
    if (depth >= 0.5f) {
        wear.Dry(seconds / kWashed);
        wear.mud = Towards(wear.mud, 0.0f, seconds / kWashed);
        wear.snow = Towards(wear.snow, 0.0f, seconds / kWashed);
        wear.cold = 0.0f;
    } else if (depth >= 0.12f) {
        wear.mud = Towards(wear.mud, 0.0f, seconds / 20.0f);
    }
}

void NewFrame() {
    if (s_frame == FrameTime::s_curTimeMs) {
        return;
    }

    s_frame = FrameTime::s_curTimeMs;
    s_someoneBefore = s_someone;
    s_someone = false;

    if (s_frame - s_swept > 30000) {
        s_swept = s_frame;

        for (auto i = s_wear.begin(); i != s_wear.end();) {
            i = s_frame - i->second.seen > kForgetMs ? s_wear.erase(i) : std::next(i);
        }
    }
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
CGUnit_C* QaUnit(lua_State* L) {
    const char* token = lua_tolstring(L, 1, nullptr);
    WOWGUID guid;

    if (!token || !Script_GetGUIDFromToken(token, guid, false)) {
        return nullptr;
    }

    return static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__));
}

// Self-test harness only. MadosQAWear(unit or "all", blood, mud, snow, held): sets the wear, and keeps it when held.
int32_t Script_QaWear(lua_State* L) {
    const char* token = lua_tolstring(L, 1, nullptr);
    const bool all = token && !SStrCmpI(token, "all", STORM_MAX_STR);
    CGUnit_C* unit = all ? nullptr : QaUnit(L);
    int32_t count = 0;

    for (auto& entry : s_wear) {
        if (!all && (!unit || entry.first != unit->m_obj->m_guid.m_guid)) {
            continue;
        }

        entry.second.Blood(Clamp01(static_cast<float>(lua_tonumber(L, 2))));
        entry.second.mud = Clamp01(static_cast<float>(lua_tonumber(L, 3)));
        entry.second.snow = Clamp01(static_cast<float>(lua_tonumber(L, 4)));
        entry.second.held = lua_toboolean(L, 5) != 0;
        count++;
    }

    lua_pushnumber(L, count);
    return 1;
}

// MadosQAWearEverybody(on): every unit with a character's shape takes wear, not only players.
int32_t Script_QaWearEverybody(lua_State* L) {
    s_everybody = lua_toboolean(L, 1) != 0;
    return 0;
}

// MadosQAWearWeather(type, strength): the weather a server would send. 0 none, 1 rain, 2 snow.
int32_t Script_QaWearWeather(lua_State* L) {
    if (World::s_weather) {
        World::s_weather->SetType(static_cast<uint32_t>(lua_tonumber(L, 1)), static_cast<float>(lua_tonumber(L, 2)), nullptr, false, 1.0f);
    }

    return 0;
}

// MadosQAWearInfo(unit): blood, mud, snow, how much of it shows, ground type, weather type and strength, water depth in
// body heights, whether the head was found and its radius and height, how many characters are remembered.
int32_t Script_QaWearInfo(lua_State* L) {
    CGUnit_C* unit = QaUnit(L);
    const auto found = unit ? s_wear.find(unit->m_obj->m_guid.m_guid) : s_wear.end();

    if (found == s_wear.end()) {
        lua_pushnil(L);
        return 1;
    }

    const Wear& wear = found->second;
    int32_t ground = -1;

    if (unit->m_worldObject) {
        World::QueryGroundType(unit->m_worldObject, &ground);
    }

    const float values[] = {wear.Blood(), wear.mud, wear.snow, wear.shown, static_cast<float>(ground),
        World::s_weather ? static_cast<float>(World::s_weather->GetType()) : 0.0f, World::s_weather ? World::s_weather->m_intensity : 0.0f,
        (unit->m_clientFlags & kInDeepWater) ? 1.0f : unit->m_swimDepth / std::max(unit->m_movementData.m_collisionHeight, 0.5f),
        wear.head ? 1.0f : 0.0f, wear.skull, wear.headZ, static_cast<float>(s_wear.size())};

    for (const float value : values) {
        lua_pushnumber(L, value);
    }

    return static_cast<int32_t>(std::size(values));
}

// MadosQAWearMarks(unit): the blood on the legs, the trunk and the head, each in front, left, behind and right; then how
// much of it is not red, and the colour of that.
int32_t Script_QaWearMarks(lua_State* L) {
    CGUnit_C* unit = QaUnit(L);
    const auto found = unit ? s_wear.find(unit->m_obj->m_guid.m_guid) : s_wear.end();

    if (found == s_wear.end()) {
        lua_pushnil(L);
        return 1;
    }

    const Wear& wear = found->second;

    for (const auto& height : wear.blood) {
        for (const float value : height) {
            lua_pushnumber(L, value);
        }
    }

    lua_pushnumber(L, wear.share);
    lua_pushnumber(L, wear.tint.x);
    lua_pushnumber(L, wear.tint.y);
    lua_pushnumber(L, wear.tint.z);
    return 16;
}
#endif

}

void UnitBattleWear::RegisterCVars() {
    if (!s_battleWear) {
        s_battleWear = CVar::Register("battleWear", "Claude WEAR: how much blood, mud and snow shows on characters: 0 = off, 0.5 = medium, 1 = full", 1, "0.5", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }
}

void UnitBattleWear::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQAWear", &Script_QaWear);
    FrameScript_RegisterFunction("MadosQAWearEverybody", &Script_QaWearEverybody);
    FrameScript_RegisterFunction("MadosQAWearWeather", &Script_QaWearWeather);
    FrameScript_RegisterFunction("MadosQAWearInfo", &Script_QaWearInfo);
    FrameScript_RegisterFunction("MadosQAWearMarks", &Script_QaWearMarks);
#endif
}

void UnitBattleWear::PreAnimate(CGUnit_C* unit) {
    if (!Wears(unit)) {
        return;
    }

    CM2Model* model = unit->m_worldModel;
    const float strength = Strength();

    if (strength == 0.0f) {
        if (model) {
            model->m_battleWear.m_amounts = 0;
        }

        s_wear.clear();
        s_someone = s_someoneBefore = false;
        M2BattleWear::s_any = false;
        return;
    }

    NewFrame();
    const C3Vector at = unit->GetPosition();
    Wear& wear = s_wear[unit->m_obj->m_guid.m_guid];

    if (!wear.seen) {
        wear.at = at;
        wear.seen = s_frame;
    }

    const float away = (s_frame - wear.seen) * 0.001f;
    const float seconds = std::min(away, 0.25f);

    // What fades goes on fading while nobody looks.
    if (away > 0.25f && !wear.held) {
        wear.Dry(away / kBloodFades);
        wear.mud = Towards(wear.mud, 0.0f, away / kMudFades);
    }

    const bool dead = Dead(unit);

    if (wear.dead && !dead) {
        wear.Clean();
    }

    wear.dead = dead;

    if (!wear.held) {
        Age(wear, unit, seconds, at);
    }

    wear.seen = s_frame ? s_frame : 1;
    wear.at = at;

    if (!model) {
        return;
    }

    // Only a character's own shape: no wear on a bear, a wolf or a sheep, and it is still there afterwards.
    if (!(model->m_fFlags & 1) || !model->m_shared || SStrCmpI(model->m_shared->m_fileName, "Character\\", 10)) {
        model->m_battleWear.m_amounts = 0;
        return;
    }

    if (wear.model != model || wear.shared != model->m_shared) {
        wear.model = model;
        wear.shared = model->m_shared;
        wear.head = M2BattleWear::MeasureHead(*model->m_shared, wear.skull, wear.headX, wear.headZ);
    }

    // Nothing on what can be seen through: stealth, ghosts, somebody fading in or away. The player's own character also
    // turns see-through when the camera comes close (m_alphaScale); that alone takes nothing off.
    const bool close = unit->m_alphaScale != 0xFF && unit->m_obj->m_guid == ClntObjMgrGetActivePlayer();
    const bool solid = unit->m_alpha == 0xFF && model->m_baseAlpha >= 0.999f
        && (close || (model->m_effectiveAlpha >= 0.999f && model->m_alpha >= 0.999f))
        && !(Player(unit) && (static_cast<CGPlayer_C*>(unit)->m_player->m_playerFlags & kGhost));
    wear.shown = solid ? std::min(wear.shown + seconds, 1.0f) : 0.0f;

    float distance = 0.0f;

    if (const C3Vector* camera = World::GetCamPos()) {
        const float x = at.x - camera->x, y = at.y - camera->y, z = at.z - camera->z;
        distance = sqrtf(x * x + y * y + z * z);
    }

    const float much = wear.head ? strength * wear.shown * Clamp01((kFar - distance) / (kFar - kNear)) : 0.0f;
    const auto byte = [much](float value) {
        return static_cast<uint32_t>(Clamp01(value * much) * 255.0f + 0.5f);
    };
    M2BattleWear& drawn = model->m_battleWear;
    const float blood = wear.Blood();
    drawn.m_amounts = byte(blood) << 16 | byte(wear.mud) << 8 | byte(wear.snow);
    drawn.m_tint = 0;

    if (blood > 0.0f) {
        const auto part = [blood](float value) {
            return static_cast<uint32_t>(value / blood * 63.0f + 0.5f);
        };
        const auto colour = [](float value) {
            return static_cast<uint32_t>(Clamp01(value) * 255.0f + 0.5f);
        };

        for (uint32_t i = 0; i < 3; i++) {
            const float* height = wear.blood[i];
            drawn.m_marks[i] = part(height[0]) << 18 | part(height[1]) << 12 | part(height[2]) << 6 | part(height[3]);
        }

        drawn.m_tint = colour(wear.share) << 24 | colour(wear.tint.x) << 16 | colour(wear.tint.y) << 8 | colour(wear.tint.z);
    }

    drawn.m_seed = static_cast<uint32_t>((unit->m_obj->m_guid.m_guid * 0x9E3779B97F4A7C15ull) >> 58);
    drawn.m_skull = wear.skull;
    drawn.m_headX = wear.headX;
    drawn.m_headZ = wear.headZ;
    s_someone = s_someone || drawn.m_amounts != 0;
    M2BattleWear::s_any = s_someone || s_someoneBefore;
}

void UnitBattleWear::Leave() {
    s_wear.clear();
    s_someone = s_someoneBefore = false;
    M2BattleWear::s_any = false;
}

void UnitBattleWear::OnBlow(const WOWGUID& victimGuid, const WOWGUID& attackerGuid, int32_t damage, bool critical, bool swing) {
    if (damage <= 0 || s_wear.empty()) {
        return;
    }

    CGUnit_C* victim = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(victimGuid, TYPEMASK_UNIT, __FILE__, __LINE__));
    CGUnit_C* attacker = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(attackerGuid, TYPEMASK_UNIT, __FILE__, __LINE__));

    const uint32_t kind = victim && attacker && victim != attacker ? BloodOf(victim) : 0;

    if (!kind) {
        return;
    }

    if (!swing) {
        const C3Vector a = victim->GetPosition(), b = attacker->GetPosition();
        const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;

        if (x * x + y * y + z * z > kClose * kClose) {
            return;
        }
    }

    const float health = static_cast<float>(victim->m_unit->m_unitFieldMaxhealth);
    const float part = health > 0.0f ? std::min(damage / health, 0.3f) : 0.05f;
    const float much = critical ? 1.4f : 1.0f;

    const auto splash = [much, kind](const WOWGUID& guid, float amount) {
        const auto found = s_wear.find(guid.m_guid);

        if (found != s_wear.end() && !found->second.held) {
            found->second.Mix(12.0f * amount * much, kind);

            for (auto& height : found->second.blood) {
                for (float& value : height) {
                    value = Clamp01(value + amount * much * (1.0f - 0.6f * value));
                }
            }
        }
    };

    splash(victimGuid, 0.025f + 0.9f * part);
    splash(attackerGuid, 0.012f + 0.5f * part);
}

bool UnitBattleWear::Shows() {
    return Strength() > 0.0f;
}

void UnitBattleWear::OnDrop(CGUnit_C* unit, const C3Vector& at, float amount, uint32_t kind) {
    const auto found = s_wear.find(unit->m_obj->m_guid.m_guid);

    if (found == s_wear.end() || found->second.held || amount <= 0.0f) {
        return;
    }

    Wear& wear = found->second;
    const C3Vector feet = unit->GetPosition();
    const float facing = unit->GetSmoothFacing();
    const float x = at.x - feet.x, y = at.y - feet.y;
    const float ahead = x * cosf(facing) + y * sinf(facing), left = y * cosf(facing) - x * sinf(facing);
    const float round = ahead * ahead + left * left;
    const float head = wear.headZ > 0.0f ? wear.headZ * unit->GetTrueScale() : unit->m_movementData.m_collisionHeight * 0.9f;
    const float high = (at.z - feet.z) / std::max(head, 0.3f);

    // As the shader has it (battle_wear_pattern.py).
    const auto smooth = [](float from, float to, float value) {
        const float t = Clamp01((value - from) / (to - from));
        return t * t * (3.0f - 2.0f * t);
    };
    const float above = smooth(0.34f, 0.60f, high), top = smooth(0.76f, 0.98f, high);
    const float heights[3] = {(1.0f - above) * (1.0f - top), above * (1.0f - top), top};
    float sides[4] = {1.0f, 0.0f, 0.0f, 0.0f};

    if (round > 0.0001f) {
        sides[0] = ahead > 0.0f ? ahead * ahead / round : 0.0f;
        sides[1] = left > 0.0f ? left * left / round : 0.0f;
        sides[2] = ahead > 0.0f ? 0.0f : ahead * ahead / round;
        sides[3] = left > 0.0f ? 0.0f : left * left / round;
    }

    // A mark that shows, however little there is about it: the pattern has none below this. It has least on the legs.
    static const float marks[3] = {0.50f, 0.36f, 0.36f};
    float next[3][4];
    float added = 0.0f;

    for (uint32_t h = 0; h < 3; h++) {
        for (uint32_t s = 0; s < 4; s++) {
            // The arms, at the sides, get some of what comes from the front.
            const float here = heights[h] * std::min(sides[s] + 0.3f * (sides[(s + 1) & 3] + sides[(s + 3) & 3]), 1.0f);
            float value = wear.blood[h][s];

            if (here > 0.02f) {
                value = std::max(value, marks[h] * std::min(1.2f * here, 1.0f));
                value = Clamp01(value + amount * here * (1.0f - 0.6f * value));
            }

            next[h][s] = value;
            added += value - wear.blood[h][s];
        }
    }

    wear.Mix(added, kind);
    std::copy(&next[0][0], &next[0][0] + 12, &wear.blood[0][0]);
}
