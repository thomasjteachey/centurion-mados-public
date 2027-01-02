#include "WoW/Source/Glue/CharacterFightLooks.h"
#include <algorithm>
#include <initializer_list>
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Os/TimeManager.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/CreatureDisplayInfoRec.h"
#include "WoW/Source/DB/Rec/CreatureModelDataRec.h"
#include "WoW/Source/DB/Rec/ItemDisplayInfoRec.h"
#include "WoW/Source/DB/Rec/ItemRec.h"
#include "WoW/Source/DB/Rec/ItemSetRec.h"
#include "WoW/Source/Game/GameClient/CDrawBowString.h"
#include "WoW/Source/Glue/CharacterSelection.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/WorldClient/World.h"
#include "WoW/Source/WowServices/RealmConnection.h"

namespace {

constexpr uint32_t PATIENCE = 5000;
constexpr uint32_t ASK_AGAIN = 250;     // milliseconds

// The three gear sets a made-up fighter of a class may wear: a dungeon one and the first two raid ones.
struct Wardrobe {
    int32_t classID;
    int32_t sets[3];
};

constexpr Wardrobe WARDROBES[] = {
    {1, {189, 209, 218}},
    {2, {188, 208, 217}},
    {3, {186, 206, 215}},
    {4, {184, 204, 213}},
    {5, {182, 202, 211}},
    {7, {187, 207, 216}},
    {8, {181, 201, 210}},
    {9, {183, 203, 212}},
    {11, {185, 205, 214}},
};

constexpr int32_t SWORDS[] = {18832, 19351, 19352, 18348, 12940, 17705, 19363};
constexpr int32_t MACES[] = {17075, 19335, 19360, 11684, 13246};
constexpr int32_t DAGGERS[] = {18816, 18805, 12783, 17103};
constexpr int32_t GREAT_WEAPONS[] = {17076, 12784, 19364, 17182, 19358, 17193, 11786, 12592, 13047, 21134, 12775, 18822};
constexpr int32_t STAVES[] = {18608, 18609, 18842, 19356, 19355, 11932, 12532, 13161, 22335, 873};
constexpr int32_t SHIELDS[] = {17066, 19348, 19349, 12602, 13083, 18168};
constexpr int32_t RANGED[] = {18713, 17069, 19350, 2824, 17072, 18282, 13380, 19361, 12651, 13039};

// The classic races of each side and the classes each can be.
struct Race {
    int32_t race;
    bool horde;
    uint32_t classes;
};

constexpr uint32_t Classes(std::initializer_list<int32_t> list) {
    uint32_t mask = 0;

    for (int32_t classID : list) {
        mask |= 1u << classID;
    }

    return mask;
}

constexpr Race RACES[] = {
    {1, false, Classes({1, 2, 4, 5, 8, 9})},
    {3, false, Classes({1, 2, 3, 4, 5})},
    {4, false, Classes({1, 3, 4, 5, 11})},
    {7, false, Classes({1, 4, 8, 9})},
    {2, true, Classes({1, 3, 4, 7, 9})},
    {5, true, Classes({1, 4, 5, 8, 9})},
    {6, true, Classes({1, 3, 7, 11})},
    {8, true, Classes({1, 3, 4, 5, 7, 8})},
};

uint32_t Next(uint32_t& seed) {
    seed = seed * 1664525u + 1013904223u;
    return seed >> 8;
}

template <size_t N>
int32_t Pick(const int32_t (&list)[N], uint32_t& seed) {
    return list[Next(seed) % N];
}

int32_t SlotOf(int32_t inventoryType) {
    switch (inventoryType) {
        case INVTYPE_HEAD: return INVSLOT_HEAD;
        case INVTYPE_SHOULDERS: return 2;
        case INVTYPE_CHEST:
        case INVTYPE_ROBE: return INVSLOT_CHEST;
        case INVTYPE_WAIST: return INVSLOT_WAIST;
        case INVTYPE_LEGS: return 6;
        case INVTYPE_FEET: return 7;
        case INVTYPE_WRISTS: return INVSLOT_WRIST;
        case INVTYPE_HANDS: return 9;
        case INVTYPE_CLOAK: return INVSLOT_BACK;
        default: return -1;
    }
}

void Wear(CHARACTER_INFO& info, int32_t itemID, int32_t slot) {
    const ItemRec* item = itemID ? g_itemDB.GetRecord(itemID) : nullptr;

    if (!item) {
        return;
    }

    slot = slot < 0 ? SlotOf(item->m_inventoryType) : slot;

    if (slot >= 0) {
        info.m_inventoryItemDisplayID[slot] = item->m_displayInfoID;
        info.m_inventoryItemType[slot] = item->m_inventoryType;
    }
}

bool IsWeapon(uint32_t inventoryType) {
    return inventoryType == INVTYPE_WEAPON || inventoryType == INVTYPE_2HWEAPON || inventoryType == INVTYPE_WEAPONMAINHAND || inventoryType == INVTYPE_WEAPONOFFHAND;
}

bool ShootsWith(const CHARACTER_INFO& info) {
    return info.m_classID == 3 && info.m_inventoryItemDisplayID[INVSLOT_RANGED]
        && (info.m_inventoryItemType[INVSLOT_RANGED] == INVTYPE_RANGED || info.m_inventoryItemType[INVSLOT_RANGED] == INVTYPE_RANGEDRIGHT);
}

// The list tells a gun from a crossbow only by its looks.
bool LoadsBullets(const CHARACTER_INFO& info) {
    ItemDisplayInfoRec display;
    return ShootsWith(info) && info.m_inventoryItemType[INVSLOT_RANGED] == INVTYPE_RANGEDRIGHT
        && g_itemDisplayInfoDB.GetRecord(info.m_inventoryItemDisplayID[INVSLOT_RANGED], &display)
        && SStrStrI(display.m_modelName[0], "firearm");
}

CharacterFightLooks::Hold HoldOf(const CHARACTER_INFO& info, bool shoots) {
    using namespace CharacterFightLooks;

    if (shoots) {
        return info.m_inventoryItemType[INVSLOT_RANGED] == INVTYPE_RANGED ? HOLD_BOW : HOLD_GUN;
    }

    if (!info.m_inventoryItemDisplayID[INVSLOT_MAINHAND]) {
        return HOLD_FISTS;
    }

    if (info.m_inventoryItemType[INVSLOT_MAINHAND] == INVTYPE_2HWEAPON) {
        // The list does not say what kind it is; who casts leans on a staff.
        const bool staff = info.m_classID == 5 || info.m_classID == 8 || info.m_classID == 9 || info.m_classID == 11;
        return staff ? HOLD_LONG : HOLD_TWO;
    }

    return info.m_inventoryItemDisplayID[INVSLOT_OFFHAND] && IsWeapon(info.m_inventoryItemType[INVSLOT_OFFHAND]) ? HOLD_PAIR : HOLD_ONE;
}

// The bow, or what is held in the two hands.
void Arm(CM2Model* model, const CHARACTER_INFO& info, bool shoots) {
    for (const int32_t slot : {INVSLOT_MAINHAND, INVSLOT_OFFHAND, INVSLOT_RANGED}) {
        const int32_t displayID = info.m_inventoryItemDisplayID[slot];
        ItemDisplayInfoRec display;

        if ((slot == INVSLOT_RANGED) != shoots || !displayID || !g_itemDisplayInfoDB.GetRecord(displayID, &display)) {
            continue;
        }

        const int32_t visual = g_itemVisualsDB.GetRecord(display.m_itemVisual) ? 0 : info.m_inventoryItemVisualID[slot];
        // A bow is held in the left hand, a gun and a crossbow in the right one.
        const bool right = slot == INVSLOT_RANGED && info.m_inventoryItemType[slot] == INVTYPE_RANGEDRIGHT;
        CCharacterComponent::AddHandItem(model, &display, static_cast<INVENTORY_SLOTS>(slot), SHEATHE_NONE, false, info.m_inventoryItemType[slot] == INVTYPE_SHIELD, right, visual);
    }
}

// As CCharacterSelection::BuildCharacter dresses a character, except that a hunter without a bow keeps its other weapons.
void Dress(CCharacterComponent* component, const CHARACTER_INFO& info) {
    Arm(component->m_data.m_model, info, ShootsWith(info));

    for (int32_t slot = 0; slot <= INVSLOT_TABARD; slot++) {
        const int32_t displayID = info.m_inventoryItemDisplayID[slot];
        ItemDisplayInfoRec display;

        if (slot == INVSLOT_MAINHAND || slot == INVSLOT_OFFHAND || slot == INVSLOT_RANGED || !displayID || !g_itemDisplayInfoDB.GetRecord(displayID, &display)) {
            continue;
        }

        if ((slot == INVSLOT_HEAD && (info.m_flags & 0x400)) || (slot == INVSLOT_BACK && (info.m_flags & 0x800))) {
            continue;
        }

        const int32_t visual = g_itemVisualsDB.GetRecord(display.m_itemVisual) ? 0 : info.m_inventoryItemVisualID[slot];
        component->AddItemBySlot(static_cast<INVENTORY_SLOTS>(slot), displayID, visual);
    }
}

bool WearsGuildTabard(const CHARACTER_INFO& info) {
    ItemDisplayInfoRec display;
    const int32_t displayID = info.m_inventoryItemDisplayID[INVSLOT_TABARD];
    return info.m_guildID && displayID && g_itemDisplayInfoDB.GetRecord(displayID, &display) && (display.m_flags & 0x1);
}

void ColorTabard(CharacterFightLooks::Body& body, const CHARACTER_INFO& info) {
    int32_t emblem;
    int32_t emblemColor;
    int32_t border;
    int32_t borderColor;
    int32_t background;

    // The server is asked the first time; the character screen's own answer to that does no harm.
    const auto answer = body.asked ? nullptr : &CCharacterSelection::GuildCallback;
    body.asked = std::max(1u, static_cast<uint32_t>(OsGetAsyncTimeMs()));

    if (GuildGetGuildTabard(info.m_guid, info.m_guildID, answer, nullptr, emblem, emblemColor, border, borderColor, background)) {
        body.component->ApplyGuildColor(emblem, emblemColor, border, borderColor, background);
        body.tabard = false;
    }
}

void Measure(CharacterFightLooks::Body& body, const CHARACTER_INFO& info) {
    body.scale = 1.0f;
    body.radius = 0.45f;
    body.height = 2.0f;
    const CreatureDisplayInfoRec* display = g_creatureDisplayInfoDB.GetRecord(GetDisplayIdFromRaceAndGender(info.m_raceID, info.m_sexID));
    const CreatureModelDataRec* model = display ? g_creatureModelDataDB.GetRecord(display->m_modelID) : nullptr;

    if (!model) {
        return;
    }

    const float scale = display->m_creatureModelScale * model->m_modelScale;
    body.scale = scale > 0.0f ? scale : 1.0f;
    body.radius = std::clamp(std::max(-model->m_geoBoxMinY, model->m_geoBoxMaxY) * body.scale * 0.75f, 0.25f, 1.0f);
    body.height = std::clamp(model->m_geoBoxMaxZ * body.scale, 1.0f, 3.2f);
}

}

