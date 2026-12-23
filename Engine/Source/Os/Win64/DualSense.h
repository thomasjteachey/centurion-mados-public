#pragma once

#include <Windows.h>
#include <Xinput.h>
#include <cstdint>

namespace DualSense {
constexpr bool Supported(DWORD vendor, DWORD product) {
    return vendor == 0x054c && (product == 0x0ce6 || product == 0x0df2); // DualSense and Edge
}

// Keep the existing binding names, dead zones and trigger hysteresis. Windows
// can pad a simple Bluetooth report to 78 bytes, so check both ID and length.
constexpr bool Decode(const BYTE* report, UINT size, XINPUT_GAMEPAD& pad) {
    if (!size) {
        return false;
    }
    const bool simple = report[0] == 0x01 && (size == 10 || size == 78);
    const bool usb = report[0] == 0x01 && size == 64;
    const bool enhanced = report[0] == 0x31 && size == 78;
    if (!simple && !usb && !enhanced) {
        return false;
    }

    const BYTE* axes = report + (enhanced ? 2 : 1);
    const BYTE* triggers = axes + (simple ? 7 : 4);
    const BYTE* buttons = axes + (simple ? 4 : 7);
    const BYTE face = buttons[0];
    const BYTE controls = buttons[1];
    constexpr WORD up = XINPUT_GAMEPAD_DPAD_UP, down = XINPUT_GAMEPAD_DPAD_DOWN;
    constexpr WORD left = XINPUT_GAMEPAD_DPAD_LEFT, right = XINPUT_GAMEPAD_DPAD_RIGHT;
    constexpr WORD hat[] = {up, up | right, right, down | right, down, down | left, left, up | left};
    const unsigned direction = face & 0x0f;
    WORD pressed = direction < 8 ? hat[direction] : 0;
    if (face & 0x10) pressed |= XINPUT_GAMEPAD_X; // Square
    if (face & 0x20) pressed |= XINPUT_GAMEPAD_A; // Cross
    if (face & 0x40) pressed |= XINPUT_GAMEPAD_B; // Circle
    if (face & 0x80) pressed |= XINPUT_GAMEPAD_Y; // Triangle
    if (controls & 0x01) pressed |= XINPUT_GAMEPAD_LEFT_SHOULDER;
    if (controls & 0x02) pressed |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    if (controls & 0x10) pressed |= XINPUT_GAMEPAD_BACK;  // Create
    if (controls & 0x20) pressed |= XINPUT_GAMEPAD_START; // Options
    if (controls & 0x40) pressed |= XINPUT_GAMEPAD_LEFT_THUMB;
    if (controls & 0x80) pressed |= XINPUT_GAMEPAD_RIGHT_THUMB;

    pad.wButtons = pressed;
    pad.bLeftTrigger = !triggers[0] && (controls & 0x04) ? 255 : triggers[0];
    pad.bRightTrigger = !triggers[1] && (controls & 0x08) ? 255 : triggers[1];
    pad.sThumbLX = static_cast<SHORT>(axes[0] * 257 - 32768);
    pad.sThumbLY = static_cast<SHORT>(32767 - axes[1] * 257);
    pad.sThumbRX = static_cast<SHORT>(axes[2] * 257 - 32768);
    pad.sThumbRY = static_cast<SHORT>(32767 - axes[3] * 257);
    return true;
}

// WM_INPUT and the game loop run on the same thread. Sample the latest
// complete report once per frame, just as we do for an XInput slot.
struct Reader {
    uintptr_t device = 0;
    uint32_t lastReport = 0;
    XINPUT_GAMEPAD pad{};
    bool interrupted = false;

    constexpr void Receive(uintptr_t source, const BYTE* data, UINT available,
                           UINT stride, UINT count, uint32_t now) {
        if (!source || (device && device != source) || !stride || count > available / stride) {
            return;
        }
        for (UINT i = 0; i < count; ++i) {
            if (Decode(data + i * stride, stride, pad)) {
                device = source;
                lastReport = now;
            }
        }
    }

    constexpr void Remove(uintptr_t source) {
        if (source && device == source) {
            device = 0;
            interrupted = true; // Release held actions even if another pad arrives before the next frame.
        }
    }

    constexpr bool Read(uint32_t now, XINPUT_GAMEPAD& result) {
        if (interrupted) {
            interrupted = false;
            return false;
        }
        // Bluetooth can stop reporting before Windows signals removal.
        if (!device || now - lastReport >= 1000) {
            device = 0;
            return false;
        }
        result = pad;
        return true;
    }
};

bool Poll(HWND window, uint32_t now, XINPUT_GAMEPAD& pad);
void Stop();
}
