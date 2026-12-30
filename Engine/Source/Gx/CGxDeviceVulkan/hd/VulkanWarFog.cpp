#include "VulkanWarFog.h"

#include <array>
#include <cmath>
#include <cstring>
#include "native/Present.hpp"
#include "stages/Chain.hpp"
#include "stages/Gpu.hpp"
#include "vulkan/Pipelines.hpp"
#include "wxl/Script.hpp"

namespace HD::VulkanWarFog {
namespace {
    namespace present = wxlvk::native::present;
    namespace pipelines = wxlvk::vk::pipelines;
    namespace gpu = wxlvk::stages::gpu;
    namespace chain = wxlvk::stages::chain;

    #include "shaders/warfog/WarFog.spv.h"

    struct Params {
        float rot0[4], rot1[4], rot2[4];
        float projection[4];
        float depth[4];
        float viewport[4];
        float grid[4];
    };
    static_assert(sizeof(Params) == 112);

    struct Resources {
        gpu::OwnedImage image;
        bool uploaded = false;
        uint64_t lastUsed = 0;
        VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        std::array<VkDescriptorSet, pipelines::kFrameSlots> sets{};
        const Mask* mask = nullptr;     // while World() runs
        float camera[2]{};
        bool stale = false;             // a change that could not be uploaded yet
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

    // The mask into its image; false when there is nothing to draw with.
    bool Upload(VkCommandBuffer cmd) {
        const Mask& mask = *s.mask;
        const VkExtent2D extent{mask.width, mask.height};
        if (s.image.img.image && (s.image.extent.width != extent.width || s.image.extent.height != extent.height)) {
            gpu::RetireImage(s.image, s.lastUsed);
            s.image = {};
        }
        if (!s.image.img.image) {
            s.uploaded = false;
            if (!gpu::MakeImage(VK_FORMAT_R8_UNORM, extent, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, s.image)) return false;
        }
        s.stale |= mask.changed;
        if (s.uploaded && !s.stale) return true;

        const VkDeviceSize bytes = VkDeviceSize(mask.width) * mask.height;
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceSize offset = 0;
        void* mapped = nullptr;
        bool full = false;
        // No room this frame: the last picture stands and the next frame tries again.
        if (!present::StageUpload(bytes, buffer, offset, mapped, full)) return s.uploaded;
        std::memcpy(mapped, mask.texels, bytes);

        Transition(cmd, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
        VkBufferImageCopy copy{};
        copy.bufferOffset = offset;
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {mask.width, mask.height, 1};
        gpu::Api()->CmdCopyBufferToImage(cmd, buffer, s.image.img.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        Transition(cmd, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                   VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
        s.uploaded = true;
        s.stale = false;
        return true;
    }

    // The world's camera from the scene, as the height fog reads it (HdVulkanFog.cpp Prepare).
    bool Fill(const WXL_VkStageContext& ctx, Params& params) {
        if (!ctx.sceneValid || !ctx.scene || !ctx.extent.width || !ctx.extent.height) return false;
        const float* p = ctx.scene->projection;
        const float* v = ctx.scene->view;
        const VkViewport& vp = ctx.viewport;
        for (int i = 0; i < 16; ++i) {
            if (!std::isfinite(p[i]) || !std::isfinite(v[i])) return false;
        }
        if (p[0] == 0.0f || p[5] == 0.0f || p[11] != 1.0f || p[14] == 0.0f
            || !(vp.maxDepth > vp.minDepth) || !(vp.width > 0.0f) || !(vp.height > 0.0f)) return false;

        // The view turns without stretching, so the camera's axes in the world are its columns.
        for (int i = 0; i < 3; ++i) {
            params.rot0[i] = v[i * 4 + 0];
            params.rot1[i] = v[i * 4 + 1];
            params.rot2[i] = v[i * 4 + 2];
        }
        params.rot0[3] = s.camera[0];
        params.rot1[3] = s.camera[1];
        params.rot2[3] = s.mask->explored;
        params.projection[0] = p[0];
        params.projection[1] = p[5];
        params.projection[2] = p[8];
        params.projection[3] = p[9];
        params.depth[0] = p[10];
        params.depth[1] = p[14];
        params.depth[2] = vp.minDepth;
        params.depth[3] = vp.maxDepth;
        const float width = static_cast<float>(ctx.extent.width);
        const float height = static_cast<float>(ctx.extent.height);
        params.viewport[0] = vp.x / width;
        params.viewport[1] = vp.y / height;
        params.viewport[2] = width / vp.width;
        params.viewport[3] = height / vp.height;
        params.grid[0] = s.mask->x;
        params.grid[1] = s.mask->y;
        params.grid[2] = 1.0f / (s.mask->cell * s.mask->width);
        params.grid[3] = 1.0f / (s.mask->cell * s.mask->height);
        return true;
    }

    int Wanted(void*) {
        return s.pipeline && s.mask;
    }

    void Draw(void*, const WXL_VkStageContext* ctx) {
        const auto* api = gpu::Api();
        const VkDevice device = gpu::Device();
        Params params{};
        if (!ctx->depthView || !Fill(*ctx, params) || !Upload(ctx->cmd)) return;

        const VkDescriptorSet set = s.sets[ctx->frameSlot];
        VkDescriptorImageInfo images[] = {
            {VK_NULL_HANDLE, ctx->colorView, VK_IMAGE_LAYOUT_GENERAL},
            {gpu::PointSampler(), ctx->depthView, ctx->depthLayout},
            {gpu::LinearSampler(), s.image.img.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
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
        shaderInfo.codeSize = sizeof(kWarFogSpv);
        shaderInfo.pCode = kWarFogSpv;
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

        // The stage is inert between devices and whenever World() is not running.
        const WXL_VkStageDesc desc{
            sizeof(WXL_VkStageDesc), nullptr, WXL_VK_POINT_AFTER_WORLD_SPELLS, 0,
            WXL_VK_STAGE_NEEDS_DEPTH | WXL_VK_STAGE_WRITES_COLOR, Wanted, Draw,
        };
        static const void* registration = chain::Add(desc, "Centurion.WarFog");
        return registration != nullptr;
    }
}

void World(const Mask& mask, float cameraX, float cameraY) {
    if (!mask.texels || !mask.width || !mask.height || !(mask.cell > 0.0f) || s.initFailed) return;
    if (!s.pipeline && !CreatePipeline()) {
        ReleasePipeline();
        s.initFailed = true;
        wxl::ScriptMgr::Log(WXL_LOG_WARN, "Centurion fog of war: could not create the stage");
        return;
    }
    s.stale |= mask.changed;
    s.mask = &mask;
    s.camera[0] = cameraX;
    s.camera[1] = cameraY;
    chain::Run(wxlvk::stages::Point::AfterWorldSpells);
    s.mask = nullptr;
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
