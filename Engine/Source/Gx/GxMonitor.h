#ifndef ENGINE_SOURCE_GX_GXMONITOR_H
#define ENGINE_SOURCE_GX_GXMONITOR_H

// Centurion (WoW Forever parity): the monitor the game plays on, Forever's "gxMonitor".
//
// 0 follows the Windows primary monitor; 1, 2, ... are the monitors of the desktop in Windows' own order
// (\\.\DISPLAY1 first). A number without a monitor behind it (unplugged since) counts as the primary, so a saved
// choice never opens the game where nobody can see it, and it works again once the monitor is back.
// Everything that used to ask for the primary monitor (display modes, desktop size, window position) asks here.

#include <cstdint>
#include "Engine/Source/Gx/CGxDevice/Types.h"
#include "Engine/Source/Storm/H/stpl.h"

namespace GxMonitor {
    constexpr uint32_t MAX_MONITORS = 16;
    constexpr int32_t SELECTED = -1;

    struct Area {
        int32_t left;
        int32_t top;
        int32_t right;
        int32_t bottom;
    };

    struct Info {
        char device[32];    // "\\.\DISPLAY1"
        Area monitor;       // the whole screen, in desktop coordinates
        Area work;          // without the taskbar
        bool primary;
    };

    uint32_t Count();
    void Select(int32_t monitor);
    int32_t Selected();
    bool Get(int32_t monitor, Info& info);
    // The name the monitor gives itself ("DELL U2720Q"); false when it has none.
    bool Name(int32_t monitor, char* name, uint32_t size, bool& primary);
    bool DesktopMode(int32_t monitor, CGxMonitorMode& mode);
    // Every mode of at least 640x480 and 16 bits, smallest first.
    bool Modes(int32_t monitor, TSGrowableArray<CGxMonitorMode>& modes);
}

#endif
