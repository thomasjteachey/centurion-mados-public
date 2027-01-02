#ifndef ENGINE_SOURCE_GX_GXHDR_H
#define ENGINE_SOURCE_GX_GXHDR_H

#include <cstdint>

// Centurion: the world in 16-bit float, and HDR output.
//
// Two things, the second built on the first:
//   hdHDRWorld  the world is drawn into 16-bit float images instead of 8-bit ones, so light that adds up past white
//               is kept, and one tone mapping pass brings it to the screen.
//   hdHDR       on a monitor Windows runs in HDR, the game sends an HDR picture: light past white is shown brighter
//               than white, and the interface keeps a brightness of its own.
//
// This file owns the cvars and asks Windows about the monitor. The renderer (CGxDeviceVulkan/wxl, vulkan/Hdr.hpp and
// native/present/Tone.cpp) asks it what to do each frame and tells it what it really did.
namespace GxHdr {
    // The monitor the game's window is on, as Windows describes it.
    struct Display {
        bool known = false;         // Windows answered
        bool supported = false;     // the monitor can do HDR
        bool on = false;            // Windows runs it in HDR now
        float paperWhite = 200.0f;  // nits Windows shows white at ("SDR content brightness")
        float peak = 400.0f;        // the brightest the monitor says it gets, in nits
    };

    // What the tone mapping and the output use, in nits.
    struct Levels {
        float interfaceNits = 200.0f;   // white of the interface
        float worldNits = 200.0f;       // white of the world
        float peakNits = 400.0f;        // the brightest thing shown
    };

    enum class Output { Off, ScRgb, Hdr10 };

    // "hdHDRWorld", "hdHDR", "hdHDRInterface", "hdHDRWorldBrightness", "hdHDRPeak". Safe to repeat.
    void RegisterCVars();

    // The device can do the work (formats and shader features). Until the renderer says so nothing is wanted.
    void SetCapable(bool world, bool output);

    // The 16-bit float world is wanted (and possible).
    bool WorldWanted();

    // The full-size texture the game's own glow copies the world into and draws back (FFX::s_full[0]): it has to keep
    // what is past white too. True when `texture` must be made again, in the other format.
    bool NoteWorldCopy(const void* texture);
    // The renderer, making the image of `texture`: a 16-bit float one.
    bool IsFloatCopy(const void* texture);

    // An HDR picture is wanted now: the option, the 16-bit world, the monitor in HDR, nothing in its way.
    bool OutputWanted();

    // Frame generation makes its frames from 8-bit images: no HDR picture while it runs.
    void SetBlocked(bool byFrameGeneration);

    // The HDR swapchain or its present pass could not be made: no new attempt until the option or the monitor changes.
    void NoteOutputFailure();

    // What the swapchain really is.
    void NoteOutput(Output output);
    Output CurrentOutput();

    // Once a frame, with the game's window (an HWND). Asks Windows at most every two seconds.
    void Poll(void* window);

    // "hdHDRShow 1" (testing): the picture in grey, everything past white in colour.
    bool ShowBright();

    const Display& CurrentDisplay();
    Levels CurrentLevels();

    // One line for the options page: what is shown and why.
    const char* StatusText();
}

#endif
