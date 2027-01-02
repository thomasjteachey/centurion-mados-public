// The swapchain: its format, its present mode, its images, its rebuild.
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
#include "Engine/Source/Gx/GxHdr.h"
#ifdef WOWDECOMP_FSR
#include "Engine/Source/Gx/CGxDeviceVulkan/hd/fsr/HdFsrRuntime.h"
#endif

namespace wxlvk::vk::context::detail
{
    // --- swapchain --------------------------------------------------------------------------------

    /**
     * Picks the surface format, and says why.
     *
     * Preference: B8G8R8A8_UNORM with SRGB_NONLINEAR, then R8G8B8A8_UNORM, then whatever the surface
     * offered first.
     *
     * B8G8R8A8 first because it is what the client already produces. The engine's back buffer is a
     * CGxFormat colour format of X8R8G8B8 or A8R8G8B8 (EGxFormat 1 and 2, reference doc 9.5), and a
     * D3D `A8R8G8B8` is blue-green-red-alpha in memory -- byte for byte a Vulkan B8G8R8A8. Choosing
     * the matching order makes the back buffer's present a copy rather than a swizzle, and the back
     * buffer's own format (the swapchain's) the engine's.
     *
     * UNORM rather than SRGB for the same kind of reason: the engine applies gamma through the ramp
     * at device +0x354 (reference doc 9.6) and its shaders write values that are already encoded, so
     * an _SRGB view would encode them a second time.
     *
     * @param vector formats : what vkGetPhysicalDeviceSurfaceFormatsKHR returned
     * @param string& why : receives a literal explaining the pick
     * @return VkSurfaceFormatKHR format
     */
    VkSurfaceFormatKHR PickFormat(const std::vector<VkSurfaceFormatKHR>& formats, const char*& why)
    {
        // The legacy "no preferred format" convention: a single entry of VK_FORMAT_UNDEFINED means
        // the surface accepts anything. Rare now, but cheap to honour and a crash to ignore.
        if (formats.size() == 1 && formats[0].format == VK_FORMAT_UNDEFINED)
        {
            why = "the surface has no preferred format, so our own first choice was used";
            return { VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
        }

        for (const VkSurfaceFormatKHR& f : formats)
            if (f.format == VK_FORMAT_B8G8R8A8_UNORM
                && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                why = "it matches the engine's A8R8G8B8 back buffer byte for byte, and UNORM leaves "
                      "the engine's own gamma ramp as the only encoder";
                return f;
            }

        for (const VkSurfaceFormatKHR& f : formats)
            if (f.format == VK_FORMAT_R8G8B8A8_UNORM
                && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
            {
                why = "B8G8R8A8_UNORM was not offered; this is the same 8-bit UNORM at the cost of a "
                      "channel swizzle later";
                return f;
            }

        why = "none of our preferred formats was offered, so the surface's first entry was taken";
        return formats[0];
    }

    /// Centurion: the format of an HDR picture, scRGB first (16-bit float, linear: nothing is lost on the way to the
    /// compositor), then HDR10. False when the surface offers neither.
    static bool PickHdrFormat(const std::vector<VkSurfaceFormatKHR>& formats, VkSurfaceFormatKHR& out, GxHdr::Output& kind)
    {
        const struct { VkSurfaceFormatKHR format; GxHdr::Output kind; } wanted[] = {
            { { VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT }, GxHdr::Output::ScRgb },
            { { VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_COLOR_SPACE_HDR10_ST2084_EXT }, GxHdr::Output::Hdr10 },
            { { VK_FORMAT_A2R10G10B10_UNORM_PACK32, VK_COLOR_SPACE_HDR10_ST2084_EXT }, GxHdr::Output::Hdr10 },
        };
        for (const auto& w : wanted)
            for (const VkSurfaceFormatKHR& f : formats)
                if (f.format == w.format.format && f.colorSpace == w.format.colorSpace)
                {
                    out  = f;
                    kind = w.kind;
                    return true;
                }
        return false;
    }

    // Vsync on: Mailbox shows the newest finished image at each refresh without blocking, and the
    // frame cap (CGxDevice::WaitForFPSCap) holds drawing to the refresh rate. FIFO blocked in
    // present and cost frame rate. Without Mailbox, FIFO-relaxed tears a late frame rather than
    // wait a whole refresh. Vsync off: IMMEDIATE, else Mailbox. FIFO is the one mode every
    // surface supports.
    static VkPresentModeKHR PickPresentMode(bool vsync, const std::vector<VkPresentModeKHR>& modes,
                                            const char*& why)
    {
        bool immediate = false, mailbox = false, relaxed = false;
        for (VkPresentModeKHR mode : modes)
        {
            if (mode == VK_PRESENT_MODE_IMMEDIATE_KHR) immediate = true;
            if (mode == VK_PRESENT_MODE_MAILBOX_KHR) mailbox = true;
            if (mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR) relaxed = true;
        }
        if (!vsync && immediate)
        {
            why = "vsync is off and IMMEDIATE is supported";
            return VK_PRESENT_MODE_IMMEDIATE_KHR;
        }
        if (mailbox)
        {
            why = vsync ? "vsync is on and Mailbox is supported"
                        : "vsync is off and IMMEDIATE is unavailable";
            return VK_PRESENT_MODE_MAILBOX_KHR;
        }
        if (vsync && relaxed)
        {
            why = "vsync is on and Mailbox is unavailable";
            return VK_PRESENT_MODE_FIFO_RELAXED_KHR;
        }
        why = vsync ? "vsync is on and neither Mailbox nor FIFO-relaxed is available"
                    : "neither IMMEDIATE nor Mailbox is available";
        return VK_PRESENT_MODE_FIFO_KHR;
    }

    static bool RetryWithFifo(VkPresentModeKHR mode, VkResult result)
    {
        // Keep device loss, surface loss and other fatal errors on their normal paths.
        return mode != VK_PRESENT_MODE_FIFO_KHR &&
               (result == VK_ERROR_INITIALIZATION_FAILED || result == VK_ERROR_OUT_OF_DEVICE_MEMORY);
    }

    /**
     * Creates the swapchain on the existing surface.
     *
     * @param Found& win : the located window, for the fallback extent
     * @return bool ok : false on a real failure; a zero extent is reported as false with a log line
     *         that says it is transient
     */
    bool CreateSwapchain(const window::Found& win)
    {
        VkSurfaceCapabilitiesKHR caps = {};
        VkResult r = g.iapi.GetPhysicalDeviceSurfaceCapabilitiesKHR(g.physical, g.surface, &caps);
        if (r != VK_SUCCESS)
        {
            wxl::ScriptMgr::Log(WXL_LOG_WARN,
                                "vulkan: vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed: %s",
                                ResultName(r));
            return false;
        }

        uint32_t formatCount = 0;
        g.iapi.GetPhysicalDeviceSurfaceFormatsKHR(g.physical, g.surface, &formatCount, nullptr);
        if (formatCount == 0)
        {
            wxl::ScriptMgr::Log(WXL_LOG_WARN, "vulkan: the surface offers no format; declining the "
                                              "swapchain");
            return false;
        }
        std::vector<VkSurfaceFormatKHR> formats(formatCount);
        g.iapi.GetPhysicalDeviceSurfaceFormatsKHR(g.physical, g.surface, &formatCount,
                                                  formats.data());
        formats.resize(formatCount);

        uint32_t modeCount = 0;
        std::vector<VkPresentModeKHR> modes;
        r = g.iapi.GetPhysicalDeviceSurfacePresentModesKHR(g.physical, g.surface, &modeCount, nullptr);
        if (r == VK_SUCCESS && modeCount)
        {
            modes.resize(modeCount);
            r = g.iapi.GetPhysicalDeviceSurfacePresentModesKHR(g.physical, g.surface, &modeCount,
                                                               modes.data());
            modes.resize(r == VK_SUCCESS ? modeCount : 0);
        }
        if (r != VK_SUCCESS)
            wxl::ScriptMgr::Log(WXL_LOG_WARN, "vulkan: present mode query failed (%s), using FIFO",
                                ResultName(r));

        // --- extent ---
        //
        // currentExtent of 0xFFFFFFFF is the surface saying "the swapchain's size decides the
        // window's", which on Win32 does not happen for an ordinary HWND -- but it is the documented
        // signal and the fallback has to exist. Otherwise currentExtent is authoritative and must be
        // used verbatim: choosing anything else on Windows yields VK_ERROR_OUT_OF_DATE_KHR straight
        // away.
        VkExtent2D extent = caps.currentExtent;
        const char* extentFrom = "the surface's currentExtent";
        if (extent.width == 0xFFFFFFFFu || extent.height == 0xFFFFFFFFu)
        {
            extentFrom = "the window's client rect, clamped to the surface's limits";
            extent.width  = win.width;
            extent.height = win.height;
            if (extent.width  < caps.minImageExtent.width)  extent.width  = caps.minImageExtent.width;
            if (extent.height < caps.minImageExtent.height) extent.height = caps.minImageExtent.height;
            if (extent.width  > caps.maxImageExtent.width)  extent.width  = caps.maxImageExtent.width;
            if (extent.height > caps.maxImageExtent.height) extent.height = caps.maxImageExtent.height;
        }

        if (extent.width == 0 || extent.height == 0)
        {
            // Not a failure. A minimised window reports a 0x0 client area, and vkCreateSwapchainKHR
            // with a zero extent is invalid usage, so declining is correct. Bring()'s own window
            // check catches this before anything is created; reaching it here means the surface
            // reported a zero currentExtent against a non-empty client rect, a mid-resize race. The
            // next rebuild (Rebind()) retries.
            wxl::ScriptMgr::Log(WXL_LOG_DEBUG,
                                "vulkan: the surface's extent is 0x0 (minimised or mid-resize); no "
                                "swapchain this time, the next rebuild retries");
            return false;
        }

        // --- image count ---
        //
        // minImageCount + 1. At exactly minImageCount the CPU cannot start a frame until the
        // compositor has released the only spare image, so the two serialise and the frame time
        // becomes the sum of CPU and GPU instead of the larger of the two. One extra image buys that
        // overlap back.
        uint32_t imageCount = caps.minImageCount + 1;
        if (caps.maxImageCount != 0 && imageCount > caps.maxImageCount) imageCount = caps.maxImageCount;

        const char* modeWhy = "";
        VkPresentModeKHR presentMode = PickPresentMode(g.vsync, modes, modeWhy);

        const char* formatWhy = "";
        VkSurfaceFormatKHR format = PickFormat(formats, formatWhy);

        // Centurion: an HDR picture, when the player, the monitor and the device all allow it. The frame must be a back
        // buffer of our own (TRANSFER_DST, EnsureImageObjects), since only the present pass turns it into HDR.
#ifdef WOWDECOMP_FSR
        GxHdr::SetBlocked(HD::Fsr::Runtime::Generate());
#endif
        GxHdr::Poll(win.hwnd);
        const VkSurfaceFormatKHR plainFormat = format;
        GxHdr::Output            hdr = GxHdr::Output::Off;
        if (GxHdr::OutputWanted())
        {
            if ((caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) && PickHdrFormat(formats, format, hdr))
                formatWhy = "the monitor is in HDR";
            else
            {
                GxHdr::NoteOutputFailure();
                wxl::ScriptMgr::Log(WXL_LOG_WARN, "vulkan: HDR: the surface offers no HDR format");
            }
        }

        // --- usage, transform, alpha ---
        if ((caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) == 0)
        {
            wxl::ScriptMgr::Log(WXL_LOG_WARN,
                                "vulkan: the surface does not support COLOR_ATTACHMENT usage "
                                "(flags 0x%08X); declining the swapchain",
                                caps.supportedUsageFlags);
            return false;
        }

        if (caps.supportedCompositeAlpha == 0)
        {
            wxl::ScriptMgr::Log(WXL_LOG_WARN, "vulkan: the surface supports no composite alpha "
                                              "mode; declining the swapchain");
            return false;
        }
        VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        if ((caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) == 0)
            // The lowest set bit. OPAQUE is what a game window wants and is what every Windows
            // driver reports, so this is a correctness guard rather than an expected path.
            alpha = static_cast<VkCompositeAlphaFlagBitsKHR>(
                caps.supportedCompositeAlpha & (~caps.supportedCompositeAlpha + 1u));

        const uint32_t families[2] = { g.graphicsFamily, g.presentFamily };
        const bool concurrent = g.graphicsFamily != g.presentFamily;

        VkSwapchainCreateInfoKHR info = {};
        info.sType            = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        info.surface          = g.surface;
        info.minImageCount    = imageCount;
        info.imageFormat      = format.format;
        info.imageColorSpace  = format.colorSpace;
        info.imageExtent      = extent;
        info.imageArrayLayers = 1;
        // COLOR_ATTACHMENT is what the present pass and the direct path render through and is
        // required of every surface. TRANSFER_DST is what the back buffer's copy writes and is
        // optional, so it is requested only when offered and the frame reads the result off
        // Handles::swapchainUsage before it copies. Asking for a usage the surface does not support
        // fails the create; copying into an image made without the bit is invalid usage that drivers
        // perform anyway, and the second is the worse failure because it is the one nobody sees.
        VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)
            usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        else
            wxl::ScriptMgr::Log(WXL_LOG_WARN,
                                "vulkan: the surface does not offer TRANSFER_DST usage (flags "
                                "0x%08X); the swapchain is created without it and the frame renders "
                                "straight into its images", caps.supportedUsageFlags);
        info.imageUsage       = usage;
        info.imageSharingMode = concurrent ? VK_SHARING_MODE_CONCURRENT : VK_SHARING_MODE_EXCLUSIVE;
        info.queueFamilyIndexCount = concurrent ? 2u : 0u;
        info.pQueueFamilyIndices   = concurrent ? families : nullptr;
        // currentTransform, not IDENTITY: passing a transform the surface does not support is
        // invalid, and on a rotated display currentTransform is the only one guaranteed to be.
        info.preTransform     = caps.currentTransform;
        info.compositeAlpha   = alpha;
        info.presentMode      = presentMode;
        info.clipped          = VK_TRUE;
        info.oldSwapchain     = VK_NULL_HANDLE;

#ifdef WOWDECOMP_FSR
        // FSR frame generation (hd/fsr/HdFsrRuntime.cpp): AMD's runtime makes the swapchain itself when generation is
        // asked for, and the device table drives it through its entry points until DropSwapchainObject. Declined (or
        // failed, which it logs), the plain swapchain below is made exactly as without it.
        g.replaced = false;
        if (g.replace)
        {
            SwapchainFunctions fns;
            VkSwapchainKHR     made = VK_NULL_HANDLE;
            if (g.replace(info, &made, fns) && made != VK_NULL_HANDLE && fns.getImages && fns.acquire && fns.present)
            {
                g.original.getImages = g.dapi.GetSwapchainImagesKHR;
                g.original.acquire   = g.dapi.AcquireNextImageKHR;
                g.original.present   = g.dapi.QueuePresentKHR;
                g.dapi.GetSwapchainImagesKHR = fns.getImages;
                g.dapi.AcquireNextImageKHR   = fns.acquire;
                g.dapi.QueuePresentKHR       = fns.present;
                g.swapchain = made;
                g.replaced  = true;
            }
        }
        if (g.replaced)
            r = VK_SUCCESS;
        else
#endif
        {
            r = g.dapi.CreateSwapchainKHR(g.device, &info, nullptr, &g.swapchain);
            if (RetryWithFifo(presentMode, r))
            {
                wxl::ScriptMgr::Log(WXL_LOG_WARN, "vulkan: present mode %d failed (%s), retrying FIFO", presentMode,
                                    ResultName(r));
                info.presentMode = presentMode = VK_PRESENT_MODE_FIFO_KHR;
                modeWhy = "the chosen present mode failed";
                g.swapchain = VK_NULL_HANDLE;
                r = g.dapi.CreateSwapchainKHR(g.device, &info, nullptr, &g.swapchain);
            }
        }
        if (r != VK_SUCCESS && hdr != GxHdr::Output::Off)
        {
            wxl::ScriptMgr::Log(WXL_LOG_WARN, "vulkan: HDR: the swapchain was refused (%s); the plain picture instead", ResultName(r));
            GxHdr::NoteOutputFailure();
            hdr                  = GxHdr::Output::Off;
            format               = plainFormat;
            info.imageFormat     = format.format;
            info.imageColorSpace = format.colorSpace;
            g.swapchain          = VK_NULL_HANDLE;
            r = g.dapi.CreateSwapchainKHR(g.device, &info, nullptr, &g.swapchain);
        }
        if (r != VK_SUCCESS)
        {
            wxl::ScriptMgr::Log(WXL_LOG_WARN, "vulkan: vkCreateSwapchainKHR failed: %s",
                                ResultName(r));
            g.swapchain = VK_NULL_HANDLE;
            return false;
        }

        // The driver may hand out more images than were asked for; the real number is read back
        // rather than assumed.
        uint32_t actual = 0;
        g.dapi.GetSwapchainImagesKHR(g.device, g.swapchain, &actual, nullptr);

        g.surfaceFormat = format;
        if (hdr != GxHdr::CurrentOutput())
            wxl::ScriptMgr::Log(WXL_LOG_INFO, "vulkan: HDR picture %s (%s / %s; monitor peak %.0f nits, white %.0f nits)",
                                hdr == GxHdr::Output::Off ? "off" : "on", FormatName(format.format), ColorSpaceName(format.colorSpace),
                                GxHdr::CurrentDisplay().peak, GxHdr::CurrentDisplay().paperWhite);
        GxHdr::NoteOutput(hdr);
        g.presentMode   = presentMode;
        g.extent        = extent;
        g.imageCount    = actual ? actual : imageCount;
        g.usage         = usage;
        ++g.swapGen;

        wxl::ScriptMgr::Log(WXL_LOG_DEBUG,
                            "vulkan: swapchain created %ux%u, %s / %s, %s, %u image(s) "
                            "(asked %u, surface allows %u..%u), sharing %s; extent from %s (engine "
                            "curWindow %ux%u); format chosen because %s; present mode chosen because %s",
                            extent.width, extent.height, FormatName(format.format),
                            ColorSpaceName(format.colorSpace), PresentModeName(presentMode),
                            g.imageCount, imageCount, caps.minImageCount, caps.maxImageCount,
                            concurrent ? "CONCURRENT" : "EXCLUSIVE", extentFrom, win.curWidth,
                            win.curHeight, formatWhy, modeWhy);
#ifdef WOWDECOMP_FSR
        if (g.replaced)
            wxl::ScriptMgr::Log(WXL_LOG_INFO, "vulkan: swapchain %ux%u (%s, %u image(s)) made by the FSR frame generation "
                                "runtime; present, acquire and image queries go through its entry points",
                                extent.width, extent.height, PresentModeName(presentMode), g.imageCount);
#endif
        return true;
    }

    /// Destroys the swapchain if there is one. Safe to call repeatedly.
    void DropSwapchainObject()
    {
        if (g.swapchain == VK_NULL_HANDLE) return;

        // The spec requires that no work still references the swapchain's images.
        if (g.dapi.DeviceWaitIdle) g.dapi.DeviceWaitIdle(g.device);

#ifdef WOWDECOMP_FSR
        if (g.replaced)
        {
            // Made by the FSR runtime: destroyed by it (its presents drained first), then the device's own entry
            // points go back for the next, plain or replaced, swapchain.
            if (g.release) g.release(g.swapchain);
            g.dapi.GetSwapchainImagesKHR = g.original.getImages;
            g.dapi.AcquireNextImageKHR   = g.original.acquire;
            g.dapi.QueuePresentKHR       = g.original.present;
            g.original = SwapchainFunctions();
            g.replaced = false;
        }
        else
#endif
        g.dapi.DestroySwapchainKHR(g.device, g.swapchain, nullptr);
        g.swapchain = VK_NULL_HANDLE;
        g.extent    = VkExtent2D{ 0, 0 };
        g.imageCount = 0;
        g.usage      = 0;
        ++g.swapGen;
    }

    /// Destroys the surface if there is one. The swapchain must already be gone.
    void DropSurface()
    {
        if (g.surface == VK_NULL_HANDLE) return;
        g.iapi.DestroySurfaceKHR(g.instance, g.surface, nullptr);
        g.surface = VK_NULL_HANDLE;
        g.hwnd    = nullptr;
    }
}
