#ifdef WOWDECOMP_FSR
#include "Engine/Source/Gx/CGxDeviceVulkan/hd/fsr/HdFsrRigid.h"
#endif
#include "Engine/Source/Gx/CGxDeviceVulkan/hd/lamp/HdLampHooks.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map> // Claude PERF2
#include "Engine/Source/Model2/CM2SceneRender.h"
#include "Engine/Source/Gx/CGxBuf.h"
#include "Engine/Source/Gx/CGxDevice/CGxDevice.h"
#include "Engine/Source/Gx/Gx.h"
#include "Engine/Source/Gx/GxSeam.h"
#include "Engine/Source/Model2/M2Cache.h"
#include "Engine/Source/Model2/M2Light.h"
#include "Engine/Source/Model2/M2Model.h"
#include "Engine/Source/Model2/M2Scene.h"
#include "Engine/Source/Model2/M2Shared.h"
#include "Engine/Source/Model2/HdM2Count.h"
#include "Engine/Source/Model2/HdGpuSceneHooks.h" // Claude B2
#include "Engine/Source/Services/HdParticles.h" // Claude PARTICLES
#include "Engine/Source/Services/ParticleSystem2.h"
#include "Engine/Source/Services/RibbonEmitter.h"
#include "Engine/Source/Services/Texture.h"
#include "Engine/Source/ShaderEffect/ShaderEffect.h"
#include "Engine/Source/ShaderEffect/ShaderEffectManager.h"
#include "Engine/Source/ShaderEffect/ShadowCache.h"
#include "Engine/Source/Storm/H/storm.h"
#include "Engine/Source/Tempest/C4Vector.h"
#include "Engine/Source/Tempest/CMath.h"
#include "Engine/Source/Tempest/CImVector.h"

// STATIC: 0x00A45390
const uint32_t s_fogModes[7] = { 1, 1, 1, 2, 2, 3, 4 };

// STATIC: 0x00AF58A8
static C44Matrix s_identity;

// VERIFY: 6a3520ef manual
// OFFSET: 0x0081F330
CM2SceneRender::CM2SceneRender(CM2Scene* scene) {
    this->m_scene = scene;
    this->m_cache = scene->m_cache;
    this->m_prevElement = nullptr;
    this->m_curElement = nullptr;
    this->m_prevType = -1;
    this->m_curType = -1;
    this->m_prevModel = nullptr;
    this->m_curModel = nullptr;
    this->m_prevShared = nullptr;
    this->m_curShared = nullptr;
    this->m_data = nullptr;
    this->m_prevLighting = nullptr;
    this->m_curLighting = nullptr;
    this->m_prevLocalLighting = 0;
    this->m_curLocalLighting = 0;
    this->m_prevFogMode = 0xFFFFFFFF;
    this->m_curFogMode = 0xFFFFFFFF;
    this->m_prevBatch = nullptr;
    this->m_curBatch = nullptr;
    this->m_prevSkinSection = nullptr;
    this->m_curSkinSection = nullptr;
    this->m_prevMaterial = nullptr;
    this->m_curMaterial = nullptr;
    this->m_defaultMaterial.m_flags = 0;
    this->m_defaultMaterial.m_blendMode = 0;
    this->m_particleEffect = CShaderEffectManager::GetEffect("Particle");
    this->m_particleUnlitEffect = CShaderEffectManager::GetEffect("Particle_Unlit");
    this->m_projectedModModEffect = CShaderEffectManager::GetEffect("Projected_ModMod");
    this->m_projectedModModUnlitEffect = CShaderEffectManager::GetEffect("Projected_ModMod_Unlit");
    this->m_projectedModAddEffect = CShaderEffectManager::GetEffect("Projected_ModAdd");
    this->m_projectedModAddUnlitEffect = CShaderEffectManager::GetEffect("Projected_ModAdd_Unlit");
}

// VERIFY: 43a75437 manual
// OFFSET: 0x0081F450
void CM2SceneRender::SetupTextures() {
    if (this->m_curType > 2) {
        for (uint32_t i = 0; i < 2; i++) {
            g_theGxDevicePtr->RsSet(static_cast<EGxRenderState>(GxRs_Texture0 + i), nullptr);
            CShaderEffect::SetTexMtx_Identity(i);
        }

        return;
    }

    M2Batch* batch = this->m_curBatch;
    uint32_t count = batch->m_textureCount;
    int32_t envSecond;

    if (!CShaderEffect::s_enableShaders) {
        if (batch->m_shader & 0x8000) {
            count = 1;
        }

        envSecond = 0;
    } else {
        envSecond = (batch->m_shader & 0x4000) && count == 1;
    }

    uint32_t i = 0;

    if (count) {
        uint32_t shift = 4;

        do {
            uint32_t combo = this->m_data->m_textureCombos[i + this->m_curBatch->m_textureComboIndex];
            CGxTex* gxTex = nullptr;
            CTexture* texture;

            if (combo < this->m_data->m_textures.m_count && (texture = this->m_curModel->m_textures[combo]) != nullptr) {
                gxTex = TextureGetGxTex(texture, 1, nullptr);

                if (gxTex) {
                    uint32_t flags = this->m_data->m_textures[combo].m_flags;
                    GxTexSetWrap(gxTex, static_cast<EGxTexWrapMode>(flags & 1), static_cast<EGxTexWrapMode>((flags >> 1) & 1));
                }
            }

            g_theGxDevicePtr->RsSet(static_cast<EGxRenderState>(GxRs_Texture0 + i), gxTex);

            uint32_t transform = this->m_data->m_textureTransformCombos[i + this->m_curBatch->m_textureTransformComboIndex];
            uint32_t stage = envSecond ? 1 : i;
            uint16_t shader = this->m_curBatch->m_shader;

            if ((shader & 0x8000) || !((shader >> shift) & 8)) {
                if (transform >= this->m_data->m_textureTransforms.m_count) {
                    CShaderEffect::SetTexMtx_Identity(stage);
                } else {
                    CShaderEffect::SetTexMtx(this->m_curModel->m_textureMatrices[transform], stage);
                }
            } else {
                CShaderEffect::SetTexMtx_SphereMap(stage);
            }

            shift -= 4;
            i++;
        } while (i < count);

        if (i >= 2) {
            return;
        }
    }

    do {
        g_theGxDevicePtr->RsSet(static_cast<EGxRenderState>(GxRs_Texture0 + i), nullptr);
        i++;
    } while (i < 2);
}

// VERIFY: 64c8b0c5 manual
// OFFSET: 0x0081F620
void CM2SceneRender::SetupBillboardView(const C3Vector& position) {
    C44Matrix view = this->m_scene->m_view;
    view.Translate(position);
    g_theGxDevicePtr->XformSetView(view);

    CGxMatrixStack& world = g_theGxDevicePtr->m_xforms[GxXform_World];
    world.m_dirty = 1;
    world.m_flags[world.m_level] &= ~CGxMatrixStack::F_Identity;
    world.m_mtx[world.m_level] = s_identity;
}

// VERIFY: 83b1c9c6 manual
// OFFSET: 0x0081F6A0
void CM2SceneRender::EndFixed() {
    g_theGxDevicePtr->RsPop();
    g_theGxDevicePtr->XformSetView(s_identity);

    CGxMatrixStack& world = g_theGxDevicePtr->m_xforms[GxXform_World];
    world.m_dirty = 1;
    world.m_flags[world.m_level] &= ~CGxMatrixStack::F_Identity;
    world.m_mtx[world.m_level] = s_identity;
}

