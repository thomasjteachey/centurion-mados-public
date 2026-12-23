#include "CenturionMovement.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <vector>
#include <windows.h>

#include "DoubleJumpSurface.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "WoW/Source/Object/Movement.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/WorldClient/World.h"

namespace {
    class SurfaceFile final : public DoubleJump::Reader {
    public:
        explicit SurfaceFile(FILE* file) : m_file(file) {}
        ~SurfaceFile() override { std::fclose(m_file); }

        bool Read(uint32_t offset, void* dst, uint32_t size) override {
            return _fseeki64(m_file, offset, SEEK_SET) == 0 && std::fread(dst, 1, size, m_file) == size;
        }

    private:
        FILE* m_file;
    };

    DoubleJump::Surface& SurfaceForMap(uint32_t mapId) {
        // All calls run on the movement thread. The reader holds only the current map.
        static DoubleJump::Surface surface;
        static auto loadedMap = std::numeric_limits<uint32_t>::max();
        if (mapId == loadedMap) {
            return surface;
        }

        loadedMap = mapId;
        surface.Clear();
        wchar_t executable[32768];
        const auto length = GetModuleFileNameW(nullptr, executable, static_cast<DWORD>(std::size(executable)));
        if (!length || length == std::size(executable)) {
            return surface;
        }

        wchar_t filename[16];
        swprintf_s(filename, L"%03u.djs", mapId);
        const auto path = std::filesystem::path(executable).parent_path() / L"doublejump" / filename;
        if (FILE* file = _wfopen(path.c_str(), L"rb")) {
            if (_fseeki64(file, 0, SEEK_END) == 0) {
                const auto size = _ftelli64(file);
                if (size > 0 && size <= std::numeric_limits<uint32_t>::max()) {
                    surface.Open(new SurfaceFile(file), static_cast<uint32_t>(size), 12);
                    if (surface.Loaded() && surface.MapId() != mapId) {
                        surface.Clear();
                    }
                    return surface;
                }
            }
            std::fclose(file);
        }

        return surface;
    }

    bool LegitColumn(DoubleJump::Surface& surface, float x, float y, float z) {
        // A rail may support the player's footprint even when the centre ray misses.
        constexpr float footprint = 0.4f;
        constexpr float offsets[][2] = {{0, 0}, {footprint, 0}, {-footprint, 0}, {0, footprint}, {0, -footprint}};
        constexpr uint32_t groundFlags = 0x100111;
        float ground = -std::numeric_limits<float>::infinity();

        for (const auto& offset : offsets) {
            const C3Vector top(x + offset[0], y + offset[1], z + 0.25f);
            const C3Vector bottom(top.x, top.y, z - 250.0f);
            C3Vector hit;
            float fraction = 1.0f;
            if (World::Intersect(top, bottom, &hit, &fraction, groundFlags, nullptr)) {
                ground = std::max(ground, hit.z);
            }
        }

        return std::isfinite(ground) && surface.IsLegitGround(x, y, ground);
    }

    // Match the regular Centurion client's circular collision profile.
    constexpr float bodyDistance = 1.5f;
    constexpr float bodyHeight = 1.4f;
    constexpr float slideFriction = 0.5f;
    constexpr float penetrationDeadband = 0.12f;
    constexpr float maxSeparation = 0.04f;

    float Dot(const C2Vector& a, const C2Vector& b) {
        return a.x * b.x + a.y * b.y;
    }

    C2Vector BodyNormal(const C2Vector& offset, float distance) {
        if (distance <= 1e-6f) {
            return {1.0f, 0.0f};
        }
        return {offset.x / distance, offset.y / distance};
    }

    float InwardComponent(const C2Vector& move, const C2Vector& normal) {
        const float x = move.x * normal.x;
        const float y = move.y * normal.y;
        constexpr float roundingError = 4.0f * std::numeric_limits<float>::epsilon();
        return x + y < -(std::abs(x) + std::abs(y)) * roundingError ? x + y : 0.0f;
    }

