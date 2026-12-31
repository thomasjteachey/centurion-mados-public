// SPDX-License-Identifier: GPL-3.0-or-later
#include "HdVulkanShimmer.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/Types.h"
#include "Engine/Source/Services/HdParticles.h"
#include "native/Present.hpp"
#include "wxl/Script.hpp"
#include "wxl/VkRenderApi.h"

namespace HD::VulkanShimmer {
namespace {
#include "shaders/particles/HdShimmer.comp.spv.h"

constexpr uint32_t kSlots = 8;
constexpr uint32_t kBindings = 6;
// How far the air moves what stands behind it, against the first version of 1.00092 (the owner: down by half).
constexpr float kStrength = 0.5f;
// The part of the picture a source may cover: from the first on it gets weaker, from the second on it is gone. Without
// this a fire next to the camera made the whole view swim.
constexpr float kCoverFull = 0.08f;
constexpr float kCoverNone = 0.25f;

struct Push {
    int32_t rect[4];
    float centre[4];
    float extent[4];
    float toView[4];
    int32_t mode[4];
};
static_assert(sizeof(Push) == 80, "the push block of HdShimmer.comp");

struct Source {
    int32_t rect[4];
    float centre[4];
    float extent[4];
    int32_t portal;
};

const WXL_VkRenderApi* s_api = nullptr;
WXL_VkDeviceInfo s_device{};
void* s_stage = nullptr;
bool s_wanted = false;
bool s_failed = false;
uint64_t s_last = 0;
VkDescriptorSetLayout s_setLayout = VK_NULL_HANDLE;
VkPipelineLayout s_layout = VK_NULL_HANDLE;
VkPipeline s_pipeline = VK_NULL_HANDLE;
VkDescriptorPool s_pool = VK_NULL_HANDLE;
VkSampler s_linear = VK_NULL_HANDLE;
VkSampler s_point = VK_NULL_HANDLE;
std::array<VkDescriptorSet, kSlots> s_sets{};
void* s_images[2] = {};             // the copy, the push map
WXL_VkImageInfo s_views[2] = {};
uint32_t s_width = 0;
uint32_t s_height = 0;
bool s_fresh = false;

#define SHIMMER_FUNCTIONS(X) \
    X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) X(CreatePipelineLayout) X(DestroyPipelineLayout) \
    X(CreateDescriptorPool) X(DestroyDescriptorPool) X(AllocateDescriptorSets) X(UpdateDescriptorSets) \
    X(CreateSampler) X(DestroySampler) X(CreateShaderModule) X(DestroyShaderModule) X(CreateComputePipelines) \
    X(DestroyPipeline) X(CmdPipelineBarrier) X(CmdBindPipeline) X(CmdBindDescriptorSets) X(CmdPushConstants) X(CmdDispatch)
#define SHIMMER_DECLARE(name) PFN_vk##name name = nullptr;
SHIMMER_FUNCTIONS(SHIMMER_DECLARE)
#undef SHIMMER_DECLARE

float Seconds() {
    static const auto start = std::chrono::steady_clock::now();
    // The noise repeats nowhere near this; a float keeps its thousandths.
    return static_cast<float>(std::fmod(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), 1000.0));
}

// The images only grow: the world's size changes from frame to frame with the dynamic render scale.
bool Reserve(uint32_t width, uint32_t height, uint64_t serial) {
    if (width <= s_width && height <= s_height) {
        return true;
    }

    width = std::max(width, s_width);
    height = std::max(height, s_height);
    void* images[2] = {};
    WXL_VkImageInfo views[2] = {};

    for (uint32_t i = 0; i < 2; i++) {
        const WXL_VkImageDesc desc{i ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM, i ? width / 2 + 1 : width, i ? height / 2 + 1 : height, 1,
                                   VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT};
        images[i] = s_api->CreateImage(&desc, &views[i]);
    }

    if (!images[0] || !images[1]) {
        for (void* image : images) {
            if (image) {
                s_api->RetireImage(image, 0);
            }
        }

        s_failed = true;
        wxl::ScriptMgr::Log(WXL_LOG_WARN, "shimmer: no room for a %ux%u copy; off", width, height);
        return false;
    }

    for (uint32_t i = 0; i < 2; i++) {
        if (s_images[i]) {
            s_api->RetireImage(s_images[i], serial);
        }

        s_images[i] = images[i];
        s_views[i] = views[i];
    }

    s_width = width;
    s_height = height;
    s_fresh = true;
    return true;
}