// Whose home is with the Horde. Our realms' ChrRaces puts all who can be played on one side.
bool CharacterFightLooks::IsHorde(int32_t race) {
    switch (race) {
        case 2:     // orc
        case 5:     // undead
        case 6:     // tauren
        case 8:     // troll
        case 9:     // goblin
        case 10:    // blood elf
        case 24:    // Windshaper Skyborne
            return true;
        default:
            return false;
    }
}

void CharacterFightLooks::Invent(CHARACTER_INFO& info, bool horde, int32_t classID, uint32_t seed) {
    info = CHARACTER_INFO();
    info.m_classID = static_cast<uint8_t>(classID);
    info.m_sexID = static_cast<uint8_t>(Next(seed) % 2);
    int32_t races[8];
    int32_t count = 0;

    for (const Race& race : RACES) {
        if (race.horde == horde && (race.classes & 1u << classID)) {
            races[count++] = race.race;
        }
    }

    info.m_raceID = static_cast<uint8_t>(count ? races[Next(seed) % count] : horde ? 2 : 1);

    for (const Wardrobe& wardrobe : WARDROBES) {
        const ItemSetRec* set = wardrobe.classID == classID ? g_itemSetDB.GetRecord(wardrobe.sets[Next(seed) % 3]) : nullptr;

        for (int32_t i = 0; set && i < 17; i++) {
            Wear(info, set->m_itemID[i], -1);
        }
    }

    // Half of them would rather have their hair seen.
    if (Next(seed) % 2) {
        info.m_flags |= 0x400;
    }

    switch (classID) {
        case 1:
        case 2:
            if (Next(seed) % 2) {
                Wear(info, Pick(GREAT_WEAPONS, seed), INVSLOT_MAINHAND);
            } else {
                Wear(info, Next(seed) % 2 ? Pick(SWORDS, seed) : Pick(MACES, seed), INVSLOT_MAINHAND);
                Wear(info, Pick(SHIELDS, seed), INVSLOT_OFFHAND);
            }
            break;
        case 3:
            Wear(info, Pick(RANGED, seed), INVSLOT_RANGED);
            break;
        case 4:
            for (int32_t slot : {INVSLOT_MAINHAND, INVSLOT_OFFHAND}) {
                Wear(info, Next(seed) % 2 ? Pick(DAGGERS, seed) : Pick(SWORDS, seed), slot);
            }
            break;
        case 7:
            Wear(info, Pick(MACES, seed), INVSLOT_MAINHAND);
            Wear(info, Pick(SHIELDS, seed), INVSLOT_OFFHAND);
            break;
        default:
            Wear(info, Pick(STAVES, seed), INVSLOT_MAINHAND);
            break;
    }
}

