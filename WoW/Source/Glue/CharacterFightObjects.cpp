#include "WoW/Source/Glue/CharacterFightObjects.h"
#include <cmath>
#include <vector>
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/Tempest/C4Quaternion.h"
#include "Engine/Source/Tempest/CAaBox.h"
#include "Engine/Source/Tempest/CAaSphere.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/GameObjectDisplayInfoRec.h"
#include "WoW/Source/Glue/CharacterFightScene.h"
#include "WoW/Source/WorldClient/World.h"

namespace {

// The fight has begun: the gates the realm opens then are open and nobody runs into one, the others stay shut.
enum Pose { STAND, OPEN, SHUT, RAISED };

struct Object {
    int32_t map;
    int32_t display;            // in GameObjectDisplayInfo
    float size;
    C3Vector at;
    float rotation[4];
    Pose pose;
};

const Object OBJECTS[] = {
#include "WoW/Source/Glue/CharacterFightObjects.inl"
};

struct Standing {
    const Object* object;
    CharacterFightScene::Thing thing;
    bool posed;
};

constexpr uint32_t PATIENCE = 4000;

using Collision = int32_t (*)(WOWGUID* guid, uintptr_t param, World::ObjectCollisionData* data, uint32_t flags);

std::vector<Standing> s_standing;
Collision s_otherwise;
bool s_solid;
uint32_t s_since;               // when they were first put there

// The world asks for the model of whatever a line may hit; for game objects it is found by their number.
int32_t Solid(WOWGUID* guid, uintptr_t param, World::ObjectCollisionData* data, uint32_t flags) {
    if (guid->m_guid != CharacterFightScene::SOLID) {
        return s_otherwise ? s_otherwise(guid, param, data, flags) : 0;
    }

    CM2Model* model = reinterpret_cast<CM2Model*>(param);

    if (!model->IsLoaded(0, 0)) {
        return 0;
    }

    const C44Matrix& matrix = model->m_worldTransform;
    const CAaSphere sphere = model->GetBoundingSphere();
    const C3Vector middle = sphere.c * matrix;
    const float scale = std::sqrt(C3Vector(matrix.a0, matrix.a1, matrix.a2).SquaredMag());
    const C3Vector reach(sphere.r * scale, sphere.r * scale, sphere.r * scale);
    data->m_model = model;
    data->m_bounds = CAaBox(middle - reach, middle + reach);
    data->m_scale = scale;
    data->m_mat = matrix;
    return 1;
}

// As CGGameObject_C_TypeAnimated picks one: not every gate has all of them.
void Hold(CM2Model* model, Pose pose) {
    uint32_t sequence = 0;
    float speed = 1.0f;

    if (pose == OPEN || pose == RAISED) {
        if (model->HasSequence(149)) {
            sequence = 149;
        } else if (model->HasSequence(146)) {
            sequence = 146;
            speed = 0.0f;
        }
    } else if (pose == SHUT) {
        if (model->HasSequence(147)) {
            sequence = 147;
        } else if (model->HasSequence(148)) {
            sequence = 148;
            speed = 0.0f;
        }
    }

    model->SetBoneSequence(0xFFFFFFFF, sequence, 0xFFFFFFFF, 0, speed, 0, 1);
}

void Put(Standing& standing) {
    const Object& object = *standing.object;
    C4Quaternion rotation;
    rotation.x = object.rotation[0];
    rotation.y = object.rotation[1];
    rotation.z = object.rotation[2];
    rotation.w = object.rotation[3];
    C44Matrix matrix(rotation);
    matrix.Scale(object.size);
    matrix.d0 = object.at.x;
    matrix.d1 = object.at.y;
    matrix.d2 = object.at.z;
    CharacterFightScene::Move(standing.thing, matrix, object.pose == OPEN ? CharacterFightScene::KIND_OBJECT : CharacterFightScene::KIND_SOLID);
}

}

void CharacterFightObjects::Start(int32_t mapID) {
    Stop();

    for (const Object& object : OBJECTS) {
        const GameObjectDisplayInfoRec* display = object.map == mapID ? g_gameObjectDisplayInfoDB.GetRecord(object.display) : nullptr;

        if (display) {
            const CharacterFightScene::Thing thing = CharacterFightScene::Add(display->m_modelName);

            if (thing.model) {
                s_standing.push_back({&object, thing, false});
            }
        }
    }

    s_since = 0;
    s_otherwise = World::s_objectCollisionCallback;
    s_solid = true;
    World::SetObjectCollisionCallback(&Solid);
}

bool CharacterFightObjects::Stand() {
    const uint32_t now = OsGetAsyncTimeMs();
    bool all = true;

    if (!s_since) {
        s_since = now ? now : 1;
    }

    for (Standing& standing : s_standing) {
        if (standing.posed) {
            continue;
        }

        if (standing.thing.model->IsLoaded(0, 0)) {
            // From now on its true size is known, by which it is found in the map.
            Hold(standing.thing.model, standing.object->pose);
            Put(standing);
            standing.posed = true;
        }

        all = false;
    }

    return all || now - s_since > PATIENCE;
}

int32_t CharacterFightObjects::Count(int32_t& missing) {
    int32_t standing = 0;

    for (const Standing& one : s_standing) {
        standing += one.posed;
    }

    missing = static_cast<int32_t>(s_standing.size()) - standing;
    return standing;
}

void CharacterFightObjects::Stop() {
    for (Standing& standing : s_standing) {
        CharacterFightScene::Remove(standing.thing);
    }

    s_standing.clear();

    if (s_solid) {
        World::SetObjectCollisionCallback(s_otherwise);
        s_solid = false;
    }
}
