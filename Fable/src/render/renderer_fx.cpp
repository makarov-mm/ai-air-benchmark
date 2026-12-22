// BREAKWATER - renderer: particles, tracers, the transparent pass, volumetric clouds, the environment cube
// and post-processing (bloom, eye adaptation, tone mapping, lens flares).
#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/util.h"
#include "render/renderer_internal.h"
#include "render/textures.h"

namespace bw {

namespace {
const VkShaderStageFlags kVF = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

// Cube map faces in Vulkan order (+X, -X, +Y, -Y, +Z, -Z): image right, image up and view direction.
const Vec3 kFaceRight[6] = {{0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {1, 0, 0}, {1, 0, 0}, {-1, 0, 0}};
const Vec3 kFaceUp[6] = {{0, 1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
const Vec3 kFaceForward[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
} // namespace

// ---------------------------------------------------------------------------------------------------
// Particles and tracers
// ---------------------------------------------------------------------------------------------------
void Renderer::gatherParticles(FrameContext& fc, const FrameInput& in) {
    fc.particleCount = 0;
    fc.tracerCount = 0;
    const Sim* sim = in.sim;
    if (!sim) return;
    struct Item { float key; ParticleGpu gpu; };
    static std::vector<Item> items; // reused between frames to avoid allocations
    items.clear();
    float back = (1.0f - in.alpha) * kPhysicsDt;
    for (const Particle& p : sim->particles) {
        if (!p.active) continue;
        float t = saturate(p.age / maxf(p.life, 1e-3f));
        Vec3 pos = p.pos - p.vel * back;
        Vec3 rel = pos - fc.camPos;
        float size = lerpf(p.size0, p.size1, t);
        float depth = dot(rel, fc.camFwd);
        if (depth < -size || depth > 30000.0f) continue;
        if (!frustumIntersectsSphere(fc.frustum, rel, size * 1.5f)) continue;
        ParticleGpu g{};
        g.x = rel.x; g.y = rel.y; g.z = rel.z; g.size = size;
        g.r = p.r; g.g = p.g; g.b = p.b;
        g.rot = p.rot;
        g.heat = 0.0f;
        g.soft = size * 0.5f;
        float fade = smoothstep(0.0f, 0.07f, t) * (1.0f - smoothstep(0.4f, 1.0f, t));
        switch (p.type) {
            case ParticleType::SmokeLight:
            case ParticleType::SmokeDark:
            case ParticleType::SmokeWhite:
                g.cell = static_cast<float>(CellSmoke0 + (p.variant & 3));
                g.a = p.alpha * fade;
                break;
            case ParticleType::TireSmoke:
                g.cell = static_cast<float>(CellSmoke0 + (p.variant & 3));
                g.a = p.alpha * smoothstep(0.0f, 0.1f, t) * (1.0f - smoothstep(0.25f, 1.0f, t));
                break;
            case ParticleType::Dust:
                g.cell = static_cast<float>(CellDust);
                g.a = p.alpha * fade;
                break;
            case ParticleType::Fire:
                g.cell = static_cast<float>(CellFlame0 + (p.variant & 1));
                g.a = p.alpha * smoothstep(0.0f, 0.1f, t) * (1.0f - t);
                g.heat = maxf(p.heat, 1.0f) * (1.0f - t * 0.6f);
                break;
            case ParticleType::Flash:
                g.cell = static_cast<float>((p.variant & 1) ? CellStar : CellGlow);
                g.a = p.alpha * sqr(1.0f - t);
                g.heat = maxf(p.heat, 2.0f);
                g.size = size * 0.55f;
                g.soft = size * 0.25f;
                break;
            case ParticleType::Spark:
                g.cell = static_cast<float>(CellGlow);
                g.a = p.alpha * (1.0f - t * t);
                g.heat = maxf(p.heat, 1.5f) * (1.0f - 0.7f * t);
                g.soft = 0.0f;
                break;
            case ParticleType::Spray:
                g.cell = static_cast<float>(CellSpray);
                g.a = p.alpha * smoothstep(0.0f, 0.05f, t) * (1.0f - smoothstep(0.45f, 1.0f, t));
                break;
            case ParticleType::Foam:
                g.cell = static_cast<float>(CellFoam);
                g.a = p.alpha * smoothstep(0.0f, 0.05f, t) * (1.0f - smoothstep(0.5f, 1.0f, t));
                break;
            case ParticleType::Shard:
                g.cell = static_cast<float>(CellShard0 + (p.variant & 1));
                g.a = p.alpha * (1.0f - smoothstep(0.85f, 1.0f, t));
                g.soft = 0.0f;
                break;
            case ParticleType::Casing:
                g.cell = static_cast<float>(CellCasing);
                g.a = p.alpha * (1.0f - smoothstep(0.85f, 1.0f, t));
                g.soft = 0.0f;
                break;
            case ParticleType::Fireball: {
                g.cell = static_cast<float>(CellFireball);
                g.a = p.alpha * smoothstep(0.0f, 0.04f, t) * (1.0f - smoothstep(0.55f, 1.0f, t));
                float cool = smoothstep(0.05f, 0.5f, t);
                g.heat = maxf(p.heat, 2.0f) * (1.0f - cool);
                // The fireball turns into dark smoke as it cools.
                g.r = lerpf(p.r, 0.035f, cool); g.g = lerpf(p.g, 0.033f, cool); g.b = lerpf(p.b, 0.03f, cool);
                break;
            }
            default:
                g.cell = static_cast<float>(CellSmoke0);
                g.a = p.alpha * fade;
                break;
        }
        if (g.a <= 0.003f) continue;
        items.push_back({depth, g});
    }
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.key > b.key; });
    ParticleGpu* out = static_cast<ParticleGpu*>(fc.fr->particles.mapped);
    uint32_t count = static_cast<uint32_t>(std::min(items.size(), static_cast<size_t>(kMaxParticles)));
    for (uint32_t i = 0; i < count; ++i) out[i] = items[i].gpu;
    fc.particleCount = count;
    m_stats.particles = count;

    // Tracers: glowing streaks along the path of every tracer round, and rocket motor flames.
    TracerGpu* tr = static_cast<TracerGpu*>(fc.fr->tracers.mapped);
    uint32_t tc = 0;
    float pixelAngle = 2.0f * std::tan(fc.fovY * 0.5f) / static_cast<float>(m_gpu->swapExtent.height);
    for (const Bullet& b : sim->bullets) {
        if (!b.active || !b.tracer || tc >= kMaxTracers) continue;
        Vec3 head = lerp(b.prevPos, b.pos, in.alpha);
        float speed = length(b.vel);
        if (speed < 1.0f) continue;
        Vec3 dir = b.vel / speed;
        float len = minf(speed * 0.032f, maxf(b.age * speed - 2.0f, 0.5f));
        Vec3 tail = head - dir * len;
        Vec3 rel = head - fc.camPos;
        float dist = length(rel);
        if (dot(rel, fc.camFwd) < -30.0f) continue;
        float width = maxf(0.06f, dist * pixelAngle * 2.1f);
        float glow = 30.0f * minf(1.0f, 0.06f / width * 2.0f + 0.32f);
        bool own = b.owner == 0;
        tr[tc++] = {tail.x - fc.camPos.x, tail.y - fc.camPos.y, tail.z - fc.camPos.z, width, rel.x, rel.y, rel.z, glow,
                    1.0f, own ? 0.80f : 0.42f, own ? 0.32f : 0.16f, 1.0f};
    }
    for (const Rocket& r : sim->rockets) {
        if (!r.active || tc >= kMaxTracers || r.age > kRocketBurnTime) continue;
        Vec3 pos = lerp(r.prevPos, r.pos, in.alpha);
        Vec3 dir = normalizeOr(r.dir, Vec3{0, 0, -1});
        // The flame trails behind the rocket: the bright end sits at the nozzle.
        Vec3 nozzle = pos - dir * 0.65f - fc.camPos, end = pos - dir * 4.2f - fc.camPos;
        float flick = 0.8f + 0.2f * std::sin(fc.time * 90.0f + static_cast<float>(r.seed & 255u));
        tr[tc++] = {end.x, end.y, end.z, 0.22f, nozzle.x, nozzle.y, nozzle.z, 34.0f * flick, 1.0f, 0.66f, 0.28f, 1.0f};
    }
    fc.tracerCount = tc;
}

void Renderer::passTransparent(FrameContext& fc, const FrameInput& in) {
    VkCommandBuffer cmd = fc.cmd;
    uint32_t w = m_gpu->swapExtent.width, h = m_gpu->swapExtent.height;
    m_gpu->transition(cmd, m_sceneDepth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    VkRenderingAttachmentInfo ca = colorAttachment(m_sceneColor.view, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 1);
    VkRenderingAttachmentInfo da = depthAttachment(m_sceneDepth.view, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_NONE, 0.0f, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    beginPass(cmd, {ca}, &da, w, h);
    if (in.showWorld) {
        drawAircraftList(fc, false, -1, true);
        VkDescriptorSet sets[2] = {m_setGlobal, m_setParticles};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plGlobalTex2, 0, 2, sets, 1, &fc.uboMain);
        VkDeviceSize off = 0;
        if (fc.particleCount > 0) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeParticle);
            vkCmdBindVertexBuffers(cmd, 0, 1, &fc.fr->particles.buffer, &off);
            vkCmdDraw(cmd, 6, fc.particleCount, 0, 0);
            m_stats.drawCalls++;
        }
        if (fc.tracerCount > 0) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeTracer);
            vkCmdBindVertexBuffers(cmd, 0, 1, &fc.fr->tracers.buffer, &off);
            vkCmdDraw(cmd, 6, fc.tracerCount, 0, 0);
            m_stats.drawCalls++;
        }
    }
    vkCmdEndRendering(cmd);
}

