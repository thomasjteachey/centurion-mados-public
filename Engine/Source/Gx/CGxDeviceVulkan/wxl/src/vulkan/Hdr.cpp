// The 16-bit float world's part of the SPIR-V modules (Hdr.hpp).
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

#include "vulkan/Hdr.hpp"

#include <cstring>

namespace
{
    // The opcodes and enumerants read or written here (SPIR-V 1.0 unified specification).
    constexpr uint32_t kMagic = 0x07230203u;
    enum : uint32_t
    {
        OpExtInstImport = 11, OpExtInst = 12, OpMemoryModel = 14, OpEntryPoint = 15, OpCapability = 17,
        OpTypeFloat = 22, OpTypeVector = 23, OpTypeImage = 25, OpTypePointer = 32, OpConstant = 43,
        OpConstantComposite = 44, OpFunction = 54, OpFunctionEnd = 56, OpVariable = 59, OpLoad = 61, OpStore = 62,
        OpDecorate = 71, OpReturn = 253
    };
    constexpr uint32_t kModelFragment = 4, kStorageOutput = 3, kDecorationLocation = 30, kDecorationIndex = 32,
                       kDecorationComponent = 31, kFormatUnknown = 0, kFormatRgba8 = 4, kNClamp = 81,
                       kReadWithoutFormat = 55, kWriteWithoutFormat = 56;

    bool g_any = false;
    PFN_vkCreateShaderModule g_create = nullptr;
    PFN_vkGetDeviceProcAddr  g_proc   = nullptr;

    /// Calls `f(op, words, count, offset)` for every instruction; false when the module is not well formed.
    template <class F> bool Each(const std::vector<uint32_t>& w, F f)
    {
        if (w.size() < 5 || w[0] != kMagic) return false;
        for (size_t i = 5; i < w.size();)
        {
            const uint32_t count = w[i] >> 16;
            if (!count || i + count > w.size()) return false;
            f(w[i] & 0xFFFFu, &w[i], count, i);
            i += count;
        }
        return true;
    }

    uint32_t Bits(float v)
    {
        uint32_t u;
        std::memcpy(&u, &v, sizeof u);
        return u;
    }

    VkResult VKAPI_CALL CreateShaderModule(VkDevice device, const VkShaderModuleCreateInfo* info,
                                           const VkAllocationCallbacks* alloc, VkShaderModule* out)
    {
        if (g_any && info && info->pCode && info->codeSize >= 20)
        {
            std::vector<uint32_t> words(info->pCode, info->pCode + info->codeSize / 4);
            if (wxlvk::vk::hdr::RelaxStorage(words))
            {
                VkShaderModuleCreateInfo relaxed = *info;
                relaxed.codeSize = words.size() * sizeof(uint32_t);
                relaxed.pCode    = words.data();
                return g_create(device, &relaxed, alloc, out);
            }
        }
        return g_create(device, info, alloc, out);
    }
}

namespace wxlvk::vk::hdr
{
    void SetAnyFormat(bool on) { g_any = on; }
    bool AnyFormat() { return g_any; }

    bool RelaxStorage(std::vector<uint32_t>& words)
    {
        bool   found = false, haveRead = false, haveWrite = false;
        size_t capabilities = 0;   // just after the last OpCapability
        const bool ok = Each(words, [&](uint32_t op, const uint32_t* in, uint32_t count, size_t at) {
            if (op == OpCapability && count == 2)
            {
                capabilities = at + count;
                haveRead     = haveRead || in[1] == kReadWithoutFormat;
                haveWrite    = haveWrite || in[1] == kWriteWithoutFormat;
            }
            // result, sampled type, dim, depth, arrayed, multisampled, sampled (2: a storage image), format
            if (op == OpTypeImage && count >= 9 && in[7] == 2 && in[8] == kFormatRgba8) found = true;
        });
        if (!ok || !found || !capabilities) return false;
        Each(words, [&](uint32_t op, const uint32_t* in, uint32_t count, size_t at) {
            if (op == OpTypeImage && count >= 9 && in[7] == 2 && in[8] == kFormatRgba8) words[at + 8] = kFormatUnknown;
        });
        std::vector<uint32_t> add;
        if (!haveRead) { add.push_back((2u << 16) | OpCapability); add.push_back(kReadWithoutFormat); }
        if (!haveWrite) { add.push_back((2u << 16) | OpCapability); add.push_back(kWriteWithoutFormat); }
        words.insert(words.begin() + capabilities, add.begin(), add.end());
        return true;
    }

