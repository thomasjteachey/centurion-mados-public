#include "WoW/Source/Glue/CharacterFightScene.h"
#include <algorithm>
#include <map>
#include <vector>
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Tempest/C44Matrix.h"
#include "Engine/Source/Tempest/CAaBox.h"
#include "Engine/Source/Tempest/CAaSphere.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/SpellRec.h"
#include "WoW/Source/DB/Rec/SpellVisualEffectNameRec.h"
#include "WoW/Source/DB/Rec/SpellVisualKitRec.h"
#include "WoW/Source/DB/Rec/SpellVisualRec.h"
#include "WoW/Source/WorldClient/Map.h"
#include "WoW/Source/WorldClient/World.h"

namespace {

// Of CMap::ObjectCreate: what moves by itself in view or not, and is lit like a character or like the ground it is on.
// The last two are those of the game objects, a line through the world hits only the solid ones.
constexpr uint32_t ENTITY_FLAGS[] = {0x14, 0x6, 0x6, 0xA, 0xB};

struct Light {
    CM2Model* model;
    CM2Model* on;
    float left;             // seconds
    int32_t key;            // above 0 a cast's, below 0 a state's, 0 for what plays once
    bool again;             // a state that begins anew all the time instead of being held
    bool over;              // it melts away, or what it threw out is still in the air
    float waits;            // seconds its file took so far
    bool begun;
};

// Of a state's model: how it begins (0), how it stays and how it ends.
constexpr uint32_t ANIM_BEGIN = 0;
constexpr uint32_t ANIM_HOLD = 158;
constexpr uint32_t ANIM_DECAY = 159;
constexpr int32_t KIT_AGAIN = 0x20;
constexpr float LINGER = 2.0f;              // at most, seconds
constexpr float LONGEST_LOAD = 5.0f;

// More than anybody can tell apart, and all that a weak computer should have to draw.
constexpr size_t MOST_LIGHTS = 150;
constexpr size_t MOST_READY = 200;

std::vector<Light> s_lights;
std::map<int32_t, CM2Model*> s_ready;       // by SpellVisualEffectName
CM2Scene* s_stage;
int32_t s_held;

// A millisecond in: a sequence is otherwise set to begin a millisecond from now, and drawn in this very picture it would be at
// "-1", which comes round to somewhere in its middle. Frost flashed up fully grown before it spread.
void Animate(CM2Model* model, uint32_t sequence) {
    model->SetBoneSequence(0xFFFFFFFF, sequence, 0xFFFFFFFF, 1, 1.0f, sequence != ANIM_BEGIN, 1);
}

// As CGObject_C::EffectOnceHandler and AuraEffectHandler: a flash is over when it has played, a state goes on in its hold;
// ice would freeze over and over again otherwise.
void Played(CM2Model* model, uint32_t boneID, uint32_t sequence, int32_t interrupted, uint32_t time, uint64_t param) {
    auto light = std::find_if(s_lights.begin(), s_lights.end(), [&](const Light& one) { return one.model == model; });

    if (interrupted || boneID != 0xFFFFFFFF || light == s_lights.end()) {
        return;
    }

    if (!light->key) {
        light->left = 0.0f;
    } else if (light->key < 0 && light->again) {
        Animate(model, ANIM_BEGIN);
    } else if (light->key < 0 && model->HasSequence(ANIM_HOLD)) {
        s_held += sequence != ANIM_HOLD;
        Animate(model, ANIM_HOLD);
    }
}

// A state melts away if its model knows how, and sparks that are in the air stay there until they have burnt out, as in
// CEffect::MoveToDestroyList. True if it is on its way out by itself.
bool Decay(Light& light) {
    CM2Model* model = light.model;

    if (!light.begun || !model->IsLoaded(0, 0)) {
        return false;
    }

    if (light.key < 0 && !light.over && model->HasSequence(ANIM_DECAY)) {
        light.key = 0;
        light.left = 1.0f;
        light.over = true;
        Animate(model, ANIM_DECAY);
        return true;
    }

    // Without the 0x80 the model itself is not drawn any more, its particles are.
    if (!(model->m_fFlags & 0x80) || !model->m_shared->m_data->m_particles.m_count) {
        return false;
    }

    light.key = 0;
    light.left = LINGER;
    light.over = true;
    model->SetSequenceCallback(nullptr, 0);
    model->m_fFlags &= ~0x80u;
    model->SetEmittersEnabled(0);
    return true;
}

void Drop(Light& light) {
    if (light.model->m_attachParent) {
        light.model->DetachFromParent();
    }

    light.model->Release();
}

void Attach(CM2Model* on, int32_t effectID, uint32_t attachment, float seconds, int32_t key, bool again) {
    const SpellVisualEffectNameRec* effect = effectID > 0 ? g_spellVisualEffectNameDB.GetRecord(effectID) : nullptr;

    if (s_lights.size() >= MOST_LIGHTS || !effect || !effect->m_fileName || !*effect->m_fileName || !on->HasAttachment(attachment)) {
        return;
    }

    CM2Model* model = CharacterFightScene::Scene()->CreateModel(effect->m_fileName, 0);

    if (!model) {
        return;
    }

    C44Matrix matrix;
    matrix.Scale(effect->m_scale > 0.0f ? effect->m_scale : 1.0f);
    model->m_worldTransform = matrix;
    model->m_fFlags |= 0x8000;
    model->AttachToParent(on, attachment, nullptr, 0);

    if (!model->m_attachParent) {
        model->Release();
        return;
    }

    model->SetSequenceCallback(reinterpret_cast<void*>(&Played), 0);
    model->m_fFlags &= ~0x80u;          // not to be seen before it begins: it would flash up fully grown
    s_lights.push_back({model, on, seconds, key, again, false, 0.0f, false});
}

}

