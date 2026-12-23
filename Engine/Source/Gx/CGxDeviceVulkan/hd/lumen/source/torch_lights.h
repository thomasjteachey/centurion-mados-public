// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "effect_lights.h"
#include <string_view>

namespace HD::Lumen::Source {

// Moving lights with no halo. The shadow atlas redraws moving cubes every frame,
// so bound their cost and keep the nearest flames when the scene is crowded.
struct TorchLights {
    static constexpr int Max = 8;
    static constexpr uint32_t Kind = 0x30000000u;
    static constexpr bool IsTorch(uint32_t id) { return (id & 0xF0000000u) == Kind; }
    // LampSurfaces skips set bits. Only classes 2 and 3 (exterior and interior WMO) receive these.
    static constexpr uint32_t ExcludedClasses = 0x3Fu & ~((1u << 2) | (1u << 3));

    struct Entry {
        const void* owner;
        float distanceSquared;
        EffectLamp light;
    };
    Entry entries[Max]{};
    int count = 0, limit = 0;
    float gain = 0;

    constexpr void Begin(int budget = 0, float lampGain = 0) {
        count = 0;
        limit = lampGain > 0 ? std::clamp(budget, 0, Max) : 0;
        gain = lampGain;
    }

    // CM2Cache normalizes the model basename to lowercase and converts .mdx to .m2.
    static constexpr bool IsTorchModel(std::string_view name) {
        return name.substr(0, 14) == "club_1h_torch_";
    }

    constexpr bool Contains(const void* owner) const {
        for (int i = 0; i < count; ++i)
            if (entries[i].owner == owner) return true;
        return false;
    }

    constexpr void Offer(const void* owner, float distanceSquared, const EffectLamp& light) {
        if (!limit || !(distanceSquared >= 0 && distanceSquared <= kEffectFarthestYards * kEffectFarthestYards)
            || !(light.surfaceReach > 0) || Contains(owner)) return;
        int at = count;
        if (count == limit) {
            at = 0;
            for (int i = 1; i < count; ++i)
                if (entries[i].distanceSquared > entries[at].distanceSquared) at = i;
            if (distanceSquared >= entries[at].distanceSquared) return;
        } else {
            ++count;
        }
        entries[at] = {owner, distanceSquared, light};
    }
};

} // namespace HD::Lumen::Source

namespace HD::Lumen {
// Scene thread only. Prepared before AnimateST, then consumed by the WMO draw
// and opaque pass. Owner pointers are compared for identity only, never dereferenced.
inline Source::TorchLights heldTorches;
}