    bool ClampColour(std::vector<uint32_t>& words, Cut cut)
    {
        if (cut == Cut::None) return false;
        uint32_t entry = 0, glsl = 0, colour = 0, pointer = 0, vec4 = 0, scalar = 0;
        size_t   memoryModel = 0, firstFunction = 0;
        bool     several = false;
        std::vector<uint32_t> atZero, second;
        bool ok = Each(words, [&](uint32_t op, const uint32_t* in, uint32_t count, size_t at) {
            switch (op)
            {
                case OpExtInstImport:
                    if (count >= 6 && std::strncmp(reinterpret_cast<const char*>(in + 2), "GLSL.std.450", (count - 2) * 4) == 0)
                        glsl = in[1];
                    break;
                case OpMemoryModel: memoryModel = at; break;
                case OpEntryPoint:
                    if (entry || in[1] != kModelFragment) several = true;
                    entry = in[2];
                    break;
                case OpDecorate:
                    if (count >= 4 && in[2] == kDecorationLocation && in[3] == 0) atZero.push_back(in[1]);
                    if (count >= 4 && (in[2] == kDecorationIndex || in[2] == kDecorationComponent) && in[3] != 0)
                        second.push_back(in[1]);
                    break;
                case OpVariable:
                    if (count >= 4 && in[3] == kStorageOutput)
                        for (uint32_t id : atZero)
                            if (id == in[2]) { if (colour) several = true; colour = in[2]; pointer = in[1]; }
                    break;
                case OpFunction: if (!firstFunction) firstFunction = at; break;
            }
        });
        if (!ok || several || !entry || !colour || !memoryModel || !firstFunction) return false;
        for (uint32_t id : second) if (id == colour) return false;
        // The output must be a vec4 of 32-bit floats.
        Each(words, [&](uint32_t op, const uint32_t* in, uint32_t count, size_t) {
            if (op == OpTypePointer && count == 4 && in[1] == pointer) vec4 = in[3];
        });
        Each(words, [&](uint32_t op, const uint32_t* in, uint32_t count, size_t) {
            if (op == OpTypeVector && count == 4 && in[1] == vec4 && in[3] == 4) scalar = in[2];
        });
        bool isFloat = false;
        Each(words, [&](uint32_t op, const uint32_t* in, uint32_t count, size_t) {
            if (op == OpTypeFloat && count >= 3 && in[1] == scalar && in[2] == 32) isFloat = true;
        });
        if (!scalar || !isFloat) return false;

        uint32_t   next = words[3];
        const bool import = glsl == 0;
        if (import) glsl = next++;
        const uint32_t zero = next++, one = next++, top = next++, low = next++, high = next++;
        const float    most = cut == Cut::World ? kMaxColour : 1.0f;
        const uint32_t constants[] = {
            (4u << 16) | OpConstant, scalar, zero, Bits(0.0f),
            (4u << 16) | OpConstant, scalar, one, Bits(1.0f),
            (4u << 16) | OpConstant, scalar, top, Bits(most),
            (7u << 16) | OpConstantComposite, vec4, low, zero, zero, zero, zero,
            (7u << 16) | OpConstantComposite, vec4, high, top, top, top, one,
        };

        std::vector<uint32_t> out(words.begin(), words.begin() + 5);
        out.reserve(words.size() + 96);
        bool inEntry = false, done = false;
        Each(words, [&](uint32_t op, const uint32_t* in, uint32_t count, size_t at) {
            if (import && at == memoryModel)
            {
                uint32_t name[4] = {};
                std::memcpy(name, "GLSL.std.450", 12);
                out.push_back((6u << 16) | OpExtInstImport);
                out.push_back(glsl);
                out.insert(out.end(), name, name + 4);
            }
            if (at == firstFunction) out.insert(out.end(), constants, constants + sizeof constants / sizeof constants[0]);
            if (op == OpFunction) inEntry = in[2] == entry;
            if (op == OpFunctionEnd) inEntry = false;
            if (op == OpReturn && inEntry)
            {
                const uint32_t loaded = next++, clamped = next++;
                const uint32_t code[] = {
                    (4u << 16) | OpLoad, vec4, loaded, colour,
                    (8u << 16) | OpExtInst, vec4, clamped, glsl, kNClamp, loaded, low, high,
                    (3u << 16) | OpStore, colour, clamped,
                };
                out.insert(out.end(), code, code + sizeof code / sizeof code[0]);
                done = true;
            }
            out.insert(out.end(), in, in + count);
        });
        if (!done) return false;
        out[3] = next;
        words.swap(out);
        return true;
    }

    Cut CutFor(VkFormat target, const VkPipelineColorBlendAttachmentState& blend)
    {
        if (target != kWorldFormat) return Cut::None;
        if (!blend.blendEnable) return Cut::World;
        const auto multiplies = [](VkBlendFactor f) {
            return f == VK_BLEND_FACTOR_DST_COLOR || f == VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR
                   || f == VK_BLEND_FACTOR_SRC_COLOR || f == VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
        };
        return multiplies(blend.srcColorBlendFactor) || multiplies(blend.dstColorBlendFactor) ? Cut::Unit : Cut::World;
    }

    void Install(loader::Device& table)
    {
        if (!table.CreateShaderModule || table.CreateShaderModule == &CreateShaderModule) return;
        g_create                 = table.CreateShaderModule;
        table.CreateShaderModule = &CreateShaderModule;
    }

    void SetDeviceProc(PFN_vkGetDeviceProcAddr real) { g_proc = real; }

    PFN_vkVoidFunction VKAPI_CALL DeviceProc(VkDevice device, const char* name)
    {
        if (!g_proc) return nullptr;
        if (g_create && name && std::strcmp(name, "vkCreateShaderModule") == 0)
            return reinterpret_cast<PFN_vkVoidFunction>(&CreateShaderModule);
        return g_proc(device, name);
    }
}
