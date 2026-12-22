#include "VulkanRenderer.h"
#include <cstring>
#include <cmath>
#include <algorithm>
#include <numeric>

namespace bw {

namespace {

// Vulkan cubemap face view directions (+X, -X, +Y, -Y, +Z, -Z) with standard cubemap up vectors
struct CubeFaceBasis {
    Vec3 dir;
    Vec3 up;
};
constexpr CubeFaceBasis kCubeFaces[6] = {
    {{ 1,  0,  0}, {0, -1,  0}}, // +X
    {{-1,  0,  0}, {0, -1,  0}}, // -X
    {{ 0,  1,  0}, {0,  0,  1}}, // +Y
    {{ 0, -1,  0}, {0,  0, -1}}, // -Y
    {{ 0,  0,  1}, {0, -1,  0}}, // +Z
    {{ 0,  0, -1}, {0, -1,  0}}  // -Z
};

// Perspective projection WITHOUT Y-flip for cubemap face rendering (matches Vulkan cubemap face orientation!)
Mat4 PerspectiveCubeReversedZ(float nearZ, float farZ) noexcept {
    // 90 deg FOV, aspect 1.0, reversed-Z [1..0], Y NOT inverted because CubeFaceBasis up vectors already match cubemap UV!
    Mat4 out{};
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            out.m[c][r] = 0.0f;
    out.m[0][0] = 1.0f;
    out.m[1][1] = 1.0f;
    out.m[2][2] = nearZ / (farZ - nearZ);
    out.m[2][3] = -1.0f;
    out.m[3][2] = (farZ * nearZ) / (farZ - nearZ);
    return out;
}

void BindAndDrawMesh(VkCommandBuffer cmd, const GpuMesh& mesh, uint32_t& ioDraws, uint32_t& ioTris) {
    if (mesh.indexCount == 0 || mesh.vb.buffer == VK_NULL_HANDLE) return;
    VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &mesh.vb.buffer, &offset);
    vkCmdBindIndexBuffer(cmd, mesh.ib.buffer, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd, mesh.indexCount, 1, 0, 0, 0);
    ioDraws++;
    ioTris += mesh.indexCount / 3;
}

} // namespace

bool VulkanRenderer::UploadWorldAndAssets(const World& world) {
    // 1. Procedural textures & 3D cloud volume
    if (!UploadMaterial(GenerateAircraftTextures(AircraftType::Kestrel, kDefaultSeed), m_matKestrel)) return false;
    if (!UploadMaterial(GenerateAircraftTextures(AircraftType::Viper,   kDefaultSeed), m_matViper)) return false;
    if (!UploadMaterial(GenerateAircraftTextures(AircraftType::Manta,   kDefaultSeed), m_matManta)) return false;
    if (!UploadMaterial(GenerateRunwayTextures(kDefaultSeed), m_matRunway)) return false;
    if (!UploadMaterial(GenerateWorldDetailTextures(kDefaultSeed), m_matWorldDetail)) return false;

    if (!UploadTexture3D(GenerateCloudNoiseVolume3D(kDefaultSeed), m_cloudNoise3D)) return false;
    if (!UploadTexture2D(GenerateParticleAtlas(kDefaultSeed), true, m_particleTex)) return false;

    // 2. Custom aviation HUD font atlas
    FontAtlas font = GenerateAviationFontAtlas();
    m_hudBuilder.Init(font);
    Texture2DData fontTexData{font.width, font.height, false, font.rgba};
    if (!UploadTexture2D(fontTexData, false, m_fontTex)) return false;
    {
        VkDescriptorImageInfo fi{m_samplerLinearClamp, m_fontTex.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_fontDescSet, 0, 0, 1,
                               VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &fi, nullptr, nullptr};
        vkUpdateDescriptorSets(m_device, 1, &w, 0, nullptr);
    }

    // 3. Multi-part aircraft models (Kestrel, Viper, Manta) + LOD1
    for (int t = 0; t < 3; ++t) {
        AircraftModelSet cpu = GenerateAircraftModel(static_cast<AircraftType>(t));
        GpuAircraftModel& gpu = m_aircraftModels[static_cast<size_t>(t)];
        for (size_t p = 0; p < static_cast<size_t>(PartMeshId::Count); ++p) {
            gpu.pivots[p] = cpu.parts[p].pivotLocal;
            gpu.hasPart[p] = cpu.parts[p].hasMesh;
            if (cpu.parts[p].hasMesh) {
                if (!UploadMesh(cpu.parts[p].mesh, gpu.parts[p])) return false;
            }
        }
        if (!UploadMesh(cpu.lod1Mesh, gpu.lod1)) return false;
    }

    // 4. Chunked continuous terrain, runway, apron, ocean, windsock, props & debris
    auto terrainChunks = GenerateTerrainChunks(world);
    m_terrainChunks.resize(terrainChunks.size());
    for (size_t i = 0; i < terrainChunks.size(); ++i) {
        m_terrainChunks[i].boundsMin = terrainChunks[i].boundsMin;
        m_terrainChunks[i].boundsMax = terrainChunks[i].boundsMax;
        if (!UploadMesh(terrainChunks[i].mesh, m_terrainChunks[i].mesh)) return false;
    }

    if (!UploadMesh(GenerateRunwayMesh(world), m_runwayMesh)) return false;
    if (!UploadMesh(GenerateApronAndTaxiwaysMesh(world), m_apronMesh)) return false;
    if (!UploadMesh(GenerateOceanGridMesh(), m_oceanMesh)) return false;
    if (!UploadMesh(GenerateWindsockClothMesh(), m_windsockClothMesh)) return false;

    for (int k = 0; k < 20; ++k) {
        if (!UploadMesh(GeneratePropMesh(static_cast<PropKind>(k)), m_propMeshes[static_cast<size_t>(k)])) return false;
    }
    for (int d = 0; d < 8; ++d) {
        if (!UploadMesh(GenerateDebrisMesh(static_cast<DebrisShape>(d)), m_debrisMeshes[static_cast<size_t>(d)])) return false;
    }

    m_cpuTransVerts.reserve(65536);
    m_cpuTransDraws.reserve(128);
    return true;
}

void VulkanRenderer::UpdateGlobalDescriptorSets() {
    auto WriteGlobal = [&](VkDescriptorSet set, VkBuffer uboBuf) {
        VkDescriptorBufferInfo bi{uboBuf, 0, sizeof(GlobalUBOData)};
        VkDescriptorImageInfo shdI{m_samplerShadow,       m_shadowImg.view,    VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo cubI{m_samplerCube,         m_envCubeImg.view,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo cldI{m_samplerLinearRepeat, m_cloudNoise3D.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo prtI{m_samplerLinearClamp,  m_particleTex.view,  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

        VkWriteDescriptorSet w[5] = {};
        w[0] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &bi, nullptr};
        w[1] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 1, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &shdI, nullptr, nullptr};
        w[2] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 2, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &cubI, nullptr, nullptr};
        w[3] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 3, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &cldI, nullptr, nullptr};
        w[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 4, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &prtI, nullptr, nullptr};
        vkUpdateDescriptorSets(m_device, 5, w, 0, nullptr);
    };

    for (uint32_t i = 0; i < kFramesInFlight; ++i) {
        WriteGlobal(m_frames[i].globalDescSet, m_frames[i].globalUBO.buffer);
    }
    for (int f = 0; f < 6; ++f) {
        WriteGlobal(m_cubeGlobalDescSets[f], m_cubeUBOs[f].buffer);
    }
}

