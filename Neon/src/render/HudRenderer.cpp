#include "HudRenderer.h"
#include <cstdio>
#include <cstdarg>
#include <cmath>
#include <algorithm>

namespace bw {

namespace {

// Restrained 1940s aviation instrument HUD palette (dark translucent panels, warm white, amber, green, red)
constexpr Vec4 kPanelBg      {0.05f, 0.07f, 0.09f, 0.64f};
constexpr Vec4 kPanelBgDark  {0.04f, 0.05f, 0.07f, 0.84f};
constexpr Vec4 kPanelBorder  {0.62f, 0.68f, 0.72f, 0.34f};
constexpr Vec4 kTextWhite    {0.96f, 0.94f, 0.88f, 0.96f};
constexpr Vec4 kTextMuted    {0.68f, 0.72f, 0.74f, 0.86f};
constexpr Vec4 kAccentAmber  {0.98f, 0.72f, 0.20f, 0.96f};
constexpr Vec4 kAccentGreen  {0.34f, 0.88f, 0.44f, 0.96f};
constexpr Vec4 kWarnRed      {0.96f, 0.24f, 0.18f, 0.98f};
constexpr Vec4 kSightCol     {0.98f, 0.82f, 0.32f, 0.88f};
constexpr Vec4 kShadowCol    {0.02f, 0.03f, 0.04f, 0.78f};

std::string Fmt(const char* fmt, ...) {
    char buf[256];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    return std::string(buf);
}

const char* QualityLabel(int q) noexcept {
    if (q <= 0) return "LOW";
    if (q == 1) return "MEDIUM";
    return "HIGH";
}

Vec4 ComponentHealthColor(float frac, bool detached) noexcept {
    if (detached || frac <= 0.001f) return {0.95f, 0.16f, 0.14f, 0.95f};
    if (frac < 0.35f) return {0.96f, 0.34f, 0.16f, 0.95f};
    if (frac < 0.75f) return {0.96f, 0.74f, 0.20f, 0.95f};
    return {0.36f, 0.86f, 0.46f, 0.92f};
}

} // namespace

void HudBuilder::BeginBatch(bool font) {
    if (!m_batches.empty() && m_batches.back().useFontTex == font) return;
    HudDrawBatch b;
    b.firstVertex = static_cast<uint32_t>(m_verts.size());
    b.vertexCount = 0;
    b.useFontTex = font;
    m_batches.push_back(b);
}

void HudBuilder::PushQuad(float x0, float y0, float x1, float y1, const Vec4& col) {
    BeginBatch(false);
    m_verts.push_back({{x0, y0}, {0, 0}, col});
    m_verts.push_back({{x1, y0}, {1, 0}, col});
    m_verts.push_back({{x1, y1}, {1, 1}, col});
    m_verts.push_back({{x0, y0}, {0, 0}, col});
    m_verts.push_back({{x1, y1}, {1, 1}, col});
    m_verts.push_back({{x0, y1}, {0, 1}, col});
    m_batches.back().vertexCount += 6;
}

void HudBuilder::PushRectOutline(float x, float y, float w, float h, float thick, const Vec4& col) {
    PushQuad(x, y, x + w, y + thick, col);
    PushQuad(x, y + h - thick, x + w, y + h, col);
    PushQuad(x, y + thick, x + thick, y + h - thick, col);
    PushQuad(x + w - thick, y + thick, x + w, y + h - thick, col);
}

void HudBuilder::PushPanel(float x, float y, float w, float h, const Vec4& bgCol, const Vec4& borderCol) {
    PushQuad(x, y, x + w, y + h, bgCol);
    PushRectOutline(x, y, w, h, 1.5f, borderCol);
}

void HudBuilder::PushLine(const Vec2& a, const Vec2& b, float thick, const Vec4& col) {
    Vec2 d = b - a;
    float len = d.Length();
    if (len < 0.25f) return;
    Vec2 n{-d.y / len, d.x / len};
    Vec2 off = n * (thick * 0.5f);
    BeginBatch(false);
    Vec2 p0 = a - off, p1 = a + off, p2 = b + off, p3 = b - off;
    m_verts.push_back({p0, {0, 0}, col});
    m_verts.push_back({p1, {1, 0}, col});
    m_verts.push_back({p2, {1, 1}, col});
    m_verts.push_back({p0, {0, 0}, col});
    m_verts.push_back({p2, {1, 1}, col});
    m_verts.push_back({p3, {0, 1}, col});
    m_batches.back().vertexCount += 6;
}

void HudBuilder::PushCircle(const Vec2& c, float r, int segs, float thick, const Vec4& col) {
    for (int i = 0; i < segs; ++i) {
        float a0 = static_cast<float>(i) / segs * kTwoPi;
        float a1 = static_cast<float>(i + 1) / segs * kTwoPi;
        PushLine({c.x + std::cos(a0) * r, c.y + std::sin(a0) * r},
                 {c.x + std::cos(a1) * r, c.y + std::sin(a1) * r}, thick, col);
    }
}

void HudBuilder::PushTriangle(const Vec2& a, const Vec2& b, const Vec2& c, const Vec4& col) {
    BeginBatch(false);
    m_verts.push_back({a, {0, 0}, col});
    m_verts.push_back({b, {1, 0}, col});
    m_verts.push_back({c, {0.5f, 1}, col});
    m_batches.back().vertexCount += 3;
}

float HudBuilder::MeasureTextWidth(float fontPx, const std::string& text) const noexcept {
    float w = 0.0f;
    for (char ch : text) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (c < 32 || c >= 127) c = ' ';
        w += m_atlas.glyphs[c].advance * fontPx;
    }
    return w;
}

void HudBuilder::PushText(float x, float y, float fontPx, const std::string& text, const Vec4& col, int align) {
    if (text.empty()) return;
    float totalW = MeasureTextWidth(fontPx, text);
    float curX = x;
    if (align == 1) curX -= totalW * 0.5f;
    else if (align == 2) curX -= totalW;

    BeginBatch(true);
    // Render crisp subtle dark drop-shadow first, then bright foreground glyph for legibility over bright clouds!
    float glyphW = fontPx * 0.76f;
    float glyphH = fontPx;
    for (int pass = 0; pass < 2; ++pass) {
        float ox = (pass == 0) ? 1.3f : 0.0f;
        float oy = (pass == 0) ? 1.3f : 0.0f;
        Vec4 c = (pass == 0) ? Vec4{0.02f, 0.03f, 0.04f, col.w * 0.75f} : col;
        float px = curX;
        for (char ch : text) {
            unsigned char code = static_cast<unsigned char>(ch);
            if (code < 32 || code >= 127) code = ' ';
            const GlyphInfo& g = m_atlas.glyphs[code];
            if (code != ' ') {
                float x0 = px + ox;
                float y0 = y + oy;
                float x1 = x0 + glyphW;
                float y1 = y0 + glyphH;
                m_verts.push_back({{x0, y0}, {g.u0, g.v0}, c});
                m_verts.push_back({{x1, y0}, {g.u1, g.v0}, c});
                m_verts.push_back({{x1, y1}, {g.u1, g.v1}, c});
                m_verts.push_back({{x0, y0}, {g.u0, g.v0}, c});
                m_verts.push_back({{x1, y1}, {g.u1, g.v1}, c});
                m_verts.push_back({{x0, y1}, {g.u0, g.v1}, c});
                m_batches.back().vertexCount += 6;
            }
            px += g.advance * fontPx;
        }
    }
}

