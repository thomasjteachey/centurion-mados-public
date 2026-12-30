// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include "wxl/VkRenderApi.h"
namespace HD::VulkanShadows {
struct Settings {
 bool enabled=false, contact=true; uint32_t quality=1, debug=0;
 float strength=1, sunAngle=.00465f, maxPenumbra=1.5f, normalBias=.015f;
 float contactLength=1.5f, contactThickness=.08f, contactStart=.035f, contactStrength=1.0f, tagTolerance=.03f, grassShade=1.0f;
 float extraJitterX=0,extraJitterY=0;
 float pixelScale=1; // HD (Claude) O1: render size / display size (FSR world target), 1 otherwise
 float farBias=.25f; // HD (Claude) O1: hdSunFarBias, receiver-plane bias in texels of slope (0 = none, .71 = full half diagonal)
 bool farFix=true; // HD (Claude) O1: hdSunFarFix (0 = shadows exactly as before O1, for A/B)
 float penumbraMin=.3f; // HD (Claude) SH3: hdSunPenumbraMin, narrowest penumbra radius in yards (soft start of a hill's shadow)
 bool unitContact=true; // Centurion: hdSunUnitContact, a unit's contact shadow ends where its soft map shadow takes over
 bool unitBands=false; // Centurion: the 40/160/640 yd bands hold the units too (the top shadow mode), not the near map alone
 uint32_t contactOpt=0;
 bool light=true; // Claude OMBRE1 hdOmbre1: the vertical blur inside the apply pass, the uniform blur windows left as they are, the finer tiles (same image); false = before
 uint32_t tiles=0; // Claude SOLMM1 hdSunTiles: 1 the PCSS skips its taps where the map region is all lit or all dark, 3 control
};
struct NativeMaps {
 VkImageView views[5]{};VkImageLayout layouts[5]{};
 const void* images[5]{}; // HD: wxlvk image, layout re-read at Record (a map can still be a render target at capture)
 uint32_t captured=0,late=0;
 float rows[15][4]{},meta[5][4]{},towardLight[4]{};
 uint64_t serial=0;
};
struct alignas(16) Constants {
 float screen[4],view[4],rect[4],projection[4],depth[4],sun[4],settings[4],contact[4],jitter[4];
 float rows[15][4],maps[5][4];
 float extra[4]; // HD (Claude) O1: x = pixelScale (screen-space blur kept the same width on the display), y = farFix; SH3: w = penumbraMin
};
static_assert(sizeof(Constants)==480,"GLSL UBO; no x86 offsets");
inline float Penumbra(float receiver,float blocker,float angularTan,float radius) {
 return std::max(0.0f,receiver-blocker)*angularTan/std::max(2*radius,.001f);
}
inline float DepthTag(float z) {return .505f+.49f*std::clamp((std::log2(std::max(z,.0625f))+4)/16,0.0f,1.0f);}
bool BuildConstants(const WXL_VkStageContext&,const Settings&,const NativeMaps&,Constants&);
class Effect {
public:
 bool Init(const WXL_VkRenderApi*);
 bool Resize(uint32_t,uint32_t);
 bool Record(const WXL_VkStageContext&,const Settings&,const NativeMaps&,const WXL_VkGBuffer&);
 bool Shutdown(uint64_t completedSerial);
 uint64_t LastUsed()const;uint64_t ImageAllocations()const;const char*Error()const;
 Effect()=default;Effect(const Effect&)=delete;Effect&operator=(const Effect&)=delete;
private:struct Impl;Impl*state_=nullptr;
};
bool Init();void Resize();void Record(const WXL_VkStageContext&);bool Shutdown();
void SetSubpixelOffset(float,float);
bool FullCasters();void CaptureNativeMaps();
bool TakePcfReload(); // HD: true once after Mode() flipped s_usePcfFiltering: caller reloads the terrain PCF shaders
}
