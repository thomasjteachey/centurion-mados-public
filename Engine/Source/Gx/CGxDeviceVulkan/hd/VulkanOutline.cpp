#include "VulkanOutline.h"

#include <algorithm>
#include <array>
#include <vector>
#include "Engine/Source/Model2/CM2SceneRender.h"
#include "Engine/Source/Model2/M2Data.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "native/Present.hpp"
#include "stages/Chain.hpp"
#include "stages/Gpu.hpp"
#include "vulkan/Pipelines.hpp"
#include "vulkan/Texture.hpp"
#include "wxl/Script.hpp"

namespace HD::VulkanOutline {
namespace {
    namespace present = wxlvk::native::present;
    namespace texture = wxlvk::vk::texture;
    namespace pipelines = wxlvk::vk::pipelines;
    namespace gpu = wxlvk::stages::gpu;
    namespace chain = wxlvk::stages::chain;

    #include "shaders/outline/UnitOutline.spv.h"

    using Color = std::array<float, 4>;
    struct alignas(16) CompositeParams {
        Color target;
        Color hover;
        float maskOffset[2];
        uint32_t swapRB;
        uint32_t padding;
    };
    static_assert(sizeof(CompositeParams) == 48);

    struct Resources {
        texture::Image mask;
        uint64_t maskLastUsed = 0;
        uint64_t maskFrame = 0;
        uint64_t compositeFrame = 0;
        VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        std::array<VkDescriptorSet, pipelines::kFrameSlots> sets{};
        CompositeParams params{};
        bool resolvedJitter = false;
        bool initFailed = false;
    } s;

    const CM2Model* Root(const CM2Model* model) {
        for (int i = 0; model && model->m_attachParent && i < 8; ++i) {
            model = model->m_attachParent;
        }
        return model;
    }

    Color ReactionColor(int32_t reaction, float strength) {
        if (reaction <= 1) return {1.00f, 0.18f, 0.12f, strength};
        if (reaction == 2) return {1.00f, 0.50f, 0.08f, strength};
        if (reaction == 3) return {1.00f, 0.85f, 0.10f, strength};
        return {0.25f, 1.00f, 0.30f, strength};
    }

    void ReleaseMask() {
        if (!s.mask.handle) return;
        present::ForgetView(s.mask.view, s.maskLastUsed);
        present::RetireImage(s.mask, s.maskLastUsed);
        s.maskLastUsed = s.maskFrame = 0;
    }

    void ReleasePipeline() {
        const auto* api = gpu::Api();
        const VkDevice device = gpu::Device();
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

    int Wanted(void*) {
        return s.pipeline && s.maskFrame == present::Serial();
    }

    void Composite(void*, const WXL_VkStageContext* ctx) {
        const auto* api = gpu::Api();
        const VkDevice device = gpu::Device();
        const VkDescriptorSet set = s.sets[ctx->frameSlot];
        VkDescriptorImageInfo images[] = {
            {VK_NULL_HANDLE, ctx->colorView, VK_IMAGE_LAYOUT_GENERAL},
            {gpu::LinearSampler(), s.mask.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        };
        VkWriteDescriptorSet writes[2]{};
        const VkDescriptorType types[] = {
            VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        };
        for (uint32_t i = 0; i < 2; ++i) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = set;
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = types[i];
            writes[i].pImageInfo = &images[i];
        }
        api->UpdateDescriptorSets(device, 2, writes, 0, nullptr);

        auto params = s.params;
        params.swapRB = ctx->swapRB;
        if (s.resolvedJitter) {
            params.maskOffset[0] = ctx->jitter[0] / static_cast<float>(s.mask.extent.width);
            params.maskOffset[1] = ctx->jitter[1] / static_cast<float>(s.mask.extent.height);
        }
        api->CmdBindPipeline(ctx->cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s.pipeline);
        api->CmdBindDescriptorSets(ctx->cmd, VK_PIPELINE_BIND_POINT_COMPUTE, s.layout, 0, 1, &set, 0, nullptr);
        api->CmdPushConstants(ctx->cmd, s.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), &params);
        api->CmdDispatch(ctx->cmd, gpu::Groups(ctx->extent.width, 8), gpu::Groups(ctx->extent.height, 8), 1);
        s.compositeFrame = s.maskLastUsed = ctx->serial;
    }