bool HudBuilder::ProjectToScreen(const Vec3& worldPos, const Mat4& vp, int w, int h, Vec2& outPx, bool& outInFront) const noexcept {
    Vec4 clip = vp * Vec4(worldPos, 1.0f);
    outInFront = (clip.w > 0.05f);
    if (std::fabs(clip.w) < 1e-5f) return false;
    float invW = 1.0f / std::fabs(clip.w);
    float ndcX = clip.x * invW;
    float ndcY = clip.y * invW;
    if (!outInFront) {
        ndcX = -ndcX;
        ndcY = -ndcY;
    }
    outPx.x = (ndcX * 0.5f + 0.5f) * static_cast<float>(w);
    outPx.y = (ndcY * 0.5f + 0.5f) * static_cast<float>(h);
    return outInFront && ndcX >= -1.0f && ndcX <= 1.0f && ndcY >= -1.0f && ndcY <= 1.0f;
}

void HudBuilder::DrawGunsightAndTargets(const GameSimulation& sim, const HudOverlayState& ui, int W, int H) {
    const Aircraft& player = sim.Player();
    if (!player.active || !player.alive) return;
    if (sim.GetCamera().IsRearViewHeld()) return;
    if (sim.Phase() == MissionPhase::Ready || sim.Phase() == MissionPhase::Complete || sim.Phase() == MissionPhase::Failed) return;

    float aspect = static_cast<float>(W) / static_cast<float>(std::max(1, H));
    Mat4 vp = sim.GetCamera().ViewProjMatrix(aspect);
    float sc = Clamp(std::min(static_cast<float>(W), static_cast<float>(H)) / 1080.0f, 0.72f, 1.35f);

    // 1. World-space converged gunsight (exact 300 m convergence point in BOTH chase & cowling views!)
    Vec3 acPos = player.RenderPos(sim.RenderAlpha());
    Quat acRot = player.RenderRot(sim.RenderAlpha());
    Vec3 convergePt = acPos + acRot.Forward() * kGunConvergenceDist;
    Vec2 sightPx{};
    bool sightFront = false;
    if (ProjectToScreen(convergePt, vp, W, H, sightPx, sightFront) && sightFront) {
        float rOuter = 20.0f * sc;
        float rInner = 4.0f * sc;
        // Restrained vintage reflector ring + 4 tick pippers + crisp center dot
        PushCircle(sightPx, rOuter, 24, 1.6f * sc, {kSightCol.x, kSightCol.y, kSightCol.z, 0.72f});
        PushLine({sightPx.x - rOuter - 7 * sc, sightPx.y}, {sightPx.x - rInner * 2.2f, sightPx.y}, 1.6f * sc, kSightCol);
        PushLine({sightPx.x + rInner * 2.2f, sightPx.y}, {sightPx.x + rOuter + 7 * sc, sightPx.y}, 1.6f * sc, kSightCol);
        PushLine({sightPx.x, sightPx.y - rOuter - 7 * sc}, {sightPx.x, sightPx.y - rInner * 2.2f}, 1.6f * sc, kSightCol);
        PushLine({sightPx.x, sightPx.y + rInner * 2.2f}, {sightPx.x, sightPx.y + rOuter + 7 * sc}, 1.6f * sc, kSightCol);
        PushQuad(sightPx.x - 1.8f * sc, sightPx.y - 1.8f * sc, sightPx.x + 1.8f * sc, sightPx.y + 1.8f * sc, kSightCol);

        // Brief hit confirmation cross around gunsight!
        if (sim.GetCombat().Stats().playerHitMarkerTimer > 0.0f) {
            float a = Saturate(sim.GetCombat().Stats().playerHitMarkerTimer * 4.0f);
            Vec4 hc = sim.GetCombat().Stats().playerHitMarkerKill ? Vec4{kWarnRed.x, kWarnRed.y, kWarnRed.z, a}
                                                                  : Vec4{kTextWhite.x, kTextWhite.y, kTextWhite.z, a};
            float d0 = 7.0f * sc, d1 = 15.0f * sc;
            PushLine({sightPx.x - d1, sightPx.y - d1}, {sightPx.x - d0, sightPx.y - d0}, 2.2f * sc, hc);
            PushLine({sightPx.x + d1, sightPx.y - d1}, {sightPx.x + d0, sightPx.y - d0}, 2.2f * sc, hc);
            PushLine({sightPx.x - d1, sightPx.y + d1}, {sightPx.x - d0, sightPx.y + d0}, 2.2f * sc, hc);
            PushLine({sightPx.x + d1, sightPx.y + d1}, {sightPx.x + d0, sightPx.y + d0}, 2.2f * sc, hc);
        }
    }

    // 2. Active Navigation Waypoint Marker (channel or runway approach)
    if (sim.HasActiveWaypoint() && !ui.cleanCaptureMode) {
        Vec3 wp = sim.ActiveWaypointPos();
        Vec2 wpPx{};
        bool inFront = false;
        bool onScreen = ProjectToScreen(wp, vp, W, H, wpPx, inFront);
        float distM = Distance(player.pos, wp);
        std::string distStr = (distM >= 1000.0f) ? Fmt("%.1f KM", distM * 0.001f) : Fmt("%.0f M", distM);
        if (onScreen) {
            float sz = 10.0f * sc;
            PushLine({wpPx.x, wpPx.y - sz}, {wpPx.x + sz, wpPx.y}, 1.8f * sc, kAccentGreen);
            PushLine({wpPx.x + sz, wpPx.y}, {wpPx.x, wpPx.y + sz}, 1.8f * sc, kAccentGreen);
            PushLine({wpPx.x, wpPx.y + sz}, {wpPx.x - sz, wpPx.y}, 1.8f * sc, kAccentGreen);
            PushLine({wpPx.x - sz, wpPx.y}, {wpPx.x, wpPx.y - sz}, 1.8f * sc, kAccentGreen);
            PushText(wpPx.x, wpPx.y + sz + 4 * sc, 13.0f * sc, sim.ActiveWaypointLabel(), kAccentGreen, 1);
            PushText(wpPx.x, wpPx.y + sz + 18 * sc, 12.0f * sc, distStr, kTextWhite, 1);
        }
    }

    // 3. Visible Enemy Target Brackets, Off-Screen Threat Edge Arrows, and Advisory Lead Indicator (< 1000 m)
    //    NEVER reveals exact enemy position through dense clouds or mountains!
    const float margin = 42.0f * sc;
    Vec2 centerPx{W * 0.5f, H * 0.5f};

    for (const auto& ac : sim.GetAircraft()) {
        if (ac.isPlayer || !ac.active || !ac.alive || ac.destroyedCounted) continue;
        if (!sim.IsTargetVisibleToPlayer(ac.id)) continue;

        bool selected = (ac.id == sim.SelectedTargetId());
        Vec3 tPos = ac.RenderPos(sim.RenderAlpha());
        Vec2 tPx{};
        bool inFront = false;
        bool onScreen = ProjectToScreen(tPos, vp, W, H, tPx, inFront);
        float distM = Distance(player.pos, ac.pos);

        Vec4 col = selected ? kAccentAmber : Vec4{0.94f, 0.36f, 0.24f, 0.85f};
        if (onScreen) {
            float b = (selected ? 16.0f : 11.0f) * sc;
            float tick = 5.0f * sc;
            if (selected) {
                // Selected target: distinct outer corner brackets + diamond
                PushLine({tPx.x - b, tPx.y - b}, {tPx.x - b + tick, tPx.y - b}, 2.0f * sc, col);
                PushLine({tPx.x - b, tPx.y - b}, {tPx.x - b, tPx.y - b + tick}, 2.0f * sc, col);
                PushLine({tPx.x + b, tPx.y - b}, {tPx.x + b - tick, tPx.y - b}, 2.0f * sc, col);
                PushLine({tPx.x + b, tPx.y - b}, {tPx.x + b, tPx.y - b + tick}, 2.0f * sc, col);
                PushLine({tPx.x - b, tPx.y + b}, {tPx.x - b + tick, tPx.y + b}, 2.0f * sc, col);
                PushLine({tPx.x - b, tPx.y + b}, {tPx.x - b, tPx.y + b - tick}, 2.0f * sc, col);
                PushLine({tPx.x + b, tPx.y + b}, {tPx.x + b - tick, tPx.y + b}, 2.0f * sc, col);
                PushLine({tPx.x + b, tPx.y + b}, {tPx.x + b, tPx.y + b - tick}, 2.0f * sc, col);
            } else {
                // Non-selected visible enemy: smaller red diamond
                PushLine({tPx.x, tPx.y - b}, {tPx.x + b, tPx.y}, 1.5f * sc, col);
                PushLine({tPx.x + b, tPx.y}, {tPx.x, tPx.y + b}, 1.5f * sc, col);
                PushLine({tPx.x, tPx.y + b}, {tPx.x - b, tPx.y}, 1.5f * sc, col);
                PushLine({tPx.x - b, tPx.y}, {tPx.x, tPx.y - b}, 1.5f * sc, col);
            }

            if (!ui.cleanCaptureMode) {
                std::string dStr = (distM >= 1000.0f) ? Fmt("%.1f KM", distM * 0.001f) : Fmt("%.0f M", distM);
                if (selected) {
                    PushText(tPx.x, tPx.y - b - 16 * sc, 13.0f * sc, ac.Spec().name, col, 1);
                }
                PushText(tPx.x, tPx.y + b + 4 * sc, 12.0f * sc, dStr, col, 1);
            }

            // Advisory lead indicator ONLY for selected visible target within 1,000 m!
            if (selected && distM <= 1000.0f) {
                Vec3 leadWorld = EnemyAIController::ComputeLeadPoint(player.pos, player.vel, ac.pos, ac.vel, kGunMuzzleSpeed);
                Vec2 leadPx{};
                bool leadFront = false;
                if (ProjectToScreen(leadWorld, vp, W, H, leadPx, leadFront) && leadFront) {
                    Vec4 leadCol{0.98f, 0.78f, 0.25f, 0.78f};
                    PushLine(tPx, leadPx, 1.2f * sc, {leadCol.x, leadCol.y, leadCol.z, 0.35f});
                    PushCircle(leadPx, 9.0f * sc, 16, 1.8f * sc, leadCol);
                    PushQuad(leadPx.x - 1.5f * sc, leadPx.y - 1.5f * sc, leadPx.x + 1.5f * sc, leadPx.y + 1.5f * sc, leadCol);
                }
            }
        } else if (!ui.cleanCaptureMode) {
            // Visible off-screen threat edge arrow pointing cleanly toward hostile
            Vec2 dir = Normalize(tPx - centerPx);
            if (dir.LengthSq() < 0.01f) dir = {0, -1};
            float halfW = W * 0.5f - margin;
            float halfH = H * 0.5f - margin;
            float tx = (std::fabs(dir.x) > 1e-4f) ? (halfW / std::fabs(dir.x)) : 1e9f;
            float ty = (std::fabs(dir.y) > 1e-4f) ? (halfH / std::fabs(dir.y)) : 1e9f;
            Vec2 edgePt = centerPx + dir * std::min(tx, ty);
            Vec2 perp{-dir.y, dir.x};
            float sz = (selected ? 11.0f : 8.0f) * sc;
            PushTriangle(edgePt + dir * sz, edgePt - dir * (sz * 0.7f) + perp * (sz * 0.65f),
                         edgePt - dir * (sz * 0.7f) - perp * (sz * 0.65f), col);
        }
    }

    // 4. Restrained incoming-fire directional cue around center ring
    if (sim.GetCombat().Stats().incomingFireTimer > 0.0f) {
        Vec3 localDir = sim.GetCamera().Orientation().InvRotate(sim.GetCombat().Stats().incomingFireDirWorld);
        Vec2 cueDir = Normalize({localDir.x, -localDir.y});
        if (cueDir.LengthSq() > 0.01f) {
            float a = Saturate(sim.GetCombat().Stats().incomingFireTimer * 1.6f) * 0.85f;
            float rad = 95.0f * sc;
            Vec2 tip = centerPx + cueDir * rad;
            Vec2 perp{-cueDir.y, cueDir.x};
            PushTriangle(tip + cueDir * (14 * sc), tip - cueDir * (4 * sc) + perp * (11 * sc),
                         tip - cueDir * (4 * sc) - perp * (11 * sc), {kWarnRed.x, kWarnRed.y, kWarnRed.z, a});
        }
    }
}

