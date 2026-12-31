#include "Engine/Source/Services/HdParticles.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/Types.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Services/ParticleSystem2.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/Storm/H/storm.h"

// Read by the renderer while a batch of such particles is drawn (wxl draw/Reader.cpp).
thread_local const float* g_hdParticleRows = nullptr;

namespace HD::Particles {
int32_t g_quality = 0;
bool g_world = false;
bool g_depth = false;
int32_t (*g_pickLights)(const float* low, const float* high, Light* out) = nullptr;
Heat g_heat[kMaxHeat];
uint32_t g_heatCount = 0;
Drawn g_drawn = {};

namespace {
constexpr float kHeatReach = 60.0f;

bool Has(const char* text, const char* word) {
    const size_t length = std::strlen(word);

    for (; *text; text++) {
        size_t i = 0;

        while (i < length && std::tolower(static_cast<unsigned char>(text[i])) == word[i]) {
            i++;
        }

        if (i == length) {
            return true;
        }
    }

    return false;
}

bool HasAny(const char* text, std::initializer_list<const char*> words) {
    return std::any_of(words.begin(), words.end(), [text](const char* word) { return Has(text, word); });
}

// Whether a model is a fire spell. Only those make hot air (the owner, 2026-12-31): with every flame and portal of the
// world, the glow on weapons and whatever else wears a fire texture, the air was moving everywhere.
bool IsFireSpell(const char* model) {
    // The Eternity realm's own models lie in a folder of their own.
    if (!SStrCmpI(model, "eternity\\", 9)) {
        model += 9;
    }

    if (SStrCmpI(model, "spells\\", 7) || Has(model, "\\enchantments\\")) {
        return false;
    }

    const char* name = std::strrchr(model, '\\') + 1;

    // Called fire and is none, or lies on somebody for as long as a buff does.
    if (HasAny(name, { "rapidfire", "firearm", "firecracker", "firework", "faerie", "innerfire", "moonfire", "starfire", "sunfire", "firestarter", "jetpack",
                       "weapon", "armor", "shield", "ward", "resist", "reflect", "protection" })) {
        return false;
    }

    return HasAny(name, { "fire", "flame", "lava", "magma", "moltenblast", "immolat", "pyro", "meteor", "incinerat", "scorch", "conflagr", "combust", "blastwave" });
}

// 1: nothing hot, 2: fire. (3, the turning air of a portal, is still in the shader; nothing asks for it any more.)
uint8_t KindOf(const CParticleEmitter2* emitter, const CM2Model* model) {
    const uint32_t blend = emitter->m_params.m_materialBlend;

    if (blend != GxBlend_Add && blend != GxBlend_NoAlphaAdd && blend != GxBlend_Alpha) {
        return 1;
    }

    if (!model || !model->m_shared || !IsFireSpell(model->m_shared->m_fileName)) {
        return 1;
    }

    const char* name = emitter->m_texture ? TextureGetFilename(emitter->m_texture) : nullptr;

    if (!name) {
        return 1;
    }

    // The file only: a folder called Fire holds sparks and smoke too.
    if (const char* slash = std::strrchr(name, '\\')) {
        name = slash + 1;
    }

    if (Has(name, "firefl") || Has(name, "smoke") || Has(name, "frost") || Has(name, "spark")) {
        return 1;
    }

    // The Eternity realm's textures seldom say what they show, some are only numbers. In a fire spell what glows is fire.
    if (!SStrCmpI(model->m_shared->m_fileName, "eternity\\", 9)) {
        return blend == GxBlend_Alpha || HasAny(name, { "snow", "star", "ember", "dust", "flare" }) ? 1 : 2;
    }

    static const char* const kHot[] = { "fire", "flame", "lava", "magma", "explo" };

    for (const char* word : kHot) {
        if (Has(name, word)) {
            return 2;
        }
    }

    return 1;
}
}

bool Active() {
    return g_quality > 0 && g_theGxDevicePtr && g_theGxDevicePtr->DeviceApi() == GxApi_Vulkan;
}

void NoteHeat(CParticleEmitter2* emitter, const CM2Model* model) {
    if (g_quality < 3 || !g_world || emitter->m_renderedParticles < 2) {
        return;
    }

    if (!emitter->m_hdKind) {
        emitter->m_hdKind = KindOf(emitter, model);
    }

    if (emitter->m_hdKind < 2) {
        return;
    }

    const CAaBox& box = emitter->m_worldBounds;
    Heat heat;
    heat.position[0] = (box.b.x + box.t.x) * 0.5f;
    heat.position[1] = (box.b.y + box.t.y) * 0.5f;
    heat.position[2] = (box.b.z + box.t.z) * 0.5f;
    heat.radius = std::max(box.t.x - box.b.x, box.t.y - box.b.y) * 0.5f;
    heat.height = (box.t.z - box.b.z) * 0.5f;
    heat.swirl = emitter->m_hdKind == 3 ? 1.0f : 0.0f;
    heat.strength = std::min(emitter->m_renderedParticles / 8.0f, 1.0f) * emitter->m_alphaScale;

    const float dx = heat.position[0] - emitter->m_viewPos.x;
    const float dy = heat.position[1] - emitter->m_viewPos.y;
    const float dz = heat.position[2] - emitter->m_viewPos.z;
    const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);

    // A candle is too small to see it over, a burning field is weather.
    if (!std::isfinite(distance) || distance > kHeatReach || heat.radius < 0.12f || heat.radius > 12.0f || heat.height > 16.0f) {
        return;
    }

    heat.strength *= std::min((kHeatReach - distance) / 15.0f, 1.0f);

    // The emitters of one fire make one column of air.
    for (uint32_t i = 0; i < g_heatCount; i++) {
        Heat& other = g_heat[i];
        const float x = heat.position[0] - other.position[0];
        const float y = heat.position[1] - other.position[1];
        const float z = heat.position[2] - other.position[2];
        const float reach = std::max(heat.radius, other.radius);

        if (heat.swirl == other.swirl && x * x + y * y < reach * reach && std::fabs(z) < heat.height + other.height) {
            if (heat.radius * heat.height > other.radius * other.height) {
                std::memcpy(other.position, heat.position, sizeof(heat.position));
                other.radius = heat.radius;
                other.height = heat.height;
            }

            other.strength = std::max(other.strength, heat.strength);
            return;
        }
    }

    if (g_heatCount < kMaxHeat) {
        g_heat[g_heatCount++] = heat;
    }
}
}