    bool CreatePipeline() {
        const auto* api = gpu::Api();
        const VkDevice device = gpu::Device();
        if (!api || !gpu::LinearSampler()) return false;
        const VkDescriptorType types[] = {
            VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
        };
        s.setLayout = gpu::ComputeSetLayout(types, 2);
        if (!s.setLayout) return false;
        s.layout = gpu::ComputeLayout(s.setLayout, sizeof(CompositeParams));
        if (!s.layout) return false;

        const VkDescriptorPoolSize sizes[] = {
            {types[0], pipelines::kFrameSlots}, {types[1], pipelines::kFrameSlots},
        };
        if (!gpu::AllocateSets(s.setLayout, sizes, 2, pipelines::kFrameSlots, s.pool, s.sets.data())) return false;

        VkShaderModuleCreateInfo shaderInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        shaderInfo.codeSize = sizeof(kUnitOutlineSpv);
        shaderInfo.pCode = kUnitOutlineSpv;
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

        // The stage is inert between devices and whenever this frame has no mask.
        const WXL_VkStageDesc desc{
            sizeof(WXL_VkStageDesc), nullptr, WXL_VK_POINT_AFTER_WORLD_UPSCALE, 0,
            WXL_VK_STAGE_WRITES_COLOR, Wanted, Composite,
        };
        static const void* registration = chain::Add(desc, "Centurion.Outline");
        return registration != nullptr;
    }

    bool EnsureMask(VkExtent2D extent) {
        if (!s.pipeline) {
            if (s.initFailed) return false;
            if (!CreatePipeline()) {
                ReleasePipeline();
                s.initFailed = true;
                wxl::ScriptMgr::Log(WXL_LOG_WARN, "Centurion outline: could not create the composite stage");
                return false;
            }
        }
        if (s.mask.handle && s.mask.extent.width == extent.width && s.mask.extent.height == extent.height) {
            return true;
        }
        ReleaseMask();
        return texture::CreateTarget(extent.width, extent.height, 1, false, VK_FORMAT_R8G8B8A8_UNORM, false, s.mask);
    }