// VERIFY: fc4925ef auto
// OFFSET: 0x0081F700
void CM2SceneRender::SetBatchVertices(int32_t sharedVertices) {
    if (CShaderEffect::s_enableShaders) {
        if (this->m_curType != this->m_prevType || this->m_curShared != this->m_prevShared) {
            this->m_curShared->SetVertices(0);
        }

        return;
    }

    uint32_t env = this->m_curBatch->m_shader & 0x4000;
    int32_t sameEnv = this->m_prevBatch && env == (this->m_prevBatch->m_shader & 0x4000u);

    if (sharedVertices) {
        if (this->m_curType != this->m_prevType || this->m_curShared != this->m_prevShared || !sameEnv) {
            this->m_curShared->SetVertices(env != 0);
        }
    } else if (this->m_curType != this->m_prevType || this->m_curModel != this->m_prevModel || this->m_curSkinSection != this->m_prevSkinSection || !sameEnv) {
        if (this->m_curBatch->m_flags & 0x40) {
            this->m_curModel->SetVerticesMultiSample(this->m_curElement->m_flags & 4, this->m_curSkinSection);
        } else {
            this->m_curModel->SetVertices(this->m_curElement->m_flags & 4, this->m_curSkinSection, env != 0);
        }
    }
}

// VERIFY: 8bd7c1b0 auto
// OFFSET: 0x0081F800
int32_t CM2SceneRender::LightingColorsMatch(const CM2Lighting* a, const CM2Lighting* b) {
    return fabsf(a->m_sunAmbient.x - b->m_sunAmbient.x) < 0.0039215689f && fabsf(a->m_sunAmbient.y - b->m_sunAmbient.y) < 0.0039215689f && fabsf(a->m_sunAmbient.z - b->m_sunAmbient.z) < 0.0039215689f && fabsf(a->m_sunDiffuse.x - b->m_sunDiffuse.x) < 0.0039215689f && fequalz(a->m_sunDiffuse.y, b->m_sunDiffuse.y, 0.0039215689f) && fequalz(a->m_sunDiffuse.z, b->m_sunDiffuse.z, 0.0039215689f);
}

// VERIFY: 702a8f8e manual
// OFFSET: 0x0081FB10
void CM2SceneRender::SetupLighting() {
    M2Material* material = this->m_curMaterial;
    int32_t localLighting = !(material->m_flags & 1) && s_localLighting[material->m_blendMode];
    uint32_t shadow = this->m_curElement->m_shadowValue;

    this->m_curLocalLighting = localLighting;
    CShaderEffect::SetLocalLighting(this->m_curLighting, localLighting, nullptr);
#ifdef WOWDECOMP_VULKAN
    HD::Lamp::Native::ModelOwner(reinterpret_cast<uintptr_t>(this->m_curModel));
#endif
    CShaderEffect::s_shadowValue = shadow;

    uint32_t fogMode;

    if ((this->m_curMaterial->m_flags & 2) || this->m_curLighting->m_fogScale <= 0.0f) {
        fogMode = 0;
    } else {
        fogMode = s_fogModes[this->m_curMaterial->m_blendMode];
    }

    this->m_curFogMode = fogMode;

    if (fogMode) {
        uint32_t color = 0;

        switch (fogMode) {
            case 1: {
                const C3Vector& fogColor = this->m_curLighting->m_fogColor;
                uint8_t b = fogColor.z > 0.0f ? static_cast<uint8_t>(fogColor.z < 1.0f ? fogColor.z * 255.0f + 0.5f : 255.0f) : 0;
                uint8_t g = fogColor.y > 0.0f ? static_cast<uint8_t>(1.0f > fogColor.y ? fogColor.y * 255.0f + 0.5f : 255.0f) : 0;
                uint8_t r = 0.0f < fogColor.x ? static_cast<uint8_t>(1.0f > fogColor.x ? 255.0f * fogColor.x + 0.5f : 255.0f) : 0;
                color = 0xFF000000 | (r << 16) | (g << 8) | b;
                break;
            }
            case 2:
                color = 0;
                break;
            case 3:
                color = 0xFFFFFF;
                break;
            case 4:
                color = 0x808080;
                break;
            default:
                break;
        }

        CShaderEffect::SetFogParams(this->m_curLighting->m_fogStart, this->m_curLighting->m_fogEnd, this->m_curLighting->m_fogDensity, *reinterpret_cast<CImVector*>(&color));
        CShaderEffect::SetFogEnabled(1);
    } else {
        CShaderEffect::SetFogEnabled(0);
    }

    if (this->m_curType == this->m_prevType && this->m_curModel == this->m_prevModel && this->m_curLighting == this->m_prevLighting && !((this->m_curElement->m_flags ^ this->m_prevElement->m_flags) & 2)) {
        return;
    }

    if (this->m_curElement->m_flags & 2) {
        C4Vector plane;
        plane.x = this->m_curLighting->m_liquidPlane.n.x;
        plane.y = this->m_curLighting->m_liquidPlane.n.y;
        plane.z = this->m_curLighting->m_liquidPlane.n.z;
        plane.w = this->m_curLighting->m_liquidPlane.d;

        if (g_theGxDevicePtr->DeviceApi() && CShaderEffect::s_enableShaders) {
            plane = plane * this->m_matrix;
        }

        if (this->m_pass == M2PASS_2) {
            plane.x = -plane.x;
            plane.y = -plane.y;
            plane.z = -plane.z;
            plane.w = -plane.w;
        }

        g_theGxDevicePtr->ClipPlaneSet(0, *reinterpret_cast<C4Plane*>(&plane));
        GxRsSet(GxRs_ClipPlaneMask, 1);
    } else {
        GxRsSet(GxRs_ClipPlaneMask, 0);
    }
}

