// BREAKWATER - renderer: aircraft, detached airframe sections and damage decals.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/util.h"
#include "render/renderer_internal.h"

namespace bw {

namespace {
const VkShaderStageFlags kVF = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

float linearToSrgb(float v) {
    v = clampf(v, 0.0f, 1.0f);
    return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}
} // namespace

bool Renderer::createModels() {
    MeshData mesh;
    double t0 = nowSeconds();
    uint8_t srgbLut[256];
    for (int i = 0; i < 256; ++i) srgbLut[i] = static_cast<uint8_t>(linearToSrgb(static_cast<float>(i) / 255.0f) * 255.0f + 0.5f);
    for (int t = 0; t < 3; ++t) {
        PaintAtlas atlas;
        int size = t == 0 ? 2048 : 1024;
        if (m_options.quality == 0) size /= 2;
        buildAircraftModel(static_cast<AircraftType>(t), size, m_models[static_cast<size_t>(t)], mesh, atlas);
        // The paint was computed in linear light; store the color with the sRGB curve for precision in the darks.
        for (size_t i = 0; i < atlas.albedo.size(); i += 4) {
            atlas.albedo[i + 0] = srgbLut[atlas.albedo[i + 0]];
            atlas.albedo[i + 1] = srgbLut[atlas.albedo[i + 1]];
            atlas.albedo[i + 2] = srgbLut[atlas.albedo[i + 2]];
        }
        for (int k = 0; k < 2; ++k) {
            GpuImage& img = k == 0 ? m_texPaint[static_cast<size_t>(t)] : m_texPaintNormal[static_cast<size_t>(t)];
            ImageDesc d;
            d.width = d.height = static_cast<uint32_t>(size);
            d.mips = 1;
            for (int s = size; s > 1; s /= 2) d.mips++;
            d.format = k == 0 ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
            d.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            const std::vector<uint8_t>& px = k == 0 ? atlas.albedo : atlas.normal;
            if (!m_gpu->createImage(d, img) || !m_gpu->uploadImage(img, px.data(), px.size(), true)) return false;
        }
        const AircraftModel& m = m_models[static_cast<size_t>(t)];
        logInfo("Aircraft model %s: %u / %u / %u triangles (three levels of detail), %d px atlas.", aircraftSpec(static_cast<AircraftType>(t)).name,
                m.lods[0].triangles, m.lods[1].triangles, m.lods[2].triangles, size);
    }
    if (!uploadMesh(mesh, m_aircraftVb, m_aircraftIb)) return false;
    logInfo("Aircraft models built in %.2f s.", nowSeconds() - t0);
    return true;
}

void Renderer::gatherAircraft(FrameContext& fc, const FrameInput& in) {
    fc.aircraft.clear();
    const Sim* sim = in.sim;
    if (!sim) return;
    PartBlock block;
    Mat4 local[kMaxModelParts];
    auto addDraw = [&](const AircraftModel& model, int type, Vec3 pos, float radius, int lodBias) {
        FrameContext::AircraftDraw d;
        d.type = type;
        d.rel = pos - fc.camPos;
        d.radius = radius;
        d.distance = length(d.rel);
        // Level of detail from the projected size.
        float apparent = d.distance * std::tan(fc.fovY * 0.5f) / 0.577f;
        int lod = apparent < 85.0f ? 0 : (apparent < 480.0f ? 1 : 2);
        lod = std::min(2, lod + lodBias);
        const ModelLod& ml = model.lods[lod];
        const ModelLod& sl = model.lods[std::max(lod, 1)];
        d.firstIndex = ml.opaqueFirst; d.indexCount = ml.opaqueCount;
        d.shadowFirst = sl.opaqueFirst; d.shadowCount = sl.opaqueCount;
        d.glassFirst = ml.glassFirst; d.glassCount = ml.glassCount;
        d.diskFirst = ml.diskFirst; d.diskCount = ml.diskCount;
        d.uboOffset = pushUbo(fc, &block, sizeof(PartBlock));
        fc.aircraft.push_back(d);
    };
    for (int i = 0; i < kMaxAircraft; ++i) {
        const Aircraft& a = sim->aircraft[static_cast<size_t>(i)];
        if (!a.active() || !a.spec) continue;
        int type = static_cast<int>(a.spec->type);
        const AircraftModel& model = m_models[static_cast<size_t>(type)];
        Vec3 pos = lerp(a.prevPos, a.pos, in.alpha);
        Quat rot = nlerp(a.prevRot, a.rot, in.alpha);
        Mat4 body = mat4Compose(pos - fc.camPos, rot);
        aircraftPartMatrices(model, a, fc.time, local);
        for (int p = 0; p < kMaxModelParts; ++p) block.m[p] = body * local[p];
        auto diskAlpha = [&](int e) { return e < a.spec->engineCount ? smoothstep(420.0f, 900.0f, a.engineRpm[e]) * (0.55f + 0.45f * saturate(a.engineRpm[e] / 2400.0f)) : 0.0f; };
        float worst = 1.0f;
        for (int c = 0; c < CompCount; ++c) {
            if (a.spec->integrity[static_cast<size_t>(c)] > 0.0f) worst = minf(worst, componentHealth(a, static_cast<Component>(c)));
        }
        float scorch = saturate(maxf(a.fire, (1.0f - worst) * 0.55f) + (a.state == AircraftState::Wreck ? 0.35f : 0.0f));
        block.info = {diskAlpha(0), diskAlpha(1), scorch, 0.0f};
        block.info2 = {a.gunFlash, hashToUnit(hashU32(static_cast<uint32_t>(i) + 17u)), a.state == AircraftState::Flying ? 1.0f : 0.0f, fc.time};
        addDraw(model, type, pos, model.radius, 0);
    }
    for (const Debris& d : sim->debris) {
        if (!d.active) continue;
        bool airframe = d.kind == DebrisKind::Fuselage || d.kind == DebrisKind::WingL || d.kind == DebrisKind::WingR || d.kind == DebrisKind::Tail ||
                        d.kind == DebrisKind::Propeller || ((d.kind == DebrisKind::Engine0 || d.kind == DebrisKind::Engine1) && d.type == AircraftType::Manta);
        if (!airframe) continue;
        int type = static_cast<int>(d.type);
        const AircraftModel& model = m_models[static_cast<size_t>(type)];
        Vec3 pos = lerp(d.prevPos, d.pos, in.alpha);
        Quat rot = nlerp(d.prevRot, d.rot, in.alpha);
        Mat4 body = mat4Compose(pos - fc.camPos, rot) * mat4Translation(-d.centerOffset);
        debrisPartMatrices(model, d.kind, d.detachedMask, local);
        for (int p = 0; p < kMaxModelParts; ++p) block.m[p] = body * local[p];
        block.info = {0.0f, 0.0f, saturate(0.35f + d.fire * 0.6f + d.smoke * 0.3f), 1.0f};
        block.info2 = {0.0f, hashToUnit(d.seed), 0.0f, fc.time};
        addDraw(model, type, pos, model.radius, length(pos - fc.camPos) > 60.0f ? 1 : 0);
    }
}

void Renderer::drawAircraftList(FrameContext& fc, bool shadow, int cascade, bool transparent) {
    if (fc.aircraft.empty() || !m_aircraftVb.buffer) return;
    VkCommandBuffer cmd = fc.cmd;
    VkDeviceSize off = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &m_aircraftVb.buffer, &off);
    vkCmdBindIndexBuffer(cmd, m_aircraftIb.buffer, 0, VK_INDEX_TYPE_UINT32);
    if (shadow) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeShadowAircraft);
        struct { Mat4 m; Vec4 params; } pc;
        pc.m = fc.cascadeMat[cascade];
        pc.params = {0, 0, 0, 0};
        vkCmdPushConstants(cmd, m_plShadowAircraft, kVF, 0, sizeof(pc), &pc);
        for (const FrameContext::AircraftDraw& d : fc.aircraft) {
            if (length(d.rel - fc.cascadeCenter[cascade]) > fc.cascadeRadius[cascade] + d.radius + 60.0f) continue;
            // Far cascades only need the airframe when it is big on screen or close to the ground.
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plShadowAircraft, 0, 1, &m_setAircraft[static_cast<size_t>(d.type)], 1, &d.uboOffset);
            bool fine = cascade == 0 && d.distance < 60.0f;
            vkCmdDrawIndexed(cmd, fine ? d.indexCount : d.shadowCount, 1, fine ? d.firstIndex : d.shadowFirst, 0, 0);
            m_stats.shadowDraws++;
        }
        return;
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, transparent ? m_pipeAircraftGlass : m_pipeAircraft);
    for (const FrameContext::AircraftDraw& d : fc.aircraft) {
        if (!frustumIntersectsSphere(fc.frustum, d.rel, d.radius)) continue;
        VkDescriptorSet sets[2] = {m_setGlobal, m_setAircraft[static_cast<size_t>(d.type)]};
        uint32_t offsets[2] = {fc.uboMain, d.uboOffset};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plGlobalAircraft, 0, 2, sets, 2, offsets);
        if (!transparent) {
            vkCmdDrawIndexed(cmd, d.indexCount, 1, d.firstIndex, 0, 0);
            m_stats.drawCalls++;
            m_stats.triangles += d.indexCount / 3;
        } else {
            if (d.glassCount > 0) { vkCmdDrawIndexed(cmd, d.glassCount, 1, d.glassFirst, 0, 0); m_stats.drawCalls++; }
            if (d.diskCount > 0) { vkCmdDrawIndexed(cmd, d.diskCount, 1, d.diskFirst, 0, 0); m_stats.drawCalls++; }
        }
    }
    if (!transparent && fc.decalVertexCount > 0) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeDecal);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_plGlobal, 0, 1, &m_setGlobal, 1, &fc.uboMain);
        vkCmdBindVertexBuffers(cmd, 0, 1, &fc.fr->decals.buffer, &off);
        vkCmdDraw(cmd, fc.decalVertexCount, 1, 0, 0);
        m_stats.drawCalls++;
    }
}

