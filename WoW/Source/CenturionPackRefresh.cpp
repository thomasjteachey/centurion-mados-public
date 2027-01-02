#include "WoW/Source/CenturionGraphicsPacks.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string_view>
#include <memory>
#include <tuple>
#include <utility>
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/Model2/M2Cache.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Services/AsyncFile.h"
#include "Engine/Source/Services/Texture.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Source/Client.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/LoadingScreen.h"
#include "WoW/Source/Magic/MagicClient/SpellVisuals.h"
#include "WoW/Source/Object/ObjectClient/Effect_C.h"
#include "WoW/Source/Object/ObjectClient/KillCam.h"
#include "WoW/Source/Object/ObjectClient/PlayOfTheGame.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/WorldFrame.h"
#include "WoW/Source/WorldClient/Map.h"
#include "WoW/Source/WorldClient/World.h"

namespace CenturionGraphicsPacks {
namespace {

constexpr uint32_t Models = HD_Creatures | HD_Players;
constexpr uint32_t Terrain = HD_Textures | HD_Battlegrounds | Alt_World;
constexpr uint32_t SpellAssets = HD_Creatures | HD_Spells;
// Every Pack bit set: the largest key a TableVariants can produce.
constexpr uint32_t AllPacks = (Forever_Skyboxes << 1) - 1;

// Render objects and sounds can retain pointers into a previous table. Keep one
// immutable set for each relevant pack combination until the client exits.
template <class T>
class TableVariants {
public:
    TableVariants(WowClientDB<T>& table, uint32_t mask) : m_table(table), m_mask(mask) {}

    bool Check(uint32_t oldMask, uint32_t newMask) const {
        if (!Changed(oldMask, newMask) || m_variants[Key(newMask)]) {
            return true;
        }
        SFileImpl* file = nullptr;
        if (!SFile::OpenEx(nullptr, T::GetFilename(), 0x20000, &file)) {
            return false;
        }
        std::array<uint32_t, 5> header{};
        constexpr uint32_t DbcMagic = 0x43424457; // WDBC
        const bool read = SFileReadFile(file, header.data(), sizeof(header), nullptr, nullptr, 0) != 0;
        const uint64_t bytes = sizeof(header) + uint64_t(header[1]) * header[3] + header[4];
        const bool valid = read && header[0] == DbcMagic && header[1] > 0 && header[2] == T::s_numColumns
            && header[3] == T::s_rowSize && bytes == SFileGetFileSize(file, nullptr);
        SFileCloseFile(file);
        return valid;
    }

    bool Probe(uint32_t oldMask, uint32_t newMask) const {
        if (!Changed(oldMask, newMask)) {
            return true;
        }
        if (!Check(oldMask, newMask)) {
            return false;
        }
        WowClientDB<T> temporary;
        temporary.Load(__FILE__, __LINE__);
        return temporary.m_loaded && temporary.m_numRecords > 0;
    }

    void Apply(uint32_t oldMask, uint32_t newMask) {
        if (!Changed(oldMask, newMask)) {
            return;
        }
        auto& next = m_variants[Key(newMask)];
        if (!next) {
            next = std::make_unique<WowClientDB<T>>();
            next->Load(__FILE__, __LINE__);
        }
        using std::swap;
        swap(m_table.m_loaded, next->m_loaded);
        swap(m_table.m_numRecords, next->m_numRecords);
        swap(m_table.m_maxID, next->m_maxID);
        swap(m_table.m_minID, next->m_minID);
        swap(m_table.m_records, next->m_records);
        swap(m_table.m_recordsById, next->m_recordsById);
        swap(m_table.m_strings, next->m_strings);
        m_variants[Key(oldMask)] = std::move(next);
    }

private:
    std::size_t Key(uint32_t mask) const { return mask & m_mask; }
    bool Changed(uint32_t a, uint32_t b) const { return ((a ^ b) & m_mask) != 0; }

