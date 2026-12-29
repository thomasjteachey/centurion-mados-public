#include "WarsongGhost.h"
#include "GameUI.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Tempest/CAaBox.h"
#include "Engine/Source/Tempest/CAaSphere.h"
#include "WoW/Common/CenturionClient.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/Object/ObjectClient/Types.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/InputControl.h"
#include "WoW/Source/WorldClient/Map.h"
#include "WoW/Source/WorldClient/World.h"
#include <cmath>
#include <cstring>

namespace WarsongGhost {
namespace {
// Like the missile trajectory preview, this is just a scene model. It has no
// unit, GUID, movement controller, nameplate, targeting or network traffic.
CCharacterComponent* runner = nullptr;
CMapEntity* entity = nullptr;
int lastAnimation = -1;
float lastRate = 0.0f;
float scale = 1.0f;

struct Sample {
    C3Vector position;
    float facing;
    float speed;
    uint32_t controls;
};

Sample launch{};
bool hasLaunch = false;

// Store movement actions only. Read directional intent separately because
// the mover can defer a stop or direction change until after landing.
Sample Snapshot(const CMovement_C& movement) {
    auto* input = CGInputControl::s_inputControl;
    uint32_t keys = input ? input->m_flags : 0;
    uint32_t controls = (keys >> 4) & 0x3F; // forward/back, strafe L/R, turn L/R
    if ((keys & 0x1000) || (keys & 3) == 3) { // auto-run or both mouse buttons
        controls |= 1;
    }
    if (keys & 0x2000001) { // turn bindings strafe while steering
        controls = (controls & 0xF) | ((controls & 0x30) >> 2);
    }
    if (movement.m_flags & MOVEMENTFLAG_WALKING) controls |= 64;
    if (movement.m_flags & MOVEMENTFLAG_FALLING) controls |= 128;
    return {movement.m_position, movement.m_facing, movement.m_currentSpeed, controls};
}

void OnJump(const CMovement_C& movement) {
    launch = Snapshot(movement);
    hasLaunch = true;
}

void PushSample(lua_State* L, const Sample& sample) {
    lua_pushnumber(L, sample.position.x);
    lua_pushnumber(L, sample.position.y);
    lua_pushnumber(L, sample.position.z);
    lua_pushnumber(L, sample.facing);
    lua_pushnumber(L, sample.speed);
    lua_pushnumber(L, sample.controls);
}

bool Create(CGPlayer_C* player) {
    auto* source = player->m_characterComponent;
    if (!source || !source->m_data.m_model || !source->m_data.m_model->m_shared) {
        return false;
    }

    ComponentData data;
    data.m_flags = 0;
    data.m_preferences = source->m_data.m_preferences;
    data.m_model = World::s_m2Scene->CreateModel(source->m_data.m_model->m_shared->m_fileName, 0);
    if (!data.m_model) {
        return false;
    }

    // Init takes ownership of the new model, even on validation failure.
    runner = CCharacterComponent::AllocComponent();
    if (!runner->Init(&data, nullptr)) {
        Clear();
        return false;
    }
    // Only copy clothing. Keep the silhouette clear of weapons and large attachments.
    for (int slot = ITEMSLOT_SHIRT; slot <= ITEMSLOT_TABARD; ++slot) {
        if (source->m_itemDisplayID[slot]) {
            runner->AddItem(static_cast<ITEM_SLOT>(slot), source->m_itemDisplayID[slot], 0);
        }
    }
    scale = player->GetTrueScale();
    return true;
}

bool Draw(CGPlayer_C* player, const C3Vector& position, float facing, int animation, float rate, float opacity) {
    if (!runner && !Create(player)) {
        return false;
    }

    CM2Model* model = runner->m_data.m_model;
    if (!model->IsLoaded(0, 0) || !runner->RenderPrep(0)) {
        return false;
    }

    if (lastAnimation != animation || lastRate != rate) {
        float sequenceRate = rate;
        if (animation == ANIM_RUN || animation == ANIM_WALK) {
            M2SequenceInfo info;
            info.Clear();
            model->GetSequenceInfo(animation, 0, info);
            if (std::fabs(info.m_moveSpeed) > 0.01f) {
                sequenceRate *= (animation == ANIM_WALK ? 2.5f : 7.0f) / std::fabs(info.m_moveSpeed);
            }
        }
        model->SetBoneSequence(0xFFFFFFFF, animation, 0, 0, sequenceRate, 1, 1);
        lastAnimation = animation;
        lastRate = rate;
    }
    model->m_diffuseTintR = 0.22f;
    model->m_diffuseTintG = 0.85f;
    model->m_diffuseTintB = 1.0f;
    model->m_emissiveTintG = 0.42f;
    model->m_emissiveTintB = 0.65f;
    model->m_fadeAlpha = opacity;
    model->SetWorldTransform(position, facing, scale);
    model->ForceAnimate();

    auto transform = model->m_worldTransform;
    if (!entity) {
        entity = CMap::ObjectCreateStaticEx(model, transform, nullptr, nullptr, 0, 0, __FILE__, __LINE__);
    }
    auto bounds = model->GetBoundingBox();
    auto sphere = model->GetBoundingSphere();
    CMap::ObjectUpdate(entity, transform, bounds, sphere, sphere.c, false, 0xFFFFFFFF);
    return true;
}
} // namespace

void Clear() {
    if (CMovement_C::s_localJumpObserver == OnJump) {
        CMovement_C::s_localJumpObserver = nullptr;
    }
    hasLaunch = false;
    if (entity) {
        World::ObjectDestroy(entity);
        entity = nullptr;
    }
    if (runner) {
        CCharacterComponent::FreeComponent(runner);
        runner = nullptr;
    }
    lastAnimation = -1;
}

int32_t Script(lua_State* L) {
    if (lua_isboolean(L, 1) || !CGGameUI::s_inWorld || CenturionClient::Build() != CenturionClient::EternityBuild ||
        ClntObjMgrGetMapID() != 489 || !CMap::bActive || !CMap::s_mapLight || !World::s_m2Scene) {
        Clear();
        return 0;
    }
    auto* player = ClntObjMgrGetActivePlayerObj();
    if (!player) {
        Clear();
        return 0;
    }
    if (lua_type(L, 1) == LUA_TSTRING) {
        const char* action = lua_tolstring(L, 1, nullptr);
        if (std::strcmp(action, "record") == 0) {
            Clear();
            CMovement_C::s_localJumpObserver = OnJump;
        } else if (std::strcmp(action, "sample") != 0 || CMovement_C::s_localJumpObserver != OnJump) {
            return 0;
        }
        const auto& movement = player->m_movementData;
        PushSample(L, Snapshot(movement));
        if (!hasLaunch) return 6;
        hasLaunch = false;
        PushSample(L, launch);
        lua_pushnumber(L, movement.m_fallTimeMs);
        return 13;
    }
    auto here = player->GetPosition();
    if (!lua_gettop(L)) {
        lua_pushnumber(L, here.x);
        lua_pushnumber(L, here.y);
        lua_pushnumber(L, here.z);
        lua_pushnumber(L, player->GetFacing());
        lua_pushnumber(L, player->m_movementData.m_collisionRadius);
        lua_pushnumber(L, player->m_movementData.m_runSpeed);
        return 6;
    }

    // Keep Lua inputs out of the scene graph unless they describe a local,
    // finite pose. Only allow the animation states used by the drills.
    const int animations[] = { ANIM_STAND, ANIM_RUN, ANIM_JUMP_START, ANIM_JUMP, ANIM_FALL, ANIM_JUMP_END, ANIM_WALK };
    float args[7];
    for (int i = 0; i < 7; ++i) {
        args[i] = static_cast<float>(lua_tonumber(L, i + 1));
        if (!lua_isnumber(L, i + 1) || !std::isfinite(args[i])) {
            Clear();
            return 0;
        }
    }
    C3Vector position(args[0], args[1], args[2]);
    if ((position - here).SquaredMag() > 100.0f * 100.0f || std::fabs(args[3]) > 7.0f ||
        args[4] < 1 || args[4] > sizeof(animations)/sizeof(animations[0]) ||
        args[5] < 0.25f || args[5] > 2.0f || args[6] < 0 || args[6] > 0.8f) {
        Clear();
        return 0;
    }
    lua_pushboolean(L, Draw(player, position, args[3], animations[static_cast<int>(args[4]) - 1], args[5], args[6]));
    return 1;
}
} // namespace WarsongGhost