// Where a source is on the screen. False when it is out of sight or too small to matter.
bool Place(const Particles::Heat& heat, const WXL_VkStageContext& ctx, Source& out) {
    const float* v = ctx.scene->view;
    const float* p = ctx.scene->projection;
    const float x = heat.position[0];
    const float y = heat.position[1];
    // The air above a fire is as hot as the fire.
    const float z = heat.position[2] + (heat.swirl > 0.0f ? 0.0f : 0.5f * heat.height + 0.8f * heat.radius);
    const float vx = x * v[0] + y * v[4] + z * v[8] + v[12];
    const float vy = x * v[1] + y * v[5] + z * v[9] + v[13];
    const float vz = x * v[2] + y * v[6] + z * v[10] + v[14];

    if (!(vz > 0.8f)) {
        return false;
    }

    const VkViewport& port = ctx.viewport;
    const float perYard = std::fabs(p[5]) / vz * 0.5f * port.height;
    const float width = static_cast<float>(ctx.extent.width);
    const float height = static_cast<float>(ctx.extent.height);
    out.centre[0] = port.x + ((vx * p[0] + vy * p[4]) / vz + p[8]) * 0.5f * port.width + 0.5f * port.width;
    out.centre[1] = port.y - ((vx * p[1] + vy * p[5]) / vz + p[9]) * 0.5f * port.height + 0.5f * port.height;
    out.centre[2] = vz;
    out.centre[3] = std::min((heat.swirl > 0.0f ? 0.08f : 0.075f) * perYard, 0.01f * height) * heat.strength;
    out.extent[0] = (heat.radius * 1.25f + 0.1f) * perYard;
    out.extent[1] = (heat.swirl > 0.0f ? heat.height * 1.1f + 0.1f : heat.height * 1.35f + heat.radius * 1.4f) * perYard;
    const float cover = 4.0f * out.extent[0] * out.extent[1] / std::max(width * height, 1.0f);
    out.centre[3] *= kStrength * std::clamp((kCoverNone - cover) / (kCoverNone - kCoverFull), 0.0f, 1.0f);
    out.extent[2] = Seconds();
    out.extent[3] = perYard;
    out.portal = heat.swirl > 0.0f;

    if (!std::isfinite(out.centre[0]) || !std::isfinite(out.centre[1]) || !(out.centre[3] > 0.1f) || out.extent[0] < 4.0f || out.extent[1] < 4.0f) {
        return false;
    }

    const float left = std::max(out.centre[0] - out.extent[0], 0.0f);
    const float top = std::max(out.centre[1] - out.extent[1], 0.0f);
    const float right = std::min(out.centre[0] + out.extent[0], width);
    const float bottom = std::min(out.centre[1] + out.extent[1], height);

    if (right - left < 4.0f || bottom - top < 4.0f) {
        return false;
    }

    out.rect[0] = static_cast<int32_t>(left) & ~1;
    out.rect[1] = static_cast<int32_t>(top) & ~1;
    out.rect[2] = static_cast<int32_t>(right) - out.rect[0];
    out.rect[3] = static_cast<int32_t>(bottom) - out.rect[1];
    return true;
}

void Between(VkCommandBuffer cmd) {
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);
}

