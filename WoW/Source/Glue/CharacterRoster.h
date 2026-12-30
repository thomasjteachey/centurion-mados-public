#ifndef WOW_SOURCE_GLUE_CHARACTERROSTER_H
#define WOW_SOURCE_GLUE_CHARACTERROSTER_H

class CharacterSelectionDisplay;
class CM2Model;

// Claude ROSTER: what the character screen shows, chosen in the game's Interface Options and read when the character
// screens open. In the battleground group an account's characters stand together at a battleground's flag, the selected
// one in front. Selecting another makes it walk to the front while the one that stood there takes its place. The room is
// the frame's background model (UI_FlagRoom* and UI_Group*, built by tc-lplus tools/loginscene/flagroom.py and
// groupplaces.py); without it, or on the classic screen, one character stands before its race's own background.
namespace CharacterRoster {
    void Register();
    void Unregister();

    // Reads the options: the screens keep what they were until they open again.
    void Choose();

    // The list is about to be emptied or read again.
    void Reset();

    // The background for the whole list ("FlagRoomHorde"), or null for the selected character's own.
    const char* Room();

    // Whether the group stands on the screen now, and how many of it are loaded.
    bool Shown();
    int Standing();

    // The selected character is built and stands at the model's first attachment.
    void OnShowCharacter(int index);

    // Every frame of the character screen: loads the others one by one, walks, and moves the camera.
    void Idle();

    // The character a model of the group belongs to.
    CharacterSelectionDisplay* Owner(const CM2Model* model);
}

#endif