void VulkanRenderer::UpdateScreenDescriptorSets() {
    auto WriteSingle = [&](VkDescriptorSet set, VkSampler samp, VkImageView view, VkImageLayout layout) {
        VkDescriptorImageInfo ii{samp, view, layout};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1,
                               VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ii, nullptr, nullptr};
        vkUpdateDescriptorSets(m_device, 1, &w, 0, nullptr);
    };

    WriteSingle(m_sceneDepthOnlyDesc, m_samplerNearestClamp, m_sceneDepth.view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    WriteSingle(m_hdrColorOnlyDesc,   m_samplerLinearClamp,  m_hdrColor.view,   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    WriteSingle(m_bloomOnlyDesc[0],   m_samplerLinearClamp,  m_bloomImg[0].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    WriteSingle(m_bloomOnlyDesc[1],   m_samplerLinearClamp,  m_bloomImg[1].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    for (int curr = 0; curr < 2; ++curr) {
        int prev = 1 - curr;
        // Cloud raymarch set: [0]=sceneDepth, [1]=prevCloud, [2]=prevHalfDepth
        {
            VkDescriptorImageInfo ii[3] = {
                {m_samplerNearestClamp, m_sceneDepth.view,      VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},
                {m_samplerLinearClamp,  m_cloudImg[prev].view,  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {m_samplerNearestClamp, m_halfDepth[prev].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
            };
            VkWriteDescriptorSet w[3] = {};
            for (uint32_t b = 0; b < 3; ++b)
                w[b] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_cloudPassDesc[curr], b, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ii[b], nullptr, nullptr};
            vkUpdateDescriptorSets(m_device, 3, w, 0, nullptr);
        }
        // Cloud composite set: [0]=currCloud, [1]=sceneDepth, [2]=currHalfDepth
        {
            VkDescriptorImageInfo ii[3] = {
                {m_samplerLinearClamp,  m_cloudImg[curr].view,  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {m_samplerNearestClamp, m_sceneDepth.view,      VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},
                {m_samplerNearestClamp, m_halfDepth[curr].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
            };
            VkWriteDescriptorSet w[3] = {};
            for (uint32_t b = 0; b < 3; ++b)
                w[b] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_cloudCompDesc[curr], b, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ii[b], nullptr, nullptr};
            vkUpdateDescriptorSets(m_device, 3, w, 0, nullptr);
        }
        // Post-process compose set: [0]=hdrColor, [1]=bloom0, [2]=sceneDepth, [3]=currCloud
        {
            VkDescriptorImageInfo ii[4] = {
                {m_samplerLinearClamp,  m_hdrColor.view,       VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {m_samplerLinearClamp,  m_bloomImg[0].view,    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                {m_samplerNearestClamp, m_sceneDepth.view,     VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL},
                {m_samplerLinearClamp,  m_cloudImg[curr].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}
            };
            VkWriteDescriptorSet w[4] = {};
            for (uint32_t b = 0; b < 4; ++b)
                w[b] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, m_postComposeDesc[curr], b, 0, 1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, &ii[b], nullptr, nullptr};
            vkUpdateDescriptorSets(m_device, 4, w, 0, nullptr);
        }
    }
}

void VulkanRenderer::ComputeShadowCascades(const CameraController& cam, float aspect, GlobalUBOData& ubo) {
    (void)aspect;
    // Stabilized texel-snapped 4-cascade shadow frustums centered ahead of camera along view direction
    const float splits[4] = {38.0f, 180.0f, 820.0f, 3400.0f};
    ubo.cascadeSplits = {splits[0], splits[1], splits[2], splits[3]};

    Vec3 sunDir = GetSunDirection();
    Vec3 camPos = cam.Position();
    Vec3 camFwd = NormalizeOr(cam.LookTarget() - camPos, {0, 0, -1});

    float prevSplit = 0.0f;
    for (int c = 0; c < 4; ++c) {
        float farD = splits[c];
        float radius = (c == 0) ? 26.0f : ((c == 1) ? 115.0f : ((c == 2) ? 480.0f : 1950.0f));
        Vec3 center = camPos + camFwd * (0.5f * (prevSplit + farD) * 0.80f);
        prevSplit = farD;

        Vec3 lightEye = center + sunDir * (radius + 950.0f);
        Mat4 lightView = Mat4::LookAt(lightEye, center, {0, 1, 0});

        // Snap cascade center to shadow texel grid in light space to eliminate shadow swimming!
        Vec3 centerLS = lightView.TransformPoint(center);
        float texelSize = (radius * 2.0f) / static_cast<float>(m_shadowRes);
        centerLS.x = std::floor(centerLS.x / texelSize) * texelSize;
        centerLS.y = std::floor(centerLS.y / texelSize) * texelSize;

        Mat4 ortho = Mat4::OrthoVulkan(centerLS.x - radius, centerLS.x + radius,
                                       centerLS.y - radius, centerLS.y + radius,
                                       10.0f, radius * 2.0f + 2200.0f);
        ubo.cascadeViewProj[c] = ortho * lightView;
    }
}

void VulkanRenderer::FillCommonUBO(const GameSimulation& sim, const HudOverlayState& ui, GlobalUBOData& ubo, uint32_t frameIdx) {
    (void)frameIdx;
    float aspect = static_cast<float>(m_swapExtent.width) / static_cast<float>(std::max(1u, m_swapExtent.height));
    const auto& cam = sim.GetCamera();

    ubo.view = cam.ViewMatrix();
    ubo.proj = cam.ProjMatrix(aspect);
    ubo.viewProj = ubo.proj * ubo.view;
    ubo.invViewProj = ubo.viewProj.Inverse();
    ubo.prevViewProj = m_historyResetPending ? ubo.viewProj : m_prevViewProj;

    // Gentle smooth eye adaptation based on camera look elevation & cloud density (no harsh exposure jumps!)
    Vec3 camFwd = NormalizeOr(cam.LookTarget() - cam.Position(), {0, 0, -1});
    float sunLook = Saturate(Dot(camFwd, GetSunDirection()));
    float cloudDens = sim.GetWorld().SampleCloudDensity(cam.Position(), sim.SimTimeSec());
    float targetExp = Lerp(1.06f, 0.86f, sunLook * 0.65f + cloudDens * 0.35f);
    m_adaptedExposure = Lerp(m_adaptedExposure, targetExp, 0.06f);

    ubo.cameraPosTime = {cam.Position().x, cam.Position().y, cam.Position().z, sim.SimTimeSec()};
    Vec3 sunDir = GetSunDirection();
    ubo.sunDirIntensity = {sunDir.x, sunDir.y, sunDir.z, 4.35f};
    // Warm late-afternoon golden sunlight (azimuth 285, elev 22)
    ubo.sunColorExposure = {1.00f, 0.82f, 0.58f, m_adaptedExposure};
    // Pale atmospheric coastal haze + cool late-afternoon zenith blue
    ubo.skyHorizonColor = {0.66f, 0.74f, 0.82f, 1.0f};
    ubo.skyZenithColor  = {0.16f, 0.34f, 0.62f, aspect};

    Vec3 wind = GetWindVelocityWorld();
    ubo.windAndScreen = {static_cast<float>(m_swapExtent.width), static_cast<float>(m_swapExtent.height), wind.x, wind.z};
    ubo.qualityParams = {
        static_cast<float>(ui.quality.shadowQuality),
        static_cast<float>(ui.quality.cloudQuality),
        static_cast<float>(ui.quality.reflectionQuality),
        m_historyResetPending ? 1.0f : 0.0f
    };

    ComputeShadowCascades(cam, aspect, ubo);

    // Explosion dynamic flash lights
    int flashCount = 0;
    for (const auto& fl : sim.GetCombat().FlashLights()) {
        if (!fl.active || flashCount >= static_cast<int>(kMaxFlashLightsUBO)) continue;
        float t = 1.0f - Saturate(fl.age / std::max(0.01f, fl.maxAge));
        ubo.flashPosRad[flashCount] = {fl.pos.x, fl.pos.y, fl.pos.z, fl.radius};
        ubo.flashColInt[flashCount] = {fl.color.x, fl.color.y, fl.color.z, fl.intensity * t * t};
        flashCount++;
    }

    // Shared 3D cumulus cloud cells (identical to CPU AI visibility!)
    const auto& cells = sim.GetWorld().GetCloudCells();
    int cellCount = std::min(static_cast<int>(cells.size()), static_cast<int>(kMaxCloudCellsUBO));
    for (int i = 0; i < cellCount; ++i) {
        ubo.cloudCells[i] = {cells[static_cast<size_t>(i)].center.x,
                             cells[static_cast<size_t>(i)].center.y,
                             cells[static_cast<size_t>(i)].center.z,
                             cells[static_cast<size_t>(i)].radiusXZ};
        ubo.cloudCellHeights[i] = {cells[static_cast<size_t>(i)].baseY,
                                   cells[static_cast<size_t>(i)].topY,
                                   cells[static_cast<size_t>(i)].density,
                                   cells[static_cast<size_t>(i)].seed};
    }

    ubo.counts[0] = flashCount;
    ubo.counts[1] = cellCount;
    ubo.counts[2] = 0;
    ubo.counts[3] = static_cast<int32_t>(m_frameCounter);

    const Aircraft& p = sim.Player();
    Vec3 pPos = p.RenderPos(sim.RenderAlpha());
    ubo.playerShadowInfo = {pPos.x, pPos.y, pPos.z, sim.GetWorld().GetSurfaceHeight(pPos.x, pPos.z)};
}

void VulkanRenderer::DrawAircraft(VkCommandBuffer cmd, const Aircraft& ac, float alpha, const Vec3& camPos,
                                  bool shadowPass, bool transparentPass, const Mat4* shadowVP,
                                  uint32_t& ioDraws, uint32_t& ioTris) {
    if (!ac.active) return;
    Vec3 pos = ac.RenderPos(alpha);
    Quat rot = ac.RenderRot(alpha);
    Mat4 acModel = Mat4::TRS(pos, rot);

    const GpuAircraftModel& gm = m_aircraftModels[static_cast<size_t>(ac.type)];
    const GpuMaterial& mat = (ac.type == AircraftType::Kestrel) ? m_matKestrel :
                             (ac.type == AircraftType::Viper ? m_matViper : m_matManta);

    float dist = Distance(camPos, pos);
    bool useLod1 = (!ac.isPlayer && dist > 720.0f && !ac.leftWingDetached && !ac.rightWingDetached && !ac.tailDetached);

    if (useLod1) {
        if (transparentPass) return;
        if (shadowPass) {
            Mat4 mvp = (*shadowVP) * acModel;
            vkCmdPushConstants(cmd, m_shadowPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), &mvp);
            BindAndDrawMesh(cmd, gm.lod1, ioDraws, ioTris);
        } else {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 1, 1, &mat.descSet, 0, nullptr);
            MeshPushConstants pc{acModel, {1, 1, 1, ac.recentHitFlash * 0.55f}, {1.0f, 0.0f, 0.0f, 2.0f}};
            vkCmdPushConstants(cmd, m_meshPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
            BindAndDrawMesh(cmd, gm.lod1, ioDraws, ioTris);
        }
        return;
    }

    auto EmitPart = [&](PartMeshId pid, const Mat4& localXform, float transMode = -1.0f, float transAlpha = 1.0f, float paramY = 0.0f) {
        size_t idx = static_cast<size_t>(pid);
        if (!gm.hasPart[idx]) return;
        Mat4 worldM = acModel * localXform;

        if (transparentPass) {
            if (transMode < 0.0f) return;
            MeshPushConstants pc{worldM, {1, 1, 1, transAlpha}, {transMode, paramY, 0.0f, 0.0f}};
            vkCmdPushConstants(cmd, m_transPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
            BindAndDrawMesh(cmd, gm.parts[idx], ioDraws, ioTris);
        } else if (shadowPass) {
            if (transMode >= 0.0f) return;
            Mat4 mvp = (*shadowVP) * worldM;
            vkCmdPushConstants(cmd, m_shadowPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), &mvp);
            BindAndDrawMesh(cmd, gm.parts[idx], ioDraws, ioTris);
        } else {
            if (transMode >= 0.0f) return;
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 1, 1, &mat.descSet, 0, nullptr);
            MeshPushConstants pc{worldM, {1, 1, 1, ac.recentHitFlash * 0.45f}, {1.0f, 0.0f, 0.0f, 2.0f}};
            vkCmdPushConstants(cmd, m_meshPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
            BindAndDrawMesh(cmd, gm.parts[idx], ioDraws, ioTris);
        }
    };

    auto PivotRot = [&](PartMeshId pid, const Quat& q, const Vec3& extraOffset = {0, 0, 0}) -> Mat4 {
        Vec3 pv = gm.pivots[static_cast<size_t>(pid)] + extraOffset;
        return Mat4::TRS(pv, q);
    };

    // Opaque airframe & articulated surfaces
    if (!transparentPass) {
        EmitPart(PartMeshId::Fuselage,    Mat4::Identity());
        EmitPart(PartMeshId::CanopyFrame, Mat4::Identity());
        EmitPart(PartMeshId::LeftWingInner,  Mat4::Identity());
        EmitPart(PartMeshId::RightWingInner, Mat4::Identity());

        // Detachable wings -> show intact outer wing OR exposed broken spar/rib stub!
        if (!ac.leftWingDetached)  EmitPart(PartMeshId::LeftWingOuter,  PivotRot(PartMeshId::LeftWingOuter,  Quat::Identity()));
        else                       EmitPart(PartMeshId::LeftWingStub,   PivotRot(PartMeshId::LeftWingStub,   Quat::Identity()));

        if (!ac.rightWingDetached) EmitPart(PartMeshId::RightWingOuter, PivotRot(PartMeshId::RightWingOuter, Quat::Identity()));
        else                       EmitPart(PartMeshId::RightWingStub,  PivotRot(PartMeshId::RightWingStub,  Quat::Identity()));

        // Articulated Flaps (deploy downward +X hinge rotation up to -38 deg)
        float flapAng = -ac.flapDeploy * 38.0f * kDegToRad;
        EmitPart(PartMeshId::LeftFlap,  PivotRot(PartMeshId::LeftFlap,  Quat::FromAxisAngle({1, 0, 0}, flapAng)));
        EmitPart(PartMeshId::RightFlap, PivotRot(PartMeshId::RightFlap, Quat::FromAxisAngle({1, 0, 0}, flapAng)));

        // Articulated Ailerons (only if outer wing attached!)
        float ailAng = ac.aileronDefl * 24.0f * kDegToRad;
        if (!ac.leftWingDetached)  EmitPart(PartMeshId::LeftAileron,  PivotRot(PartMeshId::LeftAileron,  Quat::FromAxisAngle({1, 0, 0}, -ailAng)));
        if (!ac.rightWingDetached) EmitPart(PartMeshId::RightAileron, PivotRot(PartMeshId::RightAileron, Quat::FromAxisAngle({1, 0, 0},  ailAng)));

        // Tail Section, Elevator & Rudder (if tail attached!)
        if (!ac.tailDetached) {
            EmitPart(PartMeshId::TailSection, PivotRot(PartMeshId::TailSection, Quat::Identity()));
            EmitPart(PartMeshId::Elevator,    PivotRot(PartMeshId::Elevator,    Quat::FromAxisAngle({1, 0, 0},  ac.elevatorDefl * 26.0f * kDegToRad)));
            EmitPart(PartMeshId::Rudder,      PivotRot(PartMeshId::Rudder,      Quat::FromAxisAngle({0, 1, 0}, -ac.rudderDefl   * 28.0f * kDegToRad)));
        }

        // Retractable Taildragger Landing Gear with sequential door opening/closing & suspension compression!
        if (ac.gearDeploy > 0.01f) {
            // Sequential animation: doors open smoothly during deploy [0..0.28], struts swing down [0.18..0.95]
            float doorOpen = SmoothStep(0.0f, 0.28f, ac.gearDeploy);
            float strutExt = SmoothStep(0.16f, 0.96f, ac.gearDeploy);
            float foldAngL = (1.0f - strutExt) * (-86.0f * kDegToRad);
            float foldAngR = (1.0f - strutExt) * ( 86.0f * kDegToRad);

            EmitPart(PartMeshId::LeftGearDoor,  PivotRot(PartMeshId::LeftGearDoor,  Quat::FromAxisAngle({0, 0, 1}, (1.0f - doorOpen) * -88.0f * kDegToRad)));
            EmitPart(PartMeshId::RightGearDoor, PivotRot(PartMeshId::RightGearDoor, Quat::FromAxisAngle({0, 0, 1}, (1.0f - doorOpen) *  88.0f * kDegToRad)));

            float compOffL = ac.mainCompL * ac.Spec().mainStrutTravel * 0.65f;
            float compOffR = ac.mainCompR * ac.Spec().mainStrutTravel * 0.65f;
            Quat qStrutL = Quat::FromAxisAngle({0, 0, 1}, foldAngL);
            Quat qStrutR = Quat::FromAxisAngle({0, 0, 1}, foldAngR);
            EmitPart(PartMeshId::LeftGearStrut,  PivotRot(PartMeshId::LeftGearStrut,  qStrutL, {0, compOffL, 0}));
            EmitPart(PartMeshId::RightGearStrut, PivotRot(PartMeshId::RightGearStrut, qStrutR, {0, compOffR, 0}));

            // Spinning main wheels hinged along strut fold!
            Vec3 wRelL = gm.pivots[static_cast<size_t>(PartMeshId::LeftWheel)]  - gm.pivots[static_cast<size_t>(PartMeshId::LeftGearStrut)];
            Vec3 wRelR = gm.pivots[static_cast<size_t>(PartMeshId::RightWheel)] - gm.pivots[static_cast<size_t>(PartMeshId::RightGearStrut)];
            Vec3 wPosL = gm.pivots[static_cast<size_t>(PartMeshId::LeftGearStrut)]  + qStrutL.Rotate(wRelL) + Vec3{0, compOffL, 0};
            Vec3 wPosR = gm.pivots[static_cast<size_t>(PartMeshId::RightGearStrut)] + qStrutR.Rotate(wRelR) + Vec3{0, compOffR, 0};
            Quat qSpin = Quat::FromAxisAngle({1, 0, 0}, -ac.wheelSpinRad);
            EmitPart(PartMeshId::LeftWheel,  Mat4::TRS(wPosL, qStrutL * qSpin));
            EmitPart(PartMeshId::RightWheel, Mat4::TRS(wPosR, qStrutR * qSpin));

            // Tailwheel retracts forward into tailcone
            float tailFold = (1.0f - strutExt) * 80.0f * kDegToRad;
            Quat qTail = Quat::FromAxisAngle({1, 0, 0}, tailFold);
            float compOffT = ac.tailComp * ac.Spec().tailStrutTravel * 0.65f;
            EmitPart(PartMeshId::TailGearStrut, PivotRot(PartMeshId::TailGearStrut, qTail, {0, compOffT, 0}));
            Vec3 tRel = gm.pivots[static_cast<size_t>(PartMeshId::TailWheel)] - gm.pivots[static_cast<size_t>(PartMeshId::TailGearStrut)];
            Vec3 tPos = gm.pivots[static_cast<size_t>(PartMeshId::TailGearStrut)] + qTail.Rotate(tRel) + Vec3{0, compOffT, 0};
            EmitPart(PartMeshId::TailWheel, Mat4::TRS(tPos, qTail * qSpin));
        }

        // Kestrel 8 underwing rocket rails & remaining individual unfired rockets!
        if (ac.type == AircraftType::Kestrel) {
            EmitPart(PartMeshId::RocketRailPod, Mat4::Identity());
            const AircraftSpec& s = ac.Spec();
            for (int r = 0; r < s.rocketCount; ++r) {
                if (!ac.rocketLoaded[r]) continue;
                if (s.rocketRailPos[r].x < -2.6f && ac.leftWingDetached) continue;
                if (s.rocketRailPos[r].x >  2.6f && ac.rightWingDetached) continue;
                EmitPart(PartMeshId::RocketMissile, Mat4::Translation(s.rocketRailPos[r]));
            }
        }

        // Spinners & Low-RPM Individual Propeller Blades (skip blades in shadow pass at high RPM -> stable shadow!)
        for (int e = 0; e < ac.Spec().engineCount; ++e) {
            PartMeshId spId = (e == 0) ? PartMeshId::Spinner0    : PartMeshId::Spinner1;
            PartMeshId blId = (e == 0) ? PartMeshId::PropBlades0 : PartMeshId::PropBlades1;
            Quat qProp = Quat::FromAxisAngle({0, 0, -1}, ac.propAngleRad[e]);
            EmitPart(spId, PivotRot(spId, qProp));
            // Show crisp individual twisted blades at idle/low RPM (< 1350 RPM); skip in shadow pass when spinning fast!
            bool showBlades = (ac.engineRpm[e] < 1350.0f) && (!shadowPass || ac.engineRpm[e] < 900.0f);
            if (showBlades) {
                EmitPart(blId, PivotRot(blId, qProp));
            }
        }
    } else {
        // Transparent Pass: Curved Canopy Glass + High-RPM Swept Translucent Propeller Disks!
        EmitPart(PartMeshId::CanopyGlass, Mat4::Identity(), 0.0f, 1.0f, 0.0f);
        for (int e = 0; e < ac.Spec().engineCount; ++e) {
            float diskFade = SmoothStep(580.0f, 1450.0f, ac.engineRpm[e]);
            if (diskFade > 0.02f) {
                PartMeshId dkId = (e == 0) ? PartMeshId::PropDisk0 : PartMeshId::PropDisk1;
                EmitPart(dkId, PivotRot(dkId, Quat::Identity()), 1.0f, diskFade, ac.propAngleRad[e]);
            }
        }
    }
}

void VulkanRenderer::DrawWorldSceneOpaque(VkCommandBuffer cmd, const GameSimulation& sim, const Frustum& frustum,
                                          const Vec3& camPos, bool excludePlayer, bool shadowPass, const Mat4* shadowVP,
                                          uint32_t& ioDraws, uint32_t& ioTris) {
    const float alpha = sim.RenderAlpha();

    // 1. Terrain Chunks (frustum-culled!)
    if (!shadowPass) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, excludePlayer ? m_terrainCubePipe : m_terrainPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 1, 1, &m_matWorldDetail.descSet, 0, nullptr);
    }
    for (const auto& chunk : m_terrainChunks) {
        if (!shadowPass && !frustum.IntersectsAABB(chunk.boundsMin, chunk.boundsMax)) continue;
        if (shadowPass) {
            // Only terrain within shadow cascade range (~3.5 km) needs shadow pass draw
            Vec3 cen = 0.5f * (chunk.boundsMin + chunk.boundsMax);
            if (Distance(camPos, cen) > 4800.0f) continue;
            vkCmdPushConstants(cmd, m_shadowPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), shadowVP);
        }
        BindAndDrawMesh(cmd, chunk.mesh, ioDraws, ioTris);
    }

    // 2. Runway & Concrete Apron/Taxiways
    if (!shadowPass) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, excludePlayer ? m_pbrCubePipe : m_pbrPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 1, 1, &m_matRunway.descSet, 0, nullptr);
        MeshPushConstants pcR{Mat4::Identity(), {1, 1, 1, 0}, {1.0f, 0.0f, 0.0f, 1.0f}}; // mode=1 enables wheel contact shadow!
        vkCmdPushConstants(cmd, m_meshPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pcR), &pcR);
        BindAndDrawMesh(cmd, m_runwayMesh, ioDraws, ioTris);

        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 1, 1, &m_matWorldDetail.descSet, 0, nullptr);
        MeshPushConstants pcA{Mat4::Identity(), {1, 1, 1, 0}, {1.0f, 0.08f, 0.0f, 1.0f}};
        vkCmdPushConstants(cmd, m_meshPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pcA), &pcA);
        BindAndDrawMesh(cmd, m_apronMesh, ioDraws, ioTris);
    }

    // 3. Frustum-Culled World Scenery Props (Hangars, Tower, Lighthouse, Cargo Ship, Harbor, Village, Trees)
    if (!shadowPass) {
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 1, 1, &m_matWorldDetail.descSet, 0, nullptr);
    }
    const auto& props = sim.GetWorld().GetProps();
    for (const auto& prop : props) {
        float dist = Distance(camPos, prop.position);
        // Distance-dependent culling for tiny props/trees (smoothly avoiding pop-in near ground)
        bool isSmall = (prop.kind == PropKind::FenceSegment || prop.kind == PropKind::FuelDrumCluster ||
                        prop.kind == PropKind::StoneWall || prop.kind == PropKind::RockBoulder);
        bool isTree  = (prop.kind == PropKind::TreePine || prop.kind == PropKind::TreeBroadleaf);
        if (isSmall && dist > 2600.0f) continue;
        if (isTree  && dist > (excludePlayer ? 2400.0f : 5800.0f)) continue;
        if (shadowPass && dist > 1800.0f) continue;
        if (!shadowPass && !frustum.IntersectsAABB(prop.worldBounds.minPt - Vec3(8.0f), prop.worldBounds.maxPt + Vec3(8.0f))) continue;

        Mat4 m = Mat4::TRS(prop.position, Quat::FromAxisAngle({0, 1, 0}, prop.yawRad), prop.scale);
        const GpuMesh& pm = m_propMeshes[static_cast<size_t>(prop.kind)];
        if (shadowPass) {
            Mat4 mvp = (*shadowVP) * m;
            vkCmdPushConstants(cmd, m_shadowPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), &mvp);
            BindAndDrawMesh(cmd, pm, ioDraws, ioTris);
        } else {
            float emissive = (prop.kind == PropKind::Lighthouse) ? 0.14f : 0.0f;
            MeshPushConstants pc{m, {prop.colorTint.x, prop.colorTint.y, prop.colorTint.z, emissive}, {1.0f, 0.04f, 0.0f, 0.0f}};
            vkCmdPushConstants(cmd, m_meshPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
            BindAndDrawMesh(cmd, pm, ioDraws, ioTris);

            // Animated windsock cloth fluttering in the 3 m/s north wind (+Z)!
            if (prop.kind == PropKind::WindsockPole) {
                Mat4 wsM = Mat4::Translation(prop.position + Vec3{0.0f, 8.2f, 0.0f});
                MeshPushConstants wsPC{wsM, {1, 1, 1, 0}, {1.0f, 0.10f, 1.0f, 0.0f}};
                vkCmdPushConstants(cmd, m_meshPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(wsPC), &wsPC);
                BindAndDrawMesh(cmd, m_windsockClothMesh, ioDraws, ioTris);
            }
        }
    }

    // 4. All Active Aircraft (skip player during cubemap reflection pass!)
    for (const auto& ac : sim.GetAircraft()) {
        if (!ac.active) continue;
        if (excludePlayer && ac.isPlayer) continue;
        DrawAircraft(cmd, ac, alpha, camPos, shadowPass, false, shadowVP, ioDraws, ioTris);
    }

    // 5. Active Physical Tumbling Debris & In-Flight Rockets
    if (!excludePlayer) {
        for (const auto& d : sim.GetCombat().Debris()) {
            if (!d.active) continue;
            Vec3 dp = Lerp(d.prevPos, d.pos, alpha);
            Quat dr = Slerp(d.prevRot, d.rot, alpha);
            Mat4 dm = Mat4::TRS(dp, dr, d.scale);

            const GpuMesh* meshPtr = nullptr;
            const GpuAircraftModel& am = m_aircraftModels[static_cast<size_t>(d.sourceType)];
            if (d.shape == DebrisShape::LeftWingOuter)       meshPtr = &am.parts[static_cast<size_t>(PartMeshId::LeftWingOuter)];
            else if (d.shape == DebrisShape::RightWingOuter) meshPtr = &am.parts[static_cast<size_t>(PartMeshId::RightWingOuter)];
            else if (d.shape == DebrisShape::TailSection)    meshPtr = &am.parts[static_cast<size_t>(PartMeshId::TailSection)];
            else                                             meshPtr = &m_debrisMeshes[static_cast<size_t>(d.shape)];

            if (shadowPass) {
                if (d.shape == DebrisShape::SpentCasing) continue;
                Mat4 mvp = (*shadowVP) * dm;
                vkCmdPushConstants(cmd, m_shadowPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), &mvp);
                BindAndDrawMesh(cmd, *meshPtr, ioDraws, ioTris);
            } else {
                const GpuMaterial& dMat = (d.sourceType == AircraftType::Kestrel) ? m_matKestrel :
                                          (d.sourceType == AircraftType::Viper ? m_matViper : m_matManta);
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 1, 1, &dMat.descSet, 0, nullptr);
                MeshPushConstants pc{dm, {1, 1, 1, d.onFire ? 0.35f : 0.0f}, {1.0f, 0.1f, 0.0f, 2.0f}};
                vkCmdPushConstants(cmd, m_meshPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
                BindAndDrawMesh(cmd, *meshPtr, ioDraws, ioTris);
            }
        }

        // In-flight rockets (3D missile body)
        const GpuMesh& rocketMesh = m_aircraftModels[0].parts[static_cast<size_t>(PartMeshId::RocketMissile)];
        for (const auto& r : sim.GetCombat().Rockets()) {
            if (!r.active) continue;
            Vec3 rp = Lerp(r.prevPos, r.pos, alpha);
            Quat rr = Quat::LookRotation(NormalizeOr(r.vel, r.railDir));
            Mat4 rm = Mat4::TRS(rp, rr);
            if (shadowPass) {
                Mat4 mvp = (*shadowVP) * rm;
                vkCmdPushConstants(cmd, m_shadowPipeLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Mat4), &mvp);
                BindAndDrawMesh(cmd, rocketMesh, ioDraws, ioTris);
            } else {
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 1, 1, &m_matKestrel.descSet, 0, nullptr);
                MeshPushConstants pc{rm, {1, 1, 1, 0.2f}, {1.0f, 0.0f, 0.0f, 2.0f}};
                vkCmdPushConstants(cmd, m_meshPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
                BindAndDrawMesh(cmd, rocketMesh, ioDraws, ioTris);
            }
        }
    }

    // 6. Radial Ocean Mesh (snapped on 64 m world grid around camera to eliminate shimmer!)
    if (!shadowPass) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, excludePlayer ? m_oceanCubePipe : m_oceanPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 1, 1, &m_matWorldDetail.descSet, 0, nullptr);
        float snapX = std::floor(camPos.x / 64.0f) * 64.0f;
        float snapZ = std::floor(camPos.z / 64.0f) * 64.0f;
        MeshPushConstants pcO{Mat4::Translation({snapX, 0.0f, snapZ}), {1, 1, 1, 0}, {1, 0, 0, 0}};
        vkCmdPushConstants(cmd, m_meshPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pcO), &pcO);
        BindAndDrawMesh(cmd, m_oceanMesh, ioDraws, ioTris);
    }
}