// VERIFY: 767b92a0 manual
// OFFSET: 0x0081FE90
void CM2SceneRender::SetupMaterial() {
    if (this->m_curType != this->m_prevType || this->m_curMaterial != this->m_prevMaterial || ((this->m_prevElement->m_flags ^ this->m_curElement->m_flags) & 1) || this->m_prevElement->m_alpha != this->m_curElement->m_alpha) {
        int32_t blend;

        if (this->m_curElement->m_flags & 1) {
            blend = this->m_curMaterial->m_blendMode == 1;
        } else {
            blend = s_blendModes[this->m_pass][this->m_curMaterial->m_blendMode];
        }

        GxRsSet(GxRs_ColorWrite, (this->m_curElement->m_flags & 1) ? 0 : 15);
        GxRsSet(GxRs_BlendingMode, blend);

        float alphaRef;

        if (!this->m_curMaterial->m_blendMode) {
            alphaRef = 0.0f;
        } else if (this->m_curMaterial->m_blendMode == 1) {
            alphaRef = this->m_curElement->m_alpha * 0.87843138f;
        } else {
            alphaRef = 0.0039215689f;
        }

        CShaderEffect::SetAlphaRef(alphaRef);
    }

    if (this->m_curType != this->m_prevType || this->m_curMaterial != this->m_prevMaterial) {
        GxRsSet(GxRs_Culling, !(this->m_curMaterial->m_flags & 4));
        GxRsSet(GxRs_DepthTest, !(this->m_curMaterial->m_flags & 8));
        GxRsSet(GxRs_DepthWrite, !(this->m_curMaterial->m_flags & 0x10));
    }

    float scale = 1.0f;

    if (!CShaderEffect::s_enableShaders && this->m_curType != 2) {
        int32_t normalize;

        if (this->m_curType > 2) {
            const C44Matrix& matrix = this->m_curModel->m_matrixF4;
            normalize = fabsf(matrix.a2 * matrix.a2 + matrix.a1 * matrix.a1 + matrix.a0 * matrix.a0 - 1.0f) > 0.001f;
            GxRsSet(GxRs_NormalizeNormals, normalize);
        } else if (this->m_curSkinSection->m_boneCount != 1) {
            GxRsSet(GxRs_NormalizeNormals, 1);
        } else {
            const C44Matrix& bone = this->m_curModel->m_boneMatrices[this->m_data->m_boneCombos[this->m_curSkinSection->m_boneComboIndex]];
            normalize = fabsf(bone.a2 * bone.a2 + bone.a1 * bone.a1 + bone.a0 * bone.a0 - 1.0f) > 0.001f;
            GxRsSet(GxRs_NormalizeNormals, normalize);
        }

        scale = 1.0f;
    }

    M2Element* element = this->m_curElement;

    if (element->m_type > 2) {
        if (this->m_curType != this->m_prevType || this->m_prevElement->m_alpha != element->m_alpha) {
            C4Vector diffuse;
            diffuse.x = scale;
            diffuse.y = scale;
            diffuse.z = scale;
            diffuse.w = element->m_alpha;
            CShaderEffect::SetDiffuse(diffuse);

            C4Vector emissive;
            emissive.x = 0.0f;
            emissive.y = 0.0f;
            emissive.z = 0.0f;
            emissive.w = 0.0f;
            CShaderEffect::SetEmissive(emissive);
        }

        return;
    }

    if (this->m_curType == this->m_prevType && this->m_curShared == this->m_prevShared && this->m_curLocalLighting == this->m_prevLocalLighting && this->m_curMaterial->m_blendMode == this->m_prevMaterial->m_blendMode && this->m_prevBatch && this->m_curBatch->m_colorIndex == this->m_prevBatch->m_colorIndex && this->m_prevElement->m_alpha == element->m_alpha) {
        if (!(this->m_curModel->m_diffuseColor != this->m_prevModel->m_diffuseColor) && !(this->m_curModel->m_emissiveColor != this->m_prevModel->m_emissiveColor)) {
            return;
        }

        scale = 1.0f;
        element = this->m_curElement;
    }

    C3Vector diffuse = this->m_curModel->m_diffuseColor;
    C3Vector emissive = this->m_curModel->m_emissiveColor;
    uint16_t blend = this->m_curMaterial->m_blendMode;

    if (blend == 5 || blend == 6) {
        if (blend == 6) {
            scale = 0.5f;
        }

        diffuse.x = 0.0f;
        diffuse.y = 0.0f;
        diffuse.z = 0.0f;
        emissive.x = scale;
        emissive.y = scale;
        emissive.z = scale;
    } else {
        uint32_t colorIndex = this->m_curBatch->m_colorIndex;

        if (colorIndex < this->m_data->m_colors.m_count) {
            const C3Vector& color = this->m_curModel->m_colors[colorIndex].m_colorTrack.m_currentValue;
            diffuse.x = color.x * diffuse.x;
            diffuse.y = color.y * diffuse.y;
            diffuse.z = color.z * diffuse.z;
        }

        if (!this->m_curLocalLighting) {
            emissive.x = emissive.x + diffuse.x;
            emissive.y = emissive.y + diffuse.y;
            emissive.z = emissive.z + diffuse.z;
            diffuse.x = 0.0f;
            diffuse.y = 0.0f;
            diffuse.z = 0.0f;
        }
    }

    C4Vector color;
    color.x = diffuse.x;
    color.y = diffuse.y;
    color.z = diffuse.z;
    color.w = element->m_alpha;
    CShaderEffect::SetDiffuse(color);

    color.x = emissive.x;
    color.y = emissive.y;
    color.z = emissive.z;
    color.w = 0.0f;
    CShaderEffect::SetEmissive(color);
}

// VERIFY: aeedaf63 manual
// OFFSET: 0x008203B0
// Claude PERF2: the model's own extent for the Vulkan device's shadow culling (wxl draw/Reader.cpp reads it into the
// draw's Cmd, vulkan/pipelines/Record.cpp ModelBound turns it into the draw's exact bounding sphere). -1 / 0: unknown.
thread_local float g_hdM2DrawReach = -1.0f;
thread_local uint32_t g_hdM2DrawBones = 0;
extern thread_local const float* g_hdM2Wear; // Claude WEAR: M2BattleWear.h
bool g_hdM2ExactBounds = true;   // hdShadowExactBounds (hd/lumen/LvClient.cpp)
namespace {
// The farthest of a skin section's vertices from the model's origin, bind pose: |v| over
// data->m_vertices[skin->m_vertices[j]], j in the section's range (what M2Shared::SetVertices uploads). Cached by
// section, checked against the model data, the range and the first vertex (a freed section's address reused by
// another model is measured again). -1 when the range does not fit the arrays.
float HdSectionReach(M2Data* data, M2SkinProfile* skin, const M2SkinSection* sec) {
    struct Entry { const void* data; uint32_t start, count, first; float x, y, z, reach; };
    thread_local std::unordered_map<const void*, Entry> cache;
    if (!data || !skin || !sec) return -1.0f;
    const uint32_t start = sec->m_vertexStart, count = sec->m_vertexCount;
    if (!count || start + count > skin->m_vertices.m_count) return -1.0f;
    const uint32_t first = skin->m_vertices[start];
    if (first >= data->m_vertices.m_count) return -1.0f;
    const C3Vector& p0 = data->m_vertices[first].m_position;
    auto it = cache.find(sec);
    if (it != cache.end()) {
        const Entry& e = it->second;
        if (e.data == data && e.start == start && e.count == count && e.first == first && e.x == p0.x && e.y == p0.y && e.z == p0.z) return e.reach;
    }
    float r2 = 0.0f;
    bool ok = true;
    for (uint32_t j = start; j < start + count && ok; ++j) {
        const uint32_t v = skin->m_vertices[j];
        if (v >= data->m_vertices.m_count) { ok = false; break; }
        const C3Vector& p = data->m_vertices[v].m_position;
        const float d = p.x * p.x + p.y * p.y + p.z * p.z;
        if (!std::isfinite(d)) { ok = false; break; }
        r2 = d > r2 ? d : r2;
    }
    if (cache.size() > 200000) cache.clear();
    const float reach = ok ? std::sqrt(r2) : -1.0f;
    cache[sec] = Entry{ data, start, count, first, p0.x, p0.y, p0.z, reach };
    return reach;
}
}

