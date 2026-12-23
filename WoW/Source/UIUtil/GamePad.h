#pragma once

class CGInputControl;
class CGUnit_C;

namespace GamePad {
void RegisterCVars();
void RegisterScriptFunctions();
void UnregisterScriptFunctions();
void Update(CGInputControl& input, CGUnit_C* mover, float elapsed);
void Reset(CGInputControl& input, bool dispatchReleases = false);
}
