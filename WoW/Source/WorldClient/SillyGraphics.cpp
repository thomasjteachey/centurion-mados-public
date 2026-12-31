#include "WoW/Source/WorldClient/SillyGraphics.h"
#include <cstdint>
#include "Engine/Source/ConsoleBase/ConsoleVar.h"
#include "Engine/Source/ConsoleBase/Types.h"
#ifdef WOWDECOMP_VULKAN
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/CGxDeviceVulkan/hd/VulkanSilly.h"
#endif

namespace {
CVar* s_sillyGraphics;
}

void SillyGraphics::RegisterCVars() {
    if (!s_sillyGraphics) {
        s_sillyGraphics = CVar::Register("sillyGraphics", "A silly look for the world: 0 = none, 1 = PlayStation 1, 2 = Game Boy, 3 = pencil sketch, 4 = toy world", 1, "0", nullptr, CATEGORY_GRAPHICS, false, nullptr, false);
    }
}

void SillyGraphics::Update() {
#ifdef WOWDECOMP_VULKAN
    if (s_sillyGraphics && g_theGxDevicePtr && g_theGxDevicePtr->DeviceApi() == GxApi_Vulkan) {
        HD::VulkanSilly::SetMode(static_cast<uint32_t>(s_sillyGraphics->m_intValue));
    }
#endif
}