void CM2SceneRender::DrawBatch() {
#ifdef WOWDECOMP_FSR
    // Only one affine palette matrix for the WHOLE mesh; multi-bone skinning and wind wait for M3/M4.
    const auto* fsrSkin=this->m_curElement->m_skinSection;
    const bool fsrPalette=CShaderEffect::s_enableShaders&&fsrSkin&&fsrSkin->m_boneCount>0&&fsrSkin->m_boneCount<=75
        &&fsrSkin->m_boneComboIndex<=this->m_data->m_boneCombos.m_count
        &&fsrSkin->m_boneCount<=this->m_data->m_boneCombos.m_count-fsrSkin->m_boneComboIndex;
    HD::Fsr::Rigid::Scope fsrRigid(this->m_curModel,fsrSkin,
        CShaderEffect::s_enableShaders&&this->m_data->m_bones.m_count==1&&fsrSkin&&fsrSkin->m_boneCount==1&&fsrSkin->m_boneInfluences<=1,
        false,fsrPalette?uint32_t(fsrSkin->m_boneCount)*3u:0u,
        fsrPalette?&this->m_data->m_boneCombos[fsrSkin->m_boneComboIndex]:nullptr);
    HD::Fsr::Rigid::DiagModel fsrDiagModel(this->m_curModel->m_shared->m_fileNameWithoutPath,fsrSkin?uint32_t(fsrSkin->m_boneCount):0u,uint32_t(this->m_data->m_bones.m_count)); // DIAG M3 (Claude 2026-10-31)
#endif
    DebugLog("Batch: model=%s index=%d", this->m_curModel->m_shared->m_fileNameWithoutPath, this->m_curElement->m_index);

    M2Element* element = this->m_curElement;
    this->m_curBatch = element->m_batch;
    this->m_curSkinSection = element->m_skinSection;
    this->m_curMaterial = &this->m_data->m_materials[this->m_curBatch->m_materialIndex];
    element->m_effect->SetCurrent();

    this->SetupLighting();
    this->SetupMaterial();
    this->SetupTextures();

    if (CShaderEffect::s_enableShaders && (this->m_curType != this->m_prevType || this->m_curModel != this->m_prevModel || this->m_curSkinSection->m_boneComboIndex != this->m_prevSkinSection->m_boneComboIndex)) {
        float* constants = g_theGxDevicePtr->ShaderConstantsLock(GxSh_Vertex) + 31 * 4;

        for (uint32_t i = 0; i < this->m_curSkinSection->m_boneCount; i++) {
            const C44Matrix& bone = this->m_curModel->m_boneMatrices[this->m_data->m_boneCombos[i + this->m_curSkinSection->m_boneComboIndex]];
            constants[0] = bone.a0;
            constants[1] = bone.b0;
            constants[2] = bone.c0;
            constants[3] = bone.d0;
            constants[4] = bone.a1;
            constants[5] = bone.b1;
            constants[6] = bone.c1;
            constants[7] = bone.d1;
            constants[8] = bone.a2;
            constants[9] = bone.b2;
            constants[10] = bone.c2;
            constants[11] = bone.d2;
            constants += 12;
        }

        g_theGxDevicePtr->ShaderConstantsUnlock(GxSh_Vertex, 31, 3 * this->m_curSkinSection->m_boneCount);
    }

    if (this->m_curElement->m_flags & 4) {
        if (this->m_curType != this->m_prevType || this->m_curModel != this->m_prevModel) {
            this->m_curModel->SetIndices();
        }
    } else if (this->m_curType != this->m_prevType || this->m_curShared != this->m_prevShared || (this->m_prevElement->m_flags & 4)) {
        this->m_curShared->SetIndices();
    }

    int32_t sharedVertices = this->m_curModel->m_shared->m_data->m_bones.m_count == 1 && (this->m_cache->m_flags & 0x40);
    this->SetBatchVertices(sharedVertices);
    CShaderEffect::SetShaders(this->m_curElement->m_vertexPermute, this->m_curElement->m_pixelPermute);

    CGxBatch batch;
    batch.m_primType = GxPrim_Triangles;
    batch.m_start = this->m_curSkinSection->IndexStart();
    batch.m_count = this->m_curSkinSection->m_indexCount;

    if (CShaderEffect::s_enableShaders) {
        batch.m_minIndex = this->m_curSkinSection->m_vertexStart;
        batch.m_maxIndex = this->m_curSkinSection->m_vertexCount + this->m_curSkinSection->m_vertexStart - 1;
        // Claude PERF2: the section's own extent and bone count, for the shadow replay's culling (exact bound)
        g_hdM2DrawReach = !g_hdM2ExactBounds ? -1.0f : HdSectionReach(this->m_curShared ? this->m_curShared->m_data : nullptr, this->m_curShared ? this->m_curShared->m_skinData : nullptr, this->m_curSkinSection);
        g_hdM2DrawBones = g_hdM2DrawReach >= 0.0f ? this->m_curSkinSection->m_boneCount : 0u;
        g_hdM2Wear = M2BattleWear::Row(this->m_curModel, element->m_alpha, *this->m_curMaterial); // Claude WEAR
        g_theGxDevicePtr->Draw(&batch, 1);
        g_hdM2Wear = nullptr;
        g_hdM2DrawReach = -1.0f;
        g_hdM2DrawBones = 0;
    } else if (sharedVertices) {
        CGxMatrixStack& world = g_theGxDevicePtr->m_xforms[GxXform_World];
        world.m_dirty = 1;
        world.m_flags[world.m_level] &= ~CGxMatrixStack::F_Identity;
        world.m_mtx[world.m_level] = this->m_curModel->m_boneMatrices[0];

        batch.m_minIndex = this->m_curSkinSection->m_vertexStart;
        batch.m_maxIndex = this->m_curSkinSection->m_vertexCount + this->m_curSkinSection->m_vertexStart - 1;
        g_theGxDevicePtr->Draw(&batch, 1);

        CGxMatrixStack& restore = g_theGxDevicePtr->m_xforms[GxXform_World];
        restore.m_dirty = 1;
        restore.m_flags[restore.m_level] &= ~CGxMatrixStack::F_Identity;
        restore.m_mtx[restore.m_level] = s_identity;
    } else {
        batch.m_minIndex = 0;
        batch.m_maxIndex = this->m_curSkinSection->m_vertexCount - 1;
        g_theGxDevicePtr->Draw(&batch, 1);
    }
}

// Claude B2: a group of fixed doodads, DrawBatchDoodad's state for its representative, then one GPU-driven draw (the
// shared store's buffers and the copies' rows take the place of the representative's: draw/Reader.cpp).
void CM2SceneRender::HdDrawGpuScene() {
    M2Element* element = this->m_curElement;
    this->m_curBatch = element->m_batch;
    this->m_curSkinSection = element->m_skinSection;
    this->m_curMaterial = &this->m_data->m_materials[this->m_curBatch->m_materialIndex];
    element->m_effect->SetCurrent();

    this->SetupLighting();
    this->SetupMaterial();
    this->SetupTextures();

    if (!this->m_curShared->SetIndices() || !this->m_curShared->SetVertices(0)) {
        return;
    }

    CShaderEffect::SetShaders(element->m_vertexPermute, element->m_pixelPermute);

    CGxBatch batch;
    batch.m_primType = GxPrim_Triangles;
    batch.m_start = 0;
    batch.m_count = 3;
    batch.m_minIndex = 0;
    batch.m_maxIndex = 2;

    if (HD::GpuScene::Arm(element)) {
        g_theGxDevicePtr->Draw(&batch, 1);
        HD::GpuScene::Disarm();
    }
}

// VERIFY: eebe62d2 manual
// OFFSET: 0x00820720
void CM2SceneRender::DrawBatchProj() {
    DebugLog("BatchProj: model=%s index=%d", this->m_curModel->m_shared->m_fileNameWithoutPath, this->m_curElement->m_index);

    M2Element* element = this->m_curElement;
    this->m_curBatch = element->m_batch;
    this->m_curSkinSection = element->m_skinSection;

    CAaBox box;
    box.b.x = 0.0f;
    box.b.y = 0.0f;
    box.b.z = 0.0f;
    box.t.x = 0.0f;
    box.t.y = 0.0f;
    box.t.z = 0.0f;
    this->m_curMaterial = &this->m_data->m_materials[this->m_curBatch->m_materialIndex];

    C44Matrix texMatrix;

    if (!this->m_curModel->GetRegionBounds(this->m_curSkinSection, box, texMatrix)) {
        return;
    }

    box.b.z = box.b.z - 2.0f;
    box.t.z = box.t.z + 2.0f;

    C44Matrix depthMatrix;
    depthMatrix.a0 = 0.0f;
    depthMatrix.a1 = 0.0f;
    depthMatrix.a2 = 0.0f;
    depthMatrix.a3 = 0.0f;
    depthMatrix.b0 = 0.0f;
    depthMatrix.b1 = 0.0f;
    depthMatrix.b2 = 0.0f;
    depthMatrix.b3 = 0.0f;
    depthMatrix.c1 = 0.0f;
    depthMatrix.c2 = 0.0f;
    depthMatrix.c3 = 0.0f;
    depthMatrix.d2 = 0.0f;
    depthMatrix.c0 = 1.0f / (box.t.z - box.b.z);
    depthMatrix.d0 = (this->m_scene->m_viewInv.d2 - box.b.z) * depthMatrix.c0;
    depthMatrix.d1 = 0.5f;
    depthMatrix.d3 = 1.0f;

    C3Vector color = this->m_curModel->m_diffuseColor;
    uint32_t colorIndex = this->m_curBatch->m_colorIndex;

    if (colorIndex < this->m_data->m_colors.m_count) {
        const C3Vector& modelColor = this->m_curModel->m_colors[colorIndex].m_colorTrack.m_currentValue;
        color.x = modelColor.x * color.x;
        color.y = modelColor.y * color.y;
        color.z = modelColor.z * color.z;
    }

    color.x = color.x + this->m_curModel->m_emissiveColor.x;
    color.y = color.y + this->m_curModel->m_emissiveColor.y;
    color.z = color.z + this->m_curModel->m_emissiveColor.z;

    CImVector imColor;
    imColor.r = static_cast<uint8_t>(static_cast<int32_t>((color.x >= 0.0f ? (color.x >= 1.0f ? 1.0f : color.x) : 0.0f) * 255.0f));
    imColor.g = static_cast<uint8_t>(static_cast<int32_t>((color.y >= 0.0f ? (color.y >= 1.0f ? 1.0f : color.y) : 0.0f) * 255.0f));
    imColor.b = static_cast<uint8_t>(static_cast<int32_t>((color.z >= 0.0f ? (color.z >= 1.0f ? 1.0f : color.z) : 0.0f) * 255.0f));

    float alpha = this->m_curElement->m_alpha;
    imColor.a = static_cast<uint8_t>(static_cast<int32_t>((alpha < 0.0f ? 0.0f : (alpha >= 1.0f ? 1.0f : alpha)) * 255.0f));

    this->SetupTextures();
    this->SetupLighting();
    this->SetupMaterial();

    CShaderEffect* effect;

    if (g_theGxDevicePtr->m_appRenderStates[GxRs_BlendingMode].m_value.m_data.i[0] == 4) {
        effect = this->m_curLocalLighting ? this->m_projectedModAddEffect : this->m_projectedModAddUnlitEffect;
    } else {
        effect = this->m_curLocalLighting ? this->m_projectedModModEffect : this->m_projectedModModUnlitEffect;
    }

    effect->SetCurrent();
    this->SetupBillboardView(*reinterpret_cast<const C3Vector*>(&this->m_scene->m_viewInv.d0));
    CShaderEffect::SetTexMtx_TexGen(GxTexGen_EyeLinear, texMatrix, 0);
    CShaderEffect::SetTexMtx_TexGen(GxTexGen_EyeLinear, depthMatrix, 1);
    this->m_scene->m_projectTextureCallback(box, imColor, this->m_curLocalLighting, this->m_scene->m_projectTextureParam, (this->m_curModel->m_fFlags >> 2) & 1);
    g_theGxDevicePtr->XformSetView(s_identity);

    CGxMatrixStack& world = g_theGxDevicePtr->m_xforms[GxXform_World];
    world.m_dirty = 1;
    world.m_flags[world.m_level] &= ~CGxMatrixStack::F_Identity;
    world.m_mtx[world.m_level] = s_identity;
}

