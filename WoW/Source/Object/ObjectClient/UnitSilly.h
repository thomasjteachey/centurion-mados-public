#ifndef WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITSILLY_H
#define WOW_SOURCE_OBJECT_OBJECTCLIENT_UNITSILLY_H

#include <cstdint>
#include "WoW/Source/Object/WGUID.h"

class ATTACKROUNDINFO;
class CGUnit_C;
class SpellRec;

// Claude SILLY: everybody moves like a clown (Engine M2Silly.h), on this screen only. CVar sillyMovement: 0 = off,
// 1 = bodies of jelly, 2 = silly running and fighting, 3 = both. The nearest ones have it, and their mounts; names stay
// steady, and the dead fall as they always do.
namespace UnitSilly {
    void RegisterCVars();
    void RegisterScripts();
    // Before the scene animates.
    void PreAnimate(CGUnit_C* unit);
    void OnSwing(const WOWGUID& attacker);                                                              // a swing begins
    void OnRound(CGUnit_C* victim, const ATTACKROUNDINFO& info);                                        // and lands
    void OnSpellGo(const WOWGUID& caster, const SpellRec& spell);
    void OnSpellDamage(const WOWGUID& victim, const WOWGUID& attacker, uint32_t damage, bool crit, bool periodic);
}

#endif