    void SlideAlongBody(C2Vector& move, const C2Vector& normal) {
        const float inward = InwardComponent(move, normal);
        if (inward < 0.0f) {
            move.x = (move.x - normal.x * inward) * slideFriction;
            move.y = (move.y - normal.y * inward) * slideFriction;
        }
    }

    void SweepBody(const C2Vector& from, const C2Vector& centre, const C2Vector& move,
                   float moveSquared, float& fraction, C2Vector& normal) {
        const C2Vector offset(from.x - centre.x, from.y - centre.y);
        const float inward = InwardComponent(move, offset);
        if (inward == 0.0f) {
            return;
        }

        // Resolve ordinary contact from the current position, as the regular
        // client does. Sweep the inner edge to keep long steps from tunneling
        // without clamping every first touch at the outer edge of the body.
        constexpr float sweepDistance = bodyDistance - penetrationDeadband;
        const float outside = Dot(offset, offset) - sweepDistance * sweepDistance;
        float enter = 0.0f;
        if (outside > 0.0f) {
            const float discriminant = inward * inward - moveSquared * outside;
            if (discriminant <= 0.0f) {
                return;
            }
            enter = (-inward - std::sqrt(discriminant)) / moveSquared;
        }
        if (enter < 0.0f || enter >= fraction) {
            return;
        }

        const C2Vector contact(offset.x + enter * move.x, offset.y + enter * move.y);
        fraction = enter;
        normal = BodyNormal(contact, std::sqrt(Dot(contact, contact)));
    }

    bool IsExcluded(CGUnit_C& unit) {
        return unit.m_unit->m_unitFieldHealth == 0 || unit.HasAuraBySpellId(8326) || unit.HasAuraBySpellId(90218);
    }

    bool IsOwnedBy(const CGUnit_C& unit, WOWGUID owner) {
        return unit.m_unit->m_unitFieldSummonedby == owner || unit.m_unit->m_unitFieldCreatedby == owner;
    }

    struct BodySearch {
        CGUnit_C& mover;
        const C3Vector& position;
        float reachSquared;
        bool mutualAll;
        bool mutualEnemies;
        std::vector<C2Vector> blockers;
        float nearestSquared;
        C2Vector nearestOffset{0.0f, 0.0f};
    };

    int32_t CollectBlockingBody(WOWGUID guid, void* data) {
        auto& search = *static_cast<BodySearch*>(data);
        const auto moverGuid = search.mover.m_obj->m_guid;
        if (guid == moverGuid) {
            return 1;
        }

        auto* other = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__));
        if (!other) {
            return 1;
        }

        const auto otherPosition = other->GetPosition();
        const C2Vector offset(search.position.x - otherPosition.x, search.position.y - otherPosition.y);
        const float distanceSquared = Dot(offset, offset);
        if (std::abs(search.position.z - otherPosition.z) >= bodyHeight ||
            distanceSquared > search.reachSquared) {
            return 1;
        }

        const bool blocks = search.mutualAll || other->HasAuraBySpellId(90211) || other->HasAuraBySpellId(90213)
            || ((search.mutualEnemies || other->HasAuraBySpellId(90210) || other->HasAuraBySpellId(90212))
                && search.mover.UnitReaction(other) <= 1);
        if (blocks && !IsExcluded(*other) && !IsOwnedBy(*other, moverGuid) && !IsOwnedBy(search.mover, guid)) {
            search.blockers.emplace_back(otherPosition);
            if (distanceSquared < search.nearestSquared) {
                search.nearestSquared = distanceSquared;
                search.nearestOffset = offset;
            }
        }
        return 1;
    }
}

bool CenturionMovement::PrepareAirJump(uint32_t mapId, const C3Vector& position) {
    auto& surface = SurfaceForMap(mapId);
    surface.Focus(position.x, position.y);
    return surface.Loaded();
}