// VERIFY: 2ff5e9df manual
// OFFSET: 0x00820AE0
void CM2SceneRender::DrawBatchDoodad(M2Element* elements, uint32_t* indices) {
    // HD: the Vulkan device's seam (Engine/Source/Gx/GxSeam.h): its bracket runs this function inside its own.
    if (GxSeamEnter(GxSeam_DrawBatchDoodad)) {
        GxSeamBracket<uint32_t (*)(void*, void*, void*, void*)>(GxSeam_DrawBatchDoodad)(this, nullptr, elements, indices);
        return;
    }

    DebugLog("BatchDoodad: model=%s index=%d", this->m_curModel->m_shared->m_fileNameWithoutPath, this->m_curElement->m_index);

    M2Element* element = this->m_curElement;
    this->m_curBatch = element->m_batch;
    this->m_curSkinSection = element->m_skinSection;
    this->m_curMaterial = &this->m_data->m_materials[this->m_curBatch->m_materialIndex];
    element->m_effect->SetCurrent();

    this->SetupLighting();
    this->SetupMaterial();
    this->SetupTextures();

    uint32_t total = this->m_curElement->m_count;
    uint32_t instances = this->m_curShared->AllocInstances(total);

    if (instances > total) {
        instances = total;
    }

    if (HDM2Count::on && instances) { // HD lot I1: counting only (draws this call issues, instances they carry)
        HDM2Count::Add(HDM2Count::BatchDraws, (total + instances - 1) / instances);
        HDM2Count::Add(HDM2Count::BatchInstances, total);
    }

    this->m_curShared->SetIndices();

    CGxBatch batch;
    batch.m_primType = GxPrim_Triangles;
    batch.m_start = this->m_curSkinSection->IndexStart();
    batch.m_count = 0;
    batch.m_minIndex = 0;
    batch.m_maxIndex = 0;

    if (CShaderEffect::s_enableShaders) {
        this->m_curShared->SetVertices(0);

        for (uint32_t done = 0; done < total; done += instances) {
            if (done + instances > total) {
                instances = total - done;
            }

            float* constants = g_theGxDevicePtr->ShaderConstantsLock(GxSh_Vertex) + 31 * 4;
            uint32_t registers = 0;

            for (uint32_t n = 0; n < instances; n++) {
                CM2Model* model = elements[indices[done + n]].m_model;

                for (uint32_t i = 0; i < this->m_curSkinSection->m_boneCount; i++) {
                    const C44Matrix& bone = model->m_boneMatrices[this->m_data->m_boneCombos[i + this->m_curSkinSection->m_boneComboIndex]];
                    constants[0] = bone.a0;
                    constants[1] = bone.b0;
                    constants[2] = bone.c0;
                    constants[3] = bone.d0;
                    constants[4] = bone.a1;
                    constants[5] = bone.b1;
                    constants[6] = bone.c1;
                    constants[7] = bone.d1;
                    constants[8] = bone.a2;
                    constants[9] = bone.b2;
                    constants[10] = bone.c2;
                    constants[11] = bone.d2;
                    constants += 12;
                    registers++;
                }
            }

            g_theGxDevicePtr->ShaderConstantsUnlock(GxSh_Vertex, 31, 3 * registers);
            CShaderEffect::SetShaders(this->m_curElement->m_vertexPermute, this->m_curElement->m_pixelPermute);

            batch.m_count = instances * this->m_curSkinSection->m_indexCount;
            batch.m_maxIndex = static_cast<uint16_t>(instances * this->m_curShared->m_skinData->m_vertices.m_count - 1);
            // Claude INST1-CUBES: the batch's exact extent for the lamp cubes' culling (Record.cpp ExactModelBound), as
            // DrawBatch gives it: copy n's vertices use bones n * boneCount .. (n + 1) * boneCount - 1, all at the
            // section's reach from their bone. Without it the bound read the stale c31 rows (none at all, every cube).
            g_hdM2DrawReach = !g_hdM2ExactBounds ? -1.0f : HdSectionReach(this->m_curShared ? this->m_curShared->m_data : nullptr, this->m_curShared ? this->m_curShared->m_skinData : nullptr, this->m_curSkinSection);
            g_hdM2DrawBones = g_hdM2DrawReach >= 0.0f ? registers : 0u;
            g_theGxDevicePtr->Draw(&batch, 1);
            g_hdM2DrawReach = -1.0f;
            g_hdM2DrawBones = 0;
        }
    } else {
        for (uint32_t done = 0; done < total; done += instances) {
            if (done + instances > total) {
                instances = total - done;
            }

            CGxBuf* buf = g_theGxDevicePtr->BufStream(GxPoolTarget_Vertex, 32, instances * this->m_curSkinSection->m_vertexCount);
            uint8_t* vertices = reinterpret_cast<uint8_t*>(g_theGxDevicePtr->BufLock(buf));

            if (!vertices) {
                return;
            }

            M2SkinSection* section = this->m_curSkinSection;
            int32_t normalize = section->m_boneCount != 1;

            for (uint32_t n = 0; n < instances; n++) {
                CM2Model* model = elements[indices[done + n]].m_model;
                CM2Model::s_transformVertices[section->m_boneInfluences](model, section, vertices, 0);
                section = this->m_curSkinSection;
                vertices += 32 * section->m_vertexCount;

                if (!normalize) {
                    const C44Matrix& bone = model->m_boneMatrices[this->m_data->m_boneCombos[section->m_boneComboIndex]];
                    normalize = fabsf(bone.a2 * bone.a2 + bone.a1 * bone.a1 + bone.a0 * bone.a0 - 1.0f) > 0.001f;
                }
            }

            g_theGxDevicePtr->BufUnlock(buf, 0);
            buf->m_hasData = 1;
            GxPrimVertexPtr(buf, GxVBF_PNT);
            GxRsSet(GxRs_NormalizeNormals, normalize);

            batch.m_count = instances * this->m_curSkinSection->m_indexCount;
            batch.m_maxIndex = static_cast<uint16_t>(instances * this->m_curSkinSection->m_vertexCount - 1);
            g_theGxDevicePtr->Draw(&batch, 1);
        }
    }
}

