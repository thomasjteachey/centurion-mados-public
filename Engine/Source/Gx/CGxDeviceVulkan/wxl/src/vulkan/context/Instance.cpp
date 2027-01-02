// The Vulkan instance: the loader, the layers, the extensions.
// Copyright (C) 2026 WarcraftXL
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program. If not, see <https://www.gnu.org/licenses/>.

#include "vulkan/context/Internal.hpp"
#include <cstdlib>   // Claude GPU0

// Claude GPU0 (mesure) : vkCmdBegin/EndDebugUtilsLabelEXT quand VK_EXT_debug_utils est allume, sinon null (FrameGpu.cpp).
// Des plages (debut, fin) et non des points : Nsight GPU Trace mesure chaque zone de hdGpuZones separement.
PFN_vkCmdBeginDebugUtilsLabelEXT g_gpu0BeginLabel = nullptr;
PFN_vkCmdEndDebugUtilsLabelEXT   g_gpu0EndLabel   = nullptr;
#ifdef WOWDECOMP_DLSS
#include "../../../../hd/dlss/HdDlssVk.h"
#endif

namespace wxlvk::vk::context::detail
{
    // --- instance ---------------------------------------------------------------------------------

    /**
     * Creates the instance, with the Win32 surface extensions and optionally validation.
     *
     * The device's own drawing needs only apiVersion 1.0: nothing it draws uses a function past
     * Vulkan 1.0 core plus VK_KHR_surface / VK_KHR_win32_surface / VK_KHR_swapchain. It asks for the
     * loader's own version capped at 1.2 (Caps.cpp InstanceVersion), because the optional capabilities
     * the modules may use -- FP16, 16-bit storage, subgroups, multiview, the memory budget -- are probed
     * and enabled through 1.1 core (vkGetPhysicalDeviceFeatures2 and its chains). A loader without
     * vkEnumerateInstanceVersion is 1.0 and gets a 1.0 instance, as before; WXL_VK_CAPS off asks for 1.0.
     *
     * @return bool ok
     */
    bool CreateInstance()
    {
        const loader::Global& api = loader::Api();

        uint32_t count = 0;
        if (api.EnumerateInstanceExtensionProperties(nullptr, &count, nullptr) != VK_SUCCESS)
            return false;
        std::vector<VkExtensionProperties> available(count);
        if (count && api.EnumerateInstanceExtensionProperties(nullptr, &count, available.data())
                         != VK_SUCCESS)
            return false;
        available.resize(count);

        // Both are hard requirements: without them there is no surface, and without a surface the
        // physical-device choice cannot be made on present support, which is the only defensible way
        // to make it.
        if (!HasExtension(available, VK_KHR_SURFACE_EXTENSION_NAME)
            || !HasExtension(available, VK_KHR_WIN32_SURFACE_EXTENSION_NAME))
        {
            wxl::ScriptMgr::Log(WXL_LOG_WARN,
                                "vulkan: the loader offers %u instance extension(s) but not both of "
                                "%s and %s; declining",
                                count, VK_KHR_SURFACE_EXTENSION_NAME,
                                VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
            return false;
        }

        std::vector<const char*> extensions;
        extensions.push_back(VK_KHR_SURFACE_EXTENSION_NAME);
        extensions.push_back(VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
        // Centurion: the HDR colour spaces of a surface are only named with this one.
        if (HasExtension(available, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME))
            extensions.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
        wxlvk::host::ExtendInstance(available, extensions);   // WXL_HOST only: the interop capabilities
        // Claude GPU0 (mesure) : WXL_VK_LABELS=1 au lancement = VK_EXT_debug_utils, pour que Nsight et VulkanProfiler
        // lisent les noms des zones de hdGpuZones. Sans la variable, rien ne change.
        bool gpu0Labels = false;
        if (const char* e = std::getenv("WXL_VK_LABELS"))
            if (e[0] == '1' && HasExtension(available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
            {
                extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
                gpu0Labels = true;
            }
#ifdef WOWDECOMP_DLSS
        HD::Dlss::AddInstanceExtensions(available, extensions);   // Claude 2026-11-02: what NGX asks for, only if offered
#endif

        std::vector<const char*> layers;
        if (settings::ValidationWanted())
        {
            static const char* const kValidationLayer = "VK_LAYER_KHRONOS_validation";

            bool layerPresent = false;
            if (api.EnumerateInstanceLayerProperties)
            {
                uint32_t layerCount = 0;
                if (api.EnumerateInstanceLayerProperties(&layerCount, nullptr) == VK_SUCCESS)
                {
                    std::vector<VkLayerProperties> props(layerCount);
                    if (layerCount
                        && api.EnumerateInstanceLayerProperties(&layerCount, props.data()) == VK_SUCCESS)
                    {
                        props.resize(layerCount);
                        for (const VkLayerProperties& p : props)
                            if (std::strcmp(p.layerName, kValidationLayer) == 0) layerPresent = true;
                    }
                }
            }

            // Requested is not enabled. A layer that is not installed must be a log line, not a
            // VK_ERROR_LAYER_NOT_PRESENT from vkCreateInstance -- the user asked for validation, not
            // for the device to fail without it.
            if (layerPresent && HasExtension(available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME))
            {
                layers.push_back(kValidationLayer);
                if (!gpu0Labels) extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);   // Claude GPU0 : pas deux fois
                g.validation = true;
                g.debugUtils = true;
            }
            else
            {
                wxl::ScriptMgr::Log(WXL_LOG_WARN,
                                    "vulkan: %s asked for validation but %s; continuing without it",
                                    settings::kValidationKey,
                                    layerPresent ? "the loader has no " VK_EXT_DEBUG_UTILS_EXTENSION_NAME
                                                 : "VK_LAYER_KHRONOS_validation is not installed");
            }
        }

        VkApplicationInfo app = {};
        app.sType              = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app.pApplicationName   = "World of Warcraft 3.3.5a (12340)";
        app.applicationVersion = VK_MAKE_API_VERSION(0, 3, 3, 5);
        app.pEngineName        = "WarcraftXL / wxl-vulkan-api";
        app.engineVersion      = VK_MAKE_API_VERSION(0, 0, 2, 0);
        app.apiVersion         = InstanceVersion();

        const VkDebugUtilsMessengerCreateInfoEXT messenger = MessengerInfo();

        VkInstanceCreateInfo info = {};
        info.sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        // Chaining the messenger here, and not only creating one afterwards, is what makes the
        // layers' complaints about vkCreateInstance itself visible -- they are emitted before any
        // messenger object can exist.
        info.pNext                   = g.debugUtils ? &messenger : nullptr;
        info.pApplicationInfo        = &app;
        info.enabledLayerCount       = static_cast<uint32_t>(layers.size());
        info.ppEnabledLayerNames     = layers.empty() ? nullptr : layers.data();
#ifdef WOWDECOMP_FSR
        // V1 is opt-in at process startup. Set only validate_sync; do not weaken default core/lifetime checks.
        VkBool32 v1True=VK_TRUE;
        VkLayerSettingEXT v1Setting{"VK_LAYER_KHRONOS_validation","validate_sync",VK_LAYER_SETTING_TYPE_BOOL32_EXT,1,&v1True};
        VkLayerSettingsCreateInfoEXT v1Settings{VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT};
        char v1Env[8]{};const bool v1Requested=GetEnvironmentVariableA("WAYSTONE_FSR_V1",v1Env,sizeof v1Env)==1&&v1Env[0]=='1';
        g.v1SyncConfigured=false;bool v1Chained=false;
        if(v1Requested&&g.validation){
            uint32_t n=0;std::vector<VkExtensionProperties> layerExtensions;
            if(api.EnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation",&n,nullptr)==VK_SUCCESS){layerExtensions.resize(n);if(n&&api.EnumerateInstanceExtensionProperties("VK_LAYER_KHRONOS_validation",&n,layerExtensions.data())!=VK_SUCCESS)layerExtensions.clear();}
            if(HasExtension(layerExtensions,VK_EXT_LAYER_SETTINGS_EXTENSION_NAME)){
                extensions.push_back(VK_EXT_LAYER_SETTINGS_EXTENSION_NAME);v1Settings.pNext=info.pNext;v1Settings.settingCount=1;v1Settings.pSettings=&v1Setting;info.pNext=&v1Settings;v1Chained=true;
            }else wxl::ScriptMgr::Log(WXL_LOG_WARN,"fsr: V1 synchronization settings unsupported by this layer; validation receipt must stay blocked");
        }
#endif
        info.enabledExtensionCount   = static_cast<uint32_t>(extensions.size());
        info.ppEnabledExtensionNames = extensions.data();

        VkResult r = api.CreateInstance(&info, nullptr, &g.instance);

        // One retry without layers, and only when layers were requested.
        //
        // Enumerating a layer is not the same as being able to load it, and on 32-bit Windows the
        // difference is routine rather than exotic: a 64-bit Vulkan SDK registers
        // VK_LAYER_KHRONOS_validation under HKLM\SOFTWARE\WOW6432Node\Khronos\Vulkan\ExplicitLayers
        // with a manifest whose library_path is the 64-bit DLL. vkEnumerateInstanceLayerProperties
        // reports it present, the availability check above passes, and vkCreateInstance then fails
        // with LAYER_NOT_PRESENT or INITIALIZATION_FAILED.
        //
        // Without this retry that is a permanent decline. Losing validation is a log line; losing
        // the device because validation is unloadable is an hour spent on the wrong question.
        if (r != VK_SUCCESS && !layers.empty())
        {
            wxl::ScriptMgr::Log(WXL_LOG_WARN,
                                "vulkan: vkCreateInstance failed with %u layer(s) requested: %s. "
                                "The layer enumerated but would not load -- on a 32-bit process "
                                "that usually means a 64-bit validation layer is registered. "
                                "Retrying without layers; validation will be off.",
                                static_cast<unsigned>(layers.size()), ResultName(r));

#ifdef WOWDECOMP_FSR
            if(v1Chained){info.pNext=v1Settings.pNext;extensions.pop_back();info.enabledExtensionCount=static_cast<uint32_t>(extensions.size());info.ppEnabledExtensionNames=extensions.data();v1Chained=false;}
#endif
            info.enabledLayerCount   = 0;
            info.ppEnabledLayerNames = nullptr;
            g.instance               = nullptr;

            r = api.CreateInstance(&info, nullptr, &g.instance);
            if (r == VK_SUCCESS) g.validation = false;
        }

        if (r != VK_SUCCESS)
        {
            wxl::ScriptMgr::Log(WXL_LOG_WARN, "vulkan: vkCreateInstance failed: %s", ResultName(r));
            g.instance = nullptr;
            return false;
        }

#ifdef WOWDECOMP_FSR
        g.v1SyncConfigured=g.validation&&v1Chained;
#endif
        if (!loader::LoadInstance(g.instance, g.debugUtils, g.iapi))
        {
            // The instance exists but is unusable. Destroy it here rather than leaving it to
            // Teardown(), because the table it would be destroyed through is the one that just came
            // back incomplete -- DestroyInstance is the one entry point checked for first, so if it
            // is present it is safe to use, and if it is not there is nothing to be done anyway.
            if (g.iapi.DestroyInstance) g.iapi.DestroyInstance(g.instance, nullptr);
            g.instance = nullptr;
            return false;
        }

        if ((gpu0Labels || g.debugUtils) && api.GetInstanceProcAddr)   // Claude GPU0
        {
            g_gpu0BeginLabel = reinterpret_cast<PFN_vkCmdBeginDebugUtilsLabelEXT>(
                api.GetInstanceProcAddr(g.instance, "vkCmdBeginDebugUtilsLabelEXT"));
            g_gpu0EndLabel = reinterpret_cast<PFN_vkCmdEndDebugUtilsLabelEXT>(
                api.GetInstanceProcAddr(g.instance, "vkCmdEndDebugUtilsLabelEXT"));
            if (!g_gpu0BeginLabel || !g_gpu0EndLabel) g_gpu0BeginLabel = nullptr, g_gpu0EndLabel = nullptr;
        }
        if (g.debugUtils && g.iapi.CreateDebugUtilsMessengerEXT)
        {
            const VkResult m = g.iapi.CreateDebugUtilsMessengerEXT(g.instance, &messenger, nullptr,
                                                                   &g.messenger);
            if (m != VK_SUCCESS)
            {
                g.messenger = VK_NULL_HANDLE;
                wxl::ScriptMgr::Log(WXL_LOG_WARN,
                                    "vulkan: vkCreateDebugUtilsMessengerEXT failed: %s; the instance "
                                    "stands, validation messages after creation are lost",
                                    ResultName(m));
            }
        }

        wxl::ScriptMgr::Log(WXL_LOG_DEBUG,
                            "vulkan: instance created: api %u.%u requested, %u extension(s), "
                            "validation %s",
                            VK_API_VERSION_MAJOR(app.apiVersion), VK_API_VERSION_MINOR(app.apiVersion),
                            static_cast<unsigned>(extensions.size()),
                            g.validation ? "on" : "off");
        return true;
    }
}
