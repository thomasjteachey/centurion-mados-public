// The Vulkan objects this extension owns: instance, physical device, logical device, queues,
// Win32 surface and swapchain. Created at runtime, destroyed in reverse order.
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

#pragma once

#include "vulkan/DeviceCaps.hpp"
#include "vulkan/Loader.hpp"
#include "vulkan/Vk.hpp"

// The native device brings these up synchronously in slot 13, on the client's own window
// (+0x3968), and keeps the instance and the VkDevice for the life of the process: a format change or
// a graphics restart only rebuilds the surface and the swapchain on the new window.
namespace wxlvk::vk::context
{
    /// What one bring-up attempt concluded.
    enum class Attempt
    {
        Done,     ///< everything that was asked for exists; stop calling Bring()
        Retry,    ///< the window is not usable yet (not created, or zero-size); call again next frame
        Declined, ///< a permanent reason -- no loader, no suitable device, a create failed
    };

    /**
     * One bring-up attempt on the client window. Idempotent once it has returned Done or Declined;
     * on a Declined everything it created has been torn down.
     *
     * Must run on the thread that owns the client's window, the render thread the device slots run
     * on. Win32 surface creation is not documented to require it, but every other window operation
     * in this client does.
     *
     * @return Attempt attempt
     */
    Attempt Bring();

    /**
     * Rebuilds the swapchain on the window the device holds now. Two cases, distinguished by
     * re-reading the HWND:
     *
     *  - same window, new size: the surface is still valid, the swapchain's extent is not. The
     *    swapchain alone is rebuilt.
     *  - different window (a format change or a graphics restart made a new one): surface and
     *    swapchain both go and are rebuilt against the new HWND. The instance and logical device
     *    survive, which is the point of keeping them separate from the surface.
     *
     * Does nothing when the bring-up never completed.
     */
    void Rebind();

    /**
     * Destroys the swapchain and the surface, and leaves the instance and the device standing.
     *
     * Slots 11 and 13 call it right before the client window is destroyed: a VkSurfaceKHR must not
     * outlive its window, and the device is kept so a following slot 13 builds a surface on the new
     * window without a second vkCreateDevice. Safe when nothing stands.
     */
    void ReleaseWindow();

    /**
     * The vsync of the engine's CGxFormat (slot 13). Read by every swapchain built afterwards: on,
     * MAILBOX when supported, else FIFO. Off, prefer IMMEDIATE, then MAILBOX, then FIFO.
     *
     * @param bool on : the format's vsync field is non-zero
     */
    void SetVsync(bool on);

    /**
     * Destroys everything, in exact reverse order of creation: swapchain, logical device (after
     * vkDeviceWaitIdle), surface, debug messenger, instance. The unwinder of a half-finished Bring().
     *
     * vulkan-1.dll is deliberately NOT unloaded: see the comment at the call site.
     */
    void Teardown();

    /**
     * With the validation layer on and anything reported: one line with the error and warning
     * totals, then one per message id whose occurrences past the first five were counted rather
     * than logged, with its total. Nothing when the layer reported nothing.
     */
    void LogValidationSummary();
#ifdef WOWDECOMP_FSR
    struct ValidationStatus {bool layer=false,messenger=false,syncConfigured=false;uint64_t errors=0,warnings=0;};
    ValidationStatus ReadValidationStatus(); // render thread; all raw error occurrences, including suppressed repeats
#endif

    /**
     * Whether the instance and logical device exist.
     *
     * @return bool live
     */
    bool Live();

    /**
     * Everything a renderer needs from the bring-up, in one read-only view.
     *
     * A struct handed out by pointer rather than eleven accessors, because every caller needs the
     * whole set at once and a per-field accessor would let a caller read half its state from one
     * swapchain generation and half from the next.
     *
     * Lifetime: the instance- and device-level fields are valid for as long as Live(). The
     * swapchain-derived fields -- swapchain, format, extent, imageCount -- are valid only while
     * SwapchainGeneration() is unchanged, and `swapchain` is VK_NULL_HANDLE whenever there is no
     * swapchain right now, which is a normal state during a resize and not an error.
     */
    struct Handles
    {
        VkInstance       instance;
        VkPhysicalDevice physical;
        VkDevice         device;
        VkQueue          graphicsQueue;
        VkQueue          presentQueue;
        uint32_t         graphicsFamily;
        uint32_t         presentFamily;
        VkSwapchainKHR   swapchain;
        VkFormat         format;
        VkColorSpaceKHR  colorSpace;       ///< what the swapchain's numbers mean: sRGB, or one of the HDR ones
        VkExtent2D       extent;
        uint32_t         imageCount;
        VkImageUsageFlags swapchainUsage;  ///< what the images were created for; gates a blit
        bool             textureCompressionBC; ///< BC1/2/3 images are legal on this device
        bool             largePoints;          ///< gl_PointSize above 1.0 is honoured; off, point sprites are one pixel
        bool             samplerAnisotropy;    ///< anisotropic samplers are legal on this device
        bool             occlusionQueryPrecise; ///< VK_QUERY_CONTROL_PRECISE_BIT is legal: exact sample counts
        bool             independentBlend;      ///< per-attachment blend state is legal (the G-buffer pass class needs it)
        const loader::Instance* iapi;
        const loader::Device*   dapi;
    };