// ---------------------------------------------------------------------------------------------------
// Volumetric clouds: finite-step density sampling at reduced resolution, then temporal accumulation
// ---------------------------------------------------------------------------------------------------
void Renderer::passClouds(FrameContext& fc) {
    VkCommandBuffer cmd = fc.cmd;
    // 1. Density sampling along the view direction.
    m_gpu->transition(cmd, m_cloudRaw, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    m_gpu->transition(cmd, m_cloudRawDepth, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    {
        VkRenderingAttachmentInfo c0 = colorAttachment(m_cloudRaw.view, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 1);
        VkRenderingAttachmentInfo c1 = colorAttachment(m_cloudRawDepth.view, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 0);
        beginPass(cmd, {c0, c1}, nullptr, m_cloudW, m_cloudH);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeClouds);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plGlobal, 0, 1, &m_setGlobal, 1, &fc.uboMain);
        float pc[4] = {static_cast<float>(m_cloudW), static_cast<float>(m_cloudH), static_cast<float>(m_frameIndex % 1024), 0.0f};
        vkCmdPushConstants(cmd, m_plGlobal, kVF, 0, sizeof(pc), pc);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
    }
    m_gpu->transition(cmd, m_cloudRaw, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m_gpu->transition(cmd, m_cloudRawDepth, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    // 2. Temporal accumulation into the output targets.
    m_gpu->transition(cmd, m_cloudOut, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    m_gpu->transition(cmd, m_cloudOutDepth, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    {
        VkRenderingAttachmentInfo c0 = colorAttachment(m_cloudOut.view, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 1);
        VkRenderingAttachmentInfo c1 = colorAttachment(m_cloudOutDepth.view, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 0);
        beginPass(cmd, {c0, c1}, nullptr, m_cloudW, m_cloudH);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeCloudTemporal);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plCloudTemporal, 0, 1, &m_setCloudTemporal, 1, &fc.uboMain);
        // After the history has been rejected (camera cut, restart, resize) the first frames form a plain
        // running mean, which settles much faster than the steady-state blend factor would.
        if (!m_historyValid) m_historyFrames = 0;
        float blend = m_historyValid ? maxf(0.14f, 1.0f / static_cast<float>(m_historyFrames + 1)) : 1.0f;
        float pc[4] = {blend, 1.0f / static_cast<float>(m_cloudW), 1.0f / static_cast<float>(m_cloudH), 0.0f};
        vkCmdPushConstants(cmd, m_plCloudTemporal, kVF, 0, sizeof(pc), pc);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
    }
    // 3. Keep a copy as the history of the next frame.
    m_gpu->transition(cmd, m_cloudOut, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    m_gpu->transition(cmd, m_cloudOutDepth, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    m_gpu->transition(cmd, m_cloudPrev, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    m_gpu->transition(cmd, m_cloudPrevDepth, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkImageCopy region{};
    region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.extent = {m_cloudW, m_cloudH, 1};
    vkCmdCopyImage(cmd, m_cloudOut.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_cloudPrev.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    vkCmdCopyImage(cmd, m_cloudOutDepth.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m_cloudPrevDepth.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    m_gpu->transition(cmd, m_cloudOut, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m_gpu->transition(cmd, m_cloudOutDepth, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m_gpu->transition(cmd, m_cloudPrev, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m_gpu->transition(cmd, m_cloudPrevDepth, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m_historyValid = true;
    if (m_historyFrames < 1000u) ++m_historyFrames;
}

// ---------------------------------------------------------------------------------------------------
// Environment cube: one face per frame (all six after a restart), then mip chain and roughness filtering
// ---------------------------------------------------------------------------------------------------
void Renderer::passEnvironment(FrameContext& fc, const FrameInput& in) {
    VkCommandBuffer cmd = fc.cmd;
    if (in.fullEnvRefresh) m_envFacesPending = 6;
    // Reflection quality: one cube face every frame (high), every second frame (medium) or every fourth (low).
    ++m_envFrameCounter;
    int interval = m_options.reflectionLevel() >= 2 ? 1 : (m_options.reflectionLevel() == 1 ? 2 : 4);
    if (m_envFacesPending == 0 && (m_envFrameCounter % static_cast<uint64_t>(interval)) != 0) return;
    int facesThisFrame = m_envFacesPending > 0 ? 6 : 1;
    for (int n = 0; n < facesThisFrame; ++n) {
        int face = m_envFacesPending > 0 ? n : m_envNextFace;
        // Frame constants for this face.
        FrameUbo u = fc.ubo;
        Mat4 view;
        const Vec3 r = kFaceRight[face], up = kFaceUp[face], f = kFaceForward[face];
        view.m[0] = r.x; view.m[4] = r.y; view.m[8] = r.z;
        view.m[1] = up.x; view.m[5] = up.y; view.m[9] = up.z;
        view.m[2] = -f.x; view.m[6] = -f.y; view.m[10] = -f.z;
        Mat4 proj = mat4PerspectiveReversedZ(kHalfPi, 1.0f, 0.5f);
        u.viewProj = proj * view;
        u.invViewProj = inverse(u.viewProj);
        u.prevViewProj = u.viewProj;
        u.camForward = {f, 0.5f};
        u.viewport = {static_cast<float>(kEnvSize), static_cast<float>(kEnvSize), 1.0f / static_cast<float>(kEnvSize), 1.0f / static_cast<float>(kEnvSize)};
        u.shadowParams.z = 0.0f; // the cascades belong to the main view
        u.misc.y = 0.0f;         // no screen-space cloud layer in the capture
        for (int i = 0; i < 5; ++i) u.occPos[i].w = 0.0f;
        uint32_t offset = pushUbo(fc, &u, sizeof(FrameUbo));
        uint32_t viewIndex = static_cast<uint32_t>(face); // mip 0
        VkRenderingAttachmentInfo ca = colorAttachment(m_envCapture.subViews[viewIndex], VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 1, VK_IMAGE_LAYOUT_GENERAL);
        VkRenderingAttachmentInfo da = depthAttachment(m_envDepth.view, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE, 0.0f);
        beginPass(cmd, {ca}, &da, kEnvSize, kEnvSize);
        drawWorldGeometry(fc, offset, true);
        vkCmdEndRendering(cmd);
        // Mip chain of this face.
        int32_t size = static_cast<int32_t>(kEnvSize);
        for (uint32_t mip = 1; mip < kEnvMips; ++mip) {
            VkImageBlit blit{};
            blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip - 1, static_cast<uint32_t>(face), 1};
            blit.srcOffsets[1] = {size, size, 1};
            blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, static_cast<uint32_t>(face), 1};
            blit.dstOffsets[1] = {std::max(size / 2, 1), std::max(size / 2, 1), 1};
            // The mip being read and the mip being written are different subresources of the same image.
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
            mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dep.memoryBarrierCount = 1;
            dep.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cmd, &dep);
            vkCmdBlitImage(cmd, m_envCapture.image, VK_IMAGE_LAYOUT_GENERAL, m_envCapture.image, VK_IMAGE_LAYOUT_GENERAL, 1, &blit, VK_FILTER_LINEAR);
            size = std::max(size / 2, 1);
        }
        if (m_envFacesPending == 0) m_envNextFace = (m_envNextFace + 1) % 6;
    }
    // Roughness filtering into the cube that the scene samples. After a full refresh all faces are filtered,
    // otherwise only the face that was just rendered (the others still hold their previous result).
    {
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cmd, &dep);
    }
    int lastFace = (m_envNextFace + 5) % 6;
    for (int face = 0; face < 6; ++face) {
        if (m_envFacesPending == 0 && face != lastFace) continue;
        uint32_t size = kEnvSize;
        for (uint32_t mip = 0; mip < kEnvMips; ++mip) {
            VkRenderingAttachmentInfo ca = colorAttachment(m_envFiltered.subViews[mip * 6 + static_cast<uint32_t>(face)], VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE,
                                                           0, 0, 0, 1, VK_IMAGE_LAYOUT_GENERAL);
            beginPass(cmd, {ca}, nullptr, size, size);
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeEnvFilter);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plTex1, 0, 1, &m_setEnvFilter, 0, nullptr);
            float pc[16] = {kFaceRight[face].x, kFaceRight[face].y, kFaceRight[face].z, static_cast<float>(mip),
                            kFaceUp[face].x, kFaceUp[face].y, kFaceUp[face].z, static_cast<float>(size),
                            kFaceForward[face].x, kFaceForward[face].y, kFaceForward[face].z, 0.0f,
                            0.0f, 0.0f, 0.0f, 0.0f};
            vkCmdPushConstants(cmd, m_plTex1, kVF, 0, sizeof(pc), pc);
            vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRendering(cmd);
            size = std::max(size / 2, 1u);
        }
    }
    {
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cmd, &dep);
    }
    m_envFacesPending = 0;
}

// ---------------------------------------------------------------------------------------------------
// Post-processing
// ---------------------------------------------------------------------------------------------------
void Renderer::passPost(FrameContext& fc, const FrameInput& in) {
    VkCommandBuffer cmd = fc.cmd;
    uint32_t w = m_gpu->swapExtent.width, h = m_gpu->swapExtent.height;
    m_gpu->transition(cmd, m_sceneColor, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m_gpu->transition(cmd, m_sceneDepth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);

    // --- Bloom: progressive downsample, then additive upsample ---
    for (int i = 0; i < m_bloomLevels; ++i) {
        GpuImage& dst = m_bloom[static_cast<size_t>(i)];
        m_gpu->transition(cmd, dst, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo ca = colorAttachment(dst.view, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 1);
        beginPass(cmd, {ca}, nullptr, dst.width, dst.height);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeBloomDown);
        VkDescriptorSet src = i == 0 ? m_setSceneColor : m_setBloom[static_cast<size_t>(i - 1)];
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plTex1, 0, 1, &src, 0, nullptr);
        float sw = i == 0 ? static_cast<float>(w) : static_cast<float>(m_bloom[static_cast<size_t>(i - 1)].width);
        float sh = i == 0 ? static_cast<float>(h) : static_cast<float>(m_bloom[static_cast<size_t>(i - 1)].height);
        float pc[4] = {1.0f / sw, 1.0f / sh, i == 0 ? 1.0f : 0.0f, 0.0f};
        vkCmdPushConstants(cmd, m_plTex1, kVF, 0, sizeof(pc), pc);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        m_gpu->transition(cmd, dst, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    for (int i = m_bloomLevels - 2; i >= 0; --i) {
        GpuImage& dst = m_bloom[static_cast<size_t>(i)];
        GpuImage& srcImg = m_bloom[static_cast<size_t>(i + 1)];
        m_gpu->transition(cmd, dst, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo ca = colorAttachment(dst.view, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 1);
        beginPass(cmd, {ca}, nullptr, dst.width, dst.height);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeBloomUp);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plTex1, 0, 1, &m_setBloom[static_cast<size_t>(i + 1)], 0, nullptr);
        float pc[4] = {1.0f / static_cast<float>(srcImg.width), 1.0f / static_cast<float>(srcImg.height), 0.0f, 0.0f};
        vkCmdPushConstants(cmd, m_plTex1, kVF, 0, sizeof(pc), pc);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        m_gpu->transition(cmd, dst, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }

    // --- Eye adaptation: the average scene luminance is blended into a 1 x 1 target over time ---
    {
        m_gpu->transition(cmd, m_luminance, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo ca = colorAttachment(m_luminance.view, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 1);
        beginPass(cmd, {ca}, nullptr, 1, 1);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeLuminance);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plTex1, 0, 1, &m_setLuminance, 0, nullptr);
        float blend = (!m_luminanceValid || in.cameraCut) ? 1.0f : 1.0f - std::exp(-clampf(in.frameDt, 0.0f, 0.25f) * 1.8f);
        float pc[4] = {blend, static_cast<float>(m_frameIndex % 16), 0.0f, 0.0f};
        vkCmdPushConstants(cmd, m_plTex1, kVF, 0, sizeof(pc), pc);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        m_gpu->transition(cmd, m_luminance, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        m_luminanceValid = true;
    }

    // --- Tone mapping to the swapchain, then lens flares ---
    m_gpu->barrier(cmd, m_gpu->swapImages[fc.swapIndex], VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, 1, 0, 1);
    VkRenderingAttachmentInfo ca = colorAttachment(m_gpu->swapViews[fc.swapIndex], VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE, 0, 0, 0, 1);
    beginPass(cmd, {ca}, nullptr, w, h);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeTonemap);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plTex3, 0, 1, &m_setTonemap, 0, nullptr);
    {
        float pc[4] = {in.showWorld ? 0.055f : 0.0f, 0.20f, 0.22f, static_cast<float>(m_bloomLevels)};
        vkCmdPushConstants(cmd, m_plTex3, kVF, 0, sizeof(pc), pc);
        vkCmdDraw(cmd, 3, 1, 0, 0);
    }
    // Lens flares: only while the sun is in front of the camera.
    Vec3 sun = sunDirection();
    Vec4 clip = fc.viewProj * Vec4{sun, 0.0f};
    if (in.showWorld && clip.w > 1e-4f && m_options.quality >= 1) {
        float sx = clip.x / clip.w, sy = clip.y / clip.w;
        if (absf(sx) < 1.25f && absf(sy) < 1.25f) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeFlare);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plTex3, 0, 1, &m_setFlare, 0, nullptr);
            float edge = (1.0f - smoothstep(0.85f, 1.25f, absf(sx))) * (1.0f - smoothstep(0.85f, 1.25f, absf(sy)));
            struct Sprite { float along, sizeX, sizeY, r, g, b, strength, kind; };
            const Sprite sprites[] = {
                {1.0f, 0.60f, 0.60f, 1.0f, 0.84f, 0.62f, 0.34f, 0.0f},   // glow
                {1.0f, 1.70f, 0.045f, 1.0f, 0.80f, 0.60f, 0.20f, 1.0f},  // horizontal streak
                {0.55f, 0.070f, 0.070f, 0.50f, 0.85f, 0.55f, 0.07f, 2.0f},
                {0.22f, 0.045f, 0.045f, 0.95f, 0.70f, 0.40f, 0.08f, 2.0f},
                {-0.28f, 0.110f, 0.110f, 0.45f, 0.60f, 1.00f, 0.05f, 3.0f},
                {-0.62f, 0.060f, 0.060f, 1.00f, 0.55f, 0.35f, 0.07f, 2.0f},
                {-1.05f, 0.200f, 0.200f, 0.55f, 0.80f, 0.95f, 0.035f, 3.0f},
                {-1.50f, 0.090f, 0.090f, 0.85f, 0.95f, 0.60f, 0.045f, 2.0f},
            };
            for (const Sprite& s : sprites) {
                float pc[12] = {sx, sy, sx * s.along, sy * s.along, s.sizeX / fc.aspect, s.sizeY, s.strength * edge, s.kind, s.r, s.g, s.b, fc.aspect};
                vkCmdPushConstants(cmd, m_plTex3, kVF, 0, sizeof(pc), pc);
                vkCmdDraw(cmd, 6, 1, 0, 0);
            }
        }
    }
    vkCmdEndRendering(cmd);
}

} // namespace bw
