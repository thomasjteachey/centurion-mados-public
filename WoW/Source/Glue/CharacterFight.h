#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHT_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHT_H

// Claude FIGHT: an account's characters fight each other over the flag at Arathi Basin's blacksmith, behind the
// character screen. Nothing of it exists anywhere but in this client: it is a little game of its own with the map
// (CharacterFightMap), the ground (CharacterFightGround), models dressed like the characters (CharacterFightLooks) and
// the game's own spell effects (CharacterFightScene). Made-up fighters fill the two teams. The camera follows the
// character selected in the list.
namespace CharacterFight {
    void Register();
    void Unregister();

    // What the player has chosen for the character screen; false if this client cannot show the fight.
    bool Choose(bool wanted);

    // Every frame of the character screen that shows it; false if it cannot go on, and Choose says no from then on.
    bool Idle();

    // The list of characters is another one now, or about to be.
    void Changed();

    // The map and everybody in it are gone afterwards.
    void Stop();

    // How many stand on the field, and for the self-test what has happened there.
    int Standing();
    const char* Report();
}

#endif
