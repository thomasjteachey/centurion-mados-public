#pragma once

class CGInputControl;
class CGUnit_C;
namespace CombatInput {
struct Interact;
}

namespace GamePad {
void RegisterCVars();
void RegisterScriptFunctions();
void UnregisterScriptFunctions();
void Update(CGInputControl& input, CGUnit_C* mover, float elapsed);
void Reset(CGInputControl& input, bool dispatchReleases = false);
// Whether a pad is in use right now, and what its interact button would use (Ui/CombatInput.cpp
// keeps Forever's soft interact for the keyboard and follows the pad's while one is in use).
bool Active();
void SoftInteract(CombatInput::Interact& interact);
}
