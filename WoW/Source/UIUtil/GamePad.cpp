#include "WoW/Source/UIUtil/GamePad.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/Event/EvtInput.h"
#include "Engine/Source/Frame/CSimpleEditBox.h"
#include "Engine/Source/Frame/CSimpleTop.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/lua-5.1/src/lua.h"
#include "Engine/Source/Os/Gui.h"
#include "Engine/Source/Os/Input.h"
#include "Engine/Source/Os/TimeManager.h"
#include "WoW/Source/Object/ObjectClient/GameObject_C.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Camera.h"
#include "WoW/Source/UIUtil/Cursor.h"
#include "WoW/Source/Ui/SpellBookFrame.h"
#include "WoW/Source/WorldClient/FrameTime.h"
#include "WoW/Source/UIUtil/InputControl.h"
#include "WoW/Source/Ui/GameUI.h"
#include "WoW/Source/Ui/UIBindings.h"
#include "WoW/Source/Ui/WorldFrame.h"

#include <Windows.h>
#include <Xinput.h>
#if defined(WOWDECOMP_ARCH_64)
#include "Engine/Source/Os/Win64/DualSense.h"
#endif
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <string_view>

namespace {
constexpr uint32_t moveForward = 0x10;
constexpr uint32_t moveBackward = 0x20;
constexpr uint32_t strafeLeft = 0x40;
constexpr uint32_t strafeRight = 0x80;
constexpr uint32_t otherSteering = 0x6000303; // Mouse buttons, turn keys and legacy joystick look.

struct Button {
    const char* name;
    WORD mask;
};

constexpr Button buttons[] = {
    {"A", XINPUT_GAMEPAD_A}, {"B", XINPUT_GAMEPAD_B}, {"X", XINPUT_GAMEPAD_X}, {"Y", XINPUT_GAMEPAD_Y},
    {"LB", XINPUT_GAMEPAD_LEFT_SHOULDER}, {"RB", XINPUT_GAMEPAD_RIGHT_SHOULDER},
    {"BACK", XINPUT_GAMEPAD_BACK}, {"START", XINPUT_GAMEPAD_START},
    {"LS", XINPUT_GAMEPAD_LEFT_THUMB}, {"RS", XINPUT_GAMEPAD_RIGHT_THUMB},
    {"DPADUP", XINPUT_GAMEPAD_DPAD_UP}, {"DPADDOWN", XINPUT_GAMEPAD_DPAD_DOWN},
    {"DPADLEFT", XINPUT_GAMEPAD_DPAD_LEFT}, {"DPADRIGHT", XINPUT_GAMEPAD_DPAD_RIGHT},
};
constexpr const char* layers[] = {"", "LT+", "RT+", "LT+RT+"};
constexpr WORD directions = XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN
    | XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT;
constexpr WORD menuButtons = directions | XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_X;
constexpr WORD shoulders = XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER;
// A lone bumper waits this long for the other one before its own binding runs (WoW Forever's
// both-bumpers modifier: right stick zooms, right stick click flips, left stick click centres).
constexpr uint32_t chordWindowMs = 100;
constexpr uint32_t cursorIdleMs = 2000;

constexpr char defaultBindings[] =
    "A=JUMP;X=ACTIONBUTTON1;B=ACTIONBUTTON2;"
    "Y=ACTIONBUTTON3;RB=ACTIONBUTTON4;DPADUP=ACTIONBUTTON5;"
    "DPADRIGHT=ACTIONBUTTON6;DPADDOWN=ACTIONBUTTON7;DPADLEFT=ACTIONBUTTON8;"
    "LB=TARGETNEARESTENEMY;LS=TOGGLEAUTORUN;RS=INTERACTTARGET;"
    "START=TOGGLEGAMEMENU;BACK=CURSOR;LT+X=ACTIONBUTTON9;"
    "LT+B=ACTIONBUTTON10;LT+Y=ACTIONBUTTON11;LT+RB=ACTIONBUTTON12;"
    "LT+A=MULTIACTIONBAR1BUTTON1;LT+DPADUP=MULTIACTIONBAR1BUTTON2;LT+DPADRIGHT=MULTIACTIONBAR1BUTTON3;"
    "LT+DPADDOWN=MULTIACTIONBAR1BUTTON4;LT+DPADLEFT=MULTIACTIONBAR1BUTTON5;LT+LB=TARGETPREVIOUSENEMY;"
    "LT+RS=ASSISTTARGET;LT+START=TOGGLEWORLDMAP;LT+BACK=OPENALLBAGS;"
    "RT+X=MULTIACTIONBAR2BUTTON1;RT+B=MULTIACTIONBAR2BUTTON2;RT+Y=MULTIACTIONBAR2BUTTON3;"
    "RT+RB=MULTIACTIONBAR2BUTTON4;RT+A=MULTIACTIONBAR2BUTTON5;RT+DPADUP=MULTIACTIONBAR2BUTTON6;"
    "RT+DPADRIGHT=MULTIACTIONBAR2BUTTON7;RT+DPADDOWN=MULTIACTIONBAR2BUTTON8;RT+DPADLEFT=MULTIACTIONBAR2BUTTON9;"
    "RT+LB=TARGETNEARESTFRIEND;RT+RS=TARGETSELF;RT+START=TOGGLESPELLBOOK;"
    "RT+BACK=TOGGLECHARACTER0;LT+RT+X=MULTIACTIONBAR3BUTTON1;LT+RT+B=MULTIACTIONBAR3BUTTON2;"
    "LT+RT+Y=MULTIACTIONBAR3BUTTON3;LT+RT+RB=MULTIACTIONBAR3BUTTON4;LT+RT+A=MULTIACTIONBAR3BUTTON5;"
    "LT+RT+DPADUP=MULTIACTIONBAR3BUTTON6;LT+RT+DPADDOWN=MULTIACTIONBAR3BUTTON8;LT+RT+LB=MULTIACTIONBAR3BUTTON7;"
    "LT+RT+DPADRIGHT=NEXTACTIONPAGE;LT+RT+DPADLEFT=PREVIOUSACTIONPAGE;";

CVar *enabled, *faceMovement, *followCamera, *invertY, *cameraSpeed;
CVar *leftDeadzone, *rightDeadzone, *cameraCurve, *cursorSpeed, *stateVar, *menuVar, *bindingsVar;
CVar *dualSenseVar, *radialVar;
bool dualSenseActive;

struct HeldButton {
    std::string command;
    int layer = 0;
};
std::array<HeldButton, std::size(buttons)> held;
std::array<std::array<std::string, std::size(buttons)>, std::size(layers)> bindings;
std::string savedBindings;
constexpr const char* bindingsFile = "WTF\\CenturionGamePad.bindings";
constexpr const char* bindingsTemp = "WTF\\CenturionGamePad.bindings.tmp";
constexpr size_t maxBindingsLength = 8192;
DWORD slot = XUSER_MAX_COUNT;
uint32_t nextScan;
WORD previousButtons;
bool needNeutral = true;
bool leftTrigger, rightTrigger, cursorMode;
CGCamera* lookCamera;
CGCamera* facingCamera;
uint32_t endLookAt;
float cursorX, cursorY;
int repeatingButton = -1;
uint32_t repeatAt;
lua_State* hudContext;
int previousLayer = -2;
bool shoulderChord;
WORD pendingShoulder;
uint32_t pendingSince;
bool cursorHidden;
float radialX = 2.0f, radialY = 2.0f;
bool mousePositionKnown;
int32_t lastMouseX, lastMouseY;
uint32_t mouseMovedAt;

float Option(const CVar* setting, float minimum, float maximum, float fallback) {
    float value = setting->m_floatValue;
    return std::isfinite(value) ? std::clamp(value, minimum, maximum) : fallback;
}

bool SaveBindings(CVar*, const char*, const char* value, void*) {
    if (!value || !CGGameUI::CanPerformAction(13)) {
        return false;
    }
    std::string_view map = std::string_view(value) == "RESET" ? defaultBindings : value;
    if (map.size() >= maxBindingsLength) {
        return false;
    }

    CreateDirectoryA("WTF", nullptr);
    std::ofstream file(bindingsTemp, std::ios::binary | std::ios::trunc);
    file.write(map.data(), map.size());
    file.close();
    return file && MoveFileExA(bindingsTemp, bindingsFile, MOVEFILE_REPLACE_EXISTING);
}

void ParseBindings(std::string_view overrides) {
    bindings = {};
    const std::string combined = std::string(defaultBindings) + std::string(overrides);
    std::string_view next = combined;
    while (!next.empty()) {
        const size_t end = next.find(';');
        const std::string_view entry = next.substr(0, end);
        next.remove_prefix(end == next.npos ? next.size() : end + 1);
        const size_t equals = entry.find('=');
        if (equals == entry.npos) {
            continue;
        }

        auto key = entry.substr(0, equals);
        const auto command = entry.substr(equals + 1);
        if (command.size() > 63 || command.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != command.npos) {
            continue;
        }
        for (int layer = std::size(layers) - 1; layer >= 0; --layer) {
            const std::string_view prefix = layers[layer];
            if (key.substr(0, prefix.size()) != prefix) {
                continue;
            }
            key.remove_prefix(prefix.size());
            for (size_t button = 0; button < std::size(buttons); ++button) {
                if (key == buttons[button].name) {
                    bindings[layer][button] = command == "NONE" ? "" : std::string(command);
                    break;
                }
            }
            break;
        }
    }
}

void ReadBindings() {
    const char* configured = bindingsVar->m_stringValue.m_str;
    std::string_view value = configured && *configured ? configured : defaultBindings;
    if (value == "RESET") {
        // The save callback already persisted the default map.
        bindingsVar->InternalSet(defaultBindings, true, false, false, false);
        value = defaultBindings;
    }
    if (savedBindings != value) {
        ParseBindings(value);
        savedBindings = value;
    }
}

bool ReadXInput(uint32_t now, XINPUT_STATE& state) {
    using GetState = DWORD (WINAPI*)(DWORD, XINPUT_STATE*);
    static const auto getState = []() -> GetState {
        // xinput1_4 comes with Windows 8 and newer. Windows 7 has xinput9_1_0, and xinput1_3 once the
        // DirectX runtime is installed. Loaded by full System32 path, which works on every version
        // (LOAD_LIBRARY_SEARCH_SYSTEM32 needs an update that Windows 7 can lack).
        static const wchar_t* const names[] = {L"\\xinput1_4.dll", L"\\xinput1_3.dll", L"\\xinput9_1_0.dll"};
        wchar_t path[MAX_PATH];
        const UINT length = GetSystemDirectoryW(path, MAX_PATH);
        if (!length || length + 20 > MAX_PATH) {
            return nullptr;
        }
        for (const wchar_t* name : names) {
            wcscpy_s(path + length, MAX_PATH - length, name);
            if (HMODULE module = LoadLibraryW(path)) {
                if (auto found = reinterpret_cast<GetState>(GetProcAddress(module, "XInputGetState"))) {
                    return found;
                }
                FreeLibrary(module);
            }
        }
        return nullptr;
    }();
    if (!getState) {
        return false;
    }

    if (slot < XUSER_MAX_COUNT) {
        if (getState(slot, &state) == ERROR_SUCCESS) {
            return true;
        }
        slot = XUSER_MAX_COUNT;
        nextScan = now + 2000;
    }
    if (static_cast<int32_t>(now - nextScan) < 0 && nextScan) {
        return false;
    }
    nextScan = now + 2000;
    for (DWORD candidate = 0; candidate < XUSER_MAX_COUNT; ++candidate) {
        if (getState(candidate, &state) == ERROR_SUCCESS) {
            slot = candidate;
            needNeutral = true;
            return true;
        }
    }
    return false;
}

bool ReadPad(HWND window, uint32_t now, XINPUT_STATE& state) {
#if defined(WOWDECOMP_ARCH_64)
    // Prefer an existing XInput slot (including Steam Input or DS4Windows).
    // Stay with one source until disconnect so a physical pad cannot fire twice.
    if (!dualSenseActive && ReadXInput(now, state)) {
        DualSense::Stop();
        return true;
    }
    dualSenseActive = DualSense::Poll(window, now, state.Gamepad);
    return dualSenseActive;
#else
    return ReadXInput(now, state);
#endif
}

C2Vector Stick(SHORT x, SHORT y, float deadzone) {
    const float sx = std::clamp(x / 32767.0f, -1.0f, 1.0f);
    const float sy = std::clamp(y / 32767.0f, -1.0f, 1.0f);
    const float length = std::hypot(sx, sy);
    if (length <= deadzone) {
        return {0, 0};
    }
    const float magnitude = (std::min(1.0f, length) - deadzone) / (1.0f - deadzone);
    return {sx * magnitude / length, sy * magnitude / length};
}

void Notify(const char* code) {
    if (FrameScript_GetContext()) {
        FrameScript_Execute(code, "CenturionGamePad", "CenturionGamePad");
    }
}

void NotifyLayer(int layer) {
    lua_State* context = FrameScript_GetContext();
    if (layer == previousLayer && context == hudContext) {
        return;
    }
    hudContext = context;
    previousLayer = layer;
    dualSenseVar->Set(dualSenseActive ? 1 : 0, true, false, false, false);
    stateVar->Set(layer, true, false, false, false);
    char code[128];
    std::snprintf(code, sizeof(code), "if CenturionGamePadHUD_SetState then CenturionGamePadHUD_SetState(%d) end", layer);
    Notify(code);
}

void NotifyButton(size_t button, int layer, bool down) {
    char code[152];
    std::snprintf(code, sizeof(code),
        "if CenturionGamePadHUD_Press then CenturionGamePadHUD_Press('%s%s',%d) end",
        layers[layer], buttons[button].name, down ? 1 : 0);
    Notify(code);
}

void NotifyMenu(size_t button) {
    char code[144];
    std::snprintf(code, sizeof(code),
        "if CenturionGamePadMenu_Press then CenturionGamePadMenu_Press('%s') end", buttons[button].name);
    Notify(code);
}

// ------------------------------------------------------------ soft interact
// WoW Forever's gamepad mode turns on soft interact targeting (SoftTargetInteract 1, range 20,
// arc 1 = in front) and shows the interact icon over the chosen NPC or object; the interact
// button then uses it. 3.3.5 has none of it: this picks the target with the client's own
// hover-cursor rules (CGWorldFrame::CursorTrackUnit / CursorTrackObject) and the Lua side
// (CenturionGamePadInteract.lua) draws the prompt from GetGamePadInteract().
constexpr float softRange = 20.0f;
constexpr float softArcCos = 0.34202f; // 70 degrees either side of the character's facing
WOWGUID softGuid;
int32_t softMode;
bool softUnable;
char softFile[260];
uint32_t nextSoftScan;
bool padActive;

struct SoftSearch {
    CGPlayer_C* player;
    C3Vector origin;
    float facingX, facingY;
    float bestScore;
    WOWGUID best;
    int32_t mode;
    bool unable;
    char file[260];
};

int32_t UnitSoftMode(CGPlayer_C* player, CGUnit_C* unit, float distanceSq, bool& unable, char* file, uint32_t size) {
    const float reach = unit->m_unit->m_unitFieldCombatreach + 4.0f;
    unable = reach * reach < distanceSq;
    if (player->CanInteractNow(unit) && unit->m_unit->m_unitNpcFlags) {
        // the usable form of the cursor; the prompt shows "too far" itself
        if (const int32_t mode = unit->GetCursorOverride(0)) {
            if (mode == 53) {
                unit->GetCursorFile(0, file, size);
            }
            return mode;
        }
        const uint32_t flags = unit->m_unit->m_unitNpcFlags;
        if (flags & 0x1000) return 18;                      // repair
        if (flags & 0x10000) return 22;                     // innkeeper
        if (flags & 0x2000) return 9;                       // flight master
        if (flags & 0x10) return 10;                        // trainer
        if (flags & 0xC000) return 6;                       // spirit healer / guide
        if (flags & 0x820000) return 3;                     // banker, auctioneer
        if (flags & 0x1C0000) return 6;                     // tabard, battlemaster, petition
        if (flags & 0x200000) return 3;                     // stable
        if (flags & 0x400000) return 6;
        if (flags & 0x80) return 8;                         // vendor
        if (flags & 0x1) return 6;                          // gossip
        if (flags & 0x1000000) return 5;                    // spell click
        if (unit->CanBeSpellClickedByLocalPlayer(player)) return 26;
        return 0;
    }
    if (unit->CanBeLooted(FrameTime::s_curTimeMs)) {
        unable = false;
        if (player->CanLoot(unit) || player->m_lootTarget == unit->m_obj->m_guid) {
            return CGGameUI::IsAutoLooting() ? 16 : 8;
        }
        return 0;
    }
    if ((unit->m_unit->m_unitFieldFlags & 0x4000000) && !(unit->m_obj->m_type & TYPEMASK_PLAYER)
        && CGSpellBook::GetSkinningSpell(unit)) {
        unable = 25.0f < distanceSq;
        switch (unit->GetSkinningType()) {
            case 0: return 12;
            case 1: return 13;
            case 2:
            case 3: return 11;
            default: return 0;
        }
    }
    return 0;
}

int32_t CollectSoftTarget(WOWGUID guid, void* param) {
    auto& search = *static_cast<SoftSearch*>(param);
    if (guid == search.player->m_obj->m_guid) {
        return 1;
    }
    CGObject_C* object = ClntObjMgrObjectPtr(guid, TYPEMASK_OBJECT, __FILE__, __LINE__);
    if (!object || !(object->m_obj->m_type & (TYPEMASK_UNIT | TYPEMASK_GAMEOBJECT)) || !object->CanHighlight()) {
        return 1;
    }
    const C3Vector position = object->GetPosition();
    const float dx = position.x - search.origin.x;
    const float dy = position.y - search.origin.y;
    const float dz = position.z - search.origin.z;
    const float distanceSq = dx * dx + dy * dy + dz * dz;
    if (distanceSq > softRange * softRange) {
        return 1;
    }
    const float flat = std::sqrt(dx * dx + dy * dy);
    const float facing = flat > 0.5f ? (dx * search.facingX + dy * search.facingY) / flat : 1.0f;
    if (facing < softArcCos) {
        return 1;
    }

    bool unable = false;
    char file[260] = {};
    int32_t mode = 0;
    if (object->m_obj->m_type & TYPEMASK_UNIT) {
        mode = UnitSoftMode(search.player, static_cast<CGUnit_C*>(object), distanceSq, unable, file, sizeof(file));
    } else {
        auto* gameObject = static_cast<CGGameObject_C*>(object);
        mode = gameObject->CanChangeCursor();
        if (mode == 53) {
            gameObject->GetCursorFile(file, sizeof(file));
        }
        // 3.3.5 objects use from about 5 yards (the cursor's own "unable" art is for units)
        unable = distanceSq > 25.0f;
    }
    if (!mode || (mode >= 27 && mode < 53)) {
        return 1;
    }
    // nearest wins, with what is straight ahead counted closer
    const float score = std::sqrt(distanceSq) * (2.0f - facing);
    if (score < search.bestScore) {
        search.bestScore = score;
        search.best = guid;
        search.mode = mode;
        search.unable = unable;
        std::memcpy(search.file, file, sizeof(file));
    }
    return 1;
}

void ClearSoftTarget() {
    softGuid = WOWGUID();
    softMode = 0;
}

void UpdateSoftTarget(uint32_t now, bool allowed) {
    if (!allowed) {
        ClearSoftTarget();
        return;
    }
    if (static_cast<int32_t>(now - nextSoftScan) < 0) {
        return;
    }
    nextSoftScan = now + 100;
    CGPlayer_C* player = ClntObjMgrGetActivePlayerObj();
    if (!player || player->m_unit->m_unitFieldHealth <= 0) {
        ClearSoftTarget();
        return;
    }
    const float facing = player->GetFacing();
    SoftSearch search{player, player->GetPosition(), std::cos(facing), std::sin(facing), 1.0e9f, WOWGUID(), 0, false, {}};
    ClntObjMgrEnumVisibleObjects(CollectSoftTarget, &search);
    softGuid = search.best;
    softMode = search.mode;
    softUnable = search.unable;
    std::memcpy(softFile, search.file, sizeof(softFile));
}

// Interact with the soft target the way a right click on it would. False when there is none.
bool InteractSoftTarget() {
    if (!softMode) {
        return false;
    }
    CGObject_C* object = ClntObjMgrObjectPtr(softGuid, TYPEMASK_OBJECT, __FILE__, __LINE__);
    if (!object) {
        ClearSoftTarget();
        return false;
    }
    object->OnRightClick();
    nextSoftScan = 0;
    return true;
}

// The button bound to interact on the base layer, for the prompt's glyph.
const char* InteractButton() {
    for (size_t button = 0; button < std::size(buttons); ++button) {
        const std::string& command = bindings[0][button];
        if (command == "INTERACTTARGET" || command == "INTERACTMOUSEOVER") {
            return buttons[button].name;
        }
    }
    return nullptr;
}

// GetGamePadInteract() -> nil | cursor, x, y, button, unable
// x and y are fractions of the world frame from its bottom left; cursor is a cursor file name
// (Interface\Cursor\<name>) or a full texture path.
int32_t Script_GetGamePadInteract(lua_State* L) {
    CGWorldFrame* worldFrame = CGWorldFrame::s_currentWorldFrame;
    CGObject_C* object = softMode ? ClntObjMgrObjectPtr(softGuid, TYPEMASK_OBJECT, __FILE__, __LINE__) : nullptr;
    if (!padActive || !object || !worldFrame) {
        lua_pushnil(L);
        return 1;
    }
    C3Vector position = object->GetNamePosition();
    position.z += 0.5f;
    C3Vector screen;
    const float width = worldFrame->m_rect.maxX - worldFrame->m_rect.minX;
    const float height = worldFrame->m_rect.maxY - worldFrame->m_rect.minY;
    if (!worldFrame->GetScreenCoordinates(position, &screen, nullptr) || width <= 0.0f || height <= 0.0f) {
        lua_pushnil(L);
        return 1;
    }
    const char* cursor = softMode == 53 ? softFile : CursorGetModeName(softMode);
    if (!cursor || !*cursor) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushstring(L, cursor);
    lua_pushnumber(L, screen.x / width);
    lua_pushnumber(L, screen.y / height);
    const char* button = InteractButton();
    if (button) {
        lua_pushstring(L, button);
    } else {
        lua_pushnil(L);
    }
    lua_pushboolean(L, softUnable);
    return 5;
}

void ReleaseButton(size_t button, bool dispatch);

bool RadialOpen() {
    return radialVar && radialVar->m_intValue;
}

void CloseRadial() {
    if (RadialOpen()) {
        Notify("if CenturionGamePadRadial then CenturionGamePadRadial:Hide() end");
        radialVar->Set(0, true, false, false, false);
    }
    radialX = radialY = 2.0f;
}

// WoW Forever's radial menu (CenturionGamePadRadial.lua): while it is open every button goes to it.
void RadialButtons(WORD current) {
    for (size_t button = 0; button < std::size(buttons); ++button) {
        const WORD mask = buttons[button].mask;
        if (!((current ^ previousButtons) & mask)) {
            continue;
        }
        const bool down = (current & mask) != 0;
        if (!down) {
            ReleaseButton(button, true);
        }
        char code[144];
        std::snprintf(code, sizeof(code),
            "if CenturionGamePadRadial_Press then CenturionGamePadRadial_Press('%s',%d) end",
            buttons[button].name, down ? 1 : 0);
        Notify(code);
    }
    previousButtons = current;
}

void RadialStick(SHORT x, SHORT y) {
    // Raw stick: Forever's menu applies its own 0.2 / 0.5 radii.
    const float sx = std::round(std::clamp(x / 32767.0f, -1.0f, 1.0f) * 100.0f) / 100.0f;
    const float sy = std::round(std::clamp(y / 32767.0f, -1.0f, 1.0f) * 100.0f) / 100.0f;
    if (sx == radialX && sy == radialY) {
        return;
    }
    radialX = sx;
    radialY = sy;
    char code[128];
    std::snprintf(code, sizeof(code),
        "if CenturionGamePadRadial_Stick then CenturionGamePadRadial_Stick(%.2f,%.2f) end", sx, sy);
    Notify(code);
}

void RunCommand(const std::string& command, bool down) {
    if (command == "CLICK" || command == "RIGHTCLICK") {
#if defined(WOWDECOMP_ARCH_64)
        OsInputSetGamePadButton(command == "CLICK" ? MOUSE_BUTTON_LEFT : MOUSE_BUTTON_RIGHT, down);
#endif
    } else if (command != "CURSOR" && CGUIBindings::s_bindings && CSimpleTop::s_instance) {
        CGUIBindings::s_bindings->ExecGamePadCommand(command.c_str(), down);
    }
}

void ReleaseButton(size_t button, bool dispatch = true) {
    HeldButton released = std::move(held[button]);
    held[button] = {};
    if (released.command.empty()) {
        return;
    }
    const auto match = [&](const HeldButton& other) { return released.command == other.command; };
    if ((dispatch || released.command == "CLICK" || released.command == "RIGHTCLICK")
        && std::none_of(held.begin(), held.end(), match)) {
        RunCommand(released.command, false);
    }
    NotifyButton(button, released.layer, false);
}

void ShoulderCamera(WORD mask, uint32_t now) {
    auto* camera = CGWorldFrame::GetActiveCamera();
    if (!camera) {
        return;
    }
    constexpr float pi = 3.14159265f;
    if (mask == XINPUT_GAMEPAD_RIGHT_THUMB) {
        // Flip: look at the character from the front (or back again).
        const float yaw = camera->m_yaw > 0.0f ? camera->m_yaw - pi : camera->m_yaw + pi;
        camera->SetDesiredYawAngle(yaw, 0.0f, 0.5f, now);
    } else if (mask == XINPUT_GAMEPAD_LEFT_THUMB) {
        camera->SetDesiredYawAngle(0.0f, 0.0f, 0.5f, now);
    }
}

// Both bumpers held = Forever's modifier. Returns the buttons the bindings should see.
WORD ApplyShoulderChord(WORD current, int layer, uint32_t now) {
    if (!(current & shoulders)) {
        shoulderChord = false;
    }
    const bool canChord = !layer && !menuVar->m_intValue;
    if (canChord && !shoulderChord && (current & shoulders) == shoulders) {
        shoulderChord = true;
        pendingShoulder = 0;
        for (size_t button = 0; button < std::size(buttons); ++button) {
            if (buttons[button].mask & shoulders) {
                ReleaseButton(button);
            }
        }
    }
    if (shoulderChord) {
        pendingShoulder = 0;
        return current & ~shoulders;
    }
    if (pendingShoulder) {
        if (!(current & pendingShoulder)) {
            current |= pendingShoulder; // A quick tap: press now, release next frame.
            pendingShoulder = 0;
        } else if (!canChord || static_cast<int32_t>(now - pendingSince) >= static_cast<int32_t>(chordWindowMs)) {
            pendingShoulder = 0;
        } else {
            current &= ~pendingShoulder;
        }
    } else if (canChord) {
        const WORD pressed = current & ~previousButtons & shoulders;
        if (pressed) {
            pendingShoulder = pressed;
            pendingSince = now;
            current &= ~pressed;
        }
    }
    return current;
}

void ApplyButtons(const XINPUT_GAMEPAD& pad, int layer, uint32_t now) {
    if (RadialOpen()) {
        shoulderChord = false;
        pendingShoulder = 0;
        repeatingButton = -1;
        RadialButtons(pad.wButtons);
        return;
    }
    const WORD current = ApplyShoulderChord(pad.wButtons, layer, now);
    for (size_t button = 0; button < std::size(buttons); ++button) {
        const WORD mask = buttons[button].mask;
        if (!((current ^ previousButtons) & mask)) {
            continue;
        }
        if (!(current & mask)) {
            ReleaseButton(button);
            continue;
        }
        if (shoulderChord && (mask == XINPUT_GAMEPAD_RIGHT_THUMB || mask == XINPUT_GAMEPAD_LEFT_THUMB)) {
            ShoulderCamera(mask, now);
            continue;
        }
        if (!layer && (mask & menuButtons) && menuVar->m_intValue) {
            NotifyMenu(button);
            if (mask & directions) {
                repeatingButton = static_cast<int>(button);
                repeatAt = now + 400;
            }
            continue;
        }

        std::string command = bindings[layer][button];
        if (cursorMode && !layer && (mask == XINPUT_GAMEPAD_A || mask == XINPUT_GAMEPAD_B)) {
            command = mask == XINPUT_GAMEPAD_A ? "CLICK" : "RIGHTCLICK";
        }
        if (command.empty()) {
            continue;
        }
        if (!layer && (command == "RADIAL" || (command == "TOGGLEGAMEMENU" && mask == XINPUT_GAMEPAD_START))) {
            // Start opens Forever's radial menu (the Lua side still closes open windows first).
            Notify("if CenturionGamePadRadial_MenuButton then CenturionGamePadRadial_MenuButton() end");
            continue;
        }
        if ((command == "INTERACTTARGET" || command == "INTERACTMOUSEOVER") && InteractSoftTarget()) {
            NotifyButton(button, layer, true);
            NotifyButton(button, layer, false);
            continue;
        }
        const auto match = [&](const HeldButton& other) { return command == other.command; };
        const bool newCommand = std::none_of(held.begin(), held.end(), match);
        held[button] = {command, layer};
        if (command == "CURSOR") {
            cursorMode = !cursorMode;
            cursorX = cursorY = 0;
        } else if (newCommand) {
            RunCommand(command, true);
        }
        NotifyButton(button, layer, true);
    }
    previousButtons = current;

    if (repeatingButton >= 0) {
        if (layer || !menuVar->m_intValue || !(pad.wButtons & buttons[repeatingButton].mask)) {
            repeatingButton = -1;
        } else if (static_cast<int32_t>(now - repeatAt) >= 0) {
            repeatAt = now + 110;
            NotifyMenu(repeatingButton);
        }
    }
}

void StopLook(CGInputControl& input) {
    if (lookCamera && lookCamera == CGWorldFrame::GetActiveCamera() && !(input.m_flags & otherSteering)) {
        lookCamera->DisableFreeLook(0);
    }
    lookCamera = nullptr;
}

void SetFacingCamera(CGCamera* camera) {
    if (facingCamera != camera) {
        if (facingCamera && facingCamera == CGWorldFrame::GetActiveCamera() && facingCamera->m_ignoreFacingRefs > 0) {
            facingCamera->DecIgnoreFacing();
        }
        facingCamera = camera;
        if (facingCamera) {
            facingCamera->IncIgnoreFacing();
        }
    }
}

void MoveCursor(HWND window, const C2Vector& stick, float dt) {
    RECT area;
    if (!GetClientRect(window, &area) || area.right <= 0 || area.bottom <= 0) {
        return;
    }
    const float speed = Option(cursorSpeed, 0.2f, 4.0f, 1.2f) * area.bottom * dt;
    cursorX += stick.x * speed;
    cursorY -= stick.y * speed;
    const int dx = static_cast<int>(cursorX);
    const int dy = static_cast<int>(cursorY);
    cursorX -= dx;
    cursorY -= dy;
    if (dx || dy) {
        int32_t x, y;
        OsInputGetMousePosition(&x, &y);
        OsInputSetMousePosition(std::clamp<int32_t>(x + dx, 0, area.right - 1),
                                std::clamp<int32_t>(y + dy, 0, area.bottom - 1));
    }
}

void ShowIdleCursor() {
    if (!cursorHidden) {
        return;
    }
    cursorHidden = false;
    if (g_theGxDevicePtr && Input::s_mouseMode == MOUSE_MODE_NORMAL && !g_theGxDevicePtr->m_cursorVisible) {
        g_theGxDevicePtr->CursorSetVisible(1);
    }
}

// Gamepad mode hides the mouse cursor after 2 s without mouse movement; moving the mouse brings it back.
void UpdateIdleCursor(uint32_t now) {
    int32_t x, y;
    OsInputGetMousePosition(&x, &y);
    const bool moved = !mousePositionKnown || x != lastMouseX || y != lastMouseY;
    mousePositionKnown = true;
    lastMouseX = x;
    lastMouseY = y;
    // Mouselook, the stick cursor and any mouse button count as using the mouse.
    if (moved || cursorMode || Input::s_mouseMode != MOUSE_MODE_NORMAL || Input::s_buttonState) {
        mouseMovedAt = now;
        ShowIdleCursor();
        return;
    }
    if (static_cast<int32_t>(now - mouseMovedAt) < static_cast<int32_t>(cursorIdleMs) || !g_theGxDevicePtr) {
        return;
    }
    cursorHidden = true;
    // The game shows the cursor again whenever its image changes (hovering a unit): hide it again.
    if (g_theGxDevicePtr->m_cursorVisible) {
        g_theGxDevicePtr->CursorSetVisible(0);
    }
}
}

