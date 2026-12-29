#include "Engine/Source/Os/OsClipboard.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include <windows.h>

// VERIFY: a242c6ef auto
// OFFSET: 0x00872280
char* OsClipboardGetString() {
    return IOsClipboardGetString(g_theGxDevicePtr->DeviceWindow());
}

// VERIFY: 0a0a9194 auto
// OFFSET: 0x008722A0
int32_t OsClipboardPutString(const char* string) {
    return IOsClipboardPutString(string, g_theGxDevicePtr->DeviceWindow());
}

// At most one pending image, owned by the main thread until Windows takes it.
static HGLOBAL s_image;
static HWND s_owner;
static DWORD s_sequence;
static DWORD s_started;

void OsClipboardCancelImage() {
    if (s_image) {
        GlobalFree(s_image);
        s_image = nullptr;
    }
}

void OsClipboardRetryImage() {
    if (!s_image) {
        return;
    }
    // Another application can hold the clipboard briefly during Print Screen.
    // Retry on idle without sleeping or overwriting a later copy.
    if (GetTickCount() - s_started > 250 || GetForegroundWindow() != s_owner) {
        OsClipboardCancelImage();
        return;
    }
    if (!OpenClipboard(s_owner)) {
        return;
    }
    if (GetClipboardSequenceNumber() == s_sequence && EmptyClipboard() && SetClipboardData(CF_DIB, s_image)) {
        s_image = nullptr; // Windows owns the allocation.
    }
    CloseClipboard();
    OsClipboardCancelImage();
}

void OsClipboardPutImage(void* window, const CImVector* pixels, uint32_t width, uint32_t height) {
    OsClipboardCancelImage();
    if (!window || !pixels || !width || !height || width > INT32_MAX || height > INT32_MAX) {
        return;
    }

    const uint64_t bytes = uint64_t(width) * height * 4;
    if (bytes > UINT32_MAX - sizeof(BITMAPINFOHEADER)) {
        return;
    }
    s_owner = static_cast<HWND>(window);
    s_sequence = GetClipboardSequenceNumber();
    s_started = GetTickCount();
    s_image = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + static_cast<size_t>(bytes));
    if (!s_image) {
        return;
    }
    auto* header = static_cast<BITMAPINFOHEADER*>(GlobalLock(s_image));
    if (!header) {
        OsClipboardCancelImage();
        return;
    }
    *header = {};
    header->biSize = sizeof(*header);
    header->biWidth = static_cast<LONG>(width);
    header->biHeight = static_cast<LONG>(height);
    header->biPlanes = 1;
    header->biBitCount = 32;
    header->biCompression = BI_RGB;
    header->biSizeImage = static_cast<DWORD>(bytes);

    // CF_DIB uses bottom-up BGRX rows. Discard render-target alpha so paste
    // destinations that interpret the fourth byte as alpha see an opaque frame.
    auto* dst = reinterpret_cast<uint32_t*>(header + 1);
    for (uint32_t y = height; y > 0; --y) {
        const CImVector* row = pixels + (y - 1) * width;
        for (uint32_t x = 0; x < width; ++x) {
            *dst++ = 0xFF000000u | (row[x].r << 16) | (row[x].g << 8) | row[x].b;
        }
    }
    GlobalUnlock(s_image);
    OsClipboardRetryImage();
}
