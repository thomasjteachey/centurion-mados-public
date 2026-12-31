#ifndef WOW_SOURCE_WORLDCLIENT_SILLYGRAPHICS_H
#define WOW_SOURCE_WORLDCLIENT_SILLYGRAPHICS_H

// The world as an old console, a pencil drawing or a model landscape would show it (hd/VulkanSilly.h): CVar sillyGraphics,
// 0 = as it is. Never on a login or character screen, and never over the names and the interface.
namespace SillyGraphics {
    void RegisterCVars();
    // Once a frame, while the world is drawn.
    void Update();
}

#endif
