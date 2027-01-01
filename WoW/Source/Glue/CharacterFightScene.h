#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHTSCENE_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHTSCENE_H

#include <cstdint>
#include "Engine/Source/Tempest/C3Vector.h"

class C44Matrix;
class CM2Model;
class CM2Scene;
class CMapEntity;

// Claude FIGHT: what CharacterFight puts into its map besides the fighters: missiles, the flag, and the lights a spell
// puts on hands and chests. Models in the scene and nothing else; nobody else knows of them.
namespace CharacterFightScene {
    // A model with its place in the map. It is drawn from its first Move on.
    struct Thing {
        CM2Model* model;
        CMapEntity* entity;
    };

    enum Kind { KIND_FIGHTER, KIND_MISSILE, KIND_FLAG, KIND_OBJECT, KIND_SOLID };

    // The number by which the world asks for the model of one that is KIND_SOLID (CharacterFightObjects).
    inline constexpr uint64_t SOLID = 0x5F0000C1A0DE0001;

    // Everything from here on goes into a scene of its own instead of the world's, whose owner draws it: for the screen over
    // the Gurubashi Arena (WorldClient/ArenaStage.cpp). nullptr: the world again.
    void Into(CM2Scene* scene);
    CM2Scene* Scene();

    // Owns the model it is given; both are gone after Remove.
    Thing Add(CM2Model* model);
    Thing Add(const char* file);
    void Move(Thing& thing, const C44Matrix& to, Kind kind);
    void Remove(Thing& thing);

    // Not to be seen any more until its next Move.
    void TakeOut(Thing& thing);

    // How one of the game's own spells looks. Nothing in it is needed: a spell this client does not have shows nothing.
    struct Spell {
        int32_t precastKit;
        int32_t castKit;
        int32_t impactKit;
        int32_t stateKit;           // for as long as somebody is under it
        int32_t channelKit;
        const char* missile;
        float missileScale;
    };

    Spell Find(int32_t spellID);

    // The animation of a kit, or the other one.
    uint32_t AnimationOf(int32_t kit, uint32_t otherwise);

    // Puts a kit's lights on a character for some seconds. By the key they can be taken off again before.
    void Show(CM2Model* on, int32_t kit, float seconds, int32_t key = 0);
    void Hide(CM2Model* on, int32_t key);

    // Lets what is there with a key go on for some seconds more, without beginning anew; false if there is nothing.
    bool Prolong(CM2Model* on, int32_t key, float seconds);

    // Loads what a spell will need, which otherwise comes too late for what is over in half a second, and keeps it until Forget.
    // Only for a stage: both are called while it is set, and Forget before it goes.
    void Ready(int32_t spellID);
    void Forget();

    // How many states have gone from their beginning into their hold so far, for the self-test.
    int32_t Held();

    // How many lights there are, and how many of them only burn out.
    uint32_t Lights(uint32_t* over);

    // Whether any of them is on it.
    bool Shines(const CM2Model* on);

    // For the self-test too: the first light on it that draws a trail (a ribbon) behind it, by its model's file name, or null.
    const char* Trail(const CM2Model* on);

    // Takes everything off it that is on it now.
    void Hide(CM2Model* on);
    void Idle(float elapsed);
}

#endif