    WowClientDB<T>& m_table;
    uint32_t m_mask;
    std::array<std::unique_ptr<WowClientDB<T>>, AllPacks + 1> m_variants{};
};

template<class T> TableVariants(WowClientDB<T>&, uint32_t) -> TableVariants<T>;

auto VariantTables() {
    static TableVariants characterSections(g_charSectionsDB, HD_Players);
    static TableVariants displayInfo(g_creatureDisplayInfoDB, Models);
    static TableVariants displayExtra(g_creatureDisplayInfoExtraDB, Models);
    static TableVariants models(g_creatureModelDataDB, Models);
    static TableVariants creatureSounds(g_creatureSoundDataDB, HD_Creatures);
    static TableVariants particles(g_particleColorDB, HD_Creatures);
    static TableVariants sounds(g_soundEntriesDB, SpellAssets);
    static TableVariants chains(g_spellChainEffectsDB, HD_Spells);
    static TableVariants missile(g_spellMissileDB, HD_Spells);
    static TableVariants missileMotion(g_spellMissileMotionDB, HD_Spells);
    static TableVariants spellVisual(g_spellVisualDB, HD_Spells);
    static TableVariants spellEffect(g_spellVisualEffectNameDB, SpellAssets);
    static TableVariants spellKit(g_spellVisualKitDB, HD_Spells);
    static TableVariants spellAttachment(g_spellVisualKitModelAttachDB, HD_Spells);

    return std::tie(characterSections, displayInfo, displayExtra, models, creatureSounds, particles,
        sounds, chains, missile, missileMotion, spellVisual, spellEffect, spellKit, spellAttachment);
}

struct RefreshObjects {
    bool models;
    bool effects;
};

int32_t RefreshWorldObject(WOWGUID guid, void* context) {
    auto* object = ClntObjMgrObjectPtr(guid, TYPEMASK_OBJECT, __FILE__, __LINE__);
    if (object) {
        const auto& refresh = *static_cast<const RefreshObjects*>(context);
        if (refresh.models) {
            auto* unit = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__));
            if (unit) {
                unit->RefreshGraphicsPackModels();
            }
        }
        if (refresh.effects && object->m_effectList) {
            // An effect whose unit is still loading goes to the destroyed list instead of onto the new model.
            if (object->m_worldModel) {
                object->m_worldModel->WaitForLoad(nullptr);
            }
            // Attaching can still move an effect to another list, so its own m_next may not be used afterwards:
            // it led into the destroyed list, where two effects kept changing places for ever.
            for (auto* effect = object->m_effectList; effect; ) {
                auto* next = effect->m_next;
                effect->RefreshPackModel();
                effect = next;
            }
        }
        object->UpdateWorldObject(1);
    }
    return 1;
}

} // namespace

// CENTURION_VERIFY_GRAPHICS_PACKS=1 turns on the startup trace and pack smoke test.
static bool VerifyRequested() {
    static const bool requested = [] {
        const char* value = std::getenv("CENTURION_VERIFY_GRAPHICS_PACKS");
        return value && std::string_view(value) == "1";
    }();
    return requested;
}

void TraceStartup(const char* stage) {
    if (VerifyRequested()) {
        std::ofstream("CenturionOptions/LiveGraphics.trace.txt", std::ios::app) << stage << '\n';
    }
}

void VerifyStartupSelections() {
    if (!VerifyRequested()) {
        return;
    }
    std::ofstream report("CenturionOptions/LiveGraphics.smoke.txt", std::ios::trunc);
    if (!Available()) {
        report << "Mount plan unavailable\n";
        return;
    }
    const uint32_t original = Active();
    uint32_t current = original;
    const auto check = [&](uint32_t requested) {
        ClientApplyGraphicsPackSelection(requested);
        const bool passes = std::apply([&](const auto&... tables) {
            return (tables.Probe(current, requested) && ...);
        }, VariantTables());
        if (passes) {
            current = requested;
        } else {
            ClientApplyGraphicsPackSelection(current);
        }
        report << requested << " " << (passes ? "ok" : "invalid asset tables") << '\n' << std::flush;
        return passes;
    };

    bool pass = true;
    for (uint32_t flag : {HD_Creatures, HD_Textures, HD_Spells, HD_Players}) {
        pass = check(original ^ flag) && pass;
        pass = check(original) && pass;
    }
    const uint32_t shared = HD_Creatures | HD_Textures | HD_Spells | HD_Players;
    for (uint32_t selection : {0u, uint32_t(HD_Players), uint32_t(HD_Creatures | HD_Players),
            shared | HD_Battlegrounds, shared | Alt_World, original}) {
        pass = check(selection) && pass;
    }
    if (Supported() & Forever_Weather) {
        constexpr std::array<const char*, 4> weatherTextures{{
            "Textures/Weather/RainDrop01.blp", "Textures/Weather/RainDropSplash01.blp",
            "Textures/Weather/SnowMist01.blp", "Textures/Weather/WeatherMistGrainy01.blp",
        }};
        for (const char* path : weatherTextures) {
            void* stock = nullptr;
            void* forever = nullptr;
            uint32_t stockSize = 0;
            uint32_t foreverSize = 0;
            ClientApplyGraphicsPackSelection(original & ~Forever_Weather);
            const bool hasStock = SFile::LoadFile(path, &stock, &stockSize, 0, nullptr);
            ClientApplyGraphicsPackSelection(original | Forever_Weather);
            const bool hasForever = SFile::LoadFile(path, &forever, &foreverSize, 0, nullptr);
            const bool changed = hasStock && hasForever && stockSize && foreverSize
                && (stockSize != foreverSize || std::memcmp(stock, forever, stockSize) != 0);
            if (stock) {
                SFile::Unload(stock);
            }
            if (forever) {
                SFile::Unload(forever);
            }
            report << path << " " << (changed ? "ok" : "weather texture did not switch") << '\n';
            pass = changed && pass;
        }
        ClientApplyGraphicsPackSelection(original);
    }
    if (Supported() & Forever_Skyboxes) {
        constexpr const char* sky = "Environments/ForeverSkyboxes/Environments/Stars/HellfireSkyBox.m2";
        const uint32_t base = original & ~(Alt_World | Forever_Skyboxes);
        ClientApplyGraphicsPackSelection(base | Forever_Skyboxes);
        const bool mounted = SFile::FileExists(sky);
        ClientApplyGraphicsPackSelection(base | Alt_World);
        const bool hidden = !SFile::FileExists(sky);
        ClientApplyGraphicsPackSelection(original);
        report << "Forever Skyboxes / Alt World " << (mounted && hidden ? "ok" : "invalid archive selection") << '\n';
        pass = mounted && hidden && pass;
    }
    report << (pass ? "PASS" : "FAIL") << '\n';
}