bool CharacterFightLooks::Build(Body& body, const CHARACTER_INFO& info, bool invented, bool server) {
    body = Body{};
    const CreatureModelDataRec* race = info.m_sexID < 3 ? GetModelDataRec(info.m_raceID, info.m_sexID) : nullptr;

    if (!race || !race->m_modelName) {
        return false;
    }

    ComponentData data;
    data.m_preferences.m_raceID = info.m_raceID;
    data.m_preferences.m_sexID = info.m_sexID;
    data.m_preferences.m_classId = info.m_classID;
    data.m_preferences.m_skinID = info.m_skinColorID;
    data.m_preferences.m_faceId = info.m_faceID;
    data.m_preferences.m_hairStyleId = info.m_hairStyleID;
    data.m_preferences.m_hairColorId = info.m_hairColorID;
    data.m_preferences.m_facialHairId = info.m_facialHairStyleID;
    data.m_preferences.m_bodyShape = info.BodyShape();
    data.m_preferences.m_eyeColor = info.EyeColor();
    data.m_flags |= 0x2;
    data.m_model = CharacterFightScene::Scene()->CreateModel(race->m_modelName, 0);

    if (!data.m_model) {
        return false;
    }

    // It owns the model from here on, also when it does not like the looks it was given.
    body.component = CCharacterComponent::AllocComponent();

    if (!body.component->Init(&data, nullptr)) {
        Free(body);
        return false;
    }

    if (invented) {
        body.component->SetRandomSkin(COMPONENT_CONTEXT_0);
        body.component->SetRandomFace(COMPONENT_CONTEXT_0);
        body.component->SetRandomHairStyle(COMPONENT_CONTEXT_0);
        body.component->SetRandomHairColor(COMPONENT_CONTEXT_0);
        body.component->SetRandomFacialFeature(COMPONENT_CONTEXT_0);
    }

    CM2Model* model = body.component->m_data.m_model;
    model->m_refCount++;        // CharacterFightScene's
    body.thing = CharacterFightScene::Add(model);
    model->SetBoneSequence(0xFFFFFFFF, 0, 0xFFFFFFFF, 0, 1.0f, 1, 1);
    Dress(body.component, info);
    Measure(body, info);
    body.hold = HoldOf(info, ShootsWith(info));
    body.shoots = ShootsWith(info) ? body.hold : HOLD_FISTS;
    body.bullets = LoadsBullets(info);
    body.tabard = !invented && WearsGuildTabard(info);

    if (body.tabard && server) {
        ColorTabard(body, info);
    }

    body.component->RenderPrep(0);
    body.started = OsGetAsyncTimeMs();
    return true;
}

