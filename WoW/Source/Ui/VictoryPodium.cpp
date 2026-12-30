#include "WoW/Source/Ui/VictoryPodium.h"
#include <cmath>
#include <cstring>
#include <iterator>
#include <new>
#include <typeinfo>
#include "Engine/Source/Base/CDataAllocator.h"
#include "Engine/Source/Base/CDataStore.h"
#include "Engine/Source/Base/Handle.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/Frame/CScriptObject.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/FrameXML/FrameXML.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Os/TimeManager.h"
#include "Engine/Source/Services/Camera.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/Tempest/C3Vector.h"
#include "Engine/Source/lua-5.1/src/lauxlib.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "WoW/Common/ComponentCore/CharacterComponent.h"
#include "WoW/Common/ComponentCore/Types.h"
#include "WoW/Source/DB/DBClient/DBCacheInstances.h"
#include "WoW/Source/DB/DBClient/DBClient.h"
#include "WoW/Source/DB/Rec/ChrClassesRec.h"
#include "WoW/Source/DB/Rec/ChrRacesRec.h"
#include "WoW/Source/DB/Rec/CreatureDisplayInfoRec.h"
#include "WoW/Source/DB/Rec/CreatureModelDataRec.h"
#include "WoW/Source/DB/Rec/ItemDisplayInfoRec.h"
#include "WoW/Source/DB/Rec/ItemVisualsRec.h"
#include "WoW/Source/DB/Rec/SpellItemEnchantmentRec.h"
#include "WoW/Source/Game/GameClient/CDrawBowString.h"
#include "WoW/Source/Game/GameClient/NameCache.h"
#include "WoW/Source/Object/WGUID.h"
#include "WoW/Source/Ui/BattlefieldInfo.h"
#include "WoW/Source/Ui/DressUpModelFrame.h"