void GamePad::RegisterScriptFunctions() {
    FrameScript_RegisterFunction("GetGamePadInteract", &Script_GetGamePadInteract);
}

void GamePad::UnregisterScriptFunctions() {
    FrameScript_UnregisterFunction("GetGamePadInteract");
}

void GamePad::RegisterCVars() {
#if defined(WOWDECOMP_ARCH_64)
    const auto setting = [](const char* name, const char* value, bool persist = true) {
        return CVar::Register(name, nullptr, persist ? 1 : 0x80, value, nullptr, CATEGORY_GAME, false, nullptr, false);
    };
    enabled = setting("gamepadEnabled", "0");
    faceMovement = setting("gamepadFaceMovement", "1");
    followCamera = setting("gamepadFollowCamera", "1");
    invertY = setting("gamepadInvertY", "0");
    cameraSpeed = setting("gamepadCameraSpeed", "1");
    leftDeadzone = setting("gamepadLeftDeadzone", "0.24");
    rightDeadzone = setting("gamepadRightDeadzone", "0.20");
    cameraCurve = setting("gamepadCameraCurve", "1.6");
    cursorSpeed = setting("gamepadCursorSpeed", "1.2");
    setting("gamepadHUD", "1");
    setting("gamepadHUDScale", "1");
    std::ifstream file(bindingsFile, std::ios::binary);
    char stored[maxBindingsLength] = {};
    file.read(stored, sizeof(stored));
    const char* initial = file.eof() && file.gcount() > 0 ? stored : defaultBindings;
    // Loading bindings during startup does not require saving them.
    bindingsVar = CVar::Register("gamepadBindings", nullptr, 0x88, initial,
        nullptr, CATEGORY_GAME, false, nullptr, false);
    if (!bindingsVar->m_stringValue.m_str) {
        bindingsVar->InternalSet(initial, true, false, false, false);
    }
    bindingsVar->m_callback = SaveBindings;
    dualSenseVar = setting("gamepadDualSense", "0", false);
    stateVar = setting("gamepadState", "-1", false);
    menuVar = setting("gamepadMenu", "0", false);
    radialVar = setting("gamepadRadial", "0", false);
#endif
}