void HudBuilder::DrawHeadingTape(const GameSimulation& sim, int W, int H, float sc) {
    (void)H;
    const Aircraft& p = sim.Player();
    float hdgDeg = HeadingDegFromDir(p.rot.Forward());

    float tapeW = std::min(340.0f * sc, W * 0.44f);
    float tapeH = 28.0f * sc;
    float x0 = W * 0.5f - tapeW * 0.5f;
    float y0 = 14.0f * sc;

    PushPanel(x0, y0, tapeW, tapeH, kPanelBg, kPanelBorder);

    float pxPerDeg = tapeW / 90.0f; // Shows +-45 deg around nose
    int centerDeg = static_cast<int>(std::floor(hdgDeg / 5.0f)) * 5;
    for (int d = centerDeg - 50; d <= centerDeg + 50; d += 5) {
        float diff = static_cast<float>(d) - hdgDeg;
        while (diff > 180.0f) diff -= 360.0f;
        while (diff < -180.0f) diff += 360.0f;
        float px = W * 0.5f + diff * pxPerDeg;
        if (px < x0 + 6 * sc || px > x0 + tapeW - 6 * sc) continue;

        int normD = ((d % 360) + 360) % 360;
        bool major = (normD % 15 == 0);
        float tickH = major ? 8.0f * sc : 4.5f * sc;
        PushLine({px, y0 + tapeH - tickH}, {px, y0 + tapeH}, 1.4f * sc, major ? kTextWhite : kTextMuted);

        if (normD % 30 == 0) {
            std::string lbl;
            if (normD == 0) lbl = "N";
            else if (normD == 90) lbl = "E";
            else if (normD == 180) lbl = "S";
            else if (normD == 270) lbl = "W";
            else lbl = Fmt("%03d", normD);
            PushText(px, y0 + 3.0f * sc, 12.0f * sc, lbl, (normD % 90 == 0) ? kAccentAmber : kTextWhite, 1);
        }
    }

    // Waypoint bug on heading tape
    if (sim.HasActiveWaypoint()) {
        Vec3 toWp = sim.ActiveWaypointPos() - p.pos;
        float wpHdg = HeadingDegFromDir(toWp);
        float diff = wpHdg - hdgDeg;
        while (diff > 180.0f) diff -= 360.0f;
        while (diff < -180.0f) diff += 360.0f;
        float bx = Clamp(W * 0.5f + diff * pxPerDeg, x0 + 8 * sc, x0 + tapeW - 8 * sc);
        PushTriangle({bx, y0 + tapeH - 1}, {bx - 5 * sc, y0 + tapeH + 6 * sc}, {bx + 5 * sc, y0 + tapeH + 6 * sc}, kAccentGreen);
    }

    // Center heading caret & numeric readout
    PushTriangle({W * 0.5f, y0 + 1}, {W * 0.5f - 5 * sc, y0 - 6 * sc}, {W * 0.5f + 5 * sc, y0 - 6 * sc}, kAccentAmber);
    PushText(W * 0.5f, y0 + tapeH + 4 * sc, 13.0f * sc, Fmt("%03d", static_cast<int>(WrapHeadingDeg(hdgDeg + 0.5f)) % 360), kAccentAmber, 1);
}