    /**
     * The handle view.
     *
     * @return pointer handles : null unless the instance and device exist; check `swapchain`
     *                           separately, since it comes and goes with every resize
     */
    const Handles* Get();

    /// Centurion: the swapchain that stands shows an HDR picture (GxHdr). The back buffer is then 16-bit float, 1 the
    /// interface's white, and the present pass alone may write the swapchain.
    bool HdrOutput();

    /**
     * Bumped on every swapchain create and every swapchain destroy.
     *
     * A counter rather than a callback: it cannot be registered twice and cannot fire from inside a
     * teardown that is halfway done. Anything that cached an image view, a framebuffer or an image
     * count compares this against the value it built for and rebuilds when they differ.
     *
     * @return uint32 generation : starts at 0, before any swapchain has existed
     */
    uint32_t SwapchainGeneration();

    /**
     * The optional capabilities the device was created with (src/vulkan/context/Caps.cpp, WXL_VK_CAPS): its version,
     * the optional features asked for and enabled, the subgroup and multiview limits, the queue families a module may
     * want to know about. Zeroed (a 1.0 device, nothing optional) before the device exists and with WXL_VK_CAPS off.
     */
    const DeviceCaps& Caps();

    /**
     * The adapter's memory heaps, and the driver's budget and usage per heap when VK_EXT_memory_budget is enabled.
     * Not free (a driver query): the caller caches it (src/native/render/Budget.cpp, once every few dozen presents).
     *
     * @param props  the heaps and types
     * @param budget VK_MAX_MEMORY_HEAPS entries: the driver's budget per heap, 0 where unknown
     * @param usage  VK_MAX_MEMORY_HEAPS entries: this process's usage per heap as the driver counts it, 0 where unknown
     * @return bool driver : true when budget and usage are the driver's; false when only `props` was filled
     */
    bool MemoryHeaps(VkPhysicalDeviceMemoryProperties& props, VkDeviceSize* budget, VkDeviceSize* usage);

#ifdef WOWDECOMP_FSR
    // --- FSR frame generation: its queues and its swapchain (hd/fsr/HdFsrRuntime.cpp) -----------------------

    /// One queue the device was created with for the FSR swapchain; queue null when none could be had.
    struct QueueSlot
    {
        VkQueue  queue  = nullptr;
        uint32_t family = UINT32_MAX;
        uint32_t index  = 0;
    };

    /// The three queues AMD's frame generation swapchain needs besides the game's own (src/vulkan/context/Logical.cpp):
    /// asynchronous compute, present (UI composition and the paced presents) and image acquire. Never the game's queue,
    /// never used by anything of ours: the SDK's own threads submit to them.
    struct FrameGenQueues
    {
        QueueSlot asyncCompute, present, imageAcquire;
        bool complete() const { return present.queue && imageAcquire.queue && asyncCompute.queue; }
    };
    const FrameGenQueues& FgQueues();

    /// The entry points a replaced swapchain is driven through (vkGetSwapchainImagesKHR, vkAcquireNextImageKHR,
    /// vkQueuePresentKHR): installed into the device's table while it stands, the originals put back after.
    struct SwapchainFunctions
    {
        PFN_vkGetSwapchainImagesKHR getImages = nullptr;
        PFN_vkAcquireNextImageKHR   acquire   = nullptr;
        PFN_vkQueuePresentKHR       present   = nullptr;
    };

    /// Asked at every swapchain create, before vkCreateSwapchainKHR: true when it made the swapchain itself (`*out`)
    /// from `info` and filled `fns`; false and the plain swapchain is made as before.
    using SwapchainReplace = bool (*)(const VkSwapchainCreateInfoKHR& info, VkSwapchainKHR* out, SwapchainFunctions& fns);
    /// Destroys what SwapchainReplace made; the device is idle.
    using SwapchainRelease = void (*)(VkSwapchainKHR swapchain);
    /// Waits until the replaced swapchain's own threads have presented everything handed to them.
    using SwapchainDrain = void (*)();
    /// Registered once the FSR runtime is loaded; nulls unregister (and a replaced swapchain must be gone).
    void SetSwapchainReplacer(SwapchainReplace replace, SwapchainRelease release, SwapchainDrain drain);
    /// With a replaced swapchain: its presents drained, then the device. Nothing otherwise.
    void DrainSwapchain();
    /// Whether the swapchain standing now is a replaced one.
    bool SwapchainReplaced();
    /// Destroys the swapchain now (device idle; the renderer rebuilds its image objects from the generation).
    void DropSwapchainNow();
#endif
}