void GamePad::Reset(CGInputControl& input, bool dispatchReleases) {
    if (!enabled) {
        return;
    }
    ShowIdleCursor();
    mousePositionKnown = false;
    CloseRadial();
    padActive = false;
    ClearSoftTarget();
    if (needNeutral && previousLayer == -1) {
        return;
    }
    needNeutral = true;
    dualSenseActive = false;
    previousButtons = 0;
    leftTrigger = rightTrigger = cursorMode = shoulderChord = false;
    pendingShoulder = 0;
    cursorX = cursorY = 0;
    repeatingButton = -1;
    StopLook(input);
    SetFacingCamera(nullptr);
    input.SetGamePadMovement(0, OsGetAsyncTimeMs(), true);
    for (size_t button = 0; button < held.size(); ++button) {
        ReleaseButton(button, dispatchReleases);
    }
    NotifyLayer(-1);
}

void GamePad::Update(CGInputControl& input, CGUnit_C* mover, float elapsed) {
    if (!enabled) {
        return;
    }

    ReadBindings();

    const HWND window = static_cast<HWND>(OsGuiGetWindow(0));
    const uint32_t now = OsGetAsyncTimeMs();
    XINPUT_STATE state = {};
    if (!mover || !enabled->m_intValue || GetJoystick() != 0xFFFFFFFF || s_cvCinematicJoystick->m_intValue
        || !window || GetForegroundWindow() != window) {
#if defined(WOWDECOMP_ARCH_64)
        DualSense::Stop();
#endif
        GamePad::Reset(input, mover && window && GetForegroundWindow() == window);
        return;
    }
    if (!ReadPad(window, now, state)) {
        GamePad::Reset(input, true);
        return;
    }

    const XINPUT_GAMEPAD& pad = state.Gamepad;
    C2Vector left = Stick(pad.sThumbLX, pad.sThumbLY, Option(leftDeadzone, 0.05f, 0.6f, 0.24f));
    C2Vector right = Stick(pad.sThumbRX, pad.sThumbRY, Option(rightDeadzone, 0.05f, 0.6f, 0.20f));
    if (needNeutral) {
        NotifyLayer(0);
        if (pad.wButtons || pad.bLeftTrigger > 53 || pad.bRightTrigger > 53
            || left.x || left.y || right.x || right.y) {
            return;
        }
        needNeutral = false;
    }

    UpdateIdleCursor(now);
    padActive = true;
    leftTrigger = pad.bLeftTrigger > (leftTrigger ? 53 : 76);
    rightTrigger = pad.bRightTrigger > (rightTrigger ? 53 : 76);
    const int layer = (leftTrigger ? 1 : 0) | (rightTrigger ? 2 : 0);
    NotifyLayer(layer);
    ApplyButtons(pad, layer, now);

    // A native binding can change the active mover or leave the world.
    if (mover != ClntObjMgrObjectPtr(CGUnit_C::s_activeMover, TYPEMASK_UNIT, __FILE__, __LINE__)) {
        GamePad::Reset(input);
        return;
    }
    auto* camera = CGWorldFrame::GetActiveCamera();
    const bool otherInput = (input.m_flags & otherSteering) || input.m_bindingMovement;
    const bool allowMovement = !CSimpleEditBox::s_currentFocus && CGGameUI::CanPerformAction(0);
    const bool canFace = allowMovement && camera && !otherInput && mover == ClntObjMgrGetActivePlayerObj()
        && CGInputControl::CanTurn(mover) && CGInputControl::CanMove(mover) && input.CameraCanTurnPlayer(true);
    const bool faceStick = canFace && faceMovement->m_intValue && (left.x || left.y);
    SetFacingCamera(faceStick ? camera : nullptr);
    uint32_t move = 0;
    if (allowMovement && (left.x || left.y)) {
        const float length = std::hypot(left.x, left.y);
        if (faceStick) {
            const C3Vector forward = camera->Forward();
            const float angle = std::atan2(forward.y, forward.x) + std::atan2(-left.x, left.y);
            const float facing = angle < 0 ? angle + 6.28318531f : angle;
            if (std::abs(std::remainder(facing - mover->GetFacing(), 6.28318531f)) > 0.002f) {
                input.CameraTurnPlayer(now, facing, true);
            }
            move = moveForward;
        } else {
            const float sector = length * 0.38268343f;
            if (left.y > sector) move |= moveForward;
            if (left.y < -sector) move |= moveBackward;
            if (left.x < -sector) move |= strafeLeft;
            if (left.x > sector) move |= strafeRight;
        }
        if (canFace && !cursorMode && followCamera->m_intValue && !faceMovement->m_intValue) {
            const C3Vector forward = camera->Forward();
            // Use the client's vehicle, stance and transport checks when following the camera.
            const float yaw = std::atan2(forward.y, forward.x);
            input.CameraTurnPlayer(now, yaw < 0 ? yaw + 6.28318531f : yaw, true);
        }
    }
    input.SetGamePadMovement(move, now);
    UpdateSoftTarget(now, mover == ClntObjMgrGetActivePlayerObj() && !cursorMode && !RadialOpen()
        && !menuVar->m_intValue && CGGameUI::CanPerformAction(0));

    const float magnitude = std::hypot(right.x, right.y);
    if (magnitude > 0.0f) {
        const float scale = std::pow(magnitude, Option(cameraCurve, 0.2f, 4.0f, 1.6f)) / magnitude;
        right.x *= scale;
        right.y *= scale;
    }
    const float dt = std::clamp(elapsed, 0.0f, 0.1f);
    if (RadialOpen()) {
        StopLook(input);
        RadialStick(pad.sThumbRX, pad.sThumbRY);
    } else if (cursorMode) {
        StopLook(input);
        if (!(input.m_flags & 0x3)) {
            MoveCursor(window, right, dt);
        }
    } else if (shoulderChord) {
        // Forever: both bumpers + right stick up/down zooms; the stick does not turn the camera.
        StopLook(input);
        if (camera && right.y && !(input.m_flags & otherSteering)) {
            const float distance = std::abs(right.y) * s_cvCameraDistanceMoveSpeed->m_floatValue * dt;
            if (right.y > 0.0f) {
                camera->ZoomIn(distance, now, 0.0f);
            } else {
                camera->ZoomOut(distance, now, 0.0f);
            }
        }
    } else if (camera && !(input.m_flags & otherSteering) && magnitude > 0.0f) {
        if (lookCamera != camera && !(camera->m_state & 0x1)) {
            camera->EnableFreeLook();
            lookCamera = camera;
        }
        endLookAt = now + 100;
        const float speed = Option(cameraSpeed, 0.2f, 4.0f, 1.0f) * dt;
        camera->UpdateFreeLookFacing(right.x * 800.0f * speed,
            right.y * 600.0f * speed * (invertY->m_intValue ? -1.0f : 1.0f), nullptr);
    } else if ((input.m_flags & otherSteering) || static_cast<int32_t>(now - endLookAt) >= 0) {
        StopLook(input);
    }
}
