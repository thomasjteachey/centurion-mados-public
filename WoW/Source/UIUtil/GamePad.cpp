#include "WoW/Source/UIUtil/GamePad.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include "Engine/Source/Frame/CSimpleEditBox.h"
#include "Engine/Source/Frame/CSimpleTop.h"
#include "Engine/Source/FrameScript/FrameScript.h"
#include "Engine/Source/Os/Gui.h"
#include "Engine/Source/Os/Input.h"
#include "Engine/Source/Os/TimeManager.h"
#include "WoW/Source/Object/ObjectClient/Player_C.h"
#include "WoW/Source/ObjectMgrClient/ObjectMgrClient.h"
#include "WoW/Source/UIUtil/Camera.h"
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
CVar *dualSenseVar;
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
        HMODULE module = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return module ? reinterpret_cast<GetState>(GetProcAddress(module, "XInputGetState")) : nullptr;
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

void ApplyButtons(const XINPUT_GAMEPAD& pad, int layer, uint32_t now) {
    for (size_t button = 0; button < std::size(buttons); ++button) {
        const WORD mask = buttons[button].mask;
        if (!((pad.wButtons ^ previousButtons) & mask)) {
            continue;
        }
        if (!(pad.wButtons & mask)) {
            ReleaseButton(button);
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
    previousButtons = pad.wButtons;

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
#endif
}

void GamePad::Reset(CGInputControl& input, bool dispatchReleases) {
    if (!enabled) {
        return;
    }
    if (needNeutral && previousLayer == -1) {
        return;
    }
    needNeutral = true;
    dualSenseActive = false;
    previousButtons = 0;
    leftTrigger = rightTrigger = cursorMode = false;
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

    const float magnitude = std::hypot(right.x, right.y);
    if (magnitude > 0.0f) {
        const float scale = std::pow(magnitude, Option(cameraCurve, 0.2f, 4.0f, 1.6f)) / magnitude;
        right.x *= scale;
        right.y *= scale;
    }
    const float dt = std::clamp(elapsed, 0.0f, 0.1f);
    if (cursorMode) {
        StopLook(input);
        if (!(input.m_flags & 0x3)) {
            MoveCursor(window, right, dt);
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
