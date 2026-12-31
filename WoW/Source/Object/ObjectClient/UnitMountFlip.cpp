#include "WoW/Source/Object/ObjectClient/UnitMountFlip.h"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <unordered_map>
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"

namespace {
// A jump on level ground lasts 830 ms.
constexpr uint32_t kFlipMs = 700;

struct Flip {
    uint32_t start;
    C3Vector name;      // from the unit to its name when the jump began
};

std::unordered_map<uint64_t, Flip> s_flips;
uint32_t s_oneIn = 256;

Flip* Find(const CGUnit_C& unit) {
    if (s_flips.empty() || !unit.m_mountModel) {
        return nullptr;
    }

    const auto found = s_flips.find(unit.m_obj->m_guid.m_guid);
    return found != s_flips.end() && OsGetAsyncTimeMs() - found->second.start < kFlipMs ? &found->second : nullptr;
}
}

bool UnitMountFlip::Roll() {
    return static_cast<uint32_t>(rand()) % s_oneIn == 0;
}

void UnitMountFlip::SetOdds(uint32_t oneIn) {
    s_oneIn = std::max(oneIn, 1u);
}

void UnitMountFlip::Start(CGUnit_C& unit) {
    CM2Model* mount = unit.m_mountModel;
    if (!mount || Find(unit) || mount->m_attachParent || !mount->IsLoaded(0, 0) || !mount->HasAttachment(0) || !unit.IsLeaping()) {
        return;
    }

    const uint32_t now = OsGetAsyncTimeMs();
    for (auto it = s_flips.begin(); it != s_flips.end();) {
        it = now - it->second.start >= kFlipMs ? s_flips.erase(it) : std::next(it);
    }

    const C3Vector name = unit.GetNamePosition();
    const C3Vector position = unit.GetPosition();
    s_flips.insert_or_assign(unit.m_obj->m_guid.m_guid,
        Flip{ now, C3Vector(name.x - position.x, name.y - position.y, name.z - position.z) });
}

bool UnitMountFlip::Active(const CGUnit_C& unit) {
    return Find(unit) != nullptr;
}

float UnitMountFlip::Turn(const CGUnit_C& unit) {
    const Flip* flip = Find(unit);
    if (!flip) {
        return 0.0f;
    }

    const float done = std::min(static_cast<float>(OsGetAsyncTimeMs() - flip->start) / kFlipMs, 1.0f);
    return done * done * (3.0f - 2.0f * done);
}

void UnitMountFlip::Apply(CGUnit_C& unit, float elapsed) {
    Flip* flip = Find(unit);
    if (!flip) {
        return;
    }

    // Landed early, on higher ground: finish quickly.
    if (!unit.IsLeaping()) {
        flip->start -= static_cast<uint32_t>(elapsed * 3000.0f);
    }

    const float turn = Turn(unit);
    if (turn <= 0.0f) {
        return;
    }

    CM2Model& mount = *unit.m_mountModel;
    const C3Vector saddle = mount.GetAttachmentPivot(0);
    C44Matrix transform = mount.m_worldTransform;
    transform.Translate(saddle);
    transform.RotateAroundY(turn * 6.2831855f);
    transform.Translate(C3Vector(-saddle.x, -saddle.y, -saddle.z));
    mount.SetWorldTransform(transform);
}

bool UnitMountFlip::NamePosition(const CGUnit_C& unit, C3Vector& position) {
    const Flip* flip = Find(unit);
    if (!flip) {
        return false;
    }

    position = unit.GetPosition() + flip->name;
    return true;
}
