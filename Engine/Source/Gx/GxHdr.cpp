#include "Engine/Source/Gx/GxHdr.h"
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
    #include <windows.h>
    #include <dxgi1_6.h>
#endif

namespace GxHdr {
namespace {
CVar* s_world;
CVar* s_output;
CVar* s_interface;
CVar* s_worldBrightness;
CVar* s_peak;
CVar* s_show;

bool s_worldCapable;
bool s_outputCapable;
const void* s_copy;       // the glow's copy of the world
bool s_copyWide;
bool s_blocked;
bool s_failed;
int32_t s_failedFor = -1;   // the option's value when it failed
Output s_current = Output::Off;
Display s_display;

float Clamp(float value, float low, float high) {
    return std::max(low, std::min(high, value));
}

#ifdef _WIN32
constexpr uint64_t kPollMs = 2000;
// DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, spelled out: older SDK headers lack it.
constexpr int kGetSdrWhiteLevel = 11;
constexpr int kGetAdvancedColor = 9;

struct SdrWhiteLevel {
    DISPLAYCONFIG_DEVICE_INFO_HEADER header;
    ULONG level;
};

struct AdvancedColor {
    DISPLAYCONFIG_DEVICE_INFO_HEADER header;
    UINT32 value;       // bit 0: supported, bit 1: on
    UINT32 encoding;
    UINT32 bits;
};

uint64_t s_nextPoll;

// The Windows display settings of the monitor called `device` ("\\.\DISPLAY1").
bool AskWindows(const wchar_t* device, Display& out) {
    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    DISPLAYCONFIG_PATH_INFO paths[32];
    DISPLAYCONFIG_MODE_INFO modes[96];

    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || pathCount > 32 || modeCount > 96) {
        return false;
    }

    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths, &modeCount, modes, nullptr) != ERROR_SUCCESS) {
        return false;
    }

    for (UINT32 i = 0; i < pathCount; i++) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = paths[i].sourceInfo.adapterId;
        source.header.id = paths[i].sourceInfo.id;

        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || wcscmp(source.viewGdiDeviceName, device) != 0) {
            continue;
        }

        AdvancedColor color = {};
        color.header.type = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(kGetAdvancedColor);
        color.header.size = sizeof(color);
        color.header.adapterId = paths[i].targetInfo.adapterId;
        color.header.id = paths[i].targetInfo.id;

        if (DisplayConfigGetDeviceInfo(&color.header) != ERROR_SUCCESS) {
            return false;   // before Windows 10 1709: no HDR
        }

        out.supported = (color.value & 1) != 0;
        out.on = (color.value & 2) != 0;

        SdrWhiteLevel white = {};
        white.header = color.header;
        white.header.type = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(kGetSdrWhiteLevel);
        white.header.size = sizeof(white);

        if (DisplayConfigGetDeviceInfo(&white.header) == ERROR_SUCCESS && white.level) {
            out.paperWhite = Clamp(static_cast<float>(white.level) * 80.0f / 1000.0f, 80.0f, 1000.0f);
        }

        return true;
    }

    return false;
}

// The monitor's peak brightness: only DXGI passes it on. Loaded by name, so a client without it still starts.
bool AskPeak(HMONITOR monitor, float& peak) {
    using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
    static CreateFactory create = []() -> CreateFactory {
        HMODULE module = LoadLibraryExA("dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return module ? reinterpret_cast<CreateFactory>(GetProcAddress(module, "CreateDXGIFactory1")) : nullptr;
    }();

    IDXGIFactory1* factory = nullptr;

    if (!create || FAILED(create(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) {
        return false;
    }

    bool found = false;
    IDXGIAdapter1* adapter = nullptr;

    for (UINT a = 0; !found && factory->EnumAdapters1(a, &adapter) == S_OK; a++) {
        IDXGIOutput* output = nullptr;

        for (UINT o = 0; !found && adapter->EnumOutputs(o, &output) == S_OK; o++) {
            IDXGIOutput6* output6 = nullptr;
            DXGI_OUTPUT_DESC1 desc = {};

            if (SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput6), reinterpret_cast<void**>(&output6)))) {
                if (SUCCEEDED(output6->GetDesc1(&desc)) && desc.Monitor == monitor) {
                    found = true;
                    peak = desc.MaxLuminance;
                }

                output6->Release();
            }

            output->Release();
        }

        adapter->Release();
    }

    factory->Release();
    return found;
}
#endif
}

