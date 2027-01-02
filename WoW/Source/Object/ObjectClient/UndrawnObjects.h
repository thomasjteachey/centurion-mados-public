#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNDRAWNOBJECTS_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNDRAWNOBJECTS_H

// Claude UNDRAWN: once in a while the flags and the buffs of a battleground are not to be seen for a whole match, although the
// realm has sent them. Twice a second this looks at those near the player. One that should be drawn and is not for some
// seconds goes into Logs\UndrawnObjects.log with the step at which its drawing ends, and its model is loaded anew.
//
// The log also has when this client was told of each of them and when they went: one that is not in there at all never
// came. It goes on over several starts of the client, so that nothing is lost when the game is closed.
namespace UndrawnObjects {
    void RegisterScripts();
    // CGWorldFrame::OnWorldUpdate.
    void Frame();
    // The world is left: the next one has other objects.
    void Leave();
}

#endif
