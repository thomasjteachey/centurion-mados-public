#include "WoW/Source/CenturionGraphicsPacks.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string_view>
#include <utility>
#include "Engine/Source/BlizzardCore/SFile2-Core.h"
#include "Engine/Source/Os/OsFile.h"
#include "Engine/Source/Storm/H/storm.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"

namespace CenturionGraphicsPacks {
namespace {

constexpr uint32_t CorePacks = HD_Creatures | HD_Textures | HD_Spells | HD_Battlegrounds | HD_Players | Alt_World;
constexpr uint32_t OptionalArchives = Forever_Weather | Forever_Skyboxes;
constexpr uint32_t FirstLaunchPacks = HD_Creatures | HD_Textures | HD_Spells | HD_Players |
    Forever_Weather | Forever_Skyboxes;
constexpr const char* SelectionPath = "CenturionOptions/ActiveTestPacks.txt";
constexpr const char* MarkerPath = "CenturionOptions/LiveGraphics.enabled";
constexpr const char* ParkedPath = "CenturionOptions/DisabledGraphics/Data/";
constexpr const char* ProfilePath = "CenturionOptions/ModelProfiles/";

struct PackArchive {
    const char* name;
    uint32_t required;
    uint32_t excluded;
    bool profile;
    const char* slot;
};

constexpr std::array<PackArchive, 13> Archives{{
    {"patch-F.MPQ", HD_Creatures, 0, false, "patch-F.MPQ"},
    {"patch-G.MPQ", HD_Spells, 0, false, "patch-G.MPQ"},
    {"patch-H.MPQ", HD_Spells, 0, false, "patch-H.MPQ"},
    {"patch-J.MPQ", Forever_Weather, 0, false, "patch-J.MPQ"},
    {"patch-K.MPQ", Forever_Skyboxes, Alt_World, false, "patch-K.MPQ"},
    {"patch-T.MPQ", HD_Textures, 0, false, "patch-T.MPQ"},
    {"patch-U.MPQ", HD_Battlegrounds, Alt_World, false, "patch-U.MPQ"},
    {"patch-V.MPQ", HD_Players, 0, false, "patch-V.MPQ"},
    {"patch-Y.MPQ", Alt_World, HD_Battlegrounds | Forever_Skyboxes, false, "patch-Y.MPQ"},
    {"stock.MPQ", 0, HD_Creatures | HD_Players, true, "patch-Z.MPQ"},
    {"original.MPQ", HD_Creatures, HD_Players, true, "patch-Z.MPQ"},
    {"all.MPQ", HD_Players, 0, true, "patch-Z.MPQ"},
    {"players.MPQ", HD_Players, HD_Creatures, true, "patch-~.MPQ"},
}};

constexpr std::array<std::pair<std::string_view, uint32_t>, 8> PackNames{{
    {"hd-creatures", HD_Creatures},
    {"hd-textures", HD_Textures},
    {"hd-spells", HD_Spells},
    {"hd-bgs", HD_Battlegrounds},
    {"hd-players", HD_Players},
    {"world-terrain", Alt_World},
    {"forever-weather", Forever_Weather},
    {"forever-skyboxes", Forever_Skyboxes},
}};

constexpr uint32_t EnablePack(uint32_t selection, uint32_t pack) {
    if (pack == HD_Battlegrounds || pack == Forever_Skyboxes) {
        selection &= ~Alt_World;
    } else if (pack == Alt_World) {
        selection &= ~(HD_Battlegrounds | Forever_Skyboxes);
    }
    return selection | pack;
}
static_assert(EnablePack(Alt_World | Forever_Weather, Forever_Skyboxes) == (Forever_Skyboxes | Forever_Weather));
static_assert(EnablePack(Forever_Skyboxes | HD_Battlegrounds, Alt_World) == Alt_World);
static_assert(EnablePack(HD_Battlegrounds, Forever_Skyboxes) == (HD_Battlegrounds | Forever_Skyboxes));

std::vector<SAssetPackArchive> s_rules;
bool s_available = false;
uint32_t s_supported = 0;
uint32_t s_active = 0;
uint32_t s_requested = 0;
const char* s_status = "";

std::string_view FileName(std::string_view name) {
    const auto separator = name.find_last_of('/');
    return separator == std::string_view::npos ? name : name.substr(separator + 1);
}

bool IsPlainPatch(const std::string& slot) {
    const auto name = FileName(slot);
    return name.size() == 9 || (name.size() == 14 && name.substr(5, 1) == "-");
}

uint32_t ReadSelection(uint32_t supported) {
    std::ifstream file(SelectionPath);
    std::string line;
    std::getline(file, line);
    if (!line.empty() && line.back() == 13) {
        line.pop_back();
    }
    uint32_t result = 0;
    std::stringstream fields(line);
    std::string field;
    while (std::getline(fields, field, ',')) {
        for (const auto& [name, pack] : PackNames) {
            if ((pack & supported) && field == name) {
                result = EnablePack(result, pack);
                break;
            }
        }
    }
    return result;
}

bool WriteSelection(uint32_t selection) {
    std::string text;
    for (const auto& [name, pack] : PackNames) {
        if ((selection & pack) == 0) {
            continue;
        }
        if (!text.empty()) {
            text += ',';
        }
        text += name;
    }
    if (text.empty()) {
        text = "none";
    }
    const std::string staged = std::string(SelectionPath) + ".next";
    std::ofstream output(staged, std::ios::trunc);
    output << text << '\n';
    output.close();
    std::error_code error;
    if (output.good()) {
        std::filesystem::rename(staged, SelectionPath, error);
        if (!error) {
            return true;
        }
    }
    std::filesystem::remove(staged, error);
    return false;
}

} // namespace

bool BuildMountPlan(std::vector<Mount>& mounts) {
    if (!OsFileExists(MarkerPath)) {
        return false;
    }

    for (auto& mount : mounts) {
        std::replace(mount.slot.begin(), mount.slot.end(), char(92), '/');
    }
    // Discard stale copies before selecting archives, even if a pack is missing.
    mounts.erase(std::remove_if(mounts.begin(), mounts.end(), [](const Mount& mount) {
        return SStrCmpI(mount.slot.c_str(), "Data/patch-L.MPQ", STORM_MAX_STR) == 0;
    }), mounts.end());

    std::vector<Mount> managed;
    uint32_t supported = CorePacks;
    for (const auto& archive : Archives) {
        std::string slot = std::string("Data/") + archive.slot;
        std::string path = archive.profile ? std::string(ProfilePath) + archive.name : slot;
        if (!archive.profile && !OsFileExists(path.c_str())) {
            path = std::string(ParkedPath) + archive.name;
        }
        if (!OsFileExists(path.c_str())) {
            if (archive.required & OptionalArchives) {
                continue;
            }
            s_status = "An optional patch archive is missing.";
            return false;
        }
        supported |= archive.required;
        managed.push_back({std::move(slot), std::move(path), archive.required, archive.excluded});
    }

    mounts.erase(std::remove_if(mounts.begin(), mounts.end(), [&](const Mount& mount) {
        return std::any_of(managed.begin(), managed.end(), [&](const Mount& entry) {
            return SStrCmpI(entry.slot.c_str(), mount.slot.c_str(), STORM_MAX_STR) == 0;
        });
    }), mounts.end());
    mounts.insert(mounts.end(), managed.begin(), managed.end());
    std::stable_sort(mounts.begin(), mounts.end(), [](const Mount& first, const Mount& second) {
        const bool firstPlain = IsPlainPatch(first.slot);
        const bool secondPlain = IsPlainPatch(second.slot);
        if (firstPlain || secondPlain) {
            return firstPlain && !secondPlain;
        }
        return SStrCmpI(first.slot.c_str(), second.slot.c_str(), STORM_MAX_STR) < 0;
    });
    s_supported = supported;
    // The launcher normally seeds this file during setup. Support a managed
    // installation that has no selection yet. An existing file, including
    // an empty file or "none", always belongs to the player.
    if (OsFileExists(SelectionPath)) {
        s_active = s_requested = ReadSelection(s_supported);
    } else {
        s_active = s_requested = FirstLaunchPacks & s_supported;
        if (!WriteSelection(s_active)) s_status = "The initial graphics packs could not be saved.";
    }
    s_available = true;
    s_rules.clear();
    return true;
}

void RegisterArchive(SArchive* archive, const Mount& mount) {
    if (s_available && (mount.required || mount.excluded)) {
        s_rules.push_back({archive, mount.required, mount.excluded});
    }
}

void FinishMounts() {
    if (s_available) {
        SFile::SetAssetPackArchiveRules(s_rules.data(), s_rules.size());
        SFile::SetAssetPackSelection(s_active);
    }
}

bool Available() { return s_available; }
uint32_t Supported() { return s_supported; }
uint32_t Active() { return s_active; }
uint32_t Requested() { return s_requested; }
const char* Status() { return s_status; }

bool Request(uint32_t pack, bool enabled) {
    if (!s_available || pack == 0 || (pack & (pack - 1)) || (pack & s_supported) != pack) {
        return false;
    }
    if (!ClntObjMgrGetActivePlayerObj()) {
        s_status = "Enter the world to change graphics packs.";
        return false;
    }
    s_requested = enabled ? EnablePack(s_requested, pack) : s_requested & ~pack;
    return true;
}

// Swaps the pack-dependent tables and reloads models; CenturionPackRefresh.cpp.
bool Refresh(uint32_t previous, uint32_t requested);

// Called from the world update loop after pending asset reads finish.
bool ApplyPending() {
    if (s_requested == s_active || !ClntObjMgrGetActivePlayerObj()) {
        return false;
    }
    const uint32_t requested = s_requested;
    if (!Refresh(s_active, requested)) {
        s_requested = s_active;
        s_status = "The patch change could not be applied.";
        return false;
    }
    s_active = requested;
    s_status = WriteSelection(requested) ? "" : "The graphics pack selection could not be saved.";
    return true;
}

} // namespace CenturionGraphicsPacks