void RegisterCVars() {
    if (s_world) {
        return;
    }

    s_world = CVar::Register("hdHDRWorld", "1 = draw the world in 16-bit float and tone map it, so bright light keeps its colour", 0x1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    s_output = CVar::Register("hdHDR", "HDR picture: 0 = off, 1 = on a monitor Windows runs in HDR, 2 = always (testing)", 0x1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    s_interface = CVar::Register("hdHDRInterface", "HDR: brightness of the interface's white in nits (80 to 1000, 0 = as Windows shows white)", 0x1, "0", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    s_worldBrightness = CVar::Register("hdHDRWorldBrightness", "HDR: brightness of the world against the interface (0.5 to 2)", 0x1, "1", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    s_peak = CVar::Register("hdHDRPeak", "HDR: the brightest the picture gets in nits (200 to 10000, 0 = what the monitor reports)", 0x1, "0", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    s_show = CVar::Register("hdHDRShow", "1 = show which parts of the world are brighter than white (testing)", 0, "0", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
}

void SetCapable(bool world, bool output) {
    s_worldCapable = world;
    s_outputCapable = output;
}

bool WorldWanted() {
    RegisterCVars();
    return s_worldCapable && s_world->m_intValue != 0;
}

bool NoteWorldCopy(const void* texture) {
    const bool wide = WorldWanted();
    const bool changed = texture && (wide != s_copyWide || (wide && texture != s_copy));
    s_copy = texture;
    s_copyWide = wide;
    return changed;
}

bool IsFloatCopy(const void* texture) {
    return s_copyWide && texture && texture == s_copy;
}

bool OutputWanted() {
    if (!WorldWanted() || !s_outputCapable || s_blocked || s_output->m_intValue == 0) {
        return false;
    }

    if (s_failed && s_failedFor == s_output->m_intValue) {
        return false;
    }

    return s_output->m_intValue == 2 || s_display.on;
}

void SetBlocked(bool byFrameGeneration) {
    s_blocked = byFrameGeneration;
}

void NoteOutputFailure() {
    s_failed = true;
    s_failedFor = s_output ? s_output->m_intValue : -1;
}

void NoteOutput(Output output) {
    s_current = output;
}

Output CurrentOutput() {
    return s_current;
}

void Poll(void* window) {
#ifdef _WIN32
    const uint64_t now = GetTickCount64();

    if (!window || now < s_nextPoll) {
        return;
    }

    s_nextPoll = now + kPollMs;
    RegisterCVars();

    if (s_output->m_intValue == 0) {
        return;   // nobody asks: Windows is left alone
    }

    HMONITOR monitor = MonitorFromWindow(static_cast<HWND>(window), MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW info = {};
    info.cbSize = sizeof(info);
    Display found;

    if (GetMonitorInfoW(monitor, &info) && AskWindows(info.szDevice, found)) {
        found.known = true;
        found.peak = s_display.peak;
        static HMONITOR peakOf;
        static bool peakOn;

        // The peak is a fact of the monitor: asked once for each, and again when Windows turns HDR on or off.
        if (monitor != peakOf || found.on != peakOn || !s_display.known) {
            peakOf = monitor;
            peakOn = found.on;
            float peak = 0.0f;
            found.peak = AskPeak(monitor, peak) && peak >= 100.0f ? Clamp(peak, 200.0f, 10000.0f) : 400.0f;
        }
    }

    if (found.on != s_display.on) {
        s_failed = false;
    }

    s_display = found;
#endif
}

bool ShowBright() {
    return s_show && s_show->m_intValue != 0;
}

const Display& CurrentDisplay() {
    return s_display;
}

Levels CurrentLevels() {
    RegisterCVars();
    Levels levels;
    levels.interfaceNits = s_interface->m_floatValue >= 1.0f ? Clamp(s_interface->m_floatValue, 80.0f, 1000.0f) : s_display.paperWhite;
    levels.worldNits = levels.interfaceNits * Clamp(s_worldBrightness->m_floatValue, 0.5f, 2.0f);
    levels.peakNits = s_peak->m_floatValue >= 1.0f ? Clamp(s_peak->m_floatValue, 200.0f, 10000.0f) : s_display.peak;
    // Room for the interface's own white, whatever was asked for.
    levels.peakNits = std::max(levels.peakNits, levels.interfaceNits * 1.05f);
    return levels;
}

const char* StatusText() {
    static char text[160];
    RegisterCVars();

    if (s_current != Output::Off) {
        const Levels levels = CurrentLevels();
        std::snprintf(text, sizeof(text), "HDR is on: interface %.0f nits, highlights up to %.0f", levels.interfaceNits, levels.peakNits);
    } else if (s_output->m_intValue == 0) {
        std::snprintf(text, sizeof(text), "HDR is off");
    } else if (!s_worldCapable || !s_outputCapable) {
        std::snprintf(text, sizeof(text), "This graphics card or driver cannot show HDR");
    } else if (s_world->m_intValue == 0) {
        std::snprintf(text, sizeof(text), "HDR needs the 16-bit world (hdHDRWorld 1)");
    } else if (s_blocked) {
        std::snprintf(text, sizeof(text), "HDR waits: it does not work together with frame generation");
    } else if (s_failed) {
        std::snprintf(text, sizeof(text), "The driver refused the HDR picture");
    } else if (s_display.known && s_display.supported && !s_display.on) {
        std::snprintf(text, sizeof(text), "This monitor can do HDR: turn it on in the Windows display settings");
    } else if (s_display.known && !s_display.supported) {
        std::snprintf(text, sizeof(text), "This monitor has no HDR");
    } else {
        std::snprintf(text, sizeof(text), "HDR starts with the next picture");
    }

    return text;
}
}