void VulkanRenderer::RenderCubemapFace(VkCommandBuffer cmd, int faceIdx, const GameSimulation& sim, const HudOverlayState& ui) {
    Vec3 center = sim.Player().RenderPos(sim.RenderAlpha()) + Vec3{0.0f, 2.5f, 0.0f};
    GlobalUBOData ubo{};
    FillCommonUBO(sim, ui, ubo, m_currentFrame);
    ubo.view = Mat4::LookAt(center, center + kCubeFaces[faceIdx].dir, kCubeFaces[faceIdx].up);
    ubo.proj = PerspectiveCubeReversedZ(1.0f, 55000.0f);
    ubo.viewProj = ubo.proj * ubo.view;
    ubo.invViewProj = ubo.viewProj.Inverse();
    ubo.cameraPosTime = {center.x, center.y, center.z, sim.SimTimeSec()};
    ubo.qualityParams.z = 0.0f; // Prevent recursive cubemap sampling during cubemap build!
    std::memcpy(m_cubeUBOs[faceIdx].mapped, &ubo, sizeof(ubo));

    VkClearValue clears[2] = {};
    clears[0].color = {{0.0f, 0.0f, 0.0f, 1.0f}};
    clears[1].depthStencil = {0.0f, 0};

    VkRenderPassBeginInfo rpbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rpbi.renderPass = m_cubemapPass;
    rpbi.framebuffer = m_envFaceFBs[faceIdx];
    rpbi.renderArea = {{0, 0}, {kCubeSize, kCubeSize}};
    rpbi.clearValueCount = 2;
    rpbi.pClearValues = clears;
    vkCmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

    VkViewport vp{0, 0, static_cast<float>(kCubeSize), static_cast<float>(kCubeSize), 0.0f, 1.0f};
    VkRect2D sc{{0, 0}, {kCubeSize, kCubeSize}};
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);

    // Bind cubemap face GlobalUBO
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_skyPipeLayout, 0, 1, &m_cubeGlobalDescSets[faceIdx], 0, nullptr);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_skyCubePipe);
    vkCmdDraw(cmd, 3, 1, 0, 0);

    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 0, 1, &m_cubeGlobalDescSets[faceIdx], 0, nullptr);
    Frustum faceFrust = Frustum::FromViewProjReversedZ(ubo.viewProj);
    uint32_t d = 0, t = 0;
    DrawWorldSceneOpaque(cmd, sim, faceFrust, center, true, false, nullptr, d, t);

    vkCmdEndRenderPass(cmd);
}