// VERIFY: 96d74aec manual
// OFFSET: 0x00820F40
void CM2SceneRender::DrawRibbon() {
    DebugLog("Ribbon: model=%s index=%d", this->m_curModel->m_shared->m_fileNameWithoutPath, this->m_curElement->m_index);

    this->m_curMaterial = &this->m_data->m_materials[this->m_data->m_ribbons[this->m_curElement->m_index].m_materialIndices[0]];
    this->m_particleUnlitEffect->SetCurrent();
    this->SetupTextures();
    this->SetupLighting();
    this->SetupMaterial();
    this->SetupBillboardView(C3Vector(0.0f, 0.0f, 0.0f));
    CShaderEffect::SetTexMtx_Identity(0);
    this->m_curModel->m_ribbonEmitters[this->m_curElement->m_index]->Render(static_cast<const C44Matrix*>(this->m_curModel->m_frameOfReference));
    g_theGxDevicePtr->XformSetView(s_identity);

    CGxMatrixStack& world = g_theGxDevicePtr->m_xforms[GxXform_World];
    world.m_dirty = 1;
    world.m_flags[world.m_level] &= ~CGxMatrixStack::F_Identity;
    world.m_mtx[world.m_level] = s_identity;
}

// Claude PARTICLES: HdParticles.h. The rows a batch hands to its shaders (hd/shaders/particles/HdParticle.glsl names them).
extern thread_local const float* g_hdParticleRows;

static bool HdSameLayers(const CParticleEmitter2* a, const CParticleEmitter2* b) {
    const CParticleEmitter2::HdLayers& x = a->m_hdLayers;
    const CParticleEmitter2::HdLayers& y = b->m_hdLayers;
    return x.m_texture[0] == y.m_texture[0] && x.m_texture[1] == y.m_texture[1] && x.m_texture[2] == y.m_texture[2] && x.m_threeColors == y.m_threeColors && x.m_blendAdd == y.m_blendAdd && x.m_alphaFactor == y.m_alphaFactor;
}

static void HdParticleRows(const CParticleEmitter2* emitter, const C3Vector& camera, const CAaBox& bounds, bool layered, bool depth, float (*rows)[4]) {
    memset(rows, 0, sizeof(float) * 4 * HD::Particles::kRows);
    const CParticleEmitter2::HdLayers& layers = emitter->m_hdLayers;
    const uint32_t blend = emitter->m_params.m_materialBlend;
    const bool lit = (emitter->m_params.m_materialFlags & 1) != 0;

    // How a particle fades out where it meets the world: by alpha, by colour, towards white, towards grey or all of it.
    uint32_t fade = 0;

    if (layers.m_blendAdd) {
        fade = 5;
    } else if (blend == GxBlend_Alpha || blend == GxBlend_Add) {
        fade = 1;
    } else if (blend == GxBlend_NoAlphaAdd) {
        fade = 2;
    } else if (blend == GxBlend_Mod) {
        fade = 3;
    } else if (blend == GxBlend_Mod2x) {
        fade = 4;
    }

    rows[0][0] = static_cast<float>((depth && fade ? 1 : 0) | (layered ? 2 : 0) | (layered && layers.m_threeColors ? 4 : 0) | (lit ? 8 | static_cast<int32_t>(CShaderEffect::s_localLightCount) << 4 : 0) | (layered && fade == 1 && blend == GxBlend_Add ? 128 : 0));
    rows[0][1] = static_cast<float>(fade);
    rows[0][2] = layers.m_colorFactor;
    rows[0][3] = layers.m_alphaFactor;

    const CGxMatrixStack& stack = g_theGxDevicePtr->m_xforms[GxXform_View];
    const C44Matrix& view = stack.m_mtx[stack.m_level];
    rows[1][0] = view.c0;
    rows[1][1] = view.c1;
    rows[1][2] = view.c2;

    if (depth) {
        float minX, maxX, minY, maxY, minZ, maxZ;
        GxXformViewport(minX, maxX, minY, maxY, minZ, maxZ);
        rows[13][0] = minZ;
        rows[13][1] = maxZ > minZ ? 1.0f / (maxZ - minZ) : 1.0f;
        rows[13][2] = 0.4f;     // of the particle's size
        rows[13][3] = 1.0f;     // and never more than this many yards
    }

    if (!lit || HD::Particles::g_quality < 2 || !HD::Particles::g_world || !HD::Particles::g_pickLights) {
        return;
    }

    HD::Particles::Light lights[HD::Particles::kLights];
    const int32_t count = HD::Particles::g_pickLights(&bounds.b.x, &bounds.t.x, lights);

    for (int32_t i = 0; i < count; i++) {
        const C3Vector away(lights[i].position[0] - camera.x, lights[i].position[1] - camera.y, lights[i].position[2] - camera.z);
        const C3Vector seen = away * view;
        rows[3 + i * 2][0] = seen.x;
        rows[3 + i * 2][1] = seen.y;
        rows[3 + i * 2][2] = seen.z;
        rows[3 + i * 2][3] = lights[i].radius;
        rows[4 + i * 2][0] = lights[i].colour[0];
        rows[4 + i * 2][1] = lights[i].colour[1];
        rows[4 + i * 2][2] = lights[i].colour[2];
    }

    rows[1][3] = static_cast<float>(count);
}

// VERIFY: 693b5e5e manual
// OFFSET: 0x00821040
void CM2SceneRender::RenderBatchedParticle(CParticleEmitter2* emitter, CGxBuf* buf, EGxVertexBufferFormat format, uint32_t vertexCount, uint32_t indexCount) {
    CShaderEffect* effect = (emitter->m_params.m_materialFlags & 1) ? this->m_particleEffect : this->m_particleUnlitEffect;

    g_theGxDevicePtr->RsSet(GxRs_Texture0, TextureGetGxTex(emitter->m_texture, 0, nullptr));
    GxRsSet(GxRs_Texture1, nullptr);
    effect->SetCurrent();
    this->SetupLighting();
    this->SetupMaterial();
    CParticleEmitter2::RenderParticleVertices(buf, format, vertexCount, indexCount);
}