    bool ClearMask() {
        present::PassClear clear{};
        clear.mask = 1;
        std::fill_n(clear.colour, 4, 1.0f);
        clear.place = [](const void*, const VkExtent2D& extent, VkRect2D& rect) {
            rect = {{0, 0}, extent};
            return true;
        };
        uint32_t folded = 0;
        const VkCommandBuffer cmd = present::PassClearing(clear, folded);
        if (!cmd || !present::HasDepth()) return false;
        if (!(folded & 1)) {
            VkClearAttachment attachment{};
            attachment.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            std::fill_n(attachment.clearValue.color.float32, 4, 1.0f);
            const VkClearRect rect{{{0, 0}, s.mask.extent}, 0, 1};
            gpu::Api()->CmdClearAttachments(cmd, 1, &attachment, 1, &rect);
        }
        return true;
    }
}

uint32_t g_maskChannel = 0;

void DrawMask(CM2Scene& scene, const CM2Model* target, int32_t targetReaction,
              const CM2Model* hover, int32_t hoverReaction) {
    if ((!target && !hover) || !(scene.m_passMask & (1u << M2PASS_0))
        || !present::FrameOpen() || !present::OnBackBuffer() || present::QueryActive()) return;

    const auto* targetRoot = Root(target);
    const auto* hoverRoot = Root(hover);
    std::array<std::vector<uint32_t>, 2> batches;
    const auto& opaque = scene.m_passElements[M2PASS_0];
    for (uint32_t i = 0; i < opaque.m_count; ++i) {
        const uint32_t index = opaque.m_data[i];
        const auto& element = scene.m_elements.m_data[index];
        if (element.m_type != 0 || (element.m_model->m_fFlags & 0x2000)) continue;
        const auto* root = Root(element.m_model);
        if (root == targetRoot) {
            batches[0].push_back(index);
        } else if (root == hoverRoot) {
            batches[1].push_back(index);
        }
    }

    // A faded unit (Shadowform, stealth, a ghost) has no opaque batch: a model alpha below one
    // moves every batch to the transparent passes. Those batches enter the mask as copies drawn
    // with the opaque pass's states, so a solid material still passes the mask's blend filter.
    // Left out: the depth-only twin of a depth-sorted batch (flag 1) and really blended materials.
    // Flag 2, the water line's clip that splits one batch over both transparent passes, is
    // dropped from the copy: the mask takes the whole batch once.
    std::array<std::vector<uint32_t>, 2> fadedIndices;
    for (const M2PASS pass : {M2PASS_1, M2PASS_2}) {
        if (!(scene.m_passMask & (1u << pass))) continue;
        const auto& list = scene.m_passElements[pass];
        for (uint32_t i = 0; i < list.m_count; ++i) {
            const uint32_t index = list.m_data[i];
            const auto& element = scene.m_elements.m_data[index];
            if (element.m_type != 0 || (element.m_flags & 1) || (element.m_model->m_fFlags & 0x2000)) continue;
            const auto* root = Root(element.m_model);
            if (root != targetRoot && root != hoverRoot) continue;
            const auto* data = element.m_model->m_shared->m_data;
            if (data->m_materials[element.m_batch->m_materialIndex].m_blendMode > 1) continue;
            auto& indices = fadedIndices[root == targetRoot ? 0 : 1];
            if (std::find(indices.begin(), indices.end(), index) == indices.end()) indices.push_back(index);
        }
    }
    std::array<std::vector<M2Element>, 2> faded;
    for (size_t i = 0; i < faded.size(); ++i) {
        faded[i].reserve(fadedIndices[i].size());
        for (uint32_t& index : fadedIndices[i]) {
            faded[i].push_back(scene.m_elements.m_data[index]);
            faded[i].back().m_flags &= ~2u;
            index = static_cast<uint32_t>(faded[i].size() - 1);
        }
    }
    if (batches[0].empty() && batches[1].empty() && faded[0].empty() && faded[1].empty()) return;

    VkFormat format = VK_FORMAT_UNDEFINED;
    VkExtent2D extent{};
    if (!present::BackBufferInfo(format, extent) || !EnsureMask(extent)) return;

    // Preserve the scene's depth binding, viewport and scissor. Switch just the
    // color attachment, so invisible parts of a unit cannot enter the mask.
    struct RestoreTarget {
        present::TargetDesc world = present::Target();
        ~RestoreTarget() {
            g_maskChannel = 0;
            present::SetTarget(world);
        }
    } restore;
    auto maskTarget = restore.world;
    maskTarget.colour = &s.mask;
    maskTarget.colourView = s.mask.view;
    maskTarget.colourStamp = &s.maskLastUsed;
    maskTarget.extent = extent;
    present::SetTarget(maskTarget);
    if (!ClearMask()) return;

    // GX's color write bits are R, B, G, A. Draw only the selected M2 geometry.
    const uint32_t channels[] = {1u, 4u};
    for (size_t i = 0; i < batches.size(); ++i) {
        if (batches[i].empty() && faded[i].empty()) continue;
        g_maskChannel = channels[i];
        if (!batches[i].empty()) {
            CM2SceneRender render(&scene);
            render.Draw(M2PASS_0, scene.m_elements.m_data, batches[i].data(), static_cast<uint32_t>(batches[i].size()));
        }
        if (!faded[i].empty()) {
            CM2SceneRender render(&scene);
            render.Draw(M2PASS_0, faded[i].data(), fadedIndices[i].data(), static_cast<uint32_t>(faded[i].size()));
        }
    }
    s.params.target = ReactionColor(targetReaction, 1.0f);
    s.params.hover = ReactionColor(hoverReaction, 0.75f);
    s.maskFrame = present::Serial();
}

void SetResolvedJitter(bool resolved) {
    s.resolvedJitter = resolved;
}

bool Shutdown() {
    if (s.compositeFrame > present::Completed()) {
        if (present::FrameOpen() && !present::FlushAndWait()) return false;
        if (!present::WaitSerial(s.compositeFrame)) return false;
    }
    ReleaseMask();
    ReleasePipeline();
    s = {};
    return true;
}
}