bool Refresh(uint32_t previous, uint32_t requested) {
    auto* player = ClntObjMgrGetActivePlayerObj();
    auto* camera = CGWorldFrame::GetActiveCamera();
    auto* scene = World::s_m2Scene;
    if (!player || !camera || !scene || !CMap::bActive) {
        return false;
    }
    const auto changed = previous ^ requested;
    const auto mapId = ClntObjMgrGetMapID();
    const auto* map = g_mapDB.GetRecord(mapId);
    if (!map) {
        return false;
    }

    KillCam::Stop(); // Claude KILLCAM: a spirit that is still to go to its graveyard goes
    KillCam::Leave(); // Claude KILLCAM: it holds models and records of the old packs
    PlayOfTheGame::Leave(); // Claude POTG: its stand-ins do
    AsyncFileReadWaitAll();
    ClientApplyGraphicsPackSelection(requested);

    bool valid = false;
    std::apply([&](const auto&... tables) {
        valid = (tables.Check(previous, requested) && ...);
    }, VariantTables());
    // The map reload also releases cached DayNight models and textures.
    const bool rebuildMap = (changed & (Terrain | Forever_Skyboxes)) != 0;
    if (valid && rebuildMap) {
        char name[260];
        const int length = std::snprintf(name, sizeof(name), "World/Maps/%s/%s.wdt", map->m_directory, map->m_directory);
        valid = length > 0 && length < sizeof(name) && SFile::FileExists(name);
    }
    if (!valid) {
        ClientApplyGraphicsPackSelection(previous);
        return false;
    }

    if (rebuildMap) {
        LoadingScreenEnable(mapId, false);
        World::UnloadMap(true);
    }
    std::apply([&](auto&... tables) {
        (tables.Apply(previous, requested), ...);
    }, VariantTables());
    if (changed & Models) {
        ApplyRealmPlayerModels(requested);
    }
    if (changed & HD_Players) {
        CCharacterComponent::RefreshSectionLookup();
    }
    if (changed & HD_Spells) {
        SpellVisualsInitializeModelAttachLookup();
    }

    TextureRefreshAssetPacks(changed);
    if (changed & (Models | SpellAssets | Terrain | Forever_Skyboxes)) {
        scene->m_cache->GarbageCollect(1);
        scene->m_cache->ClearSharedHash();
    }
    if (rebuildMap) {
        auto position = player->GetPosition();
        CWorld::LoadMap(map->m_directory, &position, mapId, 1);
    }
    RefreshObjects objects{(changed & Models) != 0, (changed & SpellAssets) != 0};
    if (rebuildMap || objects.models || objects.effects) {
        ClntObjMgrEnumVisibleObjects(RefreshWorldObject, &objects);
    }
    if (objects.effects) {
        CEffect::RefreshOrphanedPackModels();
    }
    if (rebuildMap) {
        LoadingScreenDisable();
    }
    return true;
}

} // namespace CenturionGraphicsPacks