void HudBuilder::DrawRadar(const GameSimulation& sim, float cx, float cy, float radius, float sc) {
    constexpr float kRadarRangeM = 6000.0f; // Clearly stated range: 6 KM
    const Aircraft& p = sim.Player();
    float hdgRad = HeadingRadFromDir(p.rot.Forward());
    float cosH = std::cos(hdgRad), sinH = std::sin(hdgRad);

    // Dark translucent circular scope + concentric range rings
    PushPanel(cx - radius - 6 * sc, cy - radius - 18 * sc, (radius + 6 * sc) * 2.0f, (radius + 14 * sc) * 2.0f, kPanelBg, kPanelBorder);
    PushCircle({cx, cy}, radius, 32, 1.5f * sc, {0.42f, 0.58f, 0.52f, 0.72f});
    PushCircle({cx, cy}, radius * 0.5f, 24, 1.0f * sc, {0.42f, 0.58f, 0.52f, 0.35f});
    PushLine({cx - radius, cy}, {cx + radius, cy}, 1.0f * sc, {0.42f, 0.58f, 0.52f, 0.25f});
    PushLine({cx, cy - radius}, {cx, cy + radius}, 1.0f * sc, {0.42f, 0.58f, 0.52f, 0.25f});
    PushText(cx, cy - radius - 15 * sc, 11.5f * sc, "RADAR  6 KM", kTextMuted, 1);

    // Helper: world offset -> heading-up radar pixel coordinates
    auto WorldToRadar = [&](const Vec3& wp) -> Vec2 {
        float dEast  = wp.x - p.pos.x;
        float dNorth = (-wp.z) - (-p.pos.z);
        // Rotate by -hdgRad so player nose points straight UP (-Y screen)
        float rx =  dEast * cosH - dNorth * sinH;
        float ry =  dEast * sinH + dNorth * cosH;
        Vec2 v{rx / kRadarRangeM, -ry / kRadarRangeM};
        float len = v.Length();
        if (len > 0.94f) v = v * (0.94f / len);
        return {cx + v.x * radius, cy + v.y * radius};
    };

    // Home Airfield runway marker (green H bar)
    Vec2 afPx = WorldToRadar(FromENU(0.0f, 0.0f, kRunwayElevation));
    PushQuad(afPx.x - 3 * sc, afPx.y - 3 * sc, afPx.x + 3 * sc, afPx.y + 3 * sc, {0.35f, 0.85f, 0.55f, 0.85f});

    // Active waypoint marker
    if (sim.HasActiveWaypoint()) {
        Vec2 wpPx = WorldToRadar(sim.ActiveWaypointPos());
        PushCircle(wpPx, 4.0f * sc, 8, 1.4f * sc, kAccentGreen);
    }

    // Known hostile contacts (selected distinguished by BOTH shape & color; fading uncertain marks when lost!)
    for (const auto& rc : sim.GetRadarContacts()) {
        Vec2 rp = WorldToRadar(rc.pos);
        float a = rc.visibleNow ? 0.96f : (rc.uncertainFade * 0.55f);
        if (rc.selected) {
            Vec4 col{kAccentAmber.x, kAccentAmber.y, kAccentAmber.z, a};
            float sz = 5.5f * sc;
            PushRectOutline(rp.x - sz, rp.y - sz, sz * 2.0f, sz * 2.0f, 1.6f * sc, col);
            PushQuad(rp.x - 2 * sc, rp.y - 2 * sc, rp.x + 2 * sc, rp.y + 2 * sc, col);
        } else {
            Vec4 col{kWarnRed.x, kWarnRed.y, kWarnRed.z, a};
            float sz = (rc.type == AircraftType::Manta) ? 5.0f * sc : 3.6f * sc;
            PushTriangle({rp.x, rp.y - sz}, {rp.x - sz, rp.y + sz}, {rp.x + sz, rp.y + sz}, col);
        }
        if (!rc.visibleNow) {
            PushText(rp.x + 6 * sc, rp.y - 6 * sc, 10.0f * sc, "?", {kTextMuted.x, kTextMuted.y, kTextMuted.z, a}, 0);
        }
    }

    // Player heading chevron at scope center
    PushTriangle({cx, cy - 5.5f * sc}, {cx - 4.0f * sc, cy + 4.5f * sc}, {cx + 4.0f * sc, cy + 4.5f * sc}, kTextWhite);
}

void HudBuilder::DrawDamageDiagram(const Aircraft& p, float x, float y, float size) {
    // Compact top-down Kestrel damage diagram with separate color-coded components:
    // Engine, Fuselage, Left Wing, Right Wing, Tail!
    float cx = x + size * 0.5f;
    float cy = y + size * 0.5f;

    Vec4 cEng  = ComponentHealthColor(p.IntegrityFrac(DamageComponent::Engine0), false);
    Vec4 cFuse = ComponentHealthColor(p.IntegrityFrac(DamageComponent::Fuselage), !p.alive);
    Vec4 cLW   = ComponentHealthColor(p.IntegrityFrac(DamageComponent::LeftWing), p.leftWingDetached);
    Vec4 cRW   = ComponentHealthColor(p.IntegrityFrac(DamageComponent::RightWing), p.rightWingDetached);
    Vec4 cTail = ComponentHealthColor(p.IntegrityFrac(DamageComponent::Tail), p.tailDetached);

    // Engine nose block
    PushQuad(cx - size * 0.08f, y + size * 0.06f, cx + size * 0.08f, y + size * 0.24f, cEng);
    // Fuselage spine
    PushQuad(cx - size * 0.07f, y + size * 0.26f, cx + size * 0.07f, y + size * 0.78f, cFuse);
    // Left wing (hidden outline if detached)
    if (!p.leftWingDetached) {
        PushQuad(x + size * 0.06f, cy - size * 0.12f, cx - size * 0.09f, cy + size * 0.05f, cLW);
    } else {
        PushRectOutline(x + size * 0.06f, cy - size * 0.12f, cx - size * 0.15f - x, size * 0.17f, 1.2f, cLW);
    }
    // Right wing
    if (!p.rightWingDetached) {
        PushQuad(cx + size * 0.09f, cy - size * 0.12f, x + size * 0.94f, cy + size * 0.05f, cRW);
    } else {
        PushRectOutline(cx + size * 0.09f, cy - size * 0.12f, x + size * 0.94f - (cx + size * 0.09f), size * 0.17f, 1.2f, cRW);
    }
    // Tail stabilizers
    if (!p.tailDetached) {
        PushQuad(cx - size * 0.22f, y + size * 0.79f, cx + size * 0.22f, y + size * 0.91f, cTail);
    } else {
        PushRectOutline(cx - size * 0.22f, y + size * 0.79f, size * 0.44f, size * 0.12f, 1.2f, cTail);
    }
}

