#ifndef WOW_SOURCE_WORLDCLIENT_GEARPAINTING_H
#define WOW_SOURCE_WORLDCLIENT_GEARPAINTING_H

#include "WoW/Source/Object/WGUID.h"

// Gear paint, the part that knows the world: whose armor is painted and how (told by the realm), the brush
// on the model in the paint window, and the way to the realm and back. The picture itself is in
// WoW/Common/ComponentCore/GearPaint.h, the window in CenturionGearPaint.lua, the rules on the realm.
namespace GearPainting {
// Every frame in the world.
void Update();
// A new map: the realm tells again who near by is painted.
void Reset();
// True: the message was for the painting alone and no Lua needs to see it.
bool OnAddonMessage(const char* prefix, const char* message, WOWGUID sender);
void RegisterScriptFunctions();
void UnregisterScriptFunctions();
}

#endif
