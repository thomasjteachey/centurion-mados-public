// The 16-bit float world onto the screen: one compute pass (hd/shaders/hdr/HdTone.comp).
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

#ifdef WOWDECOMP_FSR
#include "native/present/Internal.hpp"

namespace wxlvk::native::present::detail
{
    namespace
    {
        /// Passes a frame can record: the upscaler's input, its output, and a stretch when the upscaler gives up.
        constexpr uint32_t kPasses = 4;

        struct Push
        {
            float    level[4];
            uint32_t flags[4];
        };

        struct Pass
        {
            VkDevice              device = nullptr;   ///< the device everything below was made on
            bool                  failed = false;
            VkSampler             sampler = VK_NULL_HANDLE;
            VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
            VkPipelineLayout      layout = VK_NULL_HANDLE;
            VkDescriptorPool      pool = VK_NULL_HANDLE;
            VkDescriptorSet       sets[kFramesInFlight * kPasses] = {};
            VkPipeline            pipe = VK_NULL_HANDLE;
            uint64_t              serial = 0;
            uint32_t              used = 0;
        };
        Pass t;

        bool Refuse(const char* what, VkResult r)
        {
            t.failed = true;
            wxl::ScriptMgr::Log(WXL_LOG_WARN, "native: tone mapping: %s failed (%s): the world stays 8-bit", what, ResultName(r));
            return false;
        }

        bool Supported()
        {
            const context::Handles* h = context::Get();
            if (!h || !h->iapi || !h->iapi->GetPhysicalDeviceFormatProperties || !wxlvk::vk::hdr::AnyFormat()) return false;
            VkFormatProperties fp = {};
            h->iapi->GetPhysicalDeviceFormatProperties(h->physical, wxlvk::vk::hdr::kWorldFormat, &fp);
            const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT
                                              | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT
                                              | VK_FORMAT_FEATURE_BLIT_DST_BIT;
            return (fp.optimalTilingFeatures & need) == need;
        }
    }