void HudBuilder::DrawFlightPanels(const GameSimulation& sim, const HudOverlayState& ui, int W, int H) {
    const Aircraft& p = sim.Player();
    bool portrait = (H > W);
    float sc = Clamp(std::min(static_cast<float>(W), static_cast<float>(H)) / 1080.0f, 0.70f, 1.35f);
    float pad = 16.0f * sc;

    // In portrait F2 capture mode, keep bottom 15% completely clear and keep speed/alt/ammo outside aircraft silhouette!
    float bottomReserve = portrait ? (H * 0.165f) : pad;

    float iasKmh = p.indicatedAirspeed * 3.6f;
    float altM   = p.altitudeASL;
    float aglM   = p.heightAGL;
    float vsiMps = p.verticalSpeed;
    int   hdgDeg = static_cast<int>(WrapHeadingDeg(HeadingDegFromDir(p.rot.Forward()) + 0.5f)) % 360;
    int   thrPct = static_cast<int>(p.controls.throttle * 100.0f + 0.5f);
    int   rpm    = static_cast<int>(p.engineRpm[0] + 0.5f);

    if (ui.cleanCaptureMode) {
        // Clean F2 capture mode: minimal crisp readouts ONLY (speed, altitude, ammo) outside aircraft silhouette & above bottom 15%!
        float yBar = portrait ? (H * 0.12f) : (H - 72.0f * sc);
        PushPanel(pad, yBar, 195 * sc, 54 * sc, kPanelBg, kPanelBorder);
        PushText(pad + 10 * sc, yBar + 7 * sc,  15 * sc, Fmt("SPD  %3.0f KM/H", iasKmh), kTextWhite);
        PushText(pad + 10 * sc, yBar + 29 * sc, 15 * sc, Fmt("ALT  %4.0f M", altM), kTextWhite);

        float rw = 185 * sc;
        PushPanel(W - pad - rw, yBar, rw, 54 * sc, kPanelBg, kPanelBorder);
        PushText(W - pad - rw + 10 * sc, yBar + 7 * sc,  15 * sc, Fmt("GUNS %4d", p.TotalGunAmmo()), kTextWhite);
        PushText(W - pad - rw + 10 * sc, yBar + 29 * sc, 15 * sc, Fmt("RKTS %d / 8", p.rocketsRemaining), kAccentAmber);
        return;
    }

    // 1. TOP-LEFT: HARBOR PATROL, current objective, enemies destroyed out of 4
    {
        float pw = portrait ? (W * 0.54f) : (325.0f * sc);
        float ph = 72.0f * sc;
        PushPanel(pad, pad, pw, ph, kPanelBg, kPanelBorder);
        PushText(pad + 10 * sc, pad + 6 * sc,  15.5f * sc, "HARBOR PATROL", kAccentAmber);
        PushText(pad + 10 * sc, pad + 26 * sc, 12.5f * sc, sim.CurrentObjectiveText(), kTextWhite);
        PushText(pad + 10 * sc, pad + 47 * sc, 13.5f * sc, Fmt("HOSTILES DESTROYED: %d / 4", sim.Score().enemiesDestroyed), kAccentGreen);
    }

    // 2. TOP-RIGHT: Mission time and score
    {
        float pw = portrait ? (W * 0.36f) : (205.0f * sc);
        float ph = 56.0f * sc;
        float x0 = W - pad - pw;
        int secTotal = static_cast<int>(sim.MissionClockSec());
        PushPanel(x0, pad, pw, ph, kPanelBg, kPanelBorder);
        PushText(x0 + 10 * sc, pad + 7 * sc,  14.0f * sc, Fmt("TIME  %02d:%02d", secTotal / 60, secTotal % 60), kTextWhite);
        PushText(x0 + 10 * sc, pad + 29 * sc, 14.5f * sc, Fmt("SCORE %d", sim.Score().totalScore), kAccentAmber);
    }

    // 3. TOP-CENTER: Compact Heading Tape (in portrait move slightly below top panels to avoid crowding)
    if (!portrait) {
        DrawHeadingTape(sim, W, H, sc);
    }

    // 4. LOWER-LEFT: Flight Instruments (IAS, ALT, AGL when low, VSI, HDG, THR, RPM)
    {
        float pw = portrait ? (W * 0.44f) : (252.0f * sc);
        float ph = 152.0f * sc;
        float x0 = pad;
        float y0 = H - bottomReserve - ph;
        PushPanel(x0, y0, pw, ph, kPanelBg, kPanelBorder);

        float lx = x0 + 12 * sc;
        float rx = x0 + pw - 12 * sc;
        float lh = 21.0f * sc;
        float cy = y0 + 10 * sc;

        PushText(lx, cy, 15 * sc, "IAS", kTextMuted);
        PushText(rx, cy, 16 * sc, Fmt("%.0f KM/H", iasKmh), (p.stalling ? kWarnRed : kTextWhite), 2);
        cy += lh;

        PushText(lx, cy, 14 * sc, "ALT", kTextMuted);
        PushText(rx, cy, 15 * sc, Fmt("%.0f M", altM), kTextWhite, 2);
        cy += lh;

        if (aglM < 450.0f) {
            PushText(lx, cy, 13.5f * sc, "AGL", kTextMuted);
            PushText(rx, cy, 14.5f * sc, Fmt("%.0f M", aglM), (aglM < 60.0f && !p.WeightOnWheels()) ? kAccentAmber : kTextWhite, 2);
        } else {
            PushText(lx, cy, 13.5f * sc, "HDG", kTextMuted);
            PushText(rx, cy, 14.5f * sc, Fmt("%03d", hdgDeg), kTextWhite, 2);
        }
        cy += lh;

        PushText(lx, cy, 13.5f * sc, "VSI", kTextMuted);
        PushText(rx, cy, 14.5f * sc, Fmt("%+.1f M/S", vsiMps), (vsiMps < -15.0f) ? kAccentAmber : kTextWhite, 2);
        cy += lh;

        PushText(lx, cy, 13.5f * sc, "RPM", kTextMuted);
        PushText(rx, cy, 14.5f * sc, Fmt("%d", rpm), (p.IntegrityFrac(DamageComponent::Engine0) < 0.6f) ? kAccentAmber : kTextWhite, 2);
        cy += lh + 2 * sc;

        // Throttle bar
        PushText(lx, cy, 13 * sc, Fmt("THR %3d%%", thrPct), kAccentAmber);
        float barX = x0 + 96 * sc;
        float barW = pw - 108 * sc;
        PushQuad(barX, cy + 3 * sc, barX + barW, cy + 12 * sc, {0.15f, 0.18f, 0.22f, 0.9f});
        PushQuad(barX, cy + 3 * sc, barX + barW * Saturate(p.controls.throttle), cy + 12 * sc, kAccentAmber);
    }

    // 5. LOWER-RIGHT: Weapons (Guns, 8 Rocket Indicators, Gear, Flaps, Aircraft Damage Diagram)
    {
        float pw = portrait ? (W * 0.46f) : (276.0f * sc);
        float ph = 152.0f * sc;
        float x0 = W - pad - pw;
        float y0 = H - bottomReserve - ph;
        PushPanel(x0, y0, pw, ph, kPanelBg, kPanelBorder);

        float lx = x0 + 12 * sc;
        float cy = y0 + 10 * sc;

        Vec4 ammoCol = (p.TotalGunAmmo() < 200) ? kWarnRed : kTextWhite;
        PushText(lx, cy, 15 * sc, Fmt("GUNS  %4d", p.TotalGunAmmo()), ammoCol);
        cy += 23 * sc;

        // 8 individual rocket rail indicators (L outer -> L inner | R inner -> R outer!)
        PushText(lx, cy, 13 * sc, "RKTS", kTextMuted);
        // Indices in rocketLoaded[]: 0=L0, 2=L1, 4=L2, 6=L3, 7=R3, 5=R2, 3=R1, 1=R0
        static constexpr int kOrder[8] = {0, 2, 4, 6, 7, 5, 3, 1};
        float rx0 = lx + 56 * sc;
        for (int i = 0; i < 8; ++i) {
            float gap = (i >= 4) ? 10.0f * sc : 0.0f;
            float bx = rx0 + static_cast<float>(i) * 14.0f * sc + gap;
            bool loaded = p.rocketLoaded[kOrder[i]];
            Vec4 rc = loaded ? kAccentAmber : Vec4{0.22f, 0.24f, 0.26f, 0.55f};
            PushQuad(bx, cy + 2 * sc, bx + 9 * sc, cy + 14 * sc, rc);
        }
        cy += 26 * sc;

        // Gear state (shows intermediate transit!)
        const char* gearStr = (p.gearDeploy > 0.98f) ? "DOWN" :
                              (p.gearDeploy < 0.02f) ? "UP" :
                              (p.controls.gearDownCmd ? "LOWERING" : "RETRACTING");
        Vec4 gearCol = (p.gearDeploy > 0.98f) ? kAccentGreen :
                       ((p.gearDeploy > 0.02f) ? kAccentAmber : kTextMuted);
        PushText(lx, cy, 13.5f * sc, Fmt("GEAR  %s", gearStr), gearCol);
        cy += 22 * sc;

        // Flap state (shows requested setting clearly while moving!)
        const char* flapReq = (p.controls.flapCmd == FlapSetting::Takeoff) ? "TAKEOFF" :
                              (p.controls.flapCmd == FlapSetting::Landing ? "LANDING" : "UP");
        float flapTgt = (p.controls.flapCmd == FlapSetting::Takeoff) ? 0.45f :
                        (p.controls.flapCmd == FlapSetting::Landing ? 1.0f : 0.0f);
        bool flapMoving = std::fabs(p.flapDeploy - flapTgt) > 0.03f;
        PushText(lx, cy, 13.5f * sc, Fmt("FLAPS %s%s", flapReq, flapMoving ? "*" : ""),
                 flapMoving ? kAccentAmber : kTextWhite);
        cy += 24 * sc;

        PushText(lx, cy, 11.5f * sc, "H: CONTROLS   C/V: CAM", kTextMuted);

        // Aircraft damage silhouette diagram on right side of panel
        DrawDamageDiagram(p, x0 + pw - 86 * sc, y0 + 54 * sc, 76 * sc);
    }

    // 6. COMPACT TACTICAL RADAR (above lower-right panel in landscape, or upper-right below score in portrait)
    float radarRad = portrait ? (52.0f * sc) : (64.0f * sc);
    float radarCX = W - pad - radarRad - 8 * sc;
    float radarCY = portrait ? (pad + 56 * sc + radarRad + 28 * sc)
                             : (H - bottomReserve - 152.0f * sc - radarRad - 28.0f * sc);
    DrawRadar(sim, radarCX, radarCY, radarRad, sc);
}

