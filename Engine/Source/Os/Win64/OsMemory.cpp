#if defined(WOWDECOMP_ARCH_64)

#include <cstdint>
#include <windows.h>
#include "Engine/Source/Os/OsMemory.h"

static const uintptr_t s_nearRange = 0x60000000;

void* OsAllocNear(const void* anchor, size_t size) {
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    uintptr_t granularity = info.dwAllocationGranularity;
    uintptr_t bytes = (size + granularity - 1) & ~(granularity - 1);
    uintptr_t center = reinterpret_cast<uintptr_t>(anchor);
    uintptr_t minimum = reinterpret_cast<uintptr_t>(info.lpMinimumApplicationAddress);
    uintptr_t maximum = reinterpret_cast<uintptr_t>(info.lpMaximumApplicationAddress);

    if (center > minimum + s_nearRange) {
        minimum = center - s_nearRange;
    }

    if (center + s_nearRange < maximum) {
        maximum = center + s_nearRange;
    }

    auto scan = [&](uintptr_t address, uintptr_t limit) -> void* {
        MEMORY_BASIC_INFORMATION region;

        while (address < limit && VirtualQuery(reinterpret_cast<void*>(address), &region, sizeof(region))) {
            uintptr_t base = reinterpret_cast<uintptr_t>(region.BaseAddress);
            uintptr_t end = base + region.RegionSize;

            if (region.State == MEM_FREE) {
                uintptr_t first = base > address ? base : address;
                uintptr_t candidate = (first + granularity - 1) & ~(granularity - 1);

                if (candidate < end && candidate < limit && bytes <= end - candidate && bytes <= limit - candidate) {
                    if (void* ptr = VirtualAlloc(reinterpret_cast<void*>(candidate), bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) {
                        return ptr;
                    }
                }
            }
            address = end;
        }

        return nullptr;
    };

    if (void* ptr = scan(center, maximum)) {
        return ptr;
    }

    // VirtualQuery walks forward through free space. Querying one byte below a
    // boundary can report a single page and make a backwards scan very slow.
    return scan(minimum, center);
}

void OsFreeNear(void* ptr) {
    if (ptr) {
        VirtualFree(ptr, 0, MEM_RELEASE);
    }
}

#endif