namespace VictoryPodium {
namespace {

constexpr uint32_t MAGIC = 0x4D444F50;              // "PODM"
constexpr uint32_t HARD_CONTROL_MAGIC = 0x54434348; // "HCCT"
constexpr uint8_t VERSION = 1;
constexpr uint32_t MAX_PLACES = 3;
constexpr uint32_t WORN = 11;
constexpr uint32_t HANDS = 3;
constexpr uint8_t CLASS_HUNTER = 3;

// The order the server sends the worn items in; SMSG_MIRRORIMAGE_DATA's.
constexpr INVENTORY_SLOTS WORN_SLOTS[WORN] = {
    INVSLOT_HEAD, INVSLOT_SHOULDER, INVSLOT_BODY, INVSLOT_CHEST, INVSLOT_WAIST, INVSLOT_LEGS,
    INVSLOT_FEET, INVSLOT_WRIST, INVSLOT_HAND, INVSLOT_BACK, INVSLOT_TABARD,
};

constexpr INVENTORY_SLOTS HAND_SLOTS[HANDS] = { INVSLOT_MAINHAND, INVSLOT_OFFHAND, INVSLOT_RANGED };

struct Weapon {
    uint32_t displayId;
    uint8_t inventoryType;
    uint32_t enchantments; // the permanent one in the low half, the temporary one in the high half
};

struct Place {
    WOWGUID guid;
    uint8_t reason;
    uint32_t value;
    uint32_t displayId;
    uint8_t race;
    uint8_t sex;
    uint8_t classId;
    uint8_t skin;
    uint8_t face;
    uint8_t hairStyle;
    uint8_t hairColor;
    uint8_t facialHair;
    uint32_t guildId;
    uint32_t worn[WORN];
    uint8_t appearance; // body shape in the low 3 bits, eye colour above
    Weapon hands[HANDS];
};

Place s_places[MAX_PLACES];
uint32_t s_numPlaces;
uint32_t s_extraColumns;

// What one place takes in the packet.
constexpr uint32_t PLACE_BYTES = 8 + 1 + 4 + 4 + 8 + 4 + WORN * 4 + 1 + HANDS * 9;

void GetPlace(CDataStore* msg, Place& place) {
    msg->Get(place.guid.m_guid);
    msg->Get(place.reason);
    msg->Get(place.value);
    msg->Get(place.displayId);
    msg->Get(place.race);
    msg->Get(place.sex);
    msg->Get(place.classId);
    msg->Get(place.skin);
    msg->Get(place.face);
    msg->Get(place.hairStyle);
    msg->Get(place.hairColor);
    msg->Get(place.facialHair);
    msg->Get(place.guildId);

    for (uint32_t& item : place.worn) {
        msg->Get(item);
    }

    msg->Get(place.appearance);

    for (Weapon& weapon : place.hands) {
        msg->Get(weapon.displayId);
        msg->Get(weapon.inventoryType);
        msg->Get(weapon.enchantments);
    }
}

// The seconds go behind the row's own stats, where the scoreboard finds the last column.
bool ReadHardControl(CDataStore* msg) {
    uint32_t count;
    msg->Get(count);

    if (count != CGBattlefieldInfo::m_numScoreEntries || msg->m_size < msg->m_read + count * 4) {
        return false;
    }

    uint32_t column = CGBattlefieldInfo::m_numWorldStateStats;
    bool room = column < std::size(CGBattlefieldInfo::m_scores[0]->m_stats);

    for (uint32_t i = 0; i < count; i++) {
        uint32_t seconds;
        msg->Get(seconds);

        if (room) {
            CGBattlefieldInfo::m_scores[i]->m_stats[column] = seconds;
        }
    }

    s_extraColumns = room ? 1 : 0;
    return true;
}

bool ReadPlaces(CDataStore* msg) {
    uint8_t count;
    msg->Get(count);

    if (!count || count > MAX_PLACES || msg->m_size < msg->m_read + count * PLACE_BYTES) {
        return false;
    }

    for (uint32_t i = 0; i < count; i++) {
        GetPlace(msg, s_places[i]);
    }

    s_numPlaces = count;
    return true;
}

// The glow on a weapon, as VisibleItem_C::GetItemEnchantmentVisualID picks it: the item's own wins.
int32_t WeaponVisual(const ItemDisplayInfoRec& item, uint32_t enchantments) {
    if (g_itemVisualsDB.GetRecord(item.m_itemVisual)) {
        return 0;
    }

    for (uint32_t id : { enchantments & 0xFFFF, enchantments >> 16 }) {
        SpellItemEnchantmentRec* enchantment = g_spellItemEnchantmentDB.GetRecord(id);

        if (enchantment && enchantment->m_itemVisual) {
            return enchantment->m_itemVisual;
        }
    }

    return 0;
}

// The scene, in yards. Every winner has a frame over the whole panel and stands where SetPosition(0, right, up)
// puts them, from the middle of its lower edge: one camera for all three, so a gnome is as small beside a tauren
// as in the world. CenturionVictoryPodium.lua knows the height.
constexpr float VIEW_HEIGHT = 6.2f;
constexpr float VIEW_DISTANCE = 14.0f;
constexpr float VIEW_RAISE = 1.4f; // the camera looks slightly down, as the drawn steps are seen

class ModelFrame : public CGDressUpModelFrame {
    public:
    static CDataAllocator s_heap;
    static int32_t s_type;
    static constexpr const char* TYPE_NAME = "VictoryPodiumModel";
    static ModelFrame* s_first; // every frame of this type, for a guild's tabard that arrives late

    static CSimpleFrame* Create(CSimpleFrame* parent);
    static int32_t GetObjectType();
    static void OnGuild(int32_t guildId, const WOWGUID& guid, void* param, bool success);
    static void operator delete(void* ptr);

    explicit ModelFrame(CSimpleFrame* parent);
    ~ModelFrame() override;
    bool IsA(int32_t type) override;
    bool IsA(const char* typeName) override;
    const char* GetObjectTypeName() override;
    int32_t ShowThis() override;
    void UpdateModel() override;
    void OnModelLoaded(CM2Model* model) override;
    void OnLayerUpdate(float elapsedSec) override;

    void SetPlace(uint32_t place);
    float PlayEmote(uint32_t animation);

    private:
    void Dress();
    void PaintTabard();
    void AimCamera();