// Claude PARTICLES: the same for a batch built with the vertices of HdParticles.h.
void CM2SceneRender::HdRenderBatchedParticle(CParticleEmitter2* emitter, const CAaBox& bounds, CGxBuf* buf, uint32_t vertexCount, uint32_t indexCount) {
    static const EGxRenderState s_stages[3] = { GxRs_Texture1, GxRs_Texture2, GxRs_Texture3 };
    const CParticleEmitter2::HdLayers& layers = emitter->m_hdLayers;
    CShaderEffect* effect = (emitter->m_params.m_materialFlags & 1) ? this->m_particleEffect : this->m_particleUnlitEffect;
    CGxTex* base = TextureGetGxTex(emitter->m_texture, 0, nullptr);
    CGxTex* second = layers.m_texture[0] ? TextureGetGxTex(layers.m_texture[0], 0, nullptr) : nullptr;
    CGxTex* third = layers.m_texture[1] ? TextureGetGxTex(layers.m_texture[1], 0, nullptr) : nullptr;
    CGxTex* first = layers.m_texture[2] ? TextureGetGxTex(layers.m_texture[2], 0, nullptr) : nullptr;
    const bool layered = first && second && third;

    if (layered) {
        base = first;
    }

    const bool depth = HD::Particles::g_world && HD::Particles::g_depth && g_gxCataWater.m_ready && g_gxCataWater.m_proxy[2];

    // Every stage the shaders name has a picture; the ones a batch has no use for hold its first.
    CGxTex* textures[3] = { layered ? second : base, layered ? third : base, depth ? static_cast<CGxTex*>(g_gxCataWater.m_proxy[2]) : base };
    CGxTex* before[3];

    g_theGxDevicePtr->RsSet(GxRs_Texture0, base);

    for (uint32_t i = 0; i < 3; i++) {
        before[i] = static_cast<CGxTex*>(g_theGxDevicePtr->m_appRenderStates[s_stages[i]].m_value.m_data.p);
        g_theGxDevicePtr->RsSet(s_stages[i], textures[i]);
    }

    effect->SetCurrent();
    this->SetupLighting();
    this->SetupMaterial();

    const bool blendAdd = layers.m_blendAdd && !(this->m_curElement->m_flags & 1);

    if (blendAdd) {
        GxRsSet(GxRs_BlendingMode, static_cast<int32_t>(HD::Particles::kBlendAdd));
    }

    float rows[HD::Particles::kRows][4];
    HdParticleRows(emitter, *reinterpret_cast<const C3Vector*>(&this->m_scene->m_viewInv.d0), bounds, layered, depth, rows);

    if (HD::Particles::g_world) {
        HD::Particles::Drawn& drawn = HD::Particles::g_drawn;
        const uint32_t bits = static_cast<uint32_t>(rows[0][0]);
        drawn.batches++;
        drawn.soft += bits & 1;
        drawn.layered += bits >> 1 & 1;
        drawn.sunlit += bits >> 3 & 1;
        drawn.nearLights += static_cast<uint32_t>(rows[1][3]);
    }

    g_hdParticleRows = &rows[0][0];
    CParticleEmitter2::RenderParticleVertices(buf, GxVBF_PNCT2, vertexCount, indexCount);
    g_hdParticleRows = nullptr;

    if (blendAdd) {
        GxRsSet(GxRs_BlendingMode, GxBlend_Add);
    }

    for (uint32_t i = 0; i < 3; i++) {
        g_theGxDevicePtr->RsSet(s_stages[i], i ? before[i] : nullptr);
    }
}

// VERIFY: 1504273d manual
// OFFSET: 0x00821100
uint32_t CM2SceneRender::DrawBatchedParticle(uint32_t index, M2Element* elements, uint32_t* indices, uint32_t count) {
    uint32_t* first = &indices[index];
    M2Element* element = &elements[*first];
    CParticleEmitter2* emitter = element->m_emitter;
    EGxVertexBufferFormat format = (emitter->m_params.m_materialFlags & 1) ? GxVBF_PNCT : GxVBF_PCT;
    const bool hd = HD::Particles::Active(); // Claude PARTICLES

    if (hd) {
        format = GxVBF_PNCT2;
    }

    uint32_t vertexSize = GxVertexSize(format);
    uint32_t materialFlags = emitter->m_params.m_materialFlags;
    uint32_t materialBlend = emitter->m_params.m_materialBlend;
    CM2Lighting* lighting = element->m_model->m_currentLighting;
    uint32_t live = emitter->m_liveList.m_count;
    uint32_t maxVertices = 0x100000 / vertexSize;
    CTexture* texture = emitter->m_texture;
    uint32_t particles = 0x4000 / emitter->m_vertsPerParticle;

    if (particles >= live) {
        particles = live;
    }

    uint32_t vertices = particles * emitter->m_vertsPerParticle;

    if (0x4000 / emitter->m_vertsPerParticle < live) {
        live = 0x4000 / emitter->m_vertsPerParticle;
    }

    uint32_t indexCount = live * emitter->m_indicesPerParticle;
    uint32_t batched = 1;

    for (uint32_t i = index + 1; i < count; i++) {
        M2Element* other = &elements[indices[i]];

        if (other->m_type != 4) {
            break;
        }

        CParticleEmitter2* otherEmitter = other->m_emitter;
        uint32_t otherParticles = 0x4000 / otherEmitter->m_vertsPerParticle;
        uint32_t otherLive = otherEmitter->m_liveList.m_count;

        if (otherParticles >= otherLive) {
            otherParticles = otherLive;
        }

        uint32_t otherVertices = otherParticles * otherEmitter->m_vertsPerParticle;

        if (0x4000 / otherEmitter->m_vertsPerParticle < otherLive) {
            otherLive = 0x4000 / otherEmitter->m_vertsPerParticle;
        }

        uint32_t otherIndices = otherLive * otherEmitter->m_indicesPerParticle;

        if (otherEmitter->m_params.m_materialBlend != materialBlend) {
            break;
        }

        uint32_t lit = otherEmitter->m_params.m_materialFlags & 1;

        if (lit != (materialFlags & 1) || ((otherEmitter->m_params.m_materialFlags ^ materialFlags) & 2) || ((otherEmitter->m_params.m_materialFlags ^ materialFlags) & 4)) {
            break;
        }

        if ((reinterpret_cast<intptr_t>(otherEmitter->m_texture) - reinterpret_cast<intptr_t>(texture)) >> 2) {
            break;
        }

        if (hd && !HdSameLayers(otherEmitter, emitter)) {
            break;
        }

        if (otherVertices + vertices > maxVertices) {
            break;
        }

        if (indexCount + otherIndices > 0x20000 || (lit && !CM2SceneRender::LightingColorsMatch(other->m_model->m_currentLighting, lighting))) {
            break;
        }

        batched++;
        vertices += otherVertices;
        indexCount += otherIndices;
    }

    if (!vertices || !indexCount) {
        return 0;
    }

    DebugLog("ParticleBatch");

    CGxMatrixStack& viewStack = g_theGxDevicePtr->m_xforms[GxXform_View];
    C44Matrix view = viewStack.m_mtx[viewStack.m_level];
    this->SetupBillboardView(*reinterpret_cast<const C3Vector*>(&this->m_scene->m_viewInv.d0));

    CGxBuf* buf = g_theGxDevicePtr->BufStream(GxPoolTarget_Vertex, vertexSize, vertices);
    uint8_t* data = reinterpret_cast<uint8_t*>(g_theGxDevicePtr->BufLock(buf));
    uint32_t renderedVertices = 0;
    uint32_t renderedIndices = 0;
    CAaBox hdBounds;
    hdBounds.b = C3Vector(3.4028235e38f, 3.4028235e38f, 3.4028235e38f);
    hdBounds.t = C3Vector(-3.4028235e38f, -3.4028235e38f, -3.4028235e38f);

    for (uint32_t i = 0; i < batched; i++) {
        emitter = elements[first[i]].m_emitter;
        CParticleEmitter2::s_hdBuild = hd;
        emitter->Render(static_cast<const C44Matrix*>(this->m_curModel->m_frameOfReference), data, i == 0);
        CParticleEmitter2::s_hdBuild = false;

        if (hd && emitter->m_renderedParticles) {
            const CAaBox& box = emitter->m_worldBounds;
            hdBounds.b = C3Vector(std::min(hdBounds.b.x, box.b.x), std::min(hdBounds.b.y, box.b.y), std::min(hdBounds.b.z, box.b.z));
            hdBounds.t = C3Vector(std::max(hdBounds.t.x, box.t.x), std::max(hdBounds.t.y, box.t.y), std::max(hdBounds.t.z, box.t.z));
            HD::Particles::NoteHeat(emitter, elements[first[i]].m_model);
        }

        renderedVertices += emitter->m_renderedParticles * emitter->m_vertsPerParticle;
        data += vertexSize * emitter->m_renderedParticles * emitter->m_vertsPerParticle;
        renderedIndices += emitter->m_renderedParticles * emitter->m_indicesPerParticle;
    }

    g_theGxDevicePtr->BufUnlock(buf, 0);
    buf->m_hasData = 1;

    if (renderedVertices && renderedIndices && hd) {
        this->HdRenderBatchedParticle(emitter, hdBounds, buf, renderedVertices, renderedIndices);
    } else if (renderedVertices && renderedIndices) {
        this->RenderBatchedParticle(emitter, buf, format, renderedVertices, renderedIndices);
    }

    g_theGxDevicePtr->XformSetView(view);

    return batched - 1;
}

