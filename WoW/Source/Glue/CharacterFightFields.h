#ifndef WOW_SOURCE_GLUE_CHARACTERFIGHTFIELDS_H
#define WOW_SOURCE_GLUE_CHARACTERFIGHTFIELDS_H

#include <cstdint>
#include "Engine/Source/Tempest/C3Vector.h"

// Claude FIGHT: the places the fight behind the character screen can be at.
namespace CharacterFightFields {

enum Kind { KIND_ARATHI = 1, KIND_WARSONG, KIND_ARENA, KIND_COUNT };

struct Field {
    const char* name;
    Kind kind;
    int32_t map;
    C3Vector middle;                        // its height need only be roughly right: the ground is looked for
    float sides[2];                         // the way from the middle to where each team comes from
    float base;                             // how far that is, in yards
    bool flag;                              // one to be taken in the middle
};

// The middles and sides of the arenas are those of the realm's start places (battleground_template).
// Looked at and left out: Ruins of Lordaeron (its slime is a flat green slab here), the Nerubian Arena (the camera ends up
// at a wall), Blade's Edge Remastered and the Twisting Nether (no ground to speak of), Inventor's Library (all white).
inline const Field FIELDS[] = {
    // The blacksmith's flag. The first team comes from the north, the second from the south.
    {"Arathi Basin", KIND_ARATHI, 529, C3Vector(977.0156f, 1046.616f, -44.809f), {0.0f, 3.49f}, 38.0f, true},
    {"Warsong Gulch", KIND_WARSONG, 489, C3Vector(1227.0f, 1476.0f, 308.0f), {0.08f, 3.22f}, 40.0f, false},
    {"Nagrand Arena", KIND_ARENA, 559, C3Vector(4056.5f, 2919.8f, 13.0f), {1.99f, 5.14f}, 34.0f, false},
    {"Blade's Edge Arena", KIND_ARENA, 562, C3Vector(6238.8f, 262.3f, 2.0f), {0.45f, 3.6f}, 36.0f, false},
    {"Dalaran Sewers", KIND_ARENA, 617, C3Vector(1291.8f, 791.2f, 7.1f), {0.4f, 3.54f}, 34.0f, false},
    {"Ring of Valor", KIND_ARENA, 618, C3Vector(763.5f, -284.5f, 28.3f), {1.57f, 4.71f}, 30.0f, false},
    {"Tol'Viron Arena", KIND_ARENA, 980, C3Vector(-10714.0f, 429.5f, 24.4f), {-0.02f, 3.12f}, 38.0f, false},
    {"Tiger's Peak", KIND_ARENA, 1134, C3Vector(566.9f, 633.4f, 380.7f), {0.0f, 3.14f}, 38.0f, false},
    {"Coliseum of Past Echoes", KIND_ARENA, 982, C3Vector(8078.3f, -2750.4f, 1134.6f), {3.14f, 0.0f}, 36.0f, false},
    {"Maldraxxus Coliseum", KIND_ARENA, 984, C3Vector(2853.9f, 2253.4f, 3259.9f), {4.71f, 1.57f}, 38.0f, false},
    {"Nagrand Arena Remastered", KIND_ARENA, 985, C3Vector(-2043.5f, 6654.0f, 12.2f), {2.06f, 5.2f}, 34.0f, false},
    {"Guardian's Hall", KIND_ARENA, 1007, C3Vector(536.5f, 805.9f, 0.5f), {4.71f, 1.57f}, 36.0f, false},
    {"Spark of the Creator", KIND_ARENA, 1008, C3Vector(497.9f, 802.0f, 0.9f), {1.57f, 4.71f}, 34.0f, false},
    {"Baradin Hold", KIND_ARENA, 1401, C3Vector(-1232.3f, 984.8f, 121.0f), {0.81f, 3.95f}, 38.0f, false},
    {"Obelisk of the Stars", KIND_ARENA, 1402, C3Vector(-9259.3f, -1550.1f, 68.0f), {1.51f, 4.65f}, 38.0f, false},
    {"Black Rook Hold", KIND_ARENA, 1504, C3Vector(1422.4f, 1261.2f, 32.6f), {3.41f, 0.27f}, 34.0f, false},
    {"Ashamane's Fall", KIND_ARENA, 1552, C3Vector(3543.7f, 5536.9f, 327.0f), {1.5f, 4.64f}, 38.0f, false},
    {"Amphitheater of Anguish", KIND_ARENA, 1684, C3Vector(5780.3f, -2992.5f, 274.0f), {0.43f, 3.57f}, 28.0f, false},
    {"Eye of Eternity", KIND_ARENA, 1616, C3Vector(754.3f, 1300.9f, 268.0f), {0.79f, 3.93f}, 38.0f, false},
    {"Gamesman's Hall", KIND_ARENA, 1532, C3Vector(-11080.7f, -1876.2f, 229.6f), {2.24f, 5.39f}, 32.0f, false},
};

inline constexpr int32_t FIELD_COUNT = sizeof(FIELDS) / sizeof(FIELDS[0]);

}

#endif