void Record(const WXL_VkStageContext& ctx) {
    if (ctx.structSize < sizeof(ctx) || !ctx.cmd || !ctx.colorView || !ctx.scene || !ctx.sceneValid || ctx.frameSlot >= s_device.frameSlots ||
        ctx.colorFormat != VK_FORMAT_R8G8B8A8_UNORM || ctx.colorLayout != VK_IMAGE_LAYOUT_GENERAL || ctx.viewport.maxDepth <= ctx.viewport.minDepth) {
        return;
    }

    Source sources[Particles::kMaxHeat];
    uint32_t count = 0;

    for (uint32_t i = 0; i < Particles::g_heatCount; i++) {
        count += Place(Particles::g_heat[i], ctx, sources[count]) ? 1 : 0;
    }

    if (!count || !Reserve(ctx.extent.width, ctx.extent.height, s_last)) {
        return;
    }

    VkImageView depthView = VK_NULL_HANDLE;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;

    if (!wxlvk::native::present::SceneDepth(ctx.cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, depthView, depthFormat) || !depthView) {
        return;
    }

    std::array<VkImageMemoryBarrier, 2> barriers{};

    for (uint32_t i = 0; i < 2; i++) {
        VkImageMemoryBarrier& b = barriers[i];
        b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        b.oldLayout = s_fresh ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_GENERAL;
        b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        b.image = s_views[i].image;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        b.srcAccessMask = s_fresh ? 0 : VK_ACCESS_SHADER_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    }

    CmdPipelineBarrier(ctx.cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 2, barriers.data());
    s_fresh = false;
    s_last = ctx.serial;

    const VkDescriptorSet set = s_sets[ctx.frameSlot];
    const VkDescriptorImageInfo images[kBindings] = {
        {VK_NULL_HANDLE, ctx.colorView, VK_IMAGE_LAYOUT_GENERAL}, {VK_NULL_HANDLE, s_views[0].view, VK_IMAGE_LAYOUT_GENERAL},
        {s_linear, s_views[0].view, VK_IMAGE_LAYOUT_GENERAL},     {VK_NULL_HANDLE, s_views[1].view, VK_IMAGE_LAYOUT_GENERAL},
        {s_linear, s_views[1].view, VK_IMAGE_LAYOUT_GENERAL},     {s_point, depthView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    std::array<VkWriteDescriptorSet, kBindings> writes{};

    for (uint32_t i = 0; i < kBindings; i++) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = images[i].sampler ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        writes[i].pImageInfo = &images[i];
    }

    UpdateDescriptorSets(s_device.device, kBindings, writes.data(), 0, nullptr);
    CmdBindPipeline(ctx.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s_pipeline);
    CmdBindDescriptorSets(ctx.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s_layout, 0, 1, &set, 0, nullptr);

    const int32_t width = static_cast<int32_t>(ctx.extent.width);
    const int32_t height = static_cast<int32_t>(ctx.extent.height);

    for (int32_t pass = 0; pass < 3; pass++) {
        for (uint32_t i = 0; i < count; i++) {
            const Source& source = sources[i];
            Push push{};
            std::memcpy(push.rect, source.rect, sizeof(push.rect));
            std::memcpy(push.centre, source.centre, sizeof(push.centre));
            std::memcpy(push.extent, source.extent, sizeof(push.extent));
            push.toView[0] = ctx.viewport.minDepth;
            push.toView[1] = 1.0f / (ctx.viewport.maxDepth - ctx.viewport.minDepth);
            push.toView[2] = ctx.scene->projection[10];
            push.toView[3] = ctx.scene->projection[14];
            push.mode[0] = pass;
            push.mode[1] = source.portal;
            push.mode[2] = width;
            push.mode[3] = height;

            if (pass == 0) {
                // Also what a pixel at the edge is pushed to.
                const int32_t margin = (static_cast<int32_t>(0.02f * height) + 4) & ~1;
                const int32_t right = std::min(push.rect[0] + push.rect[2] + margin, width);
                const int32_t bottom = std::min(push.rect[1] + push.rect[3] + margin, height);
                push.rect[0] = std::max(push.rect[0] - margin, 0);
                push.rect[1] = std::max(push.rect[1] - margin, 0);
                push.rect[2] = right - push.rect[0];
                push.rect[3] = bottom - push.rect[1];
            }

            const uint32_t step = pass == 1 ? 16 : 8;
            CmdPushConstants(ctx.cmd, s_layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(push), &push);
            CmdDispatch(ctx.cmd, (push.rect[2] + step) / step, (push.rect[3] + step) / step, 1);

            if (pass == 1) {
                Between(ctx.cmd);   // the next one adds to the same map
            }
        }

        Between(ctx.cmd);
    }
}

int __cdecl Wanted(void*) {
    return s_wanted ? 1 : 0;
}

void __cdecl Run(void*, const WXL_VkStageContext* ctx) {
    if (ctx) {
        Record(*ctx);
    }
}

void Destroy() {
    for (uint32_t i = 0; i < 2; i++) {
        if (s_images[i]) {
            s_api->RetireImage(s_images[i], s_last);
        }

        s_images[i] = nullptr;
        s_views[i] = {};
    }

    if (s_pool) DestroyDescriptorPool(s_device.device, s_pool, nullptr);
    if (s_linear) DestroySampler(s_device.device, s_linear, nullptr);
    if (s_point) DestroySampler(s_device.device, s_point, nullptr);
    if (s_pipeline) DestroyPipeline(s_device.device, s_pipeline, nullptr);
    if (s_layout) DestroyPipelineLayout(s_device.device, s_layout, nullptr);
    if (s_setLayout) DestroyDescriptorSetLayout(s_device.device, s_setLayout, nullptr);

    s_pool = VK_NULL_HANDLE;
    s_linear = s_point = VK_NULL_HANDLE;
    s_pipeline = VK_NULL_HANDLE;
    s_layout = VK_NULL_HANDLE;
    s_setLayout = VK_NULL_HANDLE;
    s_width = s_height = 0;
    s_last = 0;
    s_api = nullptr;
}

bool Create() {
    VkDescriptorSetLayoutBinding bindings[kBindings] = {};

    for (uint32_t i = 0; i < kBindings; i++) {
        const bool sampled = i == 2 || i == 4 || i == 5;
        bindings[i].binding = i;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        bindings[i].descriptorType = sampled ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    }

    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.bindingCount = kBindings;
    setInfo.pBindings = bindings;
    if (CreateDescriptorSetLayout(s_device.device, &setInfo, nullptr, &s_setLayout) != VK_SUCCESS) return false;

    const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &s_setLayout;
    layoutInfo.pushConstantRangeCount = 1;
    layoutInfo.pPushConstantRanges = &range;
    if (CreatePipelineLayout(s_device.device, &layoutInfo, nullptr, &s_layout) != VK_SUCCESS) return false;

    VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    moduleInfo.codeSize = sizeof(kHdShimmer);
    moduleInfo.pCode = kHdShimmer;
    VkShaderModule module = VK_NULL_HANDLE;
    if (CreateShaderModule(s_device.device, &moduleInfo, nullptr, &module) != VK_SUCCESS) return false;

    VkComputePipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    pipelineInfo.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    pipelineInfo.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    pipelineInfo.stage.module = module;
    pipelineInfo.stage.pName = "main";
    pipelineInfo.layout = s_layout;
    const VkResult made = CreateComputePipelines(s_device.device, s_device.pipelineCache, 1, &pipelineInfo, nullptr, &s_pipeline);
    DestroyShaderModule(s_device.device, module, nullptr);
    if (made != VK_SUCCESS) return false;

    VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    samplerInfo.addressModeU = samplerInfo.addressModeV = samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (CreateSampler(s_device.device, &samplerInfo, nullptr, &s_point) != VK_SUCCESS) return false;
    samplerInfo.magFilter = samplerInfo.minFilter = VK_FILTER_LINEAR;
    if (CreateSampler(s_device.device, &samplerInfo, nullptr, &s_linear) != VK_SUCCESS) return false;

    const VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3 * s_device.frameSlots}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 3 * s_device.frameSlots}};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = s_device.frameSlots;
    poolInfo.poolSizeCount = 2;
    poolInfo.pPoolSizes = sizes;
    if (CreateDescriptorPool(s_device.device, &poolInfo, nullptr, &s_pool) != VK_SUCCESS) return false;

    std::array<VkDescriptorSetLayout, kSlots> layouts;
    layouts.fill(s_setLayout);
    VkDescriptorSetAllocateInfo setsInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    setsInfo.descriptorPool = s_pool;
    setsInfo.descriptorSetCount = s_device.frameSlots;
    setsInfo.pSetLayouts = layouts.data();
    if (AllocateDescriptorSets(s_device.device, &setsInfo, s_sets.data()) != VK_SUCCESS) return false;

    WXL_VkStageDesc stage{};
    stage.structSize = sizeof(stage);
    stage.point = WXL_VK_POINT_AFTER_WORLD_BLOOM;
    stage.order = 50;   // before the bloom (100): hot air bends its light too
    stage.flags = WXL_VK_STAGE_WRITES_COLOR;
    stage.Wanted = Wanted;
    stage.Run = Run;
    s_stage = s_api->RegisterStage(&stage, "HD.Shimmer");
    return s_stage != nullptr;
}
}