    bool ToneReady()
    {
        if (t.device != s.device) t = Pass();   // a new device: the old one took its objects with it
        if (t.pipe != VK_NULL_HANDLE) return true;
        if (t.failed || !s.device || !s.dapi) return false;
        const loader::Device& d = *s.dapi;
        t.device = s.device;
        if (!Supported())
        {
            t.failed = true;
            wxl::ScriptMgr::Log(WXL_LOG_INFO, "native: tone mapping: the device has no 16-bit float world to offer; 8-bit as before");
            return false;
        }

        VkSamplerCreateInfo si = {};
        si.sType        = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        si.magFilter    = si.minFilter = VK_FILTER_LINEAR;
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        VkResult r = d.CreateSampler(s.device, &si, nullptr, &t.sampler);
        if (r != VK_SUCCESS) return Refuse("vkCreateSampler", r);

        VkDescriptorSetLayoutBinding b[2] = {};
        for (uint32_t i = 0; i < 2; ++i)
        {
            b[i].binding         = i;
            b[i].descriptorType  = i ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            b[i].descriptorCount = 1;
            b[i].stageFlags      = VK_SHADER_STAGE_COMPUTE_BIT;
        }
        VkDescriptorSetLayoutCreateInfo li = {};
        li.sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        li.bindingCount = 2;
        li.pBindings    = b;
        r = d.CreateDescriptorSetLayout(s.device, &li, nullptr, &t.setLayout);
        if (r != VK_SUCCESS) return Refuse("vkCreateDescriptorSetLayout", r);

        const VkPushConstantRange push = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push) };
        VkPipelineLayoutCreateInfo pl = {};
        pl.sType                  = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        pl.setLayoutCount         = 1;
        pl.pSetLayouts            = &t.setLayout;
        pl.pushConstantRangeCount = 1;
        pl.pPushConstantRanges    = &push;
        r = d.CreatePipelineLayout(s.device, &pl, nullptr, &t.layout);
        if (r != VK_SUCCESS) return Refuse("vkCreatePipelineLayout", r);

        constexpr uint32_t kSets = kFramesInFlight * kPasses;
        const VkDescriptorPoolSize sizes[2] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kSets },
                                                { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kSets } };
        VkDescriptorPoolCreateInfo pi = {};
        pi.sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        pi.maxSets       = kSets;
        pi.poolSizeCount = 2;
        pi.pPoolSizes    = sizes;
        r = d.CreateDescriptorPool(s.device, &pi, nullptr, &t.pool);
        if (r != VK_SUCCESS) return Refuse("vkCreateDescriptorPool", r);
        VkDescriptorSetLayout layouts[kSets];
        for (VkDescriptorSetLayout& l : layouts) l = t.setLayout;
        VkDescriptorSetAllocateInfo ai = {};
        ai.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        ai.descriptorPool     = t.pool;
        ai.descriptorSetCount = kSets;
        ai.pSetLayouts        = layouts;
        r = d.AllocateDescriptorSets(s.device, &ai, t.sets);
        if (r != VK_SUCCESS) return Refuse("vkAllocateDescriptorSets", r);

        VkComputePipelineCreateInfo ci = {};
        ci.sType        = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        ci.stage.sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        ci.stage.stage  = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = wxlvk::vk::shaders::Get("hd_tone");
        ci.stage.pName  = "main";
        ci.layout       = t.layout;
        if (ci.stage.module == VK_NULL_HANDLE) return Refuse("the shader module", VK_ERROR_INITIALIZATION_FAILED);
        r = d.CreateComputePipelines(s.device, pipelines::PipelineCache(), 1, &ci, nullptr, &t.pipe);
        if (r != VK_SUCCESS)
        {
            t.pipe = VK_NULL_HANDLE;
            return Refuse("vkCreateComputePipelines", r);
        }
        wxl::ScriptMgr::Log(WXL_LOG_INFO, "native: tone mapping ready: the world is drawn in 16-bit float");
        return true;
    }

    bool RecordTone(VkCommandBuffer cmd, Tone what, VkImageView src, bool expand, const WorldImage& dst)
    {
        if (!cmd || t.pipe == VK_NULL_HANDLE || src == VK_NULL_HANDLE || dst.view == VK_NULL_HANDLE) return false;
        const loader::Device& d = *s.dapi;
        if (t.serial != s.serial)
        {
            t.serial = s.serial;
            t.used   = 0;
        }
        if (t.used == kPasses) return false;
        // This slot's last frame has completed (its fence was waited for at the frame's open): its sets are free.
        const VkDescriptorSet set = t.sets[s.fi * kPasses + t.used++];
        const VkDescriptorImageInfo images[2] = { { t.sampler, src, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
                                                  { VK_NULL_HANDLE, dst.view, VK_IMAGE_LAYOUT_GENERAL } };
        VkWriteDescriptorSet w[2] = {};
        for (uint32_t i = 0; i < 2; ++i)
        {
            w[i].sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w[i].dstSet          = set;
            w[i].dstBinding      = i;
            w[i].descriptorCount = 1;
            w[i].descriptorType  = i ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            w[i].pImageInfo      = &images[i];
        }
        d.UpdateDescriptorSets(s.device, 2, w, 0, nullptr);

        const bool          hdr    = context::HdrOutput();
        const GxHdr::Levels levels = GxHdr::CurrentLevels();
        Push push = {};
        push.level[0] = levels.worldNits / levels.interfaceNits;
        push.level[1] = levels.peakNits / levels.interfaceNits;
        push.level[2] = 1.0f / 255.0f;
        push.flags[0] = what == Tone::Compress ? 0u : hdr ? 2u : 1u;
        push.flags[1] = expand ? 1u : 0u;
        push.flags[2] = what == Tone::Show && GxHdr::ShowBright() ? 1u : 0u;
        d.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, t.pipe);
        d.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, t.layout, 0, 1, &set, 0, nullptr);
        d.CmdPushConstants(cmd, t.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push);
        d.CmdDispatch(cmd, (dst.extent.width + 7) / 8, (dst.extent.height + 7) / 8, 1);
        // Our own pipeline and set were bound: the draws' tracking starts over.
        pipelines::InvalidateBindings();
        return true;
    }
}
#endif // WOWDECOMP_FSR
