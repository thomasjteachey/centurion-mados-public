// The 16-bit float world's part of the SPIR-V modules: storage images of any format, colours kept in range.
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

#include "vulkan/Loader.hpp"
#include "vulkan/Vk.hpp"

#include <cstdint>
#include <vector>

// Centurion: every shader of the client was written for an 8-bit frame. Two things stand between them and a 16-bit
// float one, and both are settled here, when a module is made, so that no shader needs a second copy:
//   - the compute effects name their frame `rgba8`; on a device that can, the name is taken out (RelaxStorage) and the
//     module works on whatever image it is given;
//   - an 8-bit target cuts a pixel shader's colour to 0..1 BEFORE it is blended, and a float one does not: alpha past 1,
//     negative colours and NaNs would go into the frame and stay there. ClampColour puts that cut into the shader, with
//     room above white for the colour and none for alpha.
namespace wxlvk::vk::hdr
{
    /// The 16-bit float format of the world and, with an HDR picture, of the back buffer.
    constexpr VkFormat kWorldFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

    /// The most a single draw may put into the frame, in the engine's own (gamma) scale: white is 1.
    constexpr float kMaxColour = 8.0f;

    /// How a pixel shader's colour is cut.
    enum class Cut : uint32_t
    {
        None,    ///< an 8-bit target: the hardware cuts to 0..1
        World,   ///< a float target: 0..kMaxColour, alpha 0..1
        Unit     ///< a float target and a blend that multiplies the frame by the colour: 0..1, as on 8 bits
    };

    /// Logical.cpp: the device was made with storage images readable and writable without a format.
    void SetAnyFormat(bool on);
    bool AnyFormat();

    /// `words` with every rgba8 storage image without a format. False: nothing to change (or no SPIR-V).
    bool RelaxStorage(std::vector<uint32_t>& words);

    /// `words`, a fragment module, with its colour output cut. False: not done, `words` unchanged.
    bool ClampColour(std::vector<uint32_t>& words, Cut cut);

    /// The cut a pipeline of this target and colour blend needs.
    Cut CutFor(VkFormat target, const VkPipelineColorBlendAttachmentState& blend);

    /// vkCreateShaderModule with RelaxStorage in front of it, in the device table and for the modules' own lookups.
    void Install(loader::Device& table);
    PFN_vkVoidFunction VKAPI_CALL DeviceProc(VkDevice device, const char* name);
    void SetDeviceProc(PFN_vkGetDeviceProcAddr real);
}