void HudBuilder::DrawWarningsAndPrompts(const GameSimulation& sim, const HudOverlayState& ui, int W, int H) {
    const Aircraft& p = sim.Player();
    float sc = Clamp(std::min(static_cast<float>(W), static_cast<float>(H)) / 1080.0f, 0.72f, 1.35f);
    bool portrait = (H > W);

    // 1. Top-Center Event Banner (clean gap below heading tape, never over gunsight!)
    if (sim.EventBannerTimer() > 0.0f && !sim.EventBannerText().empty() && !ui.cleanCaptureMode) {
        float y = portrait ? (98.0f * sc) : (74.0f * sc);
        float w = MeasureTextWidth(18.0f * sc, sim.EventBannerText()) + 34.0f * sc;
        PushPanel(W * 0.5f - w * 0.5f, y, w, 34.0f * sc, kPanelBgDark, kAccentAmber);
        PushText(W * 0.5f, y + 7 * sc, 18.0f * sc, sim.EventBannerText(), kAccentAmber, 1);
    }

    if (sim.Phase() == MissionPhase::Ready || sim.Phase() == MissionPhase::Complete || sim.Phase() == MissionPhase::Failed) {
        return;
    }

    // 2. Prioritized Urgent Warnings (placed high above gunsight at y ~ 115 px so they NEVER stack over reticle!)
    std::vector<std::pair<std::string, Vec4>> warnings;
    if (sim.IsOutOfPatrolArea()) {
        warnings.push_back({Fmt("RETURN TO PATROL AREA  %.1f S", sim.PatrolCountdownSec()), kWarnRed});
    } else if (sim.IsPatrolWarning()) {
        warnings.push_back({"APPROACHING PATROL BOUNDARY", kAccentAmber});
    }

    if (!p.WeightOnWheels() && p.heightAGL < 95.0f && p.verticalSpeed < -14.0f) {
        warnings.push_back({"PULL UP", kWarnRed});
    }
    if (p.stalling) {
        warnings.push_back({"STALL", kWarnRed});
    }
    if (p.IntegrityFrac(DamageComponent::Engine0) < 0.60f) {
        warnings.push_back({p.IsEngineAlive(0) ? "ENGINE DAMAGED" : "ENGINE FAILED", kWarnRed});
    }
    if (!p.WeightOnWheels() && p.gearDeploy > 0.25f && p.indicatedAirspeed * 3.6f > 290.0f) {
        warnings.push_back({"GEAR DOWN", kAccentAmber});
    }
    if (p.TotalGunAmmo() < 200 && p.TotalGunAmmo() > 0) {
        warnings.push_back({"LOW AMMO", kAccentAmber});
    }
    if (sim.Phase() == MissionPhase::ReturnToBase && warnings.empty()) {
        warnings.push_back({"RETURN TO BASE", kAccentGreen});
    }

    float wy = portrait ? (142.0f * sc) : (112.0f * sc);
    int maxShown = std::min(static_cast<int>(warnings.size()), 3);
    for (int i = 0; i < maxShown; ++i) {
        float w = MeasureTextWidth(17.0f * sc, warnings[static_cast<size_t>(i)].first) + 28.0f * sc;
        Vec4 col = warnings[static_cast<size_t>(i)].second;
        PushPanel(W * 0.5f - w * 0.5f, wy, w, 30.0f * sc, kPanelBgDark, col);
        PushText(W * 0.5f, wy + 6 * sc, 17.0f * sc, warnings[static_cast<size_t>(i)].first, col, 1);
        wy += 35.0f * sc;
    }

    // Out-of-patrol direction arrow guiding player smoothly back toward patrol center
    if (sim.IsOutOfPatrolArea()) {
        Vec3 toIn = sim.GetWorld().DirectionToPatrolCenter(p.pos);
        Vec3 loc = sim.GetCamera().Orientation().InvRotate(toIn);
        Vec2 d = Normalize({loc.x, -loc.y});
        if (d.LengthSq() < 0.01f) d = {0, -1};
        Vec2 base{W * 0.5f, wy + 18 * sc};
        Vec2 perp{-d.y, d.x};
        PushTriangle(base + d * (14 * sc), base - d * (8 * sc) + perp * (9 * sc), base - d * (8 * sc) - perp * (9 * sc), kWarnRed);
    }

    // 3. Contextual Takeoff / Approach Prompts (cleanly above bottom 15%)
    if (!ui.cleanCaptureMode && !sim.ContextPromptText().empty()) {
        float py = portrait ? (H * 0.80f) : (H - 54.0f * sc);
        float w = MeasureTextWidth(16.0f * sc, sim.ContextPromptText()) + 30.0f * sc;
        PushPanel(W * 0.5f - w * 0.5f, py, w, 32.0f * sc, kPanelBgDark, kAccentGreen);
        PushText(W * 0.5f, py + 7 * sc, 16.0f * sc, sim.ContextPromptText(), kTextWhite, 1);
    }
}

