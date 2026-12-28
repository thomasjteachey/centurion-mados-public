#include "WoW/Source/Object/ObjectClient/SwingGuard.h"

#include <chrono>

#include "WoW/Source/Net/Types.h"
#include "WoW/Source/Object/ObjectClient/SwingGuardCore.h"

static SwingGuardCore s_core;

// The windows are down to one frame long, which the client's own millisecond clock is too coarse for.
static double NowMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void SwingGuard::OnMessage(uint32_t msgId) {
    switch (msgId) {
        case SMSG_ATTACKER_STATE_UPDATE:
        case SMSG_SPELL_START:
        case SMSG_SPELL_GO:
        case SMSG_SPELL_NON_MELEE_DAMAGE_LOG:
            s_core.OnCombatMessage(NowMs());
            break;

        default:
            break;
    }
}

bool SwingGuard::Drop(const CM2Model* model, uint32_t boneId, uint32_t torsoBoneId, uint32_t sequenceId) {
    SwingGuardCore::Track track = SwingGuardCore::Track::Other;

    if (boneId == 0xFFFFFFFF) {
        track = SwingGuardCore::Track::Body;
    } else if (boneId == torsoBoneId) {
        track = SwingGuardCore::Track::Torso;
    }

    return s_core.Drop(model, track, sequenceId, NowMs());
}