void CharacterFightScene::Into(CM2Scene* scene) {
    s_stage = scene;
}

CM2Scene* CharacterFightScene::Scene() {
    return s_stage ? s_stage : World::s_m2Scene;
}

CharacterFightScene::Thing CharacterFightScene::Add(CM2Model* model) {
    return {model, nullptr};
}

CharacterFightScene::Thing CharacterFightScene::Add(const char* file) {
    return {file && *file ? Scene()->CreateModel(file, 0) : nullptr, nullptr};
}

void CharacterFightScene::Move(Thing& thing, const C44Matrix& to, Kind kind) {
    if (!thing.model) {
        return;
    }

    thing.model->m_worldTransform = to;
    thing.model->m_fFlags |= 0x8000;

    if (s_stage) {
        thing.model->m_fFlags |= 0x8 | 0x10000;     // it is seen, and so are its particles
        thing.model->SetAnimating(1);
        return;
    }

    if (!thing.entity) {
        thing.entity = CMap::ObjectCreate(thing.model, nullptr, nullptr, kind == KIND_SOLID ? SOLID : 0, reinterpret_cast<uintptr_t>(thing.model), ENTITY_FLAGS[kind]);
    }

    CAaBox box(C3Vector(-0.5f, -0.5f, 0.0f), C3Vector(0.5f, 0.5f, 2.0f));
    CAaSphere sphere;
    sphere.c = C3Vector(0.0f, 0.0f, 1.0f);
    sphere.r = 1.5f;

    if (thing.model->IsLoaded(0, 0)) {
        box = thing.model->GetBoundingBox();
        sphere = thing.model->GetBoundingSphere();
    }

    C44Matrix transform = to;
    CMap::ObjectUpdate(thing.entity, transform, box, sphere, sphere.c, false, 0xFFFFFFFF);
    thing.model->SetAnimating(1);
}

void CharacterFightScene::Remove(Thing& thing) {
    if (thing.model) {
        Hide(thing.model);
    }

    if (thing.entity) {
        World::ObjectDestroy(thing.entity);
    }

    if (thing.model) {
        thing.model->Release();
    }

    thing = {nullptr, nullptr};
}

void CharacterFightScene::TakeOut(Thing& thing) {
    if (thing.entity) {
        World::ObjectDestroy(thing.entity);
        thing.entity = nullptr;
    }
}

CharacterFightScene::Spell CharacterFightScene::Find(int32_t spellID) {
    Spell found = {0, 0, 0, 0, 0, nullptr, 1.0f};
    SpellRec spell;

    if (!spellID || !g_spellDB.GetRecord(spellID, &spell)) {
        return found;
    }

    const SpellVisualRec* visual = g_spellVisualDB.GetRecord(spell.m_spellVisualID[0]);

    if (!visual) {
        return found;
    }

    found.precastKit = visual->m_precastKit;
    found.castKit = visual->m_castKit;
    found.impactKit = visual->m_impactKit ? visual->m_impactKit : visual->m_targetImpactKit;
    found.stateKit = visual->m_stateKit;
    found.channelKit = visual->m_channelKit;
    const SpellVisualEffectNameRec* missile = visual->m_missileModel > 0 ? g_spellVisualEffectNameDB.GetRecord(visual->m_missileModel) : nullptr;

    if (missile && missile->m_fileName && *missile->m_fileName) {
        found.missile = missile->m_fileName;
        found.missileScale = missile->m_scale > 0.0f ? missile->m_scale : 1.0f;
    }

    return found;
}

uint32_t CharacterFightScene::AnimationOf(int32_t kit, uint32_t otherwise) {
    const SpellVisualKitRec* rec = kit > 0 ? g_spellVisualKitDB.GetRecord(kit) : nullptr;
    return rec && rec->m_animID > 0 ? static_cast<uint32_t>(rec->m_animID) : otherwise;
}

