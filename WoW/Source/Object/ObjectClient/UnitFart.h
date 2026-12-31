#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITFART_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITFART_H

#include <cstdint>

struct WOWGUID;

// Claude GESTURE: /fart. EmotesText.dbc gives it only its words; the rest is ours, and every client that hears of the emote
// (SMSG_TEXT_EMOTE) does it for itself:
//   - whoever stands has a pose of its own for it (Engine/Source/Model2/M2Gesture.h). Who starts to move, fight, cast, sit
//     or mount up leaves it at once. A shape without two arms and two legs squats as if it had landed from a jump;
//   - a small green cloud, where the behind was at that moment. It belongs to the place, not to the unit: it stays there
//     for some seconds and thins out while the unit walks away.
namespace UnitFart {
    void RegisterScripts();
    // Somebody near did a text emote. Any but /fart is ignored.
    void OnTextEmote(const WOWGUID& guid, uint32_t emote);
    // Once a frame, when the units have moved.
    void Update();
}

#endif
