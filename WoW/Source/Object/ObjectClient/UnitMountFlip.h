#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITMOUNTFLIP_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITMOUNTFLIP_H

class C3Vector;
class CGUnit_C;

// The Acrobatics shirt enchant on a mount. Mounts have no flip animation, so the whole mount is turned over with its
// rider, once, in mid-jump. Only what this client draws: like the flips on foot, every client rolls its own.
namespace UnitMountFlip {
    // Whether this jump flips: as often as a night elf's own jump does. For a jump on foot too.
    bool Roll(const CGUnit_C& unit);
    // A jump begins.
    void Start(CGUnit_C& unit);
    // Turns the mount, whose place in the world has just been set.
    void Apply(CGUnit_C& unit, float elapsed);
    bool Active(const CGUnit_C& unit);
    // How far round the mount is, 0 to 1.
    float Turn(const CGUnit_C& unit);
    // The name does not go round with the mount. False: no flip, the name is where it always is.
    bool NamePosition(const CGUnit_C& unit, C3Vector& position);
}

#endif
