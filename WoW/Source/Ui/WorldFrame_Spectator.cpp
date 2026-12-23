#include "WorldFrame.h"
#include "Engine/Source/Os/TimeManager.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Camera.h"

namespace {
    CGPlayer_C* GetActivePlayer() {
        return static_cast<CGPlayer_C*>(ClntObjMgrObjectPtr(
            ClntObjMgrGetActivePlayer(), TYPEMASK_PLAYER, __FILE__, __LINE__));
    }

    bool IsCenturionSpectator(CGPlayer_C* player) {
        // The realm applies Spectator Speed and UNIT_FLAG_NON_ATTACKABLE to replay viewers.
        constexpr int32_t spectatorSpeedAura = 1557;
        constexpr uint32_t nonAttackable = 0x2;
        return player && (player->m_unit->m_unitFieldFlags & nonAttackable) &&
            player->HasAuraBySpellId(spectatorSpeedAura) && !player->IsCommentatorUberOrInArena();
    }
}

bool CGWorldFrame::CanUseSpectatorFollow() const {
    return this->m_camera && IsCenturionSpectator(GetActivePlayer());
}

void CGWorldFrame::StartSpectatorFollow(WOWGUID target) {
    if (!target || target == ClntObjMgrGetActivePlayer()) {
        return;
    }

    this->m_spectatorTarget = target;
    this->m_spectatorLanding = false;
    this->m_spectatorStoppedByMove = false;
    this->UpdateSpectatorFollow(GetActivePlayer());
}

void CGWorldFrame::StopSpectatorFollowForMovement() {
    if (!this->m_spectatorTarget || this->m_spectatorLanding) {
        return;
    }

    // The addon asks the server to land the viewer at the watched unit.
    this->m_spectatorLandingStart = OsGetAsyncTimeMs();
    this->m_spectatorLanding = true;
    this->m_spectatorStoppedByMove = true;
}

void CGWorldFrame::RestoreSpectatorCamera() {
    if (!this->m_spectatorCameraTarget) {
        return;
    }

    if (this->m_camera->m_ignoreFacingRefs > 0) {
        this->m_camera->DecIgnoreFacing();
    }

    if (this->m_camera->m_targetGUID == this->m_spectatorCameraTarget) {
        CGPlayer_C* player = GetActivePlayer();
        if (player && !player->IsCommentatorUberOrInArena()) {
            this->SetCameraTarget(player, 0);
        }
    }

    this->m_spectatorCameraTarget = {};
}

void CGWorldFrame::ResetSpectatorFollow() {
    this->RestoreSpectatorCamera();
    this->m_spectatorTarget = {};
    this->m_spectatorLanding = false;
    this->m_spectatorStoppedByMove = false;
    this->ArmSpectatorClicks(false);
}

WOWGUID CGWorldFrame::GetSpectatorFollowTarget() const {
    return this->m_spectatorLanding ? WOWGUID{} : this->m_spectatorTarget;
}

bool CGWorldFrame::TakeSpectatorMoveStop() {
    bool stopped = this->m_spectatorStoppedByMove;
    this->m_spectatorStoppedByMove = false;
    return stopped;
}

void CGWorldFrame::ArmSpectatorClicks(bool armed) {
    this->m_spectatorClicksArmed = armed;
    if (!armed) {
        this->m_spectatorClick = {};
    }
}

WOWGUID CGWorldFrame::TakeSpectatorClick() {
    WOWGUID clicked = this->m_spectatorClick;
    this->m_spectatorClick = {};
    return clicked;
}

bool CGWorldFrame::QueueSpectatorClick(WOWGUID target) {
    if (!this->m_spectatorClicksArmed || !target || target == ClntObjMgrGetActivePlayer() ||
        !this->CanUseSpectatorFollow() || !ClntObjMgrObjectPtr(target, TYPEMASK_PLAYER, __FILE__, __LINE__)) {
        return false;
    }

    this->m_spectatorClick = target;
    return true;
}

void CGWorldFrame::UpdateSpectatorFollow(CGPlayer_C* player) {
    if (!this->m_spectatorTarget) {
        return;
    }

    if (!IsCenturionSpectator(player)) {
        this->ResetSpectatorFollow();
        return;
    }

    auto* target = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(
        this->m_spectatorTarget, TYPEMASK_UNIT, __FILE__, __LINE__));

    if (this->m_spectatorLanding) {
        constexpr uint32_t landingTimeoutMs = 1500;
        constexpr float landingDistanceSquared = 4.0f * 4.0f;
        if (!target || OsGetAsyncTimeMs() - this->m_spectatorLandingStart >= landingTimeoutMs ||
            (target->GetPosition() - player->GetPosition()).SquaredMag() <= landingDistanceSquared) {
            this->RestoreSpectatorCamera();
            this->m_spectatorTarget = {};
            this->m_spectatorLanding = false;
            return;
        }
    }

    if (!target) {
        // Replay seek can remove an actor and recreate it under the same GUID.
        this->RestoreSpectatorCamera();
        return;
    }

    if (this->m_camera->m_targetGUID != this->m_spectatorTarget) {
        this->SetCameraTarget(target, 0);
    }

    if (!this->m_spectatorCameraTarget || this->m_camera->m_ignoreFacingRefs <= 0) {
        this->m_camera->IncIgnoreFacing();
    }

    this->m_spectatorCameraTarget = this->m_spectatorTarget;
}
