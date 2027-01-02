#include "Engine/Source/Gx/GxMonitor.h"
#include <cstdlib>
#include <cstring>
#include <vector>
#include <windows.h>

namespace GxMonitor {
namespace {

int32_t s_selected;

struct List {
    Info entry[MAX_MONITORS];
    uint32_t count;
};

struct Placement {
    List* list;
    bool found[MAX_MONITORS];
};

Area ToArea(const RECT& rect) {
    return { rect.left, rect.top, rect.right, rect.bottom };
}

BOOL CALLBACK Place(HMONITOR monitor, HDC, LPRECT, LPARAM param) {
    Placement& placement = *reinterpret_cast<Placement*>(param);
    MONITORINFOEXA info = {};
    info.cbSize = sizeof(info);

    if (!GetMonitorInfoA(monitor, &info)) {
        return TRUE;
    }

    for (uint32_t i = 0; i < placement.list->count; i++) {
        Info& entry = placement.list->entry[i];

        if (!strcmp(entry.device, info.szDevice)) {
            entry.monitor = ToArea(info.rcMonitor);
            entry.work = ToArea(info.rcWork);
            entry.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
            placement.found[i] = true;
        }
    }

    return TRUE;
}

// The adapters give the order, the monitors the places: EnumDisplayMonitors alone promises no order.
void Enumerate(List& list) {
    memset(&list, 0, sizeof(list));

    DISPLAY_DEVICEA device = {};
    device.cb = sizeof(device);

    for (DWORD i = 0; list.count < MAX_MONITORS && EnumDisplayDevicesA(nullptr, i, &device, 0); i++) {
        if ((device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && !(device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)) {
            strncpy(list.entry[list.count++].device, device.DeviceName, sizeof(Info::device) - 1);
        }

        device.cb = sizeof(device);
    }

    Placement placement = { &list, {} };
    EnumDisplayMonitors(nullptr, nullptr, Place, reinterpret_cast<LPARAM>(&placement));

    uint32_t kept = 0;

    for (uint32_t i = 0; i < list.count; i++) {
        if (placement.found[i]) {
            list.entry[kept++] = list.entry[i];
        }
    }

    list.count = kept;
}

int CompareModes(const void* a, const void* b) {
    const C2iVector& left = static_cast<const CGxMonitorMode*>(a)->m_size;
    const C2iVector& right = static_cast<const CGxMonitorMode*>(b)->m_size;

    // Two sizes can cover the same area: without the second test their entries could mix, and the
    // resolution list, which skips a repeat of the line before, would show both twice.
    const int32_t area = left.x * left.y - right.x * right.y;
    return area ? area : left.x - right.x;
}

void Convert(const DEVMODEA& from, CGxMonitorMode& to) {
    to.m_size.x = from.dmPelsWidth;
    to.m_size.y = from.dmPelsHeight;
    to.m_bpp = from.dmBitsPerPel;
    to.m_refreshRate = from.dmDisplayFrequency;
}

}

uint32_t Count() {
    List list;
    Enumerate(list);
    return list.count;
}

void Select(int32_t monitor) {
    s_selected = monitor > 0 ? monitor : 0;
}

int32_t Selected() {
    return s_selected;
}

bool Get(int32_t monitor, Info& info) {
    if (monitor == SELECTED) {
        monitor = s_selected;
    }

    List list;
    Enumerate(list);

    if (!list.count) {
        return false;
    }

    if (monitor > 0 && static_cast<uint32_t>(monitor) <= list.count) {
        info = list.entry[monitor - 1];
        return true;
    }

    uint32_t i = 0;

    while (i < list.count && !list.entry[i].primary) {
        i++;
    }

    info = list.entry[i < list.count ? i : 0];
    return true;
}

bool Name(int32_t monitor, char* name, uint32_t size, bool& primary) {
    Info info;
    name[0] = '\0';
    primary = false;

    if (!Get(monitor, info)) {
        return false;
    }

    primary = info.primary;

    wchar_t device[32] = {};
    MultiByteToWideChar(CP_ACP, 0, info.device, -1, device, 31);

    UINT32 pathCount = 0;
    UINT32 modeCount = 0;

    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || !pathCount || !modeCount) {
        return false;
    }

    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);

    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS) {
        return false;
    }

    for (UINT32 i = 0; i < pathCount; i++) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source = {};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = paths[i].sourceInfo.adapterId;
        source.header.id = paths[i].sourceInfo.id;

        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS || wcscmp(source.viewGdiDeviceName, device)) {
            continue;
        }

        DISPLAYCONFIG_TARGET_DEVICE_NAME target = {};
        target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        target.header.size = sizeof(target);
        target.header.adapterId = paths[i].targetInfo.adapterId;
        target.header.id = paths[i].targetInfo.id;

        if (DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS || !target.monitorFriendlyDeviceName[0]) {
            return false;
        }

        if (!WideCharToMultiByte(CP_UTF8, 0, target.monitorFriendlyDeviceName, -1, name, static_cast<int>(size), nullptr, nullptr)) {
            name[0] = '\0';
        }

        return name[0] != '\0';
    }

    return false;
}

bool DesktopMode(int32_t monitor, CGxMonitorMode& mode) {
    Info info;
    DEVMODEA devMode = {};
    devMode.dmSize = sizeof(devMode);

    if (!Get(monitor, info) || !EnumDisplaySettingsA(info.device, ENUM_CURRENT_SETTINGS, &devMode)) {
        return false;
    }

    Convert(devMode, mode);
    return true;
}

bool Modes(int32_t monitor, TSGrowableArray<CGxMonitorMode>& modes) {
    modes.SetCount(0);

    Info info;

    if (!Get(monitor, info)) {
        return false;
    }

    DEVMODEA devMode = {};
    devMode.dmSize = sizeof(devMode);

    for (DWORD i = 0; EnumDisplaySettingsA(info.device, i, &devMode); i++) {
        if (devMode.dmPelsWidth >= 640 && devMode.dmPelsHeight >= 480 && devMode.dmBitsPerPel >= 16) {
            Convert(devMode, *modes.New());
        }
    }

    if (modes.Count()) {
        qsort(modes.Ptr(), modes.Count(), sizeof(CGxMonitorMode), CompareModes);
    }

    return modes.Count() != 0;
}

}
