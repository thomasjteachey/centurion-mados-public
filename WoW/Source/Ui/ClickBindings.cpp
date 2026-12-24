#include "WoW/Source/Ui/ClickBindings.h"
#include <cfloat>
#include <cstdio>
#include <vector>
#include "Engine/Source/Event/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/GameUI.h"
#include "WoW/Source/Ui/PetInfo.h"
#include "WoW/Source/Ui/ScriptEvents.h"
#include "WoW/Source/Ui/SpellBookFrame.h"
#include "WoW/Source/Ui/TalentInfo.h"
#include "WoW/Source/Ui/UIBindings.h"
#include "WoW/Source/Ui/UIMacros.h"

namespace ClickBindings {
namespace {
// Mouse buttons are LeftButton, RightButton, MiddleButton and Button4..Button31, as a frame's
// OnClick names them; stored as 1..31.
constexpr uint32_t kMaxButton = 31;
// MakeModifiers() bits.
constexpr uint32_t kShift = 0x1;
constexpr uint32_t kCtrl = 0x2;
constexpr uint32_t kAlt = 0x4;
constexpr uint32_t kAllModifiers = kShift | kCtrl | kAlt;
constexpr uint32_t kMaxBindingsPerProfile = 256;

struct Binding {
    int32_t type;
    // Spell and PetAction: the spell ID. Macro: the macro ID. Interaction: an InteractionType.
    uint32_t action;
    uint32_t button;
    uint32_t modifiers;
};

struct Profile {
    bool saved = false;
    std::vector<Binding> bindings;
};

Profile s_profiles[MAX_TALENT_GROUPS];
bool s_tutorialShown;

const Binding kDefaultProfile[] = {
    { Interaction, Target, 1, 0 },
    { Interaction, OpenContextMenu, 2, 0 },
};

uint32_t ButtonFromName(const char* name) {
    if (!name) {
        return 0;
    }
    if (!SStrCmpI(name, "LeftButton", STORM_MAX_STR)) {
        return 1;
    }
    if (!SStrCmpI(name, "RightButton", STORM_MAX_STR)) {
        return 2;
    }
    if (!SStrCmpI(name, "MiddleButton", STORM_MAX_STR)) {
        return 3;
    }
    if (!SStrCmpI(name, "Button", 6) && name[6] >= '1' && name[6] <= '9') {
        const uint32_t button = static_cast<uint32_t>(SStrToInt(name + 6));
        return button <= kMaxButton ? button : 0;
    }
    return 0;
}

const char* ButtonName(uint32_t button, char* buffer, uint32_t size) {
    switch (button) {
        case 1:
            return "LeftButton";
        case 2:
            return "RightButton";
        case 3:
            return "MiddleButton";
        default:
            SStrPrintf(buffer, size, "Button%u", button);
            return buffer;
    }
}

Profile& CurrentProfile() {
    uint32_t group = CGTalentInfo::GetActiveTalentGroup(0);
    if (group >= MAX_TALENT_GROUPS) {
        group = 0;
    }
    return s_profiles[group];
}

uint32_t CurrentCount() {
    const Profile& profile = CurrentProfile();
    return profile.saved ? static_cast<uint32_t>(profile.bindings.size())
                         : static_cast<uint32_t>(sizeof(kDefaultProfile) / sizeof(kDefaultProfile[0]));
}

const Binding& CurrentAt(uint32_t index) {
    const Profile& profile = CurrentProfile();
    return profile.saved ? profile.bindings[index] : kDefaultProfile[index];
}

// The binding a click with these modifiers runs. A click that has no binding of its own falls
// back to the button's unmodified binding when that is Target or Open Context Menu, so that
// Shift-clicking a unit frame keeps targeting it, as the stock frames do ("*type1").
const Binding* Find(uint32_t button, uint32_t modifiers) {
    if (!button) {
        return nullptr;
    }
    const Binding* plain = nullptr;
    for (uint32_t i = 0; i < CurrentCount(); i++) {
        const Binding& binding = CurrentAt(i);
        if (binding.button != button) {
            continue;
        }
        if (binding.modifiers == modifiers) {
            return &binding;
        }
        if (!binding.modifiers && binding.type == Interaction) {
            plain = &binding;
        }
    }
    return plain;
}

bool IsValid(const Binding& binding) {
    if (!binding.button || binding.button > kMaxButton || (binding.modifiers & ~kAllModifiers)) {
        return false;
    }
    switch (binding.type) {
        case Spell:
        case PetAction:
        case Macro:
            return binding.action != 0;
        case Interaction:
            return binding.action == Target || binding.action == OpenContextMenu;
        default:
            return false;
    }
}

void SaveCharacter() {
    CGUIBindings::SaveClickBindings(BINDING_SET_CHARACTER);
}

void WriteLine(HOSFILE file, const char* line) {
    uint32_t written;
    OsWriteFile(file, line, static_cast<uint32_t>(SStrLen(line)), &written);
}

// Where a bound spell goes: a unit token, or (Centurion's squad frames have no unit token for
// an enemy squad's members) the name of a unit in sight.
bool ResolveTarget(const char* token, WOWGUID& target) {
    if (Script_GetGUIDFromToken(token, target, false)) {
        return true;
    }
    if (!token || !*token) {
        return false;
    }
    target = CGGameUI::ClosestObjectMatch(token, TYPEMASK_UNIT, 0, 1, FLT_MAX, 0);
    return target != WOWGUID();
}

void CastBound(uint32_t spellId, bool petSpell, const WOWGUID& target) {
    if (!petSpell) {
        const int32_t slot = GetSpellSlot(static_cast<int32_t>(spellId), 0);
        if (slot >= 0) {
            CGSpellBook::CastSpell(slot, 0, target);
        }
        return;
    }
    const int32_t slot = GetSpellSlot(static_cast<int32_t>(spellId), 1);
    if (slot >= 0) {
        CGSpellBook::CastSpell(slot, 1, target);
        return;
    }
    ::PetAction* action = CGPetInfo::FindSpellByID(static_cast<int32_t>(spellId));
    if (action) {
        CGPetInfo::SendPetAction(*action, target, 0);
    }
}

uint32_t ModifiersArg(lua_State* L, int32_t index) {
    return static_cast<uint32_t>(lua_tonumber(L, index)) & kAllModifiers;
}

// MakeModifiers(): the modifier keys held right now, as the number bindings are stored with.
int32_t Script_MakeModifiers(lua_State* L) {
    uint32_t modifiers = 0;
    if (CGGameUI::IsKeyDown(KEY_LSHIFT) || CGGameUI::IsKeyDown(KEY_RSHIFT)) {
        modifiers |= kShift;
    }
    if (CGGameUI::IsKeyDown(KEY_LCONTROL) || CGGameUI::IsKeyDown(KEY_RCONTROL)) {
        modifiers |= kCtrl;
    }
    if (CGGameUI::IsKeyDown(KEY_LALT) || CGGameUI::IsKeyDown(KEY_RALT)) {
        modifiers |= kAlt;
    }
    lua_pushnumber(L, modifiers);
    return 1;
}

// GetStringFromModifiers(modifiers): "ALT-CTRL-SHIFT", the order key bindings are written in.
int32_t Script_GetStringFromModifiers(lua_State* L) {
    const uint32_t modifiers = ModifiersArg(L, 1);
    char text[32] = "";
    if (modifiers & kAlt) {
        SStrPack(text, "ALT", sizeof(text));
    }
    if (modifiers & kCtrl) {
        SStrPack(text, text[0] ? "-CTRL" : "CTRL", sizeof(text));
    }
    if (modifiers & kShift) {
        SStrPack(text, text[0] ? "-SHIFT" : "SHIFT", sizeof(text));
    }
    lua_pushstring(L, text);
    return 1;
}

// C_ClickBindings.CanSpellBeClickBound(spellID): anything that can be cast.
int32_t Script_CanSpellBeClickBound(lua_State* L) {
    SpellRec spell;
    const int32_t spellId = static_cast<int32_t>(lua_tonumber(L, 1));
    const bool bindable = spellId > 0 && g_spellDB.GetRecord(spellId, &spell) && !(spell.m_attributes & 0x40);
    lua_pushboolean(L, bindable);
    return 1;
}

// C_ClickBindings.GetBindingType(button, modifiers)
int32_t Script_GetBindingType(lua_State* L) {
    const Binding* binding = Find(ButtonFromName(lua_tolstring(L, 1, nullptr)), ModifiersArg(L, 2));
    lua_pushnumber(L, binding ? binding->type : None);
    return 1;
}

// C_ClickBindings.GetEffectiveInteractionButton(button, modifiers): the button whose stock
// action (the frame's "type1" / "type2" attributes) is the interaction bound to this click.
int32_t Script_GetEffectiveInteractionButton(lua_State* L) {
    const char* name = lua_tolstring(L, 1, nullptr);
    const Binding* binding = Find(ButtonFromName(name), ModifiersArg(L, 2));
    if (binding && binding->type == Interaction) {
        lua_pushstring(L, binding->action == Target ? "LeftButton" : "RightButton");
    } else if (name) {
        lua_pushstring(L, name);
    } else {
        lua_pushnil(L);
    }
    return 1;
}

// C_ClickBindings.ExecuteBinding(targetToken, button, modifiers)
int32_t Script_ExecuteBinding(lua_State* L) {
    // Casting is for the client's own UI only, as with CastSpellByName.
    if (!CGGameUI::CanPerformAction(1)) {
        return 0;
    }
    const char* token = lua_tolstring(L, 1, nullptr);
    const char* buttonName = lua_tolstring(L, 2, nullptr);
    const uint32_t button = ButtonFromName(buttonName);
    const uint32_t modifiers = ModifiersArg(L, 3);
    const Binding* binding = Find(button, modifiers);
    if (!binding || binding->modifiers != modifiers || !ClntObjMgrGetActivePlayerObj()) {
        return 0;
    }
    if (binding->type == Macro) {
        MACRONODE* macro = CGUIMacros::GetMacroByID(binding->action);
        if (macro) {
            CGUIMacros::RunMacro(macro, buttonName);
        }
    } else if (binding->type == Spell || binding->type == PetAction) {
        WOWGUID target;
        if (ResolveTarget(token, target)) {
            CastBound(binding->action, binding->type == PetAction, target);
        }
    }
    return 0;
}

// C_ClickBindings.GetProfileInfo(): the current profile, without what the character can no
// longer use (an unlearned spell, a deleted macro).
int32_t Script_GetProfileInfo(lua_State* L) {
    lua_createtable(L, static_cast<int32_t>(CurrentCount()), 0);
    int32_t count = 0;
    for (uint32_t i = 0; i < CurrentCount(); i++) {
        const Binding& binding = CurrentAt(i);
        uint32_t action = binding.action;
        if (binding.type == Macro) {
            const int32_t index = CGUIMacros::GetMacroIndexByID(binding.action);
            if (index < 0) {
                continue;
            }
            action = static_cast<uint32_t>(index) + 1;
        } else if (binding.type == Spell && !HasSpell(static_cast<int32_t>(binding.action), 0)) {
            continue;
        }
        char buffer[16];
        lua_createtable(L, 0, 4);
        lua_pushnumber(L, binding.type);
        lua_setfield(L, -2, "type");
        lua_pushnumber(L, action);
        lua_setfield(L, -2, "actionID");
        lua_pushstring(L, ButtonName(binding.button, buffer, sizeof(buffer)));
        lua_setfield(L, -2, "button");
        lua_pushnumber(L, binding.modifiers);
        lua_setfield(L, -2, "modifiers");
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

// C_ClickBindings.SetProfileByInfo(infoVec)
int32_t Script_SetProfileByInfo(lua_State* L) {
    if (lua_type(L, 1) != LUA_TTABLE) {
        luaL_error(L, "Usage: C_ClickBindings.SetProfileByInfo(infoVec)");
        return 0;
    }
    std::vector<Binding> bindings;
    const uint32_t count = static_cast<uint32_t>(lua_objlen(L, 1));
    for (uint32_t i = 1; i <= count && bindings.size() < kMaxBindingsPerProfile; i++) {
        lua_rawgeti(L, 1, static_cast<int32_t>(i));
        if (lua_type(L, -1) == LUA_TTABLE) {
            Binding binding;
            lua_getfield(L, -1, "type");
            binding.type = static_cast<int32_t>(lua_tonumber(L, -1));
            lua_getfield(L, -2, "actionID");
            binding.action = static_cast<uint32_t>(lua_tonumber(L, -1));
            lua_getfield(L, -3, "button");
            binding.button = ButtonFromName(lua_tolstring(L, -1, nullptr));
            lua_getfield(L, -4, "modifiers");
            binding.modifiers = static_cast<uint32_t>(lua_tonumber(L, -1));
            lua_settop(L, -5);
            if (binding.type == Macro) {
                const uint32_t index = binding.action - 1;
                binding.action = index < sizeof(CGUIMacros::m_sortedMacros) / sizeof(CGUIMacros::m_sortedMacros[0])
                    ? CGUIMacros::m_sortedMacros[index] : 0;
            }
            bool taken = false;
            for (const Binding& other : bindings) {
                taken = taken || (other.button == binding.button && other.modifiers == binding.modifiers);
            }
            if (IsValid(binding) && !taken) {
                bindings.push_back(binding);
            }
        }
        lua_settop(L, -2);
    }
    Profile& profile = CurrentProfile();
    profile.saved = true;
    profile.bindings.swap(bindings);
    SaveCharacter();
    return 0;
}

// C_ClickBindings.ResetCurrentProfile()
int32_t Script_ResetCurrentProfile(lua_State* L) {
    Profile& profile = CurrentProfile();
    profile.saved = false;
    profile.bindings.clear();
    SaveCharacter();
    return 0;
}

// C_ClickBindings.GetTutorialShown()
int32_t Script_GetTutorialShown(lua_State* L) {
    lua_pushboolean(L, s_tutorialShown);
    return 1;
}

// C_ClickBindings.SetTutorialShown()
int32_t Script_SetTutorialShown(lua_State* L) {
    if (!s_tutorialShown) {
        s_tutorialShown = true;
        CGUIBindings::SaveClickBindings(BINDING_SET_ACCOUNT);
    }
    return 0;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only: ClickBindingsQARun(code) runs Lua as the client's own code, so a
// scenario can press a unit frame or a spellbook button the way a hardware click does. Returns
// the error message when the code fails.
int32_t Script_QARun(lua_State* L) {
    const char* code = lua_tolstring(L, 1, nullptr);
    if (!code) {
        return 0;
    }
    const char* taint = lua_tainted;
    const int closure = lua_taintedclosure;
    lua_tainted = nullptr;
    lua_taintedclosure = 0;
    const bool failed = luaL_loadstring(L, code) || lua_pcall(L, 0, 0, 0);
    lua_taintedclosure = closure;
    lua_tainted = taint;
    return failed ? 1 : 0;
}
#endif

const luaL_Reg kNamespace[] = {
    { "CanSpellBeClickBound", Script_CanSpellBeClickBound },
    { "ExecuteBinding", Script_ExecuteBinding },
    { "GetBindingType", Script_GetBindingType },
    { "GetEffectiveInteractionButton", Script_GetEffectiveInteractionButton },
    { "GetProfileInfo", Script_GetProfileInfo },
    { "GetTutorialShown", Script_GetTutorialShown },
    { "ResetCurrentProfile", Script_ResetCurrentProfile },
    { "SetProfileByInfo", Script_SetProfileByInfo },
    { "SetTutorialShown", Script_SetTutorialShown },
};
}

void RegisterScriptFunctions() {
    lua_State* L = FrameScript_GetContext();
    lua_createtable(L, 0, sizeof(kNamespace) / sizeof(kNamespace[0]));
    for (const luaL_Reg& entry : kNamespace) {
        lua_pushcfunction(L, entry.func);
        lua_setfield(L, -2, entry.name);
    }
    lua_setglobal(L, "C_ClickBindings");
    FrameScript_RegisterFunction("MakeModifiers", Script_MakeModifiers);
    FrameScript_RegisterFunction("GetStringFromModifiers", Script_GetStringFromModifiers);
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("ClickBindingsQARun", Script_QARun);
#endif
}

void UnregisterScriptFunctions() {
    FrameScript_UnregisterFunction("C_ClickBindings");
    FrameScript_UnregisterFunction("MakeModifiers");
    FrameScript_UnregisterFunction("GetStringFromModifiers");
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_UnregisterFunction("ClickBindingsQARun");
#endif
}

void BeginLoad(BINDING_SET set) {
    if (set == BINDING_SET_ACCOUNT) {
        s_tutorialShown = false;
    } else if (set == BINDING_SET_CHARACTER) {
        for (Profile& profile : s_profiles) {
            profile.saved = false;
            profile.bindings.clear();
        }
    }
}

bool LoadLine(BINDING_SET set, const char* text) {
    if (set == BINDING_SET_ACCOUNT) {
        if (SStrCmpI(text, "clickbindtutorial ", 18)) {
            return false;
        }
        s_tutorialShown = SStrToInt(text + 18) != 0;
        return true;
    }
    if (set != BINDING_SET_CHARACTER) {
        return false;
    }
    if (!SStrCmpI(text, "clickprofile ", 13)) {
        const uint32_t group = static_cast<uint32_t>(SStrToInt(text + 13));
        if (group < MAX_TALENT_GROUPS) {
            s_profiles[group].saved = true;
        }
        return true;
    }
    if (SStrCmpI(text, "clickbind ", 10)) {
        return false;
    }
    uint32_t group = 0;
    Binding binding = {};
    if (std::sscanf(text + 10, "%u %d %u %u %u", &group, &binding.type, &binding.action, &binding.button, &binding.modifiers) == 5
        && group < MAX_TALENT_GROUPS && IsValid(binding) && s_profiles[group].bindings.size() < kMaxBindingsPerProfile) {
        s_profiles[group].saved = true;
        s_profiles[group].bindings.push_back(binding);
    }
    return true;
}

void Save(BINDING_SET set, HOSFILE file) {
    char line[128];
    if (set == BINDING_SET_ACCOUNT) {
        if (s_tutorialShown) {
            WriteLine(file, "clickbindtutorial 1\r\n");
        }
        return;
    }
    if (set != BINDING_SET_CHARACTER) {
        return;
    }
    for (uint32_t group = 0; group < MAX_TALENT_GROUPS; group++) {
        const Profile& profile = s_profiles[group];
        if (!profile.saved) {
            continue;
        }
        SStrPrintf(line, sizeof(line), "clickprofile %u\r\n", group);
        WriteLine(file, line);
        for (const Binding& binding : profile.bindings) {
            SStrPrintf(line, sizeof(line), "clickbind %u %d %u %u %u\r\n", group, binding.type, binding.action, binding.button, binding.modifiers);
            WriteLine(file, line);
        }
    }
}

void ReplaceSpell(uint32_t oldSpellId, uint32_t newSpellId) {
    bool changed = false;
    for (Profile& profile : s_profiles) {
        for (Binding& binding : profile.bindings) {
            if ((binding.type == Spell || binding.type == PetAction) && binding.action == oldSpellId) {
                binding.action = newSpellId;
                changed = true;
            }
        }
    }
    if (changed) {
        SaveCharacter();
    }
}
}