void HudBuilder::DrawMenusAndOverlays(const GameSimulation& sim, const HudOverlayState& ui,
                                      const FramePerfStats& perf, int W, int H) {
    float sc = Clamp(std::min(static_cast<float>(W), static_cast<float>(H)) / 1080.0f, 0.72f, 1.35f);

    // 1. READY PANEL (Phase 1 Start — compact overlay keeping Kestrel & runway clearly visible!)
    if (sim.Phase() == MissionPhase::Ready && !ui.pauseMenuOpen) {
        const std::string sub = "CLEAR THE CHANNEL, INTERCEPT THE STRIKE FORMATION, AND LAND.";
        float subSz = 12.2f * sc;
        float needW = MeasureTextWidth(subSz, sub) + 42.0f * sc;
        float pw = std::min(std::max(460.0f * sc, needW), W - 28.0f * sc);
        float ph = 152.0f * sc;
        float x0 = W * 0.5f - pw * 0.5f;
        float y0 = 64.0f * sc;
        PushPanel(x0, y0, pw, ph, kPanelBgDark, kAccentAmber);
        PushText(W * 0.5f, y0 + 16 * sc, 28.0f * sc, "BREAKWATER", kTextWhite, 1);
        PushText(W * 0.5f, y0 + 52 * sc, 17.0f * sc, "MISSION: HARBOR PATROL", kAccentAmber, 1);
        PushText(W * 0.5f, y0 + 81 * sc, subSz, sub, kTextMuted, 1);
        PushText(W * 0.5f, y0 + 112 * sc, 17.5f * sc, "PRESS ENTER TO START", kAccentGreen, 1);
    }

    // 2. MISSION COMPLETE / MISSION FAILED RESULTS OVERLAY
    if ((sim.Phase() == MissionPhase::Complete || (sim.Phase() == MissionPhase::Failed && !sim.IsAftermathActive())) &&
        !ui.pauseMenuOpen) {
        const auto& scb = sim.Score();
        bool won = (sim.Phase() == MissionPhase::Complete);
        float pw = std::min(500.0f * sc, W - 36.0f * sc);
        float ph = won ? 360.0f * sc : 320.0f * sc;
        float x0 = W * 0.5f - pw * 0.5f;
        float y0 = H * 0.5f - ph * 0.5f;

        PushPanel(x0, y0, pw, ph, kPanelBgDark, won ? kAccentGreen : kWarnRed);
        PushText(W * 0.5f, y0 + 18 * sc, 26.0f * sc, won ? "MISSION COMPLETE" : "MISSION FAILED",
                 won ? kAccentGreen : kWarnRed, 1);

        float cy = y0 + 56 * sc;
        if (!won) {
            PushText(W * 0.5f, cy, 15.0f * sc, sim.FailureReasonText(), kAccentAmber, 1);
            cy += 28 * sc;
        }

        float lx = x0 + 26 * sc;
        float rx = x0 + pw - 26 * sc;
        float step = 24.0f * sc;
        int secTotal = static_cast<int>(scb.elapsedTimeSec);

        auto Row = [&](const char* k, const std::string& v, const Vec4& col = kTextWhite) {
            PushText(lx, cy, 14.5f * sc, k, kTextMuted, 0);
            PushText(rx, cy, 15.0f * sc, v, col, 2);
            cy += step;
        };

        Row("ELAPSED TIME",       Fmt("%02d:%02d", secTotal / 60, secTotal % 60));
        Row("AIRCRAFT DESTROYED", Fmt("%d / 4", scb.enemiesDestroyed));
        Row("GUN ACCURACY",       Fmt("%.1f%%", scb.gunAccuracyPct));
        Row("ROCKETS FIRED / HITS", Fmt("%u / %u", scb.rocketsFired, scb.rocketHits));
        Row("DAMAGE TAKEN",       Fmt("%.0f PTS", scb.damageTaken));
        Row("LANDING SCORE",      Fmt("%d (+%d PRECISION)", scb.landingPoints, scb.precisionBonusPoints),
            (scb.landingPoints > 0) ? kAccentGreen : kTextMuted);
        Row("TOTAL SCORE",        Fmt("%d / 6500", scb.totalScore), kAccentAmber);
        Row("BEST LOCAL SCORE",   Fmt("%d", scb.bestLocalScore), kAccentGreen);

        PushText(W * 0.5f, y0 + ph - 36 * sc, 17.0f * sc, "PRESS ENTER TO RETRY", kAccentGreen, 1);
    }

    // 3. PAUSE MENU (Esc or focus loss)
    if (ui.pauseMenuOpen) {
        PushQuad(0, 0, static_cast<float>(W), static_cast<float>(H), {0.0f, 0.0f, 0.0f, 0.42f});
        float pw = std::min(380.0f * sc, W - 40.0f * sc);
        float ph = 290.0f * sc;
        float x0 = W * 0.5f - pw * 0.5f;
        float y0 = H * 0.5f - ph * 0.5f;
        PushPanel(x0, y0, pw, ph, kPanelBgDark, kAccentAmber);
        PushText(W * 0.5f, y0 + 18 * sc, 24.0f * sc, "PAUSED", kTextWhite, 1);

        std::string items[6] = {
            "RESUME",
            "RESTART MISSION",
            Fmt("SHADOW QUALITY: %s", QualityLabel(ui.quality.shadowQuality)),
            Fmt("CLOUD QUALITY: %s", QualityLabel(ui.quality.cloudQuality)),
            Fmt("REFLECTION QUALITY: %s", QualityLabel(ui.quality.reflectionQuality)),
            "EXIT"
        };

        float cy = y0 + 64 * sc;
        for (int i = 0; i < 6; ++i) {
            bool sel = (i == ui.pauseMenuSelection);
            if (sel) {
                PushQuad(x0 + 18 * sc, cy - 4 * sc, x0 + pw - 18 * sc, cy + 24 * sc, {0.96f, 0.70f, 0.20f, 0.22f});
                PushRectOutline(x0 + 18 * sc, cy - 4 * sc, pw - 36 * sc, 28 * sc, 1.5f, kAccentAmber);
            }
            PushText(W * 0.5f, cy + 2 * sc, 15.5f * sc, items[i], sel ? kAccentAmber : kTextWhite, 1);
            cy += 34 * sc;
        }
        PushText(W * 0.5f, y0 + ph - 22 * sc, 11.5f * sc, "UP/DOWN SELECT   ENTER CONFIRM   ESC RESUME", kTextMuted, 1);
    }

    // 4. EXPANDED CONTROLS REFERENCE OVERLAY (H)
    if (ui.showControlsHelp && !ui.pauseMenuOpen) {
        float pw = std::min(430.0f * sc, W - 40.0f * sc);
        float ph = 326.0f * sc;
        float x0 = W * 0.5f - pw * 0.5f;
        float y0 = H * 0.5f - ph * 0.5f;
        PushPanel(x0, y0, pw, ph, kPanelBgDark, kPanelBorder);
        PushText(W * 0.5f, y0 + 12 * sc, 18.0f * sc, "FLIGHT CONTROLS (H TO CLOSE)", kAccentAmber, 1);

        static const char* kKeys[][2] = {
            {"ENTER",     "Start Mission / Retry"},
            {"W / S",     "Increase / Decrease Throttle"},
            {"UP / DOWN", "Pitch Nose Down / Pull Nose Up"},
            {"A / D",     "Roll Left / Right"},
            {"Q / E",     "Yaw Left / Right"},
            {"B",         "Hold Wheel Brakes"},
            {"G",         "Toggle Landing Gear"},
            {"F",         "Cycle Flaps (TAKEOFF/UP/LANDING)"},
            {"SPACE",     "Hold to Fire Guns"},
            {"R",         "Fire Unguided Rocket"},
            {"TAB",       "Cycle Living Enemy Target"},
            {"C / V",     "Chase-Cowling View / Hold Rear View"},
            {"F2 / F3",   "Clean Capture HUD / Diagnostics"},
            {"ESC",       "Pause Menu"}
        };
        float cy = y0 + 42 * sc;
        for (const auto& pair : kKeys) {
            PushText(x0 + 18 * sc, cy, 13.0f * sc, pair[0], kAccentAmber, 0);
            PushText(x0 + 132 * sc, cy, 13.0f * sc, pair[1], kTextWhite, 0);
            cy += 19.5f * sc;
        }
    }

    // 5. DIAGNOSTIC TELEMETRY OVERLAY (F3) — includes every single required readout from Section 13!
    if (ui.showDiagnostics) {
        const Aircraft& p = sim.Player();
        Vec3 enu = ToENU(p.pos);
        float pw = 365.0f * sc;
        float ph = 295.0f * sc;
        float x0 = 16.0f * sc;
        float y0 = 96.0f * sc;
        PushPanel(x0, y0, pw, ph, kPanelBgDark, kPanelBorder);

        float lx = x0 + 10 * sc;
        float cy = y0 + 8 * sc;
        float lh = 15.5f * sc;
        float fsz = 12.0f * sc;

        auto Line = [&](const std::string& s, const Vec4& col = kTextWhite) {
            PushText(lx, cy, fsz, s, col, 0);
            cy += lh;
        };

        std::string gpuStr = (perf.gpuFrameMs >= 0.0f) ? Fmt("%.2f MS", perf.gpuFrameMs) : "UNAVAILABLE";
        Line(Fmt("FPS: %.1f  CPU: %.2f MS  GPU: %s", perf.fps, perf.cpuFrameMs, gpuStr.c_str()), kAccentAmber);
        Line(Fmt("PRESENT: %s  STEPS: %u  DROPPED: %u", perf.presentModeName, sim.LastFramePhysicsSteps(), sim.TotalDroppedSteps()));
        Line(Fmt("POS ENU: E %.0f  N %.0f  ALT %.1f M", enu.x, enu.y, enu.z));
        Line(Fmt("IAS: %.1f  TAS: %.1f  GS: %.1f KM/H", p.indicatedAirspeed * 3.6f, p.trueAirspeed * 3.6f, p.groundSpeed * 3.6f));
        Line(Fmt("AOA: %.1f DEG  SLIP: %.1f DEG  LOAD: %.2f G", p.aoaRad * kRadToDeg, p.sideslipRad * kRadToDeg, p.loadFactorG));
        Line(Fmt("VSI: %+.1f M/S  PWR: %.0f KW  RPM: %.0f", p.verticalSpeed, p.enginePowerWatts[0] * 0.001f, p.engineRpm[0]));
        Line(Fmt("GEAR: %.0f%%  FLAPS: %.0f%%  STALL: %s", p.gearDeploy * 100.0f, p.flapDeploy * 100.0f, p.stalling ? "YES" : "NO"));

        const Aircraft* tgt = sim.SelectedTarget();
        if (tgt) {
            Line(Fmt("TARGET: %s  DIST: %.0f M  AI: %s", tgt->Spec().name, Distance(p.pos, tgt->pos), AIStateName(sim.SelectedTargetAIState())), kAccentGreen);
        } else {
            Line("TARGET: NONE   AI: N/A", kTextMuted);
        }

        const auto& c = sim.GetCombat();
        Line(Fmt("BULLETS: %u  ROCKETS: %u  DEBRIS: %u", c.ActiveBulletCount(), c.ActiveRocketCount(), c.ActiveDebrisCount()));
        Line(Fmt("PARTICLES: %u  DRAWS: %u  TRIS: %u", c.ActiveParticleCount(), perf.drawCalls, perf.visibleTriangles));
        Line(Fmt("QUAL: SH=%s CL=%s RF=%s", QualityLabel(ui.quality.shadowQuality), QualityLabel(ui.quality.cloudQuality), QualityLabel(ui.quality.reflectionQuality)), kTextMuted);
    }
}

void HudBuilder::Build(const GameSimulation& sim, const HudOverlayState& ui,
                       const FramePerfStats& perf, int screenW, int screenH) {
    m_verts.clear();
    m_batches.clear();
    if (screenW <= 0 || screenH <= 0) return;

    DrawGunsightAndTargets(sim, ui, screenW, screenH);
    DrawFlightPanels(sim, ui, screenW, screenH);
    DrawWarningsAndPrompts(sim, ui, screenW, screenH);
    DrawMenusAndOverlays(sim, ui, perf, screenW, screenH);
}

} // namespace bw