void CharacterFightScene::Show(CM2Model* on, int32_t kit, float seconds, int32_t key) {
    const SpellVisualKitRec* rec = on && kit > 0 ? g_spellVisualKitDB.GetRecord(kit) : nullptr;

    if (!rec) {
        return;
    }

    const bool again = (rec->m_flags & KIT_AGAIN) != 0;

    // The places on a body, as in CGlueMgr::AttachCharacterSelectVisuals.
    Attach(on, rec->m_headEffect, 20, seconds, key, again);
    Attach(on, rec->m_chestEffect, 34, seconds, key, again);
    Attach(on, rec->m_baseEffect, 19, seconds, key, again);
    Attach(on, rec->m_worldEffect, 19, seconds, key, again);    // on the ground he stands on, like the ice that holds him
    Attach(on, rec->m_leftHandEffect, 21, seconds, key, again);
    Attach(on, rec->m_rightHandEffect, 22, seconds, key, again);
    Attach(on, rec->m_breathEffect, 17, seconds, key, again);
    Attach(on, rec->m_specialEffect[0], 23, seconds, key, again);
    Attach(on, rec->m_specialEffect[1], 24, seconds, key, again);
    Attach(on, rec->m_specialEffect[2], 25, seconds, key, again);
}

void CharacterFightScene::Hide(CM2Model* on) {
    for (size_t i = s_lights.size(); i-- > 0;) {
        if (s_lights[i].on == on) {
            Drop(s_lights[i]);
            s_lights.erase(s_lights.begin() + i);
        }
    }
}

void CharacterFightScene::Hide(CM2Model* on, int32_t key) {
    for (size_t i = s_lights.size(); i-- > 0;) {
        if (s_lights[i].on == on && s_lights[i].key == key && !Decay(s_lights[i])) {
            Drop(s_lights[i]);
            s_lights.erase(s_lights.begin() + i);
        }
    }
}

void CharacterFightScene::Ready(int32_t spellID) {
    const Spell spell = Find(spellID);

    for (int32_t kit : {spell.precastKit, spell.castKit, spell.impactKit, spell.stateKit, spell.channelKit}) {
        const SpellVisualKitRec* rec = kit > 0 ? g_spellVisualKitDB.GetRecord(kit) : nullptr;

        if (!rec) {
            continue;
        }

        for (int32_t id : {rec->m_headEffect, rec->m_chestEffect, rec->m_baseEffect, rec->m_worldEffect, rec->m_leftHandEffect, rec->m_rightHandEffect, rec->m_breathEffect,
                 rec->m_specialEffect[0], rec->m_specialEffect[1], rec->m_specialEffect[2]}) {
            const SpellVisualEffectNameRec* effect = id > 0 && s_ready.size() < MOST_READY && !s_ready.count(id) ? g_spellVisualEffectNameDB.GetRecord(id) : nullptr;

            if (effect && effect->m_fileName && *effect->m_fileName) {
                s_ready[id] = Scene()->CreateModel(effect->m_fileName, 0);
            }
        }
    }
}

void CharacterFightScene::Forget() {
    for (const auto& one : s_ready) {
        if (one.second) {
            one.second->Release();
        }
    }

    s_ready.clear();
}

bool CharacterFightScene::Prolong(CM2Model* on, int32_t key, float seconds) {
    bool there = false;

    for (auto& light : s_lights) {
        if (light.on == on && light.key == key) {
            light.left = seconds;
            there = true;
        }
    }

    return there;
}

int32_t CharacterFightScene::Held() {
    return s_held;
}

uint32_t CharacterFightScene::Lights(uint32_t* over) {
    *over = static_cast<uint32_t>(std::count_if(s_lights.begin(), s_lights.end(), [](const Light& one) { return one.over; }));
    return static_cast<uint32_t>(s_lights.size());
}

bool CharacterFightScene::Shines(const CM2Model* on) {
    return std::any_of(s_lights.begin(), s_lights.end(), [on](const Light& one) { return one.on == on; });
}

const char* CharacterFightScene::Trail(const CM2Model* on) {
    for (const Light& light : s_lights) {
        if (light.on == on && light.model->IsLoaded(0, 0) && light.model->m_shared->m_data->m_ribbons.m_count) {
            return light.model->m_shared->m_fileNameWithoutPath;
        }
    }

    return nullptr;
}

void CharacterFightScene::Idle(float elapsed) {
    for (size_t i = s_lights.size(); i-- > 0;) {
        // It begins when it is there: the frost of a Frost Nova is thrown out in the first half second.
        if (!s_lights[i].begun) {
            if (s_lights[i].model->IsLoaded(0, 0)) {
                s_lights[i].begun = true;
                s_lights[i].model->m_fFlags |= 0x80;
                Animate(s_lights[i].model, ANIM_BEGIN);
            } else if (s_lights[i].waits < LONGEST_LOAD) {
                s_lights[i].waits += elapsed;
                continue;
            }
        }

        s_lights[i].left -= elapsed;

        if (s_lights[i].left <= 0.0f && !Decay(s_lights[i])) {
            Drop(s_lights[i]);
            s_lights.erase(s_lights.begin() + i);
        }
    }
}
