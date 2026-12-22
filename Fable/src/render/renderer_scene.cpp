// BREAKWATER - renderer: fixed scenery, trees, movable scenery-format objects and the shadow map pass.
#include <algorithm>
#include <cstring>

#include "core/util.h"
#include "render/renderer_internal.h"
#include "render/scenery_models.h"

namespace bw {

namespace {
const VkShaderStageFlags kVF = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
constexpr float kTreeCellSize = 256.0f;
constexpr float kTreeLod0 = 300.0f, kTreeLod1 = 1100.0f, kTreeLod2 = 7500.0f;

struct StaticPush {
    Mat4 model;
    Vec4 params;
};
} // namespace

bool Renderer::createSceneryGeometry() {
    SceneryBuild build;
    buildScenery(*m_world, build);
    if (!uploadMesh(build.mesh, m_staticVb, m_staticIb)) return false;
    m_staticRanges = build.groups;
    m_windsockRange = build.windsock;
    m_panelRange = build.panel;
    m_rocketRange = build.rocket;
    m_engineBlockRange = build.engineBlock;
    m_windsockPos = build.windsockTop;
    logInfo("Scenery: %zu vertices, %zu triangles in %zu groups.", build.mesh.vertices.size(), build.mesh.indices.size() / 3, build.groups.size());

    // Trees: meshes plus an instance buffer sorted by cell and type.
    MeshData treeMesh;
    buildTreeMeshes(treeMesh, m_treeMesh);
    if (!uploadMesh(treeMesh, m_treeVb, m_treeIb)) return false;
    const std::vector<TreeInstance>& trees = m_world->trees();
    struct Keyed { int cx, cz, type; uint32_t index; };
    std::vector<Keyed> keyed(trees.size());
    for (size_t i = 0; i < trees.size(); ++i) {
        keyed[i] = {static_cast<int>(std::floor(trees[i].pos.x / kTreeCellSize)), static_cast<int>(std::floor(trees[i].pos.z / kTreeCellSize)),
                    trees[i].type, static_cast<uint32_t>(i)};
    }
    std::sort(keyed.begin(), keyed.end(), [](const Keyed& a, const Keyed& b) {
        if (a.cz != b.cz) return a.cz < b.cz;
        if (a.cx != b.cx) return a.cx < b.cx;
        if (a.type != b.type) return a.type < b.type;
        return a.index < b.index;
    });
    std::vector<TreeGpuInstance> inst(trees.size());
    m_treeCells.clear();
    for (size_t i = 0; i < keyed.size(); ++i) {
        const TreeInstance& t = trees[keyed[i].index];
        inst[i] = {t.pos.x, t.pos.y, t.pos.z, t.scale, std::sin(t.yaw), std::cos(t.yaw), static_cast<float>(t.tint) / 255.0f, static_cast<float>(t.type)};
        bool newCell = i == 0 || keyed[i].cx != keyed[i - 1].cx || keyed[i].cz != keyed[i - 1].cz || keyed[i].type != keyed[i - 1].type;
        if (newCell) {
            TreeCell c;
            c.first = static_cast<uint32_t>(i);
            c.type = keyed[i].type;
            m_treeCells.push_back(c);
        }
        m_treeCells.back().count++;
    }
    for (TreeCell& c : m_treeCells) {
        Aabb box;
        for (uint32_t i = c.first; i < c.first + c.count; ++i) box.expand({inst[i].x, inst[i].y, inst[i].z});
        box.hi.y += 16.0f;
        c.center = box.center();
        c.radius = length(box.halfSize()) + 5.0f;
    }
    if (!inst.empty()) {
        if (!m_gpu->createBuffer(inst.size() * sizeof(TreeGpuInstance), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false, m_treeInstanceBuffer)) return false;
        m_gpu->uploadBuffer(m_treeInstanceBuffer, inst.data(), inst.size() * sizeof(TreeGpuInstance));
    }
    logInfo("Trees: %zu instances in %zu cells.", inst.size(), m_treeCells.size());
    return true;
}

void Renderer::gatherTrees(FrameContext& fc) {
    fc.trees.clear();
    uint32_t total = 0;
    for (const TreeCell& c : m_treeCells) {
        Vec3 rel = c.center - fc.camPos;
        float dist = maxf(length(rel) - c.radius * 0.6f, 0.0f);
        if (dist > kTreeLod2) continue;
        FrameContext::TreeDraw d;
        d.firstInstance = c.first;
        d.count = c.count;
        d.lod = dist < kTreeLod0 ? 0 : (dist < kTreeLod1 ? 1 : 2);
        d.rel = rel;
        d.radius = c.radius;
        d.type = c.type;
        d.visible = frustumIntersectsSphere(fc.frustum, rel, c.radius);
        fc.trees.push_back(d);
        if (d.visible) total += c.count;
    }
    m_stats.treeInstances = total;
}

void Renderer::drawTrees(FrameContext& fc, bool shadow, int cascade) {
    if (fc.trees.empty() || !m_treeInstanceBuffer.buffer) return;
    VkCommandBuffer cmd = fc.cmd;
    if (shadow && cascade > 2) return;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, shadow ? m_pipeShadowTree : m_pipeTree);
    VkBuffer vbs[2] = {m_treeVb.buffer, m_treeInstanceBuffer.buffer};
    VkDeviceSize offs[2] = {0, 0};
    vkCmdBindVertexBuffers(cmd, 0, 2, vbs, offs);
    vkCmdBindIndexBuffer(cmd, m_treeIb.buffer, 0, VK_INDEX_TYPE_UINT32);
    if (shadow) {
        StaticPush pc;
        pc.model = fc.cascadeMat[cascade] * mat4Translation(-fc.camPos);
        pc.params = {fc.time, 0.0f, 0.0f, 0.0f};
        vkCmdPushConstants(cmd, m_plShadow, kVF, 0, sizeof(pc), &pc);
    } else {
        float params[4] = {fc.time, 0.0f, 0.0f, 0.0f};
        vkCmdPushConstants(cmd, m_plGlobal, kVF, 0, sizeof(params), params);
    }
    for (const FrameContext::TreeDraw& d : fc.trees) {
        int lod = d.lod;
        if (shadow) {
            if (length(d.rel - fc.cascadeCenter[cascade]) > fc.cascadeRadius[cascade] + d.radius + 40.0f) continue;
            lod = cascade < 2 ? std::max(lod, 1) : 2;
            if (cascade == 2 && d.lod == 2 && length(d.rel) > 900.0f) continue;
        } else if (!d.visible) {
            continue;
        }
        const MeshRange& m = m_treeMesh[d.type][lod];
        vkCmdDrawIndexed(cmd, m.indexCount, d.count, m.firstIndex, 0, d.firstInstance);
        if (shadow) m_stats.shadowDraws++;
        else { m_stats.drawCalls++; m_stats.triangles += m.indexCount / 3 * d.count; }
    }
}

