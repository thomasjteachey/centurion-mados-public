#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_SWINGGUARD_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_SWINGGUARD_H

#include <cstdint>

class CM2Model;

// Centurion: melee swings that a spell animation wiped out in the same frame, and swings shown twice
// while moving. The rules and where they come from are in SwingGuardCore.h. Main thread only.
namespace SwingGuard {
    // Every message from the server; the ones about attacks and spells are remembered.
    void OnMessage(uint32_t msgId);

    // True when the animation must not start on this bone of a unit's own model.
    bool Drop(const CM2Model* model, uint32_t boneId, uint32_t torsoBoneId, uint32_t sequenceId);
}

#endif