bool Init() {
    if (s_stage) {
        return true;
    }

    s_api = wxl::ScriptMgr::GetInterface<const WXL_VkRenderApi>(WXL_VK_RENDER_API_NAME, WXL_VK_RENDER_API_VERSION);

    if (!s_api || !s_api->GetDeviceInfo || !s_api->CreateImage || !s_api->RetireImage || !s_api->RegisterStage || !s_api->UnregisterStage) {
        s_api = nullptr;
        return false;
    }

    s_device = {};
    s_device.structSize = sizeof(s_device);

    if (!s_api->GetDeviceInfo(&s_device) || !s_device.device || !s_device.getDeviceProcAddr || !s_device.frameSlots || s_device.frameSlots > kSlots) {
        s_api = nullptr;
        return false;
    }

#define SHIMMER_LOAD(name) \
    name = reinterpret_cast<PFN_vk##name>(s_device.getDeviceProcAddr(s_device.device, "vk" #name)); \
    if (!name) { s_api = nullptr; return false; }
    SHIMMER_FUNCTIONS(SHIMMER_LOAD)
#undef SHIMMER_LOAD

    s_failed = false;

    if (!Create()) {
        Destroy();
        return false;
    }

    return true;
}

bool Begin() {
    s_wanted = s_stage && !s_failed && Particles::g_heatCount && Particles::g_quality >= 3;
    return s_wanted;
}

void End() {
    s_wanted = false;
}

bool Shutdown() {
    if (!s_api) {
        return true;
    }

    s_wanted = false;

    if (s_stage) {
        s_api->UnregisterStage(s_stage);
        s_stage = nullptr;
    }

    if (s_last > wxlvk::native::present::Completed()) {
        if (wxlvk::native::present::FrameOpen() && !wxlvk::native::present::FlushAndWait()) {
            return false;
        }

        if (!wxlvk::native::present::WaitSerial(s_last)) {
            return false;
        }
    }

    Destroy();
    return true;
}
}
