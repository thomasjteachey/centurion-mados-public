#ifndef WOW_SOURCE_GLUE_CHARACTERROSTER_H
#define WOW_SOURCE_GLUE_CHARACTERROSTER_H

class CharacterSelectionDisplay;
class CM2Model;

// Claude ROSTER: on the character screen an account's characters stand together in a Warsong flag room, the selected
// one in front. Selecting another makes it walk to the front while the one that stood there takes its place. The room
// is the frame's background model (UI_FlagRoomHorde / UI_FlagRoomAlliance, built by tc-lplus tools/loginscene/
// flagroom.py); without it, or with characterGroup 0, the screen shows one character before its race's own background.
namespace CharacterRoster {
    void Register();
    void Unregister();

    // The list is about to be emptied or read again.
    void Reset();

    // The background for the whole list ("FlagRoomHorde"), or null for the selected character's own.
    const char* Room();

    // Whether the group stands on the screen now.
    bool Shown();

    // The selected character is built and stands at the model's first attachment.
    void OnShowCharacter(int index);

    // Every frame of the character screen: loads the others one by one, walks, and moves the camera.
    void Idle();

    // The character a model of the group belongs to.
    CharacterSelectionDisplay* Owner(const CM2Model* model);
}

#endif
