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

CVar* s_jiggle = nullptr;

float Clamped(float value) {
    return value > 0.0f ? std::min(value, 1.0f) : 0.0f;        // not a number: off
}

bool Changed(CVar*, const char*, const char* value, void*) {
    M2SoftSettings::s_jiggle.store(Clamped(value ? static_cast<float>(atof(value)) : 0.0f));
    return true;
}

#ifdef MADOS_DEV_CLIENT_AUTOMATION
// Self-test harness only. MadosQABodyShape(unit[, size]): parts, how far each is from where the body holds it (yd), how many
// of the mesh's sections name one, and the size, 0 to 1. nil: no such unit, or a model without any. With a size, shows the
// unit at it, on this client only.
int32_t Script_QaBodyShape(lua_State* L) {
    const char* token = lua_tolstring(L, 1, nullptr);
    WOWGUID guid;
    CGUnit_C* unit = nullptr;

    if (token && Script_GetGUIDFromToken(token, guid, false)) {
        unit = static_cast<CGUnit_C*>(ClntObjMgrObjectPtr(guid, TYPEMASK_UNIT, __FILE__, __LINE__));
    }

    CM2Model* model = unit ? unit->m_worldModel : nullptr;

    if (!model || !(model->m_fFlags & 1) || !model->m_shared || !model->m_shared->m_clothRig || !model->m_soft) {
        lua_pushnil(L);
        return 1;
    }

    if (lua_isnumber(L, 2)) {
        model->m_bodyShape.store(Clamped(static_cast<float>(lua_tonumber(L, 2))));
    }

    const M2SoftRig& rig = model->m_shared->m_clothRig->m_soft;
    const M2Data* data = model->m_shared->m_data;
    const M2SkinProfile* skin = model->m_shared->m_skinData;
    uint32_t sections = 0;

    for (uint32_t i = 0; rig.m_count && i < skin->m_skinSections.m_count; i++) {
        const M2SkinSection& section = skin->m_skinSections[i];
        const uint32_t last = data->m_boneCombos[section.m_boneComboIndex + section.m_boneCount - 1];
        sections += last >= data->m_bones.m_count && last < data->m_bones.m_count + rig.Slots();
    }

    lua_pushnumber(L, rig.m_count);
    lua_pushnumber(L, model->m_soft->Away(0));
    lua_pushnumber(L, model->m_soft->Away(1));
    lua_pushnumber(L, sections);
    lua_pushnumber(L, model->m_bodyShape.load());
    return 5;
}
#endif

}

void BodyShape::RegisterCVars() {
    if (!s_jiggle) {
        s_jiggle = CVar::Register("bodyJiggle", "Claude SOFT: how much the body shapes characters were made with move by themselves: 0 = off, 1 = the most", 1, "0.5", &Changed, CATEGORY_GRAPHICS, false, nullptr, false);
    }

    // What the settings file had, which need not have come through the callback.
    if (s_jiggle) {
        M2SoftSettings::s_jiggle.store(Clamped(s_jiggle->m_floatValue));
    }
}

void BodyShape::RegisterScripts() {
#ifdef MADOS_DEV_CLIENT_AUTOMATION
    FrameScript_RegisterFunction("MadosQABodyShape", &Script_QaBodyShape);
#endif
}