void VulkanRenderer::GenerateCubemapMipmaps(VkCommandBuffer cmd) {
    // Blit mip 0 -> 1 -> 2 -> 3 -> 4 across all 6 faces (or recently rendered face), ending in SHADER_READ_ONLY_OPTIMAL!
    auto BlitFace = [&](uint32_t face) {
        int32_t w = static_cast<int32_t>(kCubeSize);
        int32_t h = static_cast<int32_t>(kCubeSize);
        // Mip 0 is already TRANSFER_SRC_OPTIMAL from cubemapPass finalLayout; transition mips 1..kCubeMips-1 to TRANSFER_DST
        TransitionImageLayout(cmd, m_envCubeImg.image, VK_IMAGE_ASPECT_COLOR_BIT,
                              VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, kCubeMips - 1, face, 1);

        for (uint32_t m = 1; m < kCubeMips; ++m) {
            int32_t nw = std::max(1, w / 2);
            int32_t nh = std::max(1, h / 2);
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m - 1, face, 1};
            blit.srcOffsets[1] = {w, h, 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, face, 1};
            blit.dstOffsets[1] = {nw, nh, 1};
            vkCmdBlitImage(cmd, m_envCubeImg.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           m_envCubeImg.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            TransitionImageLayout(cmd, m_envCubeImg.image, VK_IMAGE_ASPECT_COLOR_BIT,
                                  VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m - 1, 1, face, 1);
            if (m + 1 < kCubeMips) {
                TransitionImageLayout(cmd, m_envCubeImg.image, VK_IMAGE_ASPECT_COLOR_BIT,
                                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m, 1, face, 1);
            } else {
                TransitionImageLayout(cmd, m_envCubeImg.image, VK_IMAGE_ASPECT_COLOR_BIT,
                                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, m, 1, face, 1);
            }
            w = nw; h = nh;
        }
    };

    if (m_needFullCubemapRefresh) {
        for (uint32_t f = 0; f < 6; ++f) BlitFace(f);
    } else {
        BlitFace(static_cast<uint32_t>(m_nextCubemapFace));
    }
}

