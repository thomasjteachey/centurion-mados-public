#include "VulkanSilly.h"

#include <array>
#include <cmath>
#include "native/Present.hpp"
#include "stages/Chain.hpp"
#include "stages/Gpu.hpp"
#include "vulkan/Pipelines.hpp"
#include "wxl/Script.hpp"

namespace HD::VulkanSilly {
namespace {
    namespace present = wxlvk::native::present;
    namespace pipelines = wxlvk::vk::pipelines;
    namespace gpu = wxlvk::stages::gpu;
    namespace chain = wxlvk::stages::chain;

    #include "shaders/silly/Silly.spv.h"

    struct Params {
        float rot0[4], rot1[4], rot2[4];
        float projection[4];
        float depth[4];
        float viewport[4];
        uint32_t mode;
        uint32_t swapRB;
        uint32_t hasDepth;
        float time;
    };
    static_assert(sizeof(Params) == 112);

    struct Resources {
        gpu::OwnedImage image;          // the frame as it was: a pixel is made from others than itself
        VkFormat format = VK_FORMAT_UNDEFINED;  // its format, the frame's
        uint64_t lastUsed = 0;
        VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        std::array<VkDescriptorSet, pipelines::kFrameSlots> sets{};
        uint32_t mode = MODE_NONE;
        uint32_t missed = 0;            // frames in a row without the scene's depth
        bool initFailed = false;
    } s;

    void ReleasePipeline() {
        const auto* api = gpu::Api();
        const VkDevice device = gpu::Device();
        if (!api) return;
        if (s.pipeline) api->DestroyPipeline(device, s.pipeline, nullptr);
        if (s.layout) api->DestroyPipelineLayout(device, s.layout, nullptr);
        if (s.pool) api->DestroyDescriptorPool(device, s.pool, nullptr);
        if (s.setLayout) api->DestroyDescriptorSetLayout(device, s.setLayout, nullptr);
        s.pipeline = VK_NULL_HANDLE;
        s.layout = VK_NULL_HANDLE;
        s.pool = VK_NULL_HANDLE;
        s.setLayout = VK_NULL_HANDLE;
        s.sets.fill(VK_NULL_HANDLE);
    }

