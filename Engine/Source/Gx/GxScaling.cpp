#include "Engine/Source/Gx/GxScaling.h"
#include <windows.h>

// Looked up at run time: the client also starts on Windows versions without them.

namespace GxScaling {
namespace {

constexpr uint32_t NORMAL = 96;

// Each window's frame follows the monitor it is on (Windows 10 1703 and later).
bool s_perMonitor;

template <class T>
T Find(const char* library, const char* name) {
    const HMODULE module = LoadLibraryA(library);    // stays loaded
    return module ? reinterpret_cast<T>(GetProcAddress(module, name)) : nullptr;
}

}

void UseRealPixels() {
    const auto setContext = Find<BOOL(WINAPI*)(HANDLE)>("user32.dll", "SetProcessDpiAwarenessContext");

    // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    if (setContext && setContext(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4)))) {
        s_perMonitor = true;
        return;
    }

    if (const auto setAware = Find<BOOL(WINAPI*)()>("user32.dll", "SetProcessDPIAware")) {
        setAware();
    }
}

uint32_t Dpi(HWND window) {
    static const auto dpiForWindow = Find<UINT(WINAPI*)(HWND)>("user32.dll", "GetDpiForWindow");
    const uint32_t dpi = dpiForWindow && window ? dpiForWindow(window) : 0;
    return dpi ? dpi : NORMAL;
}

void AddFrame(RECT* rect, uint32_t style, int32_t x, int32_t y) {
    static const auto adjust = Find<BOOL(WINAPI*)(RECT*, DWORD, BOOL, DWORD, UINT)>("user32.dll", "AdjustWindowRectExForDpi");
    static const auto dpiForMonitor = Find<HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*)>("shcore.dll", "GetDpiForMonitor");

    if (s_perMonitor && adjust && dpiForMonitor) {
        UINT dpi = 0;
        UINT dpiY = 0;

        if (SUCCEEDED(dpiForMonitor(MonitorFromPoint({ x, y }, MONITOR_DEFAULTTOPRIMARY), 0, &dpi, &dpiY)) && adjust(rect, style, FALSE, 0, dpi)) {
            return;
        }
    }

    AdjustWindowRectEx(rect, style, FALSE, 0);
}

}
