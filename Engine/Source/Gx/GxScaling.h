#ifndef ENGINE_SOURCE_GX_GXSCALING_H
#define ENGINE_SOURCE_GX_GXSCALING_H

// Centurion: Windows' display scaling ("150 %").
//
// A program that says nothing about it is shown a smaller, made-up desktop while the mouse moves on the real one. On a
// scaled monitor that shut the cursor into a part of the screen. The client asks for real pixels instead, before
// its first window, and the few things Windows then no longer scales for it are sized here.

#include <cstdint>

struct HWND__;
struct tagRECT;

namespace GxScaling {
    // Before any window is made. Without effect where Windows or the player's compatibility settings already decided.
    void UseRealPixels();
    // The scaling of the monitor a window is on, in dots per inch: 96 is 100 %.
    uint32_t Dpi(HWND__* window);
    // AdjustWindowRectEx with the frame as wide as it will be on the monitor at this point of the desktop.
    void AddFrame(tagRECT* rect, uint32_t style, int32_t x, int32_t y);
}

#endif