void CharacterFightLooks::Draw(Body& body, const CHARACTER_INFO& info, bool melee) {
    const Hold hold = melee ? HoldOf(info, false) : body.shoots;

    // Without any other weapon it is the bow all the time.
    if (!body.thing.model || body.shoots == HOLD_FISTS || hold == HOLD_FISTS || hold == body.hold) {
        return;
    }

    for (const GEOCOMPONENTLINKS link : {ATTACH_SHIELD, ATTACH_HANDRIGHT, ATTACH_HANDLEFT}) {
        CCharacterComponent::RemoveLinkpt(body.thing.model, link);
    }

    Arm(body.thing.model, info, !melee);
    body.hold = hold;
}

// The list says only what a weapon looks like and which hand it is for: it is what most of the items are that look like it.
bool CharacterFightLooks::HoldsDagger(const CHARACTER_INFO& info, int32_t slot) {
    constexpr int32_t WEAPONS = 2;
    constexpr int32_t DAGGER = 15;
    const int32_t display = info.m_inventoryItemDisplayID[slot];
    const int32_t type = info.m_inventoryItemType[slot];
    int32_t daggers[2] = {};
    int32_t others[2] = {};

    if (!display || !IsWeapon(type) || type == INVTYPE_2HWEAPON) {
        return false;
    }

    for (int32_t i = 0; i < g_itemDB.m_numRecords; i++) {
        const ItemRec* item = g_itemDB.GetRecordByIndex(i);

        if (item && item->m_displayInfoID == display && item->m_classID == WEAPONS) {
            const bool same = item->m_inventoryType == type;
            (item->m_subclassID == DAGGER ? daggers : others)[same]++;
        }
    }

    const bool same = daggers[1] || others[1];
    return daggers[same] > others[same];
}

