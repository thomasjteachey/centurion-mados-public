#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHT_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHT_H

// Claude FIGHT: an account's characters fight each other at a battleground or in an arena, behind the character screen.
// Nothing of it exists anywhere but in this client: a fight of the realm's own bots (WoW/Source/Playerbot: what they cast,
// at whom, and where they run) with the map (CharacterFightMap), the ground (CharacterFightGround), models dressed like the
// characters (CharacterFightLooks) and the game's own spell effects (CharacterFightScene). Made-up fighters fill the two
// teams. The camera follows the character selected in the list.
namespace CharacterFight {
    void Register();
    void Unregister();

    // What the player has chosen for the character screen; false if this client cannot show the fight.
    bool Choose(bool wanted);

    // Every frame of the character screen that shows it; false if it cannot go on, and Choose says no from then on.
    bool Idle();

    // Every frame of the login screen: the map is read and the fighters are dressed behind it already, so that the fight is
    // there at once when the character screen opens.
    void Ahead();

    // The list of characters is another one now, or about to be.
    void Changed();

    // The map and everybody in it are gone afterwards.
    void Stop();

    // For the self-test's clock: a character begins to leave the world, or the world is gone.
    void Leaving(bool gone);

    // How many stand on the field, and for the self-test what has happened there.
    int Standing();
    const char* Report();

    // The self-test looks at the whole field from outside: how far from the middle, from where and how high. 0 ends it.
    void Overlook(float away, float from, float up);
}

#endif
