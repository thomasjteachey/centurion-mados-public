#include "WoW/Source/Object/ObjectClient/BodyShape.h"
#include <algorithm>
#include <cstdlib>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Model2/M2Cloth.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Model2/M2Soft.h"
#include "WoW/Source/Object/ObjectClient/Object_C.h"
#include "WoW/Source/Object/ObjectClient/Unit_C.h"
#include "WoW/Source/Object/Types.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/Ui/ScriptEvents.h"

// Claude SOFT: see BodyShape.h.

namespace {

struct Setting {
    const char* name;
    const char* help;
    std::atomic<float>* value;
    CVar* cvar;
};

Setting s_settings[] = {
    {"chestSize", "Claude SOFT: chest size of the female characters: 0 = as the model is, 1 = the largest", &M2SoftSettings::s_chest, nullptr},
    {"chestJiggle", "Claude SOFT: how much the female characters' chest moves by itself: 0 = off, 1 = the most", &M2SoftSettings::s_chestJiggle, nullptr},
    {"bulgeSize", "Claude SOFT: trouser bulge of the male characters, which moves slightly: 0 = as the model is, 1 = the largest", &M2SoftSettings::s_bulge, nullptr},
};

float Clamped(float value) {
    return value > 0.0f ? std::min(value, 1.0f) : 0.0f;        // not a number: off
}

bool Changed(CVar*, const char*, const char* value, void* arg) {
    static_cast<Setting*>(arg)->value->store(Clamped(value ? static_cast<float>(atof(value)) : 0.0f));
    return true;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only. MadosQABodyShape(unit): parts, how far each is from where the body holds it (yd), and how many of
// the mesh's sections name one. nil: no such unit, or a model without any.
int32_t Script_QaBodyShape(lua_State* L) {
    const char* token = lua_tolstring(L, 1, nullptr);
    WOWGUID guid;
    CGUnit_C* unit = nullptr;

    if (token && Script_GetGUIDFromToken(token, guid, false)) {
        unit = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__));
    }

    const CM2Model* model = unit ? unit->m_worldModel : nullptr;

    if (!model || !(model->m_fFlags & 1) || !model->m_shared || !model->m_shared->m_clothRig || !model->m_soft) {
        lua_pushnil(L);
        return 1;
    }

    const M2SoftRig& rig = model->m_shared->m_clothRig->m_soft;
    const M2Data* data = model->m_shared->m_data;
    const M2SkinProfile* skin = model->m_shared->m_skinData;
    uint32_t sections = 0;

    for (uint32_t i = 0; rig.m_count && i < skin->m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin->m_skinSections[i];
        sections += data->m_boneCombos[section.m_boneComboIndex + section.m_boneCount - 1] == data->m_bones.m_count + rig.m_count - 1;
    }

    lua_pushnumber(L, rig.m_count);
    lua_pushnumber(L, model->m_soft->Away(0));
    lua_pushnumber(L, model->m_soft->Away(1));
    lua_pushnumber(L, sections);
    return 4;
}
#endif

}

void BodyShape::RegisterCVars() {
    for (Setting& setting : s_settings) {
        if (!setting.cvar) {
            setting.cvar = CVar::Register(setting.name, setting.help, 1, "0", &Changed, CATEGORY_GRAPHICS, false, &setting, false);
        }

        // What the settings file had, which need not have come through the callback.
        if (setting.cvar) {
            setting.value->store(Clamped(setting.cvar->m_floatValue));
        }
    }
}

void BodyShape::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQABodyShape", &Script_QaBodyShape);
#endif
}