bool CenturionMovement::ClipAirJump(uint32_t mapId, const C3Vector& position, C3Vector& move) {
    if (move.x == 0.0f && move.y == 0.0f) {
        return false;
    }

    auto& surface = SurfaceForMap(mapId);
    const float z = std::max(position.z, position.z + move.z);
    if (surface.Loaded() && (LegitColumn(surface, position.x + move.x, position.y + move.y, z) ||
                             !LegitColumn(surface, position.x, position.y, z))) {
        // A jump that started over forbidden ground must be able to leave that column.
        return false;
    }

    move.x = 0.0f;
    move.y = 0.0f;
    return true;
}

void CenturionMovement::ClipUnitMovement(CMovement_C& movement, C3Vector& move) {
    auto& mover = *movement.m_unit;
    const WOWGUID localPlayer = ClntObjMgrGetActivePlayer();
    if (!localPlayer || !(mover.m_obj->m_type & TYPEMASK_PLAYER) || movement.m_transportGuid ||
        IsExcluded(mover)) {
        return;
    }

    const C2Vector requested(move.x, move.y);
    const float requestedSquared = Dot(requested, requested);
    const bool isLocal = mover.m_obj->m_guid == localPlayer;
    if (requestedSquared == 0.0f && !isLocal) {
        return;
    }

    const float reach = bodyDistance + std::sqrt(requestedSquared) + 1.0f;
    BodySearch search{mover, movement.m_position, reach * reach,
                      mover.HasAuraBySpellId(90213), mover.HasAuraBySpellId(90212), {}, reach * reach};
    ClntObjMgrEnumVisibleObjects(CollectBlockingBody, &search);
    if (search.blockers.empty()) {
        return;
    }

    const float distance = std::sqrt(search.nearestSquared);
    const float signedDistance = distance - bodyDistance;
    const auto nearestNormal = BodyNormal(search.nearestOffset, distance);
    C2Vector remaining = requested;
    if (signedDistance <= 0.0f) {
        SlideAlongBody(remaining, nearestNormal);
    }

    C2Vector current(movement.m_position);
    C2Vector travelled(0.0f, 0.0f);
    for (int i = 0; i < 3; ++i) {
        const float remainingSquared = Dot(remaining, remaining);
        if (remainingSquared < 1e-10f) {
            break;
        }

        float fraction = 1.0f;
        C2Vector normal(0.0f, 0.0f);
        for (const auto& blocker : search.blockers) {
            SweepBody(current, blocker, remaining, remainingSquared, fraction, normal);
        }
        if (fraction == 1.0f) {
            break;
        }

        const float dx = remaining.x * fraction;
        const float dy = remaining.y * fraction;
        current.x += dx;
        current.y += dy;
        travelled.x += dx;
        travelled.y += dy;
        remaining.x -= dx;
        remaining.y -= dy;
        SlideAlongBody(remaining, normal);
    }

    C2Vector allowed(travelled.x + remaining.x, travelled.y + remaining.y);
    const float allowedSquared = Dot(allowed, allowed);
    if (allowedSquared > requestedSquared && allowedSquared > 1e-12f) {
        const float scale = std::sqrt(requestedSquared / allowedSquared);
        allowed.x *= scale;
        allowed.y *= scale;
    }

    // Correct a real overlap on the local player without fighting remote positions.
    if (isLocal && signedDistance < -penetrationDeadband) {
        const float separation = std::min(-signedDistance, maxSeparation);
        allowed.x += nearestNormal.x * separation;
        allowed.y += nearestNormal.y * separation;
    }

    if (requestedSquared > 1e-12f && Dot(allowed, requested) < 0.0f) {
        const float length = std::sqrt(requestedSquared);
        const C2Vector heading(requested.x / length, requested.y / length);
        const float backward = Dot(allowed, heading);
        allowed.x -= heading.x * backward;
        allowed.y -= heading.y * backward;
    }

    move.x = allowed.x;
    move.y = allowed.y;
}