// VERIFY: 8d8a4c2d manual
// OFFSET: 0x008214E0
uint32_t CM2SceneRender::DrawParticle(uint32_t index, M2Element* elements, uint32_t* indices, uint32_t count) {
    CParticleEmitter2* emitter = this->m_curElement->m_emitter;
    uint32_t flags = emitter->m_params.m_materialFlags;
    M2Material material;
    material.m_flags = 4;

    if (!(flags & 1)) {
        material.m_flags = 5;
    }

    if (!(flags & 2)) {
        material.m_flags |= 2;
    }

    if (!(flags & 4)) {
        material.m_flags |= 0x10;
    }

    material.m_blendMode = static_cast<uint16_t>(ParticleBlendToM2Blend(emitter->m_params.m_materialBlend));

    this->m_curMaterial = &material;
    this->m_prevMaterial = nullptr;

    if ((this->m_cache->m_flags & 0x80) || HD::Particles::Active()) {
        return this->DrawBatchedParticle(index, elements, indices, count);
    }

    CGxTex* gxTex = TextureGetGxTex(emitter->m_texture, 0, nullptr);

    if (!gxTex) {
        return 0;
    }

    DebugLog("Particle: model=%s", this->m_curModel->m_shared->m_fileNameWithoutPath);

    CShaderEffect* effect = (emitter->m_params.m_materialFlags & 1) ? this->m_particleEffect : this->m_particleUnlitEffect;
    g_theGxDevicePtr->RsSet(GxRs_Texture0, gxTex);
    GxRsSet(GxRs_Texture1, nullptr);
    effect->SetCurrent();
    this->SetupLighting();
    this->SetupMaterial();
    this->SetupBillboardView(*reinterpret_cast<const C3Vector*>(&this->m_scene->m_viewInv.d0));
    emitter->Render(static_cast<const C44Matrix*>(this->m_curModel->m_frameOfReference), nullptr, 1);
    g_theGxDevicePtr->XformSetView(s_identity);

    CGxMatrixStack& world = g_theGxDevicePtr->m_xforms[GxXform_World];
    world.m_dirty = 1;
    world.m_flags[world.m_level] &= ~CGxMatrixStack::F_Identity;
    world.m_mtx[world.m_level] = s_identity;

    return 0;
}

// VERIFY: fdd10672 auto
// OFFSET: 0x00823070
void CM2SceneRender::BeginFixed(const C3Vector& position) {
    this->SetupTextures();
    this->SetupLighting();
    this->SetupMaterial();
    g_theGxDevicePtr->RsSet(GxRs_VertexShader, nullptr);
    g_theGxDevicePtr->RsSet(GxRs_PixelShader, nullptr);
    this->SetupBillboardView(position);
    g_theGxDevicePtr->RsPush();
}

// VERIFY: 10b5aef5 auto
// OFFSET: 0x008230D0
void CM2SceneRender::DrawCallback() {
    DebugLog("Callback");

    this->BeginFixed(C3Vector(0.0f, 0.0f, 0.0f));
    this->m_curModel->m_drawCallback(this->m_curModel, this->m_curModel->m_currentLighting, this->m_curModel->m_drawArg);
    CM2SceneRender::EndFixed();
    CShaderEffect::UpdateProjMatrix();
}

// VERIFY: ae7d8da4 manual
// OFFSET: 0x00823130
void CM2SceneRender::Draw(M2PASS pass, M2Element* elements, uint32_t* indices, uint32_t count) {
#ifdef WOWDECOMP_FSR
    HD::Fsr::Rigid::Scope fsrNoInheritedOwner(nullptr,nullptr,false); // callbacks/particles/batched doodads cannot inherit a WMO owner
#endif
    if (!count) {
        return;
    }

    g_theGxDevicePtr->RsPush();

    CGxMatrixStack& viewStack = g_theGxDevicePtr->m_xforms[GxXform_View];
    C44Matrix view = viewStack.m_mtx[viewStack.m_level];

    for (uint32_t xf = GxXform_Tex0; xf <= GxXform_World; xf++) {
        g_theGxDevicePtr->XformPush(static_cast<EGxXform>(xf));
    }

    g_theGxDevicePtr->XformSetView(s_identity);

    CGxMatrixStack& world = g_theGxDevicePtr->m_xforms[GxXform_World];
    world.m_dirty = 1;
    world.m_flags[world.m_level] &= ~CGxMatrixStack::F_Identity;
    world.m_mtx[world.m_level] = s_identity;

    GxRsSet(GxRs_DepthFunc, 0);
    GxRsSet(GxRs_PolygonOffset, 0);
    GxRsSet(GxRs_Lighting, 0);
    GxRsSet(GxRs_Fog, 0);
    GxRsSet(GxRs_MatSpecularExp, 0.0f);

    if (CShaderEffect::s_enableShaders) {
        C44Matrix projection = g_theGxDevicePtr->m_projNative;

        if (g_theGxDevicePtr->DeviceApi() == GxApi_OpenGl) {
            projection.c0 = projection.c0 * -1.0f;
            projection.c1 = projection.c1 * -1.0f;
            projection.c2 = projection.c2 * -1.0f;
            projection.c3 = -1.0f * projection.c3;
        }

        this->m_matrix = projection.Inverse(projection.Determinant());
        this->m_matrix = this->m_matrix.Transpose();
        CShaderEffect::UpdateProjMatrix();
        CShadowCache::SetShadowMapGenericGlobal();
    }

    this->m_pass = pass;

    for (uint32_t i = 0; i < count; i++) {
        M2Element* element = &elements[indices[i]];

        if (element->m_type != 2 && (element->m_model->m_fFlags & 0x2000) && element->m_type != 4) {
            continue;
        }

        this->m_curElement = element;
        this->m_curType = element->m_type;
        this->m_curModel = element->m_model;
        this->m_curShared = this->m_curModel->m_shared;
        this->m_curLocalLighting = 1;
        this->m_curFogMode = 1;
        this->m_curBatch = nullptr;
        this->m_curSkinSection = nullptr;
        this->m_curLighting = this->m_curModel->m_currentLighting;
        this->m_curMaterial = &this->m_defaultMaterial;
        this->m_data = this->m_curShared->m_data;
        this->m_cache->LinkToSharedUpdateList(this->m_curShared);

        if (element->m_flags & HD::GpuScene::kElement) { // Claude B2
            this->m_curLighting = HD::GpuScene::Lighting(element);
        }

        switch (this->m_curElement->m_type) {
            case 0:
                this->DrawBatch();
                break;
            case 1:
                this->DrawBatchProj();
                break;
            case 2:
                if (element->m_flags & HD::GpuScene::kElement) { // Claude B2
                    this->HdDrawGpuScene();
                    break;
                }

                this->DrawBatchDoodad(elements, &indices[i]);
                i += this->m_curElement->m_count - 1;
                break;
            case 3:
                this->DrawRibbon();
                break;
            case 4:
                i += this->DrawParticle(i, elements, indices, count);
                break;
            case 5:
                this->DrawCallback();
                break;
            default:
                continue;
        }

        this->m_prevElement = this->m_curElement;
        this->m_prevType = this->m_curType;
        this->m_prevModel = this->m_curModel;
        this->m_prevShared = this->m_curShared;
        this->m_curLighting = this->m_prevLighting;
        this->m_prevLocalLighting = this->m_curLocalLighting;
        this->m_prevFogMode = this->m_curFogMode;
        this->m_prevBatch = this->m_curBatch;
        this->m_prevSkinSection = this->m_curSkinSection;
        this->m_prevMaterial = this->m_curMaterial;
    }

    for (uint32_t xf = GxXform_Tex0; xf <= GxXform_World; xf++) {
        CGxMatrixStack& stack = g_theGxDevicePtr->m_xforms[xf];

        if (stack.m_level) {
            stack.m_level--;
        }

        stack.m_dirty = 1;
    }

    g_theGxDevicePtr->XformSetView(view);
    g_theGxDevicePtr->RsPop();
    GxRsSet(GxRs_Fog, 0);
}