    void Transition(VkCommandBuffer cmd, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags srcStage,
                    VkAccessFlags srcAccess, VkPipelineStageFlags dstStage, VkAccessFlags dstAccess) {
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.oldLayout = from;
        barrier.newLayout = to;
        barrier.srcAccessMask = srcAccess;
        barrier.dstAccessMask = dstAccess;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = s.image.img.image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        gpu::Api()->CmdPipelineBarrier(cmd, srcStage, dstStage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    }

    // The frame into the image the shader reads.
    bool Keep(const WXL_VkStageContext& ctx) {
        if (s.image.img.image && (s.format != ctx.colorFormat || s.image.extent.width != ctx.extent.width || s.image.extent.height != ctx.extent.height)) {
            gpu::RetireImage(s.image, s.lastUsed);
            s.image = {};
        }
        if (!s.image.img.image && !gpu::MakeImage(ctx.colorFormat, ctx.extent, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, s.image)) return false;
        s.format = ctx.colorFormat;

        Transition(ctx.cmd, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        gpu::Barrier(ctx.cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT,
                     VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        VkImageCopy copy{};
        copy.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.dstSubresource = copy.srcSubresource;
        copy.extent = {ctx.extent.width, ctx.extent.height, 1};
        gpu::Api()->CmdCopyImage(ctx.cmd, ctx.colorImage, ctx.colorLayout, s.image.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        Transition(ctx.cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                   VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
        // The shader writes over what was just read.
        gpu::Barrier(ctx.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT);
        return true;
    }

    // The world's camera from the scene, as the fog of war reads it (VulkanWarFog.cpp Fill). False: no depth to go by.
    bool Fill(const WXL_VkStageContext& ctx, Params& params) {
        if (!ctx.depthView || !ctx.sceneValid || !ctx.scene) return false;
        const float* p = ctx.scene->projection;
        const float* v = ctx.scene->view;
        const VkViewport& vp = ctx.viewport;
        for (int i = 0; i < 16; ++i) {
            if (!std::isfinite(p[i]) || !std::isfinite(v[i])) return false;
        }
        if (p[0] == 0.0f || p[5] == 0.0f || p[11] != 1.0f || p[14] == 0.0f
            || !(vp.maxDepth > vp.minDepth) || !(vp.width > 0.0f) || !(vp.height > 0.0f)) return false;

        for (int i = 0; i < 3; ++i) {
            params.rot0[i] = v[i * 4 + 0];
            params.rot1[i] = v[i * 4 + 1];
            params.rot2[i] = v[i * 4 + 2];
        }
        params.rot0[3] = ctx.scene->cameraPos[0];
        params.rot1[3] = ctx.scene->cameraPos[1];
        params.rot2[3] = ctx.scene->cameraPos[2];
        params.projection[0] = p[0];
        params.projection[1] = p[5];
        params.projection[2] = p[8];
        params.projection[3] = p[9];
        params.depth[0] = p[10];
        params.depth[1] = p[14];
        params.depth[2] = vp.minDepth;
        params.depth[3] = vp.maxDepth;
        // The viewport is in pixels of the size the world was drawn at, which an upscaler makes smaller than the frame.
        const float width = ctx.scene->viewport[0] > 0.0f ? ctx.scene->viewport[0] : static_cast<float>(ctx.extent.width);
        const float height = ctx.scene->viewport[1] > 0.0f ? ctx.scene->viewport[1] : static_cast<float>(ctx.extent.height);
        params.viewport[0] = vp.x / width;
        params.viewport[1] = vp.y / height;
        params.viewport[2] = width / vp.width;
        params.viewport[3] = height / vp.height;
        return true;
    }

    bool NeedsDepth() {
        return s.mode != MODE_NONE && s.mode != MODE_TOYS;
    }

    int WantedWithDepth(void*) {
        if (!s.pipeline || !NeedsDepth()) return 0;
        ++s.missed;                     // Draw takes it back
        return 1;
    }

    int WantedWithout(void*) {
        return s.pipeline && s.mode != MODE_NONE && (!NeedsDepth() || s.missed > 2);
    }

    void Draw(void*, const WXL_VkStageContext* ctx) {
        const auto* api = gpu::Api();
        const VkDevice device = gpu::Device();
        Params params{};
        params.mode = s.mode;
        params.swapRB = ctx->swapRB;
        params.hasDepth = Fill(*ctx, params);
        params.time = ctx->scene ? std::fmod(ctx->scene->time[0], 3600.0f) : 0.0f;
        if (ctx->depthView) s.missed = 0;
        if (!Keep(*ctx)) return;

        const VkDescriptorSet set = s.sets[ctx->frameSlot];
        const VkDescriptorImageInfo kept{gpu::LinearSampler(), s.image.img.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo images[] = {
            {VK_NULL_HANDLE, ctx->colorView, VK_IMAGE_LAYOUT_GENERAL},
            kept,
            ctx->depthView ? VkDescriptorImageInfo{gpu::PointSampler(), ctx->depthView, ctx->depthLayout} : kept,
        };
        VkWriteDescriptorSet writes[3]{};
        for (uint32_t i = 0; i < 3; ++i) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = set;
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = i ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            writes[i].pImageInfo = &images[i];
        }
        api->UpdateDescriptorSets(device, 3, writes, 0, nullptr);
        api->CmdBindPipeline(ctx->cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s.pipeline);
        api->CmdBindDescriptorSets(ctx->cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s.layout, 0, 1, &set, 0, nullptr);
        api->CmdPushConstants(ctx->cmd, s.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), &params);
        api->CmdDispatch(ctx->cmd, gpu::Groups(ctx->extent.width, 8), gpu::Groups(ctx->extent.height, 8), 1);
        s.lastUsed = ctx->serial;
    }

    bool CreatePipeline() {
        const auto* api = gpu::Api();
        const VkDevice device = gpu::Device();
        if (!api || !gpu::LinearSampler() || !gpu::PointSampler()) return false;
        const VkDescriptorType types[] = {
            VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        };
        s.setLayout = gpu::ComputeSetLayout(types, 3);
        if (!s.setLayout) return false;
        s.layout = gpu::ComputeLayout(s.setLayout, sizeof(Params));
        if (!s.layout) return false;
        const VkDescriptorPoolSize sizes[] = {
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, pipelines::kFrameSlots},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * pipelines::kFrameSlots},
        };
        if (!gpu::AllocateSets(s.setLayout, sizes, 2, pipelines::kFrameSlots, s.pool, s.sets.data())) return false;

        VkShaderModuleCreateInfo shaderInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        shaderInfo.codeSize = sizeof(kSillySpv);
        shaderInfo.pCode = kSillySpv;
        VkShaderModule module = VK_NULL_HANDLE;
        if (api->CreateShaderModule(device, &shaderInfo, nullptr, &module) != VK_SUCCESS) return false;
        VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        info.stage.module = module;
        info.stage.pName = "main";
        info.layout = s.layout;
        const VkResult result = api->CreateComputePipelines(device, pipelines::PipelineCache(), 1, &info, nullptr, &s.pipeline);
        api->DestroyShaderModule(device, module, nullptr);
        if (result != VK_SUCCESS) return false;

        // Without the scene's depth (multisampling) the second one does what can be done with the picture alone.
        const WXL_VkStageDesc full{
            sizeof(WXL_VkStageDesc), nullptr, WXL_VK_POINT_AFTER_WORLD_UPSCALE, 100,
            WXL_VK_STAGE_NEEDS_DEPTH | WXL_VK_STAGE_WRITES_COLOR, WantedWithDepth, Draw,
        };
        const WXL_VkStageDesc flat{
            sizeof(WXL_VkStageDesc), nullptr, WXL_VK_POINT_AFTER_WORLD_UPSCALE, 101,
            WXL_VK_STAGE_WRITES_COLOR, WantedWithout, Draw,
        };
        static const void* registrations[] = {chain::Add(full, "Centurion.Silly"), chain::Add(flat, "Centurion.Silly.Flat")};
        return registrations[0] && registrations[1];
    }
}

void SetMode(uint32_t mode) {
    s.mode = mode < NUM_MODES && !s.initFailed ? mode : static_cast<uint32_t>(MODE_NONE);
    if (s.mode == MODE_NONE) {
        if (s.image.img.image) {
            gpu::RetireImage(s.image, s.lastUsed);
            s.image = {};
        }
        return;
    }
    if (!s.pipeline && !CreatePipeline()) {
        ReleasePipeline();
        s.initFailed = true;
        s.mode = MODE_NONE;
        wxl::ScriptMgr::Log(WXL_LOG_WARN, "Centurion silly graphics: could not create the stage");
    }
}

bool Shutdown() {
    if (s.lastUsed > present::Completed()) {
        if (present::FrameOpen() && !present::FlushAndWait()) return false;
        if (!present::WaitSerial(s.lastUsed)) return false;
    }
    if (s.image.img.image) gpu::RetireImage(s.image, s.lastUsed);
    ReleasePipeline();
    s = {};
    return true;
}
}