void CharacterFightLooks::Equip(CM2Model* model, const CHARACTER_INFO& info) {
    Arm(model, info, false);
}

bool CharacterFightLooks::Complete(Body& body) {
    if (!body.complete && body.component) {
        const bool done = !(body.component->m_flags & 0x1) && !body.component->m_dirtySections && body.thing.model->IsDrawable(0, 1);
        body.complete = done || OsGetAsyncTimeMs() - body.started > PATIENCE;
    }

    return body.complete;
}

void CharacterFightLooks::Refresh(Body& body, const CHARACTER_INFO& info) {
    if (body.tabard && OsGetAsyncTimeMs() - body.asked > ASK_AGAIN) {
        ColorTabard(body, info);
    }

    // New colours are only noted down until the body is painted again, which nobody else does here.
    if (body.component->m_dirtySections || (body.component->m_flags & 0x1)) {
        body.component->RenderPrep(0);
    }
}

void CharacterFightLooks::Free(Body& body) {
    CharacterFightScene::Remove(body.thing);

    if (body.component) {
        CCharacterComponent::FreeComponent(body.component);
    }

    body = Body{};
}

void CharacterFightLooks::Turn(Shape& shape, int32_t display) {
    if (shape.display == display) {
        return;
    }

    CharacterFightScene::Remove(shape.thing);
    shape = {display, {nullptr, nullptr}, 1.0f};
    const CreatureDisplayInfoRec* looks = display ? g_creatureDisplayInfoDB.GetRecord(display) : nullptr;
    const CreatureModelDataRec* data = looks ? g_creatureModelDataDB.GetRecord(looks->m_modelID) : nullptr;

    if (!data || !data->m_modelName || !*data->m_modelName) {
        return;
    }

    shape.thing = CharacterFightScene::Add(data->m_modelName);

    if (!shape.thing.model) {
        return;
    }

    const float scale = looks->m_creatureModelScale * data->m_modelScale;
    shape.scale = scale > 0.0f ? scale : 1.0f;
    CCharacterComponent::ReplaceMonsterSkin(shape.thing.model, looks, data);
    shape.thing.model->SetBoneSequence(0xFFFFFFFF, 0, 0xFFFFFFFF, 0, 1.0f, 1, 1);
}

bool CharacterFightLooks::Seen(const Shape& shape) {
    return shape.thing.model && shape.thing.model->IsDrawable(0, 1);
}
