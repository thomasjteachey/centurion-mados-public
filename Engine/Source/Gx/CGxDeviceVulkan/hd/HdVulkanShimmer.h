// SPDX-License-Identifier: GPL-3.0-or-later
// Claude PARTICLES: hdParticles 3, the hot air over fires and the turning air in portals. The particles say where it is
// (Engine/Source/Services/HdParticles.h NoteHeat); this moves the pixels of what stands behind it, before the bloom.
#pragma once
namespace HD::VulkanShimmer {
bool Init();
bool Shutdown();
// Round the after-spells point (HdVulkanBloom.cpp World): whether there is any this frame.
bool Begin();
void End();
}