    ModelFrame* m_next;
    uint32_t m_place = 0; // 1 to 3, 0 = empty
    float m_scale = 1.0f;
    float m_aspect = 0.0f;
};

CDataAllocator ModelFrame::s_heap(sizeof(ModelFrame), 3);
int32_t ModelFrame::s_type;
ModelFrame* ModelFrame::s_first;

CSimpleFrame* ModelFrame::Create(CSimpleFrame* parent) {
    void* data = ModelFrame::s_heap.GetData(0, typeid(ModelFrame).raw_name(), SLOG_OBJECT);
    return data ? new (data) ModelFrame(parent) : nullptr;
}

void ModelFrame::operator delete(void* ptr) {
    if (ptr) {
        ModelFrame::s_heap.PutData(ptr, nullptr, 0);
    }
}

int32_t ModelFrame::GetObjectType() {
    if (!ModelFrame::s_type) {
        ModelFrame::s_type = ++FrameScript_Object::s_objectTypes;
    }

    return ModelFrame::s_type;
}

ModelFrame::ModelFrame(CSimpleFrame* parent) : CGDressUpModelFrame(parent) {
    this->m_next = ModelFrame::s_first;
    ModelFrame::s_first = this;
}

ModelFrame::~ModelFrame() {
    for (ModelFrame** link = &ModelFrame::s_first; *link; link = &(*link)->m_next) {
        if (*link == this) {
            *link = this->m_next;
            break;
        }
    }
}

bool ModelFrame::IsA(int32_t type) {
    return type == ModelFrame::GetObjectType() || CGDressUpModelFrame::IsA(type);
}

bool ModelFrame::IsA(const char* typeName) {
    return !SStrCmpI(typeName, ModelFrame::TYPE_NAME, STORM_MAX_STR) || CGDressUpModelFrame::IsA(typeName);
}

const char* ModelFrame::GetObjectTypeName() {
    return ModelFrame::TYPE_NAME;
}

// Hiding a character frame drops its model, so it is dressed again whenever it comes back.
int32_t ModelFrame::ShowThis() {
    if (!this->m_isVisible) {
        this->Dress();
    }

    return CGDressUpModelFrame::ShowThis();
}

void ModelFrame::SetPlace(uint32_t place) {
    this->m_place = place;

    if (this->m_isVisible) {
        this->Dress();
    }
}

// The base class sizes a model to its frame; here it keeps its size in the world, and the camera does the framing.
void ModelFrame::UpdateModel() {
    CGDressUpModelFrame::UpdateModel();
    this->m_model->SetWorldTransform(this->m_position, this->m_facing, this->m_scale);
}

// The base class would aim at each race's own portrait camera.
void ModelFrame::OnModelLoaded(CM2Model* model) {
    CSimpleModel::OnModelLoaded(model);
    this->AimCamera();
}

void ModelFrame::OnLayerUpdate(float elapsedSec) {
    CGDressUpModelFrame::OnLayerUpdate(elapsedSec);

    CRect rect = { 0.0f, 0.0f, 0.0f, 0.0f };

    if (!this->m_model || !this->GetRect(&rect) || rect.maxY <= rect.minY) {
        return;
    }

    float aspect = (rect.maxX - rect.minX) / (rect.maxY - rect.minY);

    if (fabsf(aspect - this->m_aspect) > 0.001f) {
        this->m_aspect = aspect;
        this->AimCamera();
    }
}

void ModelFrame::AimCamera() {
    float aspect = this->m_aspect > 0.0f ? this->m_aspect : 1.0f;
    float height = 2.0f * atanf(VIEW_HEIGHT * 0.5f / VIEW_DISTANCE);
    C3Vector target(0.0f, 0.0f, VIEW_HEIGHT * 0.5f);
    CCamera* camera = CameraCreate();
    CameraSetFloat(camera, 4, height * sqrtf(1.0f + aspect * aspect)); // the engine's angle is the diagonal's
    CameraSetFloat(camera, 3, 1.0f);
    CameraSetFloat(camera, 2, 50.0f);
    CameraSetCoord(camera, 8, target, 0);
    CameraSetCoord(camera, 7, C3Vector(VIEW_DISTANCE, 0.0f, target.z + VIEW_RAISE), 0);
    this->SetCamera(camera);
    HandleClose(reinterpret_cast<HOBJECT>(camera));
}

void ModelFrame::Dress() {
    this->SetModel(static_cast<CM2Model*>(nullptr));

    if (!this->m_place || this->m_place > s_numPlaces) {
        return;
    }

    const Place& place = s_places[this->m_place - 1];
    CreatureDisplayInfoRec* display = g_creatureDisplayInfoDB.GetRecord(place.displayId);
    CreatureModelDataRec* modelData = display ? g_creatureModelDataDB.GetRecord(display->m_modelID) : nullptr;

    if (!modelData || !modelData->m_modelName || !*modelData->m_modelName) {
        return;
    }

    CM2Model* model = this->GetScene()->CreateModel(modelData->m_modelName, 0);

    if (!model) {
        return;
    }

    if (!(model->m_fFlags & 0x1)) {
        model->WaitForLoad(nullptr);
    }

    this->m_scale = display->m_creatureModelScale * modelData->m_modelScale;
    this->SetModel(model);
    model->SetBoneSequence(0xFFFFFFFF, 0, 0xFFFFFFFF, 0, 1.0f, 1, 1);

    // Somebody whose own body is not their race's (a disguised bot) stands there as what they are.
    ChrRacesRec* race = g_chrRacesDB.GetRecord(place.race);
    CreatureDisplayInfoRec* raceDisplay = race && place.sex < 2 ? g_creatureDisplayInfoDB.GetRecord(place.sex ? race->m_femaleDisplayID : race->m_maleDisplayID) : nullptr;

    if (!raceDisplay || raceDisplay->m_modelID != display->m_modelID) {
        CCharacterComponent::ReplaceMonsterSkin(model, display, modelData);
        model->Release();
        return;
    }

    ComponentData data;
    data.m_preferences.m_raceID = place.race;
    data.m_preferences.m_sexID = place.sex;
    data.m_preferences.m_classId = place.classId;
    data.m_preferences.m_skinID = place.skin;
    data.m_preferences.m_faceId = place.face;
    data.m_preferences.m_hairStyleId = place.hairStyle;
    data.m_preferences.m_hairColorId = place.hairColor;
    data.m_preferences.m_facialHairId = place.facialHair;
    data.m_preferences.m_bodyShape = place.appearance & 7u;
    data.m_preferences.m_eyeColor = place.appearance >> 3;
    data.m_model = model;
    model->m_refCount++;
    CCharacterComponent::ValidateComponentData(&data, COMPONENT_CONTEXT_2);
    this->m_component = CCharacterComponent::AllocComponent();
    this->m_component->Init(&data, nullptr);

    for (uint32_t i = 0; i < WORN; i++) {
        if (place.worn[i]) {
            this->m_component->AddItemBySlot(WORN_SLOTS[i], place.worn[i], 0);
        }
    }

    this->PaintTabard();

    // A hunter shows the bow, as on the character screen.
    bool hunter = place.classId == CLASS_HUNTER && place.hands[2].displayId;

    for (uint32_t i = 0; i < HANDS; i++) {
        const Weapon& weapon = place.hands[i];
        ItemDisplayInfoRec item;

        if ((HAND_SLOTS[i] == INVSLOT_RANGED) != hunter || !weapon.displayId || !g_itemDisplayInfoDB.GetRecord(weapon.displayId, &item)) {
            continue;
        }

        CCharacterComponent::AddHandItem(model, &item, HAND_SLOTS[i], SHEATHE_NONE, false, weapon.inventoryType == INVTYPE_SHIELD, weapon.inventoryType == INVTYPE_RANGEDRIGHT, WeaponVisual(item, weapon.enchantments));
    }

    model->Release();
}

// A guild tabard needs the guild's emblem. The first look at a guild asks the server for it; OnGuild follows.
void ModelFrame::PaintTabard() {
    if (!this->m_component || !this->m_place || this->m_place > s_numPlaces) {
        return;
    }

    const Place& place = s_places[this->m_place - 1];
    ItemDisplayInfoRec tabard;

    if (!place.guildId || !place.worn[WORN - 1] || !g_itemDisplayInfoDB.GetRecord(place.worn[WORN - 1], &tabard) || !(tabard.m_flags & 0x1)) {
        return;
    }

    int32_t emblemStyle;
    int32_t emblemColor;
    int32_t borderStyle;
    int32_t borderColor;
    int32_t background;

    if (GuildGetGuildTabard(place.guid, place.guildId, &ModelFrame::OnGuild, nullptr, emblemStyle, emblemColor, borderStyle, borderColor, background)) {
        this->m_component->ApplyGuildColor(emblemStyle, emblemColor, borderStyle, borderColor, background);
    }
}

void ModelFrame::OnGuild(int32_t guildId, const WOWGUID& guid, void* param, bool success) {
    if (!success) {
        return;
    }

    for (ModelFrame* frame = ModelFrame::s_first; frame; frame = frame->m_next) {
        frame->PaintTabard();
    }
}

float ModelFrame::PlayEmote(uint32_t animation) {
    if (!this->m_model || !this->m_model->IsLoaded(0, 0) || !this->m_model->HasSequence(animation)) {
        return 0.0f;
    }

    M2SequenceInfo info;
    info.Clear();
    this->m_model->GetSequenceInfo(animation, 0, info);

    if (!info.m_duration) {
        return 0.0f;
    }

    // CGCharacterModelBase::UpdateModel goes back to standing at the reset time.
    this->m_model->SetBoneSequence(0xFFFFFFFF, animation, 0, 0, 1.0f, 1, 1);
    this->m_sequenceResetTime = OsGetAsyncTimeMs() + info.m_duration;
    return info.m_duration * 0.001f;
}

int32_t Script_GetNumPlaces(lua_State* L) {
    lua_pushnumber(L, s_numPlaces);
    return 1;
}

int32_t Script_GetPlace(lua_State* L) {
    uint32_t index = lua_isnumber(L, 1) ? static_cast<uint32_t>(lua_tonumber(L, 1)) - 1 : MAX_PLACES;

    if (index >= s_numPlaces) {
        return 0;
    }

    const Place& place = s_places[index];
    WOWGUID none = WOWGUID();
    NameCache* name = g_nameDBCache.GetRecord(place.guid.m_guid, none, nullptr, nullptr, false);
    ChrClassesRec* chrClass = g_chrClassesDB.GetRecord(place.classId);
    char fullName[308];

    if (name) {
        lua_pushstring(L, name->FullName(fullName, 305));
    } else {
        lua_pushnil(L);
    }

    lua_pushstring(L, chrClass ? chrClass->m_filename : "");
    lua_pushnumber(L, place.reason);
    lua_pushnumber(L, place.value);
    return 4;
}

int32_t Script_SetPlace(lua_State* L) {
    ModelFrame* frame = static_cast<ModelFrame*>(FrameScript_GetObjectThis(L, ModelFrame::GetObjectType()));
    int32_t place = lua_isnumber(L, 2) ? static_cast<int32_t>(lua_tonumber(L, 2)) : 0;
    frame->SetPlace(place > 0 ? place : 0);
    return 0;
}

int32_t Script_PlayEmote(lua_State* L) {
    ModelFrame* frame = static_cast<ModelFrame*>(FrameScript_GetObjectThis(L, ModelFrame::GetObjectType()));

    if (!lua_isnumber(L, 2)) {
        luaL_error(L, "Usage: CenturionPodium_PlayEmote(frame, animation)");
        return 0;
    }

    float seconds = frame->PlayEmote(static_cast<uint32_t>(lua_tonumber(L, 2)));

    if (seconds <= 0.0f) {
        return 0;
    }

    lua_pushnumber(L, seconds);
    return 1;
}

}

void Read(CDataStore* msg, bool matchOver) {
    s_numPlaces = 0;
    s_extraColumns = 0;

    while (msg->m_size >= msg->m_read + 6) {
        uint32_t magic;
        uint8_t version;
        msg->Get(magic);
        msg->Get(version);

        if (version != VERSION) {
            return;
        }

        if (magic == HARD_CONTROL_MAGIC) {
            if (msg->m_size < msg->m_read + 4 || !ReadHardControl(msg)) {
                return;
            }
        } else if (magic != MAGIC || !matchOver || !ReadPlaces(msg)) {
            return;
        }
    }
}

uint32_t ExtraColumns() {
    return CGBattlefieldInfo::m_activeIndex >= 0 ? s_extraColumns : 0;
}

int32_t PushColumnInfo(lua_State* L) {
    lua_pushstring(L, "Hard CC");
    lua_pushstring(L, "");
    lua_pushstring(L, "Seconds you kept enemies stunned, feared, polymorphed or otherwise out of control.");
    return 3;
}

void RegisterCVars() {
    CVar::Register("victoryPodium", "Show the best players of the winning side beside the final battleground and arena scores.", 0x10, "1", nullptr, CATEGORY_GAME, false, nullptr, false);
}

void RegisterFrames() {
    FrameXML_RegisterFactory(ModelFrame::TYPE_NAME, ModelFrame::Create, false);
}

void RegisterScriptFunctions() {
    FrameScript_RegisterFunction("CenturionPodium_GetNumPlaces", &Script_GetNumPlaces);
    FrameScript_RegisterFunction("CenturionPodium_GetPlace", &Script_GetPlace);
    FrameScript_RegisterFunction("CenturionPodium_SetPlace", &Script_SetPlace);
    FrameScript_RegisterFunction("CenturionPodium_PlayEmote", &Script_PlayEmote);
}

void UnregisterScriptFunctions() {
    FrameScript_UnregisterFunction("CenturionPodium_GetNumPlaces");
    FrameScript_UnregisterFunction("CenturionPodium_GetPlace");
    FrameScript_UnregisterFunction("CenturionPodium_SetPlace");
    FrameScript_UnregisterFunction("CenturionPodium_PlayEmote");
}
}