void VulkanRenderer::BuildDynamicTransparentBatch(const GameSimulation& sim, const Vec3& camPos, uint32_t frameIdx) {
    m_cpuTransVerts.clear();
    m_cpuTransDraws.clear();
    constexpr size_t kMaxVerts = 196000;

    auto PushQuad = [&](const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                        const Vec3& norm, const Vec4& col) {
        if (m_cpuTransVerts.size() + 6 > kMaxVerts) return;
        m_cpuTransVerts.push_back({p0, norm, {1, 0, 0, 1}, {0, 0}, col});
        m_cpuTransVerts.push_back({p1, norm, {1, 0, 0, 1}, {1, 0}, col});
        m_cpuTransVerts.push_back({p2, norm, {1, 0, 0, 1}, {1, 1}, col});
        m_cpuTransVerts.push_back({p0, norm, {1, 0, 0, 1}, {0, 0}, col});
        m_cpuTransVerts.push_back({p2, norm, {1, 0, 0, 1}, {1, 1}, col});
        m_cpuTransVerts.push_back({p3, norm, {1, 0, 0, 1}, {0, 1}, col});
    };

    auto BeginBatch = [&](int mode, float paramY, float softDepth, bool additive) {
        if (!m_cpuTransDraws.empty()) {
            auto& b = m_cpuTransDraws.back();
            if (b.mode == mode && b.additive == additive &&
                std::fabs(b.paramY - paramY) < 0.05f && std::fabs(b.softDepth - softDepth) < 0.5f) {
                return;
            }
        }
        DynTransDraw d;
        d.firstVert = static_cast<uint32_t>(m_cpuTransVerts.size());
        d.vertCount = 0;
        d.mode = mode;
        d.paramY = paramY;
        d.softDepth = softDepth;
        d.additive = additive;
        m_cpuTransDraws.push_back(d);
    };

    auto EndCount = [&]() {
        if (!m_cpuTransDraws.empty()) {
            m_cpuTransDraws.back().vertCount = static_cast<uint32_t>(m_cpuTransVerts.size()) - m_cpuTransDraws.back().firstVert;
        }
    };

    const float alpha = sim.RenderAlpha();

    // 1. Persistent Surface Decals on Aircraft, Detached Debris, and Ground Scorch Marks!
    auto EmitDecal = [&](const Vec3& wPos, const Vec3& wNorm, float radius, float scorch) {
        Vec3 up = (std::fabs(wNorm.y) < 0.9f) ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
        Vec3 t = Normalize(Cross(up, wNorm)) * radius;
        Vec3 b = Cross(wNorm, t);
        Vec3 p = wPos + wNorm * 0.025f;
        BeginBatch(3, scorch, 0.0f, false);
        PushQuad(p - t - b, p + t - b, p + t + b, p - t + b, wNorm, {1, 1, 1, 0.92f});
        EndCount();
    };

    for (const auto& ac : sim.GetAircraft()) {
        if (!ac.active || ac.decals.empty()) continue;
        Vec3 acP = ac.RenderPos(alpha);
        Quat acR = ac.RenderRot(alpha);
        for (const auto& dec : ac.decals) {
            EmitDecal(acP + acR.Rotate(dec.localPos), acR.Rotate(dec.localNormal), dec.radius, dec.scorch);
        }
    }
    for (const auto& deb : sim.GetCombat().Debris()) {
        if (!deb.active || deb.decals.empty()) continue;
        Vec3 dp = Lerp(deb.prevPos, deb.pos, alpha);
        Quat dr = Slerp(deb.prevRot, deb.rot, alpha);
        for (const auto& dec : deb.decals) {
            EmitDecal(dp + dr.Rotate(dec.localPos), dr.Rotate(dec.localNormal), dec.radius, dec.scorch);
        }
    }
    for (const auto& sc : sim.GetCombat().GroundScorches()) {
        if (!sc.active) continue;
        EmitDecal(sc.pos, sc.normal, sc.radius, 1.0f);
    }

    // 2. Expanding Water Impact Foam Rings & Ripples
    for (const auto& rip : sim.GetCombat().WaterRipples()) {
        if (!rip.active) continue;
        float t = Saturate(rip.age / std::max(0.01f, rip.maxAge));
        float r = Lerp(rip.startRadius, rip.endRadius, std::pow(t, 0.65f));
        float op = (1.0f - t) * (1.0f - t) * 0.85f;
        BeginBatch(4, 0.0f, 0.0f, false);
        Vec3 p = {rip.pos.x, 0.25f, rip.pos.z};
        PushQuad(p + Vec3{-r, 0, -r}, p + Vec3{r, 0, -r}, p + Vec3{r, 0, r}, p + Vec3{-r, 0, r}, {0, 1, 0}, {1, 1, 1, op});
        EndCount();
    }

    // 3. Glowing Gun Tracers & Muzzle Flashes (camera-aligned luminous ribbons!)
    Vec3 camRight = sim.GetCamera().Orientation().Right();
    Vec3 camUp    = sim.GetCamera().Orientation().Up();

    for (const auto& b : sim.GetCombat().Bullets()) {
        if (!b.active || !b.isTracer) continue;
        Vec3 pNow = Lerp(b.prevPos, b.pos, alpha);
        Vec3 dir = NormalizeOr(b.vel, {0, 0, -1});
        Vec3 tail = pNow - dir * 16.0f; // Crisp bright 16 m glowing tracer streak!
        Vec3 toCam = NormalizeOr(camPos - pNow, {0, 1, 0});
        Vec3 side = NormalizeOr(Cross(dir, toCam), camRight) * 0.22f;
        Vec4 col = b.ownerIsPlayer ? Vec4{1.0f, 0.88f, 0.42f, 0.96f} : Vec4{1.0f, 0.36f, 0.16f, 0.96f};
        BeginBatch(5, 5.5f, 0.0f, true);
        PushQuad(tail - side, pNow - side, pNow + side, tail + side, toCam, col);
        EndCount();
    }

    for (const auto& ac : sim.GetAircraft()) {
        if (!ac.active || !ac.alive) continue;
        const AircraftSpec& s = ac.Spec();
        for (int g = 0; g < s.gunCount; ++g) {
            if (ac.muzzleFlashTimer[g] <= 0.0f) continue;
            Vec3 mp = ac.LocalToWorld(s.gunMuzzlePos[g] + Vec3{0, 0, -0.35f});
            float sz = 0.34f * (ac.muzzleFlashTimer[g] / 0.045f);
            BeginBatch(5, 7.5f, 0.0f, true);
            PushQuad(mp - camRight * sz - camUp * sz, mp + camRight * sz - camUp * sz,
                     mp + camRight * sz + camUp * sz, mp - camRight * sz + camUp * sz, -sim.GetCamera().Orientation().Forward(),
                     {1.0f, 0.85f, 0.40f, 0.92f});
            EndCount();
        }
    }

    // 4. Depth-Sorted World-Space Soft Particles (smoke, fire, explosions, rocket trail, water spray, dust, tire smoke)
    struct SortItem { uint32_t idx; float distSq; };
    std::vector<SortItem> order;
    const auto& parts = sim.GetCombat().Particles();
    const Vec3 camFwd = sim.GetCamera().Orientation().Forward();
    order.reserve(512);
    for (uint32_t i = 0; i < static_cast<uint32_t>(parts.size()); ++i) {
        if (!parts[i].active) continue;
        Vec3 toP = parts[i].pos - camPos;
        float fwdD = Dot(toP, camFwd);
        float maxR = std::max(parts[i].sizeStart, parts[i].sizeEnd) * 0.65f;
        if (fwdD < -maxR || fwdD > 16000.0f) continue;
        // Fast conservative view-cone cull to avoid rasterizing off-screen smoke quads
        float coneBound = std::max(fwdD, 8.0f) * 1.55f + maxR;
        if (std::fabs(Dot(toP, camRight)) > coneBound || std::fabs(Dot(toP, camUp)) > coneBound) continue;
        order.push_back({i, toP.LengthSq()});
    }
    std::sort(order.begin(), order.end(), [](const SortItem& a, const SortItem& b) { return a.distSq > b.distSq; });

    for (const auto& it : order) {
        const Particle& p = parts[it.idx];
        float t = Saturate(p.age / std::max(0.01f, p.maxAge));
        float sz = Lerp(p.sizeStart, p.sizeEnd, t) * 0.5f;
        float dist = std::sqrt(it.distSq);
        // Smooth near-lens fade prevents huge smoke quads filling 100% of the screen right on the camera!
        float nearFade = SmoothStep(3.5f, 16.0f, dist);
        Vec4 col{
            Lerp(p.colorStart.x, p.colorEnd.x, t),
            Lerp(p.colorStart.y, p.colorEnd.y, t),
            Lerp(p.colorStart.z, p.colorEnd.z, t),
            Lerp(p.colorStart.w, p.colorEnd.w, t) * SmoothStep(0.0f, 0.08f, t) * nearFade
        };
        if (col.w < 0.01f) continue;

        float cs = std::cos(p.rotation), sn = std::sin(p.rotation);
        Vec3 rVec = (camRight * cs + camUp * sn) * sz;
        Vec3 uVec = (-camRight * sn + camUp * cs) * sz;

        bool add = (p.kind == ParticleKind::FlameCore || p.kind == ParticleKind::Spark);
        float em = (p.emissive > 0.1f) ? (p.emissive * (1.0f - t)) : 0.0f;
        float soft = (p.kind == ParticleKind::Spark) ? 0.5f : 5.0f;

        // Pass per-particle emissive in vertex normal.x so consecutive particles merge into a single draw call!
        BeginBatch(2, 0.0f, soft, add);
        PushQuad(p.pos - rVec - uVec, p.pos + rVec - uVec, p.pos + rVec + uVec, p.pos - rVec + uVec,
                 {em, 0.0f, 0.0f}, col);
        EndCount();
    }

    if (!m_cpuTransVerts.empty()) {
        std::memcpy(m_frames[frameIdx].dynTransVB.mapped, m_cpuTransVerts.data(),
                    sizeof(Vertex) * m_cpuTransVerts.size());
    }
}

