#ifndef WOW_SOURCE_CENTURION_GRAPHICS_PACKS_H
#define WOW_SOURCE_CENTURION_GRAPHICS_PACKS_H

#include <cstdint>
#include <string>
#include <vector>

struct SArchive;

namespace CenturionGraphicsPacks {

enum Pack : uint32_t {
    HD_Creatures = 1 << 0,
    HD_Textures = 1 << 1,
    HD_Spells = 1 << 2,
    HD_Battlegrounds = 1 << 3,
    // Bit 4 was used by the retired HD Interface pack.
    HD_Players = 1 << 5,
    Alt_World = 1 << 6,
    Forever_Weather = 1 << 7,
    Forever_Skyboxes = 1 << 8,
};

struct Mount {
    std::string slot;
    std::string path;
    uint32_t required = 0;
    uint32_t excluded = 0;
};

bool BuildMountPlan(std::vector<Mount>& mounts);
void RegisterArchive(SArchive* archive, const Mount& mount);
void FinishMounts();
void ApplyRealmPlayerModels(uint32_t selection);
bool Available();
uint32_t Supported();
uint32_t Active();
uint32_t Requested();
bool Request(uint32_t pack, bool enabled);
bool ApplyPending();
void VerifyStartupSelections();
void TraceStartup(const char* stage);
const char* Status();

} // namespace CenturionGraphicsPacks

#endif