void Renderer::drawMovableStatic(FrameContext& fc, VkPipelineLayout layout, bool shadow, int cascade, const MeshRange& range, const Mat4& model, Vec4 params) {
    StaticPush pc;
    if (shadow) {
        Mat4 relModel = model;
        relModel.m[12] -= fc.camPos.x; relModel.m[13] -= fc.camPos.y; relModel.m[14] -= fc.camPos.z;
        pc.model = fc.cascadeMat[cascade] * relModel;
    } else {
        pc.model = model;
    }
    pc.params = params;
    vkCmdPushConstants(fc.cmd, layout, kVF, 0, sizeof(pc), &pc);
    vkCmdDrawIndexed(fc.cmd, range.indexCount, 1, range.firstIndex, 0, 0);
    if (shadow) m_stats.shadowDraws++;
    else { m_stats.drawCalls++; m_stats.triangles += range.indexCount / 3; }
}

void Renderer::drawStatic(FrameContext& fc, VkPipeline pipe, VkPipelineLayout layout, bool shadow, int cascade) {
    if (!m_staticVb.buffer) return;
    VkCommandBuffer cmd = fc.cmd;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    VkDeviceSize off = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &m_staticVb.buffer, &off);
    vkCmdBindIndexBuffer(cmd, m_staticIb.buffer, 0, VK_INDEX_TYPE_UINT32);
    StaticPush pc;
    pc.model = shadow ? fc.cascadeMat[cascade] * mat4Translation(-fc.camPos) : Mat4{};
    pc.params = {0.0f, 0.0f, 0.0f, 0.0f};
    vkCmdPushConstants(cmd, layout, kVF, 0, sizeof(pc), &pc);
    for (const MeshRange& r : m_staticRanges) {
        Vec3 rel = r.center - fc.camPos;
        if (shadow) {
            if (length(rel - fc.cascadeCenter[cascade]) > fc.cascadeRadius[cascade] + r.radius + 90.0f) continue;
        } else if (!frustumIntersectsSphere(fc.frustum, rel, r.radius)) {
            continue;
        }
        vkCmdDrawIndexed(cmd, r.indexCount, 1, r.firstIndex, 0, 0);
        if (shadow) m_stats.shadowDraws++;
        else { m_stats.drawCalls++; m_stats.triangles += r.indexCount / 3; }
    }
    // Windsock: points downwind, droops in the light breeze and flutters a little.
    {
        Vec3 wind = windVelocity();
        float yaw = std::atan2(wind.x, wind.z);
        float t = fc.time;
        float droop = 0.62f + 0.07f * std::sin(t * 1.7f) + 0.04f * std::sin(t * 4.3f + 1.0f);
        float sway = 0.10f * std::sin(t * 1.1f + 0.5f) + 0.05f * std::sin(t * 3.1f);
        Mat4 model = mat4Translation(m_windsockPos) * mat4RotationAxis({0, 1, 0}, yaw + sway) * mat4RotationAxis({1, 0, 0}, droop);
        if (shadow ? cascade <= 2 : frustumIntersectsSphere(fc.frustum, m_windsockPos - fc.camPos, 5.0f)) {
            drawMovableStatic(fc, layout, shadow, cascade, m_windsockRange, model, {1.0f, t, 0.0f, 0.0f});
        }
    }
    if (!fc.sim) return;
    // Rockets in flight.
    for (const Rocket& r : fc.sim->rockets) {
        if (!r.active) continue;
        Vec3 pos = lerp(r.prevPos, r.pos, fc.alpha);
        if (shadow && cascade > 1) continue;
        Quat q = quatLookRotation(normalizeOr(r.dir, Vec3{0, 0, -1}), Vec3{0, 1, 0});
        drawMovableStatic(fc, layout, shadow, cascade, m_rocketRange, mat4Compose(pos, q), {0, 0, 0, 0});
    }
    // Generic debris pieces (panels and engine blocks). Airframe sections are drawn with the aircraft pipeline.
    for (const Debris& d : fc.sim->debris) {
        if (!d.active) continue;
        if (d.kind != DebrisKind::Panel && !(d.kind == DebrisKind::Engine0 && d.type != AircraftType::Manta)) continue;
        Vec3 pos = lerp(d.prevPos, d.pos, fc.alpha);
        Vec3 rel = pos - fc.camPos;
        if (shadow) {
            if (cascade > 2 || length(rel - fc.cascadeCenter[cascade]) > fc.cascadeRadius[cascade] + 40.0f) continue;
        } else if (!frustumIntersectsSphere(fc.frustum, rel, 2.0f)) {
            continue;
        }
        Quat q = nlerp(d.prevRot, d.rot, fc.alpha);
        float scale = d.kind == DebrisKind::Panel ? clampf(d.radius, 0.5f, 1.8f) : 1.0f;
        Mat4 model = mat4Compose(pos, q, Vec3{scale, scale, scale});
        float tone = 0.4f + 0.6f * hashToUnit(d.seed);
        drawMovableStatic(fc, layout, shadow, cascade, d.kind == DebrisKind::Panel ? m_panelRange : m_engineBlockRange, model,
                          {0.0f, 0.0f, d.kind == DebrisKind::Panel ? static_cast<float>(d.type) + 1.0f : 0.0f, tone});
    }
}

void Renderer::passShadows(FrameContext& fc) {
    VkCommandBuffer cmd = fc.cmd;
    m_gpu->transition(cmd, m_shadowMap, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    for (int c = 0; c < 4; ++c) {
        VkRenderingAttachmentInfo da = depthAttachment(m_shadowMap.subViews[static_cast<size_t>(c)], VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, 1.0f);
        beginPass(cmd, {}, &da, m_shadowRes, m_shadowRes);
        drawAircraftList(fc, true, c, false);
        drawStatic(fc, m_pipeShadowStatic, m_plShadow, true, c);
        drawTrees(fc, true, c);
        vkCmdEndRendering(cmd);
    }
    m_gpu->transition(cmd, m_shadowMap, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
}

} // namespace bw