void VulkanRenderer::ReadbackSwapchainImage(uint32_t imageIndex, std::vector<uint8_t>& outBGRA, int& outW, int& outH) {
    outW = static_cast<int>(m_swapExtent.width);
    outH = static_cast<int>(m_swapExtent.height);
    VkDeviceSize sz = static_cast<VkDeviceSize>(outW) * static_cast<VkDeviceSize>(outH) * 4u;
    outBGRA.resize(static_cast<size_t>(sz));

    GpuBuffer stg;
    if (!CreateBuffer(sz, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stg, true)) {
        return;
    }

    VkCommandBuffer cmd = BeginSingleTimeCommands();
    TransitionImageLayout(cmd, m_swapImages[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT,
                          VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy reg{};
    reg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    reg.imageExtent = {m_swapExtent.width, m_swapExtent.height, 1};
    vkCmdCopyImageToBuffer(cmd, m_swapImages[imageIndex], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stg.buffer, 1, &reg);
    TransitionImageLayout(cmd, m_swapImages[imageIndex], VK_IMAGE_ASPECT_COLOR_BIT,
                          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    EndSingleTimeCommands(cmd);

    std::memcpy(outBGRA.data(), stg.mapped, static_cast<size_t>(sz));
    DestroyBuffer(stg);
}

bool VulkanRenderer::RenderFrame(const GameSimulation& sim, const HudOverlayState& ui,
                                 FramePerfStats& ioPerf, std::vector<uint8_t>* outCaptureBGRA,
                                 int* outCaptureW, int* outCaptureH) {
    if (m_pendingWidth <= 0 || m_pendingHeight <= 0) return true; // Minimized!

    if (m_needShadowRecreate) {
        vkDeviceWaitIdle(m_device);
        CreateShadowResources();
        UpdateGlobalDescriptorSets();
        m_needShadowRecreate = false;
    }

    if (m_needResize) {
        if (!RecreateSwapchain(m_pendingWidth, m_pendingHeight)) return true;
    }

    FrameResources& fr = m_frames[m_currentFrame];
    // Wait ONLY on this frame-in-flight fence (never vkDeviceWaitIdle in normal frame loop!)
    vkWaitForFences(m_device, 1, &fr.inFlightFence, VK_TRUE, UINT64_MAX);

    // Read previous GPU timestamp query for this frame slot if available
    if (m_timestampsSupported && fr.queryValid) {
        uint64_t ts[2] = {};
        if (vkGetQueryPoolResults(m_device, fr.queryPool, 0, 2, sizeof(ts), ts, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            if (ts[1] >= ts[0]) {
                double ns = static_cast<double>(ts[1] - ts[0]) * static_cast<double>(m_timestampPeriodNs);
                ioPerf.gpuFrameMs = static_cast<float>(ns * 1e-6);
            }
        }
    } else if (!m_timestampsSupported) {
        ioPerf.gpuFrameMs = -1.0f;
    }

    uint32_t imgIdx = 0;
    VkResult acqRes = vkAcquireNextImageKHR(m_device, m_swapchain, UINT64_MAX, fr.imgAvailSem, VK_NULL_HANDLE, &imgIdx);
    if (acqRes == VK_ERROR_OUT_OF_DATE_KHR) {
        RecreateSwapchain(m_pendingWidth, m_pendingHeight);
        return true;
    } else if (acqRes != VK_SUCCESS && acqRes != VK_SUBOPTIMAL_KHR) {
        return false;
    }

    vkResetFences(m_device, 1, &fr.inFlightFence);
    vkResetCommandPool(m_device, fr.cmdPool, 0);

    // Check camera history cut (mode switch / restart)
    if (const_cast<CameraController&>(sim.GetCamera()).ConsumeHistoryCutFlag()) {
        m_historyResetPending = true;
    }

    // Upload Global UBO for main frame
    GlobalUBOData ubo{};
    FillCommonUBO(sim, ui, ubo, m_currentFrame);
    std::memcpy(fr.globalUBO.mapped, &ubo, sizeof(ubo));

    // Build dynamic transparent geometry & 2D HUD geometry into mapped buffers
    BuildDynamicTransparentBatch(sim, sim.GetCamera().Position(), m_currentFrame);
    m_hudBuilder.Build(sim, ui, ioPerf, static_cast<int>(m_swapExtent.width), static_cast<int>(m_swapExtent.height));
    const auto& hudVerts = m_hudBuilder.Vertices();
    if (!hudVerts.empty()) {
        size_t copyCount = std::min<size_t>(hudVerts.size(), 65536);
        std::memcpy(fr.dynHudVB.mapped, hudVerts.data(), sizeof(HudVertex) * copyCount);
    }

    VkCommandBuffer cmd = fr.cmd;
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);

    if (m_timestampsSupported) {
        vkCmdResetQueryPool(cmd, fr.queryPool, 0, 2);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, fr.queryPool, 0);
        fr.queryValid = true;
    }

    uint32_t draws = 0;
    uint32_t tris = 0;
    const Vec3 camPos = sim.GetCamera().Position();
    const Frustum mainFrust = Frustum::FromViewProjReversedZ(ubo.viewProj);

    // ------------------------------------------------------------------------
    // PASS 1: Dynamic Reflection Cubemap (all 6 faces on init/restart, 1 face/frame during play)
    // ------------------------------------------------------------------------
    if (ui.quality.reflectionQuality > 0 || m_needFullCubemapRefresh) {
        if (m_needFullCubemapRefresh) {
            for (int f = 0; f < 6; ++f) RenderCubemapFace(cmd, f, sim, ui);
            GenerateCubemapMipmaps(cmd);
            m_needFullCubemapRefresh = false;
        } else if (ui.quality.reflectionQuality >= 2 || (m_frameCounter % 2u == 0u)) {
            RenderCubemapFace(cmd, m_nextCubemapFace, sim, ui);
            GenerateCubemapMipmaps(cmd);
            m_nextCubemapFace = (m_nextCubemapFace + 1) % 6;
        }
    }

    // ------------------------------------------------------------------------
    // PASS 2: 4-Cascade Stabilized Shadow Maps
    // ------------------------------------------------------------------------
    {
        VkViewport svp{0, 0, static_cast<float>(m_shadowRes), static_cast<float>(m_shadowRes), 0.0f, 1.0f};
        VkRect2D ssc{{0, 0}, {m_shadowRes, m_shadowRes}};
        VkClearValue shClear{};
        shClear.depthStencil = {1.0f, 0};

        int maxCascades = (ui.quality.shadowQuality >= 2) ? 4 : ((ui.quality.shadowQuality == 1) ? 3 : 2);
        for (int c = 0; c < maxCascades; ++c) {
            VkRenderPassBeginInfo rpbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            rpbi.renderPass = m_shadowPass;
            rpbi.framebuffer = m_shadowFBs[c];
            rpbi.renderArea = {{0, 0}, {m_shadowRes, m_shadowRes}};
            rpbi.clearValueCount = 1;
            rpbi.pClearValues = &shClear;
            vkCmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);
            vkCmdSetViewport(cmd, 0, 1, &svp);
            vkCmdSetScissor(cmd, 0, 1, &ssc);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_shadowPipe);
            DrawWorldSceneOpaque(cmd, sim, mainFrust, camPos, false, true, &ubo.cascadeViewProj[c], draws, tris);
            vkCmdEndRenderPass(cmd);
        }
    }

    // ------------------------------------------------------------------------
    // PASS 3: Main HDR Opaque Scene (Sky + Terrain + Runway + Props + Aircraft + Debris + Ocean)
    // ------------------------------------------------------------------------
    {
        VkClearValue clears[2] = {};
        clears[0].color = {{0.0f, 0.0f, 0.0f, 1.0f}};
        clears[1].depthStencil = {0.0f, 0}; // Reversed-Z far clear!

        VkRenderPassBeginInfo rpbi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rpbi.renderPass = m_hdrOpaquePass;
        rpbi.framebuffer = m_hdrOpaqueFB;
        rpbi.renderArea = {{0, 0}, m_swapExtent};
        rpbi.clearValueCount = 2;
        rpbi.pClearValues = clears;
        vkCmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport vp{0, 0, static_cast<float>(m_swapExtent.width), static_cast<float>(m_swapExtent.height), 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, m_swapExtent};
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);

        // Sky dome
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_skyPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_skyPipeLayout, 0, 1, &fr.globalDescSet, 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        draws++; tris++;

        // World & aircraft opaque
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_meshPipeLayout, 0, 1, &fr.globalDescSet, 0, nullptr);
        DrawWorldSceneOpaque(cmd, sim, mainFrust, camPos, false, false, nullptr, draws, tris);

        vkCmdEndRenderPass(cmd);
    }

    // ------------------------------------------------------------------------
    // PASS 4: Half-Res Depth Downsample + Volumetric 3D Cumulus Cloud Raymarch
    // ------------------------------------------------------------------------
    int currCloud = m_cloudPingPong;
    {
        VkViewport hvp{0, 0, static_cast<float>(m_halfW), static_cast<float>(m_halfH), 0.0f, 1.0f};
        VkRect2D hsc{{0, 0}, {m_halfW, m_halfH}};

        // 4a. Half-res conservative depth downsample
        VkRenderPassBeginInfo rpD{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rpD.renderPass = m_depthDownPass;
        rpD.framebuffer = m_depthDownFB[currCloud];
        rpD.renderArea = {{0, 0}, {m_halfW, m_halfH}};
        vkCmdBeginRenderPass(cmd, &rpD, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(cmd, 0, 1, &hvp);
        vkCmdSetScissor(cmd, 0, 1, &hsc);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_depthDownPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_singlePostLayout, 0, 1, &fr.globalDescSet, 0, nullptr);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_singlePostLayout, 1, 1, &m_sceneDepthOnlyDesc, 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRenderPass(cmd);

        // 4b. Volumetric 3D Cumulus Clouds with Beer-Powder & Temporal Filter
        VkRenderPassBeginInfo rpC{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rpC.renderPass = m_cloudPass;
        rpC.framebuffer = m_cloudFB[currCloud];
        rpC.renderArea = {{0, 0}, {m_halfW, m_halfH}};
        vkCmdBeginRenderPass(cmd, &rpC, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdSetViewport(cmd, 0, 1, &hvp);
        vkCmdSetScissor(cmd, 0, 1, &hsc);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudPipeLayout, 0, 1, &fr.globalDescSet, 0, nullptr);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudPipeLayout, 1, 1, &m_cloudPassDesc[currCloud], 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        draws++;
        vkCmdEndRenderPass(cmd);
    }

    // ------------------------------------------------------------------------
    // PASS 5: Bilateral Depth-Aware Cloud Composite + Transparent Effects (Canopy, Props, Decals, Ripples, Tracers, Smoke/Fire)
    // ------------------------------------------------------------------------
    {
        VkRenderPassBeginInfo rpT{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rpT.renderPass = m_hdrTransPass;
        rpT.framebuffer = m_hdrTransFB;
        rpT.renderArea = {{0, 0}, m_swapExtent};
        vkCmdBeginRenderPass(cmd, &rpT, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport vp{0, 0, static_cast<float>(m_swapExtent.width), static_cast<float>(m_swapExtent.height), 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, m_swapExtent};
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);

        // 5a. Composite volumetric 3D clouds cleanly over HDR scene!
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudCompPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudPipeLayout, 0, 1, &fr.globalDescSet, 0, nullptr);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_cloudPipeLayout, 1, 1, &m_cloudCompDesc[currCloud], 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        draws++;

        // 5b. Transparent Aircraft Canopy Glass & Swept High-RPM Propeller Disks
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_transPipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_transPipeLayout, 0, 1, &fr.globalDescSet, 0, nullptr);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_transPipeLayout, 1, 1, &m_sceneDepthOnlyDesc, 0, nullptr);
        for (const auto& ac : sim.GetAircraft()) {
            if (!ac.active) continue;
            DrawAircraft(cmd, ac, sim.RenderAlpha(), camPos, false, true, nullptr, draws, tris);
        }

        // 5c. Dynamic Transparent Batches (Decals, Water Ripples, Tracers, Muzzle Flashes, Sorted Particles)
        if (!m_cpuTransDraws.empty()) {
            VkDeviceSize off = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &fr.dynTransVB.buffer, &off);
            bool curAdd = false;
            for (const auto& b : m_cpuTransDraws) {
                if (b.vertCount == 0) continue;
                if (b.additive != curAdd) {
                    curAdd = b.additive;
                    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, curAdd ? m_transAddPipe : m_transPipe);
                }
                MeshPushConstants pc{Mat4::Identity(), {1, 1, 1, 1},
                                     {static_cast<float>(b.mode), b.paramY, b.softDepth, 0.0f}};
                vkCmdPushConstants(cmd, m_transPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(pc), &pc);
                vkCmdDraw(cmd, b.vertCount, 1, b.firstVert, 0);
                draws++;
                tris += b.vertCount / 3;
            }
        }

        vkCmdEndRenderPass(cmd);
    }

    // ------------------------------------------------------------------------
    // PASS 6: Quarter-Res Restrained HDR Bloom Pyramid (Extract -> BlurH -> BlurV)
    // ------------------------------------------------------------------------
    {
        VkViewport bvp{0, 0, static_cast<float>(m_bloomW), static_cast<float>(m_bloomH), 0.0f, 1.0f};
        VkRect2D bsc{{0, 0}, {m_bloomW, m_bloomH}};

        auto RunBloomStep = [&](VkFramebuffer fb, VkPipeline pipe, VkDescriptorSet texSet, Vec4 pcVec) {
            VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
            rp.renderPass = m_bloomPass; rp.framebuffer = fb; rp.renderArea = {{0, 0}, {m_bloomW, m_bloomH}};
            vkCmdBeginRenderPass(cmd, &rp, VK_SUBPASS_CONTENTS_INLINE);
            vkCmdSetViewport(cmd, 0, 1, &bvp);
            vkCmdSetScissor(cmd, 0, 1, &bsc);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_singlePostLayout, 0, 1, &fr.globalDescSet, 0, nullptr);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_singlePostLayout, 1, 1, &texSet, 0, nullptr);
            vkCmdPushConstants(cmd, m_singlePostLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Vec4), &pcVec);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRenderPass(cmd);
        };

        RunBloomStep(m_bloomFB[0], m_bloomBrightPipe, m_hdrColorOnlyDesc, {0, 0, 0, 0});
        RunBloomStep(m_bloomFB[1], m_bloomBlurPipe,   m_bloomOnlyDesc[0], {1, 0, 0, 0});
        RunBloomStep(m_bloomFB[0], m_bloomBlurPipe,   m_bloomOnlyDesc[1], {0, 1, 0, 0});
    }

    // ------------------------------------------------------------------------
    // PASS 7: Final Post-Process (ACES + Bloom + Lens Flares + FXAA) + Crisp 2D HUD!
    // ------------------------------------------------------------------------
    {
        VkRenderPassBeginInfo rpF{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rpF.renderPass = m_finalPass;
        rpF.framebuffer = m_finalFBs[imgIdx];
        rpF.renderArea = {{0, 0}, m_swapExtent};
        vkCmdBeginRenderPass(cmd, &rpF, VK_SUBPASS_CONTENTS_INLINE);

        VkViewport vp{0, 0, static_cast<float>(m_swapExtent.width), static_cast<float>(m_swapExtent.height), 0.0f, 1.0f};
        VkRect2D sc{{0, 0}, m_swapExtent};
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);

        // 7a. Tone map, bloom, sun flares & FXAA
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_postComposePipe);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_postComposeLayout, 0, 1, &fr.globalDescSet, 0, nullptr);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_postComposeLayout, 1, 1, &m_postComposeDesc[currCloud], 0, nullptr);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        draws++;

        // 7b. Crisp post-tonemap 2D HUD & custom aviation font
        const auto& hudBatches = m_hudBuilder.Batches();
        if (!hudBatches.empty()) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_hudPipe);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_hudPipeLayout, 0, 1, &m_fontDescSet, 0, nullptr);
            VkDeviceSize off = 0;
            vkCmdBindVertexBuffers(cmd, 0, 1, &fr.dynHudVB.buffer, &off);
            for (const auto& hb : hudBatches) {
                if (hb.vertexCount == 0 || hb.firstVertex + hb.vertexCount > 65536) continue;
                Vec4 hudPC{1.0f / static_cast<float>(m_swapExtent.width),
                           1.0f / static_cast<float>(m_swapExtent.height),
                           hb.useFontTex ? 1.0f : 0.0f, 0.0f};
                vkCmdPushConstants(cmd, m_hudPipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(hudPC), &hudPC);
                vkCmdDraw(cmd, hb.vertexCount, 1, hb.firstVertex, 0);
                draws++;
                tris += hb.vertexCount / 3;
            }
        }

        vkCmdEndRenderPass(cmd);
    }

    if (m_timestampsSupported) {
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, fr.queryPool, 1);
    }
    vkEndCommandBuffer(cmd);

    // Submit (signal per-swapchain-image semaphore to guarantee safe reuse across presentation!)
    VkSemaphore renderDoneSem = m_swapRenderDoneSems[imgIdx];
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.waitSemaphoreCount = 1; si.pWaitSemaphores = &fr.imgAvailSem; si.pWaitDstStageMask = &waitStage;
    si.commandBufferCount = 1; si.pCommandBuffers = &cmd;
    si.signalSemaphoreCount = 1; si.pSignalSemaphores = &renderDoneSem;
    if (vkQueueSubmit(m_gfxQueue, 1, &si, fr.inFlightFence) != VK_SUCCESS) return false;

    // Optional lossless screenshot readback ONLY when --captures requests this exact frame (never in normal play/benchmark!)
    if (outCaptureBGRA && outCaptureW && outCaptureH) {
        vkWaitForFences(m_device, 1, &fr.inFlightFence, VK_TRUE, UINT64_MAX);
        ReadbackSwapchainImage(imgIdx, *outCaptureBGRA, *outCaptureW, *outCaptureH);
    }

    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &renderDoneSem;
    pi.swapchainCount = 1; pi.pSwapchains = &m_swapchain;
    pi.pImageIndices = &imgIdx;
    VkResult presRes = vkQueuePresentKHR(m_presentQueue, &pi);
    if (presRes == VK_ERROR_OUT_OF_DATE_KHR || presRes == VK_SUBOPTIMAL_KHR) {
        m_needResize = true;
    }

    ioPerf.drawCalls = draws;
    ioPerf.visibleTriangles = tris;
    ioPerf.presentModeName = m_presentModeName;

    m_prevViewProj = ubo.viewProj;
    m_historyResetPending = false;
    m_cloudPingPong = 1 - m_cloudPingPong;
    m_currentFrame = (m_currentFrame + 1) % kFramesInFlight;
    m_frameCounter++;
    return true;
}

} // namespace bw