void Renderer::gatherDecals(FrameContext& fc, const FrameInput& in) {
    fc.decalVertexCount = 0;
    const Sim* sim = in.sim;
    if (!sim) return;
    DecalVertex* out = static_cast<DecalVertex*>(fc.fr->decals.mapped);
    uint32_t count = 0;
    auto emit = [&](const Mat4& body, const HitDecal& h) {
        if (count + 6 > kMaxDecalVertices) return;
        Vec3 n = normalizeOr(h.localNormal, Vec3{0, 1, 0});
        Vec3 t = anyPerpendicular(n);
        Vec3 b = cross(n, t);
        float size = h.size * (h.kind == DecalKind::Scorch ? 1.0f : 1.6f);
        Vec3 center = h.localPos + n * 0.012f;
        Vec3 corners[4] = {center - t * size - b * size, center + t * size - b * size, center + t * size + b * size, center - t * size + b * size};
        const float uv[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
        const int order[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; ++k) {
            Vec3 p = transformPoint(body, corners[order[k]]);
            out[count++] = {p.x, p.y, p.z, uv[order[k]][0], uv[order[k]][1], static_cast<float>(h.kind), h.seed, 1.0f};
        }
    };
    for (int i = 0; i < kMaxAircraft; ++i) {
        const Aircraft& a = sim->aircraft[static_cast<size_t>(i)];
        if (!a.active()) continue;
        Vec3 pos = lerp(a.prevPos, a.pos, in.alpha);
        if (length(pos - fc.camPos) > 400.0f) continue;
        Mat4 body = mat4Compose(pos - fc.camPos, nlerp(a.prevRot, a.rot, in.alpha));
        for (int k = 0; k < sim->decalCount[static_cast<size_t>(i)]; ++k) {
            const HitDecal& h = sim->decals[static_cast<size_t>(i)][static_cast<size_t>(k)];
            if (a.detached[h.component]) continue;
            emit(body, h);
        }
    }
    for (const Debris& d : sim->debris) {
        if (!d.active || d.decalCount == 0) continue;
        Vec3 pos = lerp(d.prevPos, d.pos, in.alpha);
        if (length(pos - fc.camPos) > 300.0f) continue;
        Mat4 body = mat4Compose(pos - fc.camPos, nlerp(d.prevRot, d.rot, in.alpha)) * mat4Translation(-d.centerOffset);
        for (int k = 0; k < d.decalCount; ++k) emit(body, d.decals[static_cast<size_t>(k)]);
    }
    fc.decalVertexCount = count;
}

} // namespace bw
