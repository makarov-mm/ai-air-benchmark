#include "render/HudRenderer.h"
#include <cstdio>
#include <cmath>

namespace bw {

namespace {

// Restrained aviation instrument palette (linear/sRGB UI colors)
constexpr Vec4 kPanelBg      {0.035f, 0.048f, 0.068f, 0.74f};
constexpr Vec4 kPanelBgSolid {0.028f, 0.038f, 0.055f, 0.88f};
constexpr Vec4 kPanelBorder  {0.58f,  0.54f,  0.44f,  0.52f};
constexpr Vec4 kWarmWhite    {0.94f,  0.91f,  0.84f,  0.96f};
constexpr Vec4 kMutedLabel   {0.66f,  0.68f,  0.66f,  0.88f};
constexpr Vec4 kAmber        {0.96f,  0.68f,  0.18f,  0.96f};
constexpr Vec4 kGreenConfirm {0.26f,  0.86f,  0.42f,  0.95f};
constexpr Vec4 kRedWarn      {0.94f,  0.22f,  0.18f,  0.96f};

bool ProjectWorldToScreen(const Vec3& worldPos, const Mat4& viewProj, float screenW, float screenH, Vec2& outPx, bool* outInFront = nullptr) {
    Vec4 clip = viewProj * Vec4(worldPos, 1.0f);
    bool inFront = (clip.w > 0.05f);
    if (outInFront) *outInFront = inFront;
    float invW = 1.0f / std::max(std::fabs(clip.w), 1e-4f);
    float ndcX = clip.x * invW * (inFront ? 1.0f : -1.0f);
    float ndcY = clip.y * invW * (inFront ? 1.0f : -1.0f);
    outPx.x = (ndcX * 0.5f + 0.5f) * screenW;
    outPx.y = (ndcY * 0.5f + 0.5f) * screenH;
    return inFront && ndcX >= -1.0f && ndcX <= 1.0f && ndcY >= -1.0f && ndcY <= 1.0f;
}

Vec4 IntegrityToColor(float frac, bool detached) {
    if (detached || frac <= 0.001f) return {0.42f, 0.08f, 0.08f, 0.85f};
    if (frac < 0.35f) return kRedWarn;
    if (frac < 0.75f) return kAmber;
    return kGreenConfirm;
}

const char* FlapModeName(FlapMode m) {
    switch (m) {
        case FlapMode::Takeoff: return "TAKEOFF";
        case FlapMode::Up:      return "UP";
        case FlapMode::Landing: return "LANDING";
    }
    return "UP";
}

} // namespace

void HudRenderer::AddQuad(std::vector<UiVertex>& v, float x0, float y0, float x1, float y1, const Vec4& col) {
    const Vec2 solidUv{-1.0f, -1.0f};
    v.push_back({{x0, y0}, solidUv, col});
    v.push_back({{x1, y0}, solidUv, col});
    v.push_back({{x1, y1}, solidUv, col});
    v.push_back({{x0, y0}, solidUv, col});
    v.push_back({{x1, y1}, solidUv, col});
    v.push_back({{x0, y1}, solidUv, col});
}

void HudRenderer::AddTriangle(std::vector<UiVertex>& v, Vec2 a, Vec2 b, Vec2 c, const Vec4& col) {
    const Vec2 solidUv{-1.0f, -1.0f};
    v.push_back({a, solidUv, col});
    v.push_back({b, solidUv, col});
    v.push_back({c, solidUv, col});
}

void HudRenderer::AddLine(std::vector<UiVertex>& v, Vec2 a, Vec2 b, float thickness, const Vec4& col) {
    Vec2 d = b - a;
    float len = d.Length();
    if (len < 0.25f) return;
    Vec2 n = Vec2{-d.y / len, d.x / len} * (thickness * 0.5f);
    const Vec2 solidUv{-1.0f, -1.0f};
    v.push_back({a - n, solidUv, col});
    v.push_back({b - n, solidUv, col});
    v.push_back({b + n, solidUv, col});
    v.push_back({a - n, solidUv, col});
    v.push_back({b + n, solidUv, col});
    v.push_back({a + n, solidUv, col});
}

void HudRenderer::AddCircleOutline(std::vector<UiVertex>& v, Vec2 center, float radius, int segs, float thickness, const Vec4& col) {
    for (int i = 0; i < segs; ++i) {
        float a0 = (static_cast<float>(i) / static_cast<float>(segs)) * kTwoPi;
        float a1 = (static_cast<float>(i + 1) / static_cast<float>(segs)) * kTwoPi;
        Vec2 p0{center.x + std::cos(a0) * radius, center.y + std::sin(a0) * radius};
        Vec2 p1{center.x + std::cos(a1) * radius, center.y + std::sin(a1) * radius};
        AddLine(v, p0, p1, thickness, col);
    }
}

void HudRenderer::AddPanel(std::vector<UiVertex>& v, float x, float y, float w, float h, const Vec4& bgCol, const Vec4& borderCol) {
    AddQuad(v, x, y, x + w, y + h, bgCol);
    const float t = 1.4f;
    AddQuad(v, x, y, x + w, y + t, borderCol);
    AddQuad(v, x, y + h - t, x + w, y + h, borderCol);
    AddQuad(v, x, y, x + t, y + h, borderCol);
    AddQuad(v, x + w - t, y, x + w, y + h, borderCol);
}

void HudRenderer::AddText(std::vector<UiVertex>& v, const FontAtlas& font, float x, float y, float capHeightPx, std::string_view text, const Vec4& col) {
    float scale = capHeightPx / FontAtlas::kBaseCapHeightPx;
    float cursorX = x;
    for (char c : text) {
        const GlyphMetrics& g = font.GetGlyph(c);
        if (c != ' ') {
            float x0 = cursorX - 3.0f * scale;
            float y0 = y - 3.0f * scale;
            float x1 = x0 + g.widthPx * scale;
            float y1 = y0 + g.heightPx * scale;
            v.push_back({{x0, y0}, {g.u0, g.v0}, col});
            v.push_back({{x1, y0}, {g.u1, g.v0}, col});
            v.push_back({{x1, y1}, {g.u1, g.v1}, col});
            v.push_back({{x0, y0}, {g.u0, g.v0}, col});
            v.push_back({{x1, y1}, {g.u1, g.v1}, col});
            v.push_back({{x0, y1}, {g.u0, g.v1}, col});
        }
        cursorX += g.advancePx * scale;
    }
}

void HudRenderer::AddTextCentered(std::vector<UiVertex>& v, const FontAtlas& font, float centerX, float y, float capHeightPx, std::string_view text, const Vec4& col) {
    float w = font.MeasureTextWidth(text, capHeightPx);
    AddText(v, font, centerX - w * 0.5f, y, capHeightPx, text, col);
}

void HudRenderer::AddTextRight(std::vector<UiVertex>& v, const FontAtlas& font, float rightX, float y, float capHeightPx, std::string_view text, const Vec4& col) {
    float w = font.MeasureTextWidth(text, capHeightPx);
    AddText(v, font, rightX - w, y, capHeightPx, text, col);
}

void HudRenderer::BuildHudVertices(
    const GameSim& sim,
    const FontAtlas& font,
    uint32_t screenWidth,
    uint32_t screenHeight,
    bool cleanCaptureModeF2,
    bool showControlsHelpH,
    bool showDiagnosticsF3,
    bool isBenchmarkMode,
    float benchmarkTimeSec,
    const RenderDiagnostics& diag,
    std::vector<UiVertex>& outVertices) {
    outVertices.clear();
    if (screenWidth == 0 || screenHeight == 0) return;

    const float W = static_cast<float>(screenWidth);
    const float H = static_cast<float>(screenHeight);
    const bool isPortrait = (H > W);
    // Responsive UI scale matching 720p, 1080p, 1440p and vertical 1080x1920 cleanly!
    const float uiScale = Clamp(std::min(W, H) / 1080.0f, 0.64f, 1.38f) * (isPortrait ? 0.92f : 1.0f);
    const float pad = 18.0f * uiScale;
    const float aspect = W / H;

    const AircraftState& player = sim.GetPlayer();
    const AircraftTuning& kTuning = GetAircraftTuning(player.type);
    const Mat4 viewProj = sim.GetCamera().GetProjMatrix(aspect) * sim.GetCamera().GetViewMatrix();

    char buf[256];

    // =========================================================================
    // 1. WORLD-PROJECTED 300M GUNSIGHT, HIT CONFIRMATION & ADVISORY LEAD RETICLE
    // =========================================================================
    Vec3 convWorld = CombatSystem::ComputeGunConvergenceWorldPoint(player);
    Vec2 gunsightPx{W * 0.5f, H * 0.44f};
    bool sightOnScreen = false;

    if (!sim.GetCamera().IsLookingBackward() &&
        sim.GetPhase() != MissionPhase::MissionComplete &&
        sim.GetPhase() != MissionPhase::MissionFailed) {
        bool inFront = false;
        ProjectWorldToScreen(convWorld, viewProj, W, H, gunsightPx, &inFront);
        if (inFront) {
            sightOnScreen = true;
            float r = 16.0f * uiScale;
            Vec4 sightCol{0.96f, 0.80f, 0.36f, 0.86f};
            AddCircleOutline(outVertices, gunsightPx, r, 24, 1.6f * uiScale, sightCol);
            // Center pip + four aviation sight ticks
            AddQuad(outVertices, gunsightPx.x - 1.8f * uiScale, gunsightPx.y - 1.8f * uiScale,
                    gunsightPx.x + 1.8f * uiScale, gunsightPx.y + 1.8f * uiScale, sightCol);
            AddLine(outVertices, {gunsightPx.x - r * 1.45f, gunsightPx.y}, {gunsightPx.x - r * 0.55f, gunsightPx.y}, 1.6f * uiScale, sightCol);
            AddLine(outVertices, {gunsightPx.x + r * 0.55f, gunsightPx.y}, {gunsightPx.x + r * 1.45f, gunsightPx.y}, 1.6f * uiScale, sightCol);
            AddLine(outVertices, {gunsightPx.x, gunsightPx.y - r * 1.45f}, {gunsightPx.x, gunsightPx.y - r * 0.55f}, 1.6f * uiScale, sightCol);
            AddLine(outVertices, {gunsightPx.x, gunsightPx.y + r * 0.55f}, {gunsightPx.x, gunsightPx.y + r * 1.45f}, 1.6f * uiScale, sightCol);

            // Brief crisp hit confirmation ticks around gunsight!
            if (sim.GetCombat().GetTelemetry().hitConfirmTimerSec > 0.0f) {
                float hr = r * 1.25f;
                AddLine(outVertices, gunsightPx + Vec2{-hr, -hr}, gunsightPx + Vec2{-hr * 0.5f, -hr * 0.5f}, 2.2f * uiScale, kAmber);
                AddLine(outVertices, gunsightPx + Vec2{ hr, -hr}, gunsightPx + Vec2{ hr * 0.5f, -hr * 0.5f}, 2.2f * uiScale, kAmber);
                AddLine(outVertices, gunsightPx + Vec2{-hr,  hr}, gunsightPx + Vec2{-hr * 0.5f,  hr * 0.5f}, 2.2f * uiScale, kAmber);
                AddLine(outVertices, gunsightPx + Vec2{ hr,  hr}, gunsightPx + Vec2{ hr * 0.5f,  hr * 0.5f}, 2.2f * uiScale, kAmber);
            }
        }
    }

    // Selected Target Box, Advisory Lead Indicator (< 1000m, ONLY when visible through clouds & mountains!)
    // and Off-screen Edge Threat Arrows
    if (!isBenchmarkMode && !cleanCaptureModeF2 &&
        sim.GetPhase() != MissionPhase::Ready &&
        sim.GetPhase() != MissionPhase::MissionComplete &&
        sim.GetPhase() != MissionPhase::MissionFailed) {
        const auto& aircraft = sim.GetAircraft();
        const int selectedId = sim.GetSelectedTargetId();

        for (size_t i = 1; i < aircraft.size(); ++i) {
            const AircraftState& enemy = aircraft[i];
            if (!enemy.active || enemy.countedAsDestroyed) continue;
            // Do NOT reveal enemy exact positions through dense clouds or mountains!
            if (!sim.IsTargetCurrentlyVisibleToPlayer(enemy)) continue;

            bool isSelected = (enemy.id == selectedId);
            Vec2 enemyPx{};
            bool inFront = false;
            bool onScr = ProjectWorldToScreen(enemy.position, viewProj, W, H, enemyPx, &inFront);
            float distM = (enemy.position - player.position).Length();

            if (onScr) {
                Vec4 col = isSelected ? kAmber : Vec4{0.92f, 0.34f, 0.24f, 0.72f};
                float b = (isSelected ? 15.0f : 10.0f) * uiScale;
                // Corner brackets / diamond around visible hostile
                if (isSelected) {
                    AddLine(outVertices, {enemyPx.x, enemyPx.y - b}, {enemyPx.x + b, enemyPx.y}, 1.8f * uiScale, col);
                    AddLine(outVertices, {enemyPx.x + b, enemyPx.y}, {enemyPx.x, enemyPx.y + b}, 1.8f * uiScale, col);
                    AddLine(outVertices, {enemyPx.x, enemyPx.y + b}, {enemyPx.x - b, enemyPx.y}, 1.8f * uiScale, col);
                    AddLine(outVertices, {enemyPx.x - b, enemyPx.y}, {enemyPx.x, enemyPx.y - b}, 1.8f * uiScale, col);

                    const char* typeTag = (enemy.type == AircraftType::MantaM2) ? "MANTA" : "VIPER";
                    if (distM >= 1000.0f) {
                        std::snprintf(buf, sizeof(buf), "%s %.1f KM", typeTag, distM * 0.001f);
                    } else {
                        std::snprintf(buf, sizeof(buf), "%s %.0f M", typeTag, distM);
                    }
                    AddTextCentered(outVertices, font, enemyPx.x, enemyPx.y + b + 6.0f * uiScale, 11.5f * uiScale, buf, col);

                    // Subtle Advisory Gun Lead Indicator within 1,000 m!
                    Vec3 leadWorld{};
                    if (CombatSystem::ComputeAdvisoryLeadWorldPoint(player, enemy, leadWorld)) {
                        Vec2 leadPx{};
                        bool leadFront = false;
                        if (ProjectWorldToScreen(leadWorld, viewProj, W, H, leadPx, &leadFront) && leadFront) {
                            Vec4 leadCol{0.35f, 0.92f, 0.55f, 0.78f};
                            AddLine(outVertices, enemyPx, leadPx, 1.1f * uiScale, {0.35f, 0.92f, 0.55f, 0.35f});
                            AddCircleOutline(outVertices, leadPx, 8.5f * uiScale, 16, 1.5f * uiScale, leadCol);
                        }
                    }
                } else {
                    AddLine(outVertices, {enemyPx.x - b, enemyPx.y - b}, {enemyPx.x - b * 0.4f, enemyPx.y - b}, 1.4f * uiScale, col);
                    AddLine(outVertices, {enemyPx.x - b, enemyPx.y - b}, {enemyPx.x - b, enemyPx.y - b * 0.4f}, 1.4f * uiScale, col);
                    AddLine(outVertices, {enemyPx.x + b, enemyPx.y + b}, {enemyPx.x + b * 0.4f, enemyPx.y + b}, 1.4f * uiScale, col);
                    AddLine(outVertices, {enemyPx.x + b, enemyPx.y + b}, {enemyPx.x + b, enemyPx.y + b * 0.4f}, 1.4f * uiScale, col);
                }
            } else {
                // Edge arrow for visible off-screen threat!
                Vec3 camLocalDir = sim.GetCamera().GetViewMatrix().TransformDir((enemy.position - sim.GetCamera().GetPosition()).Normalized());
                Vec2 dir2D{camLocalDir.x, -camLocalDir.y};
                if (dir2D.LengthSq() < 1e-5f) dir2D = {0.0f, -1.0f};
                dir2D = dir2D.Normalized();

                float margin = 46.0f * uiScale;
                float rx = (W * 0.5f - margin) / std::max(std::fabs(dir2D.x), 1e-3f);
                float ry = (H * 0.5f - margin) / std::max(std::fabs(dir2D.y), 1e-3f);
                float edgeT = std::min(rx, ry);
                Vec2 tip = Vec2{W * 0.5f, H * 0.5f} + dir2D * edgeT;
                Vec2 perp{-dir2D.y, dir2D.x};
                float sz = (isSelected ? 13.0f : 9.5f) * uiScale;
                Vec4 arrowCol = isSelected ? kAmber : kRedWarn;
                AddTriangle(outVertices, tip, tip - dir2D * (sz * 1.6f) + perp * sz, tip - dir2D * (sz * 1.6f) - perp * sz, arrowCol);
            }
        }

        // Active Navigation / Approach Waypoint Marker
        if (sim.HasActiveWaypoint()) {
            Vec2 wpPx{};
            bool wpFront = false;
            float wpDist = (sim.GetWaypointWorld() - player.position).Length();
            if (ProjectWorldToScreen(sim.GetWaypointWorld(), viewProj, W, H, wpPx, &wpFront) && wpFront) {
                float r = 11.0f * uiScale;
                AddLine(outVertices, {wpPx.x, wpPx.y - r}, {wpPx.x + r, wpPx.y}, 1.8f * uiScale, kGreenConfirm);
                AddLine(outVertices, {wpPx.x + r, wpPx.y}, {wpPx.x, wpPx.y + r}, 1.8f * uiScale, kGreenConfirm);
                AddLine(outVertices, {wpPx.x, wpPx.y + r}, {wpPx.x - r, wpPx.y}, 1.8f * uiScale, kGreenConfirm);
                AddLine(outVertices, {wpPx.x - r, wpPx.y}, {wpPx.x, wpPx.y - r}, 1.8f * uiScale, kGreenConfirm);
                if (wpDist >= 1000.0f) {
                    std::snprintf(buf, sizeof(buf), "%s %.1f KM", sim.GetWaypointLabel(), wpDist * 0.001f);
                } else {
                    std::snprintf(buf, sizeof(buf), "%s %.0f M", sim.GetWaypointLabel(), wpDist);
                }
                AddTextCentered(outVertices, font, wpPx.x, wpPx.y - r - 16.0f * uiScale, 11.5f * uiScale, buf, kGreenConfirm);
            }
        }

        // Restrained Incoming-Fire Directional Cue
        const auto& cTel = sim.GetCombat().GetTelemetry();
        if (cTel.incomingFireIndicatorSec > 0.0f) {
            Vec3 incLocal = sim.GetCamera().GetViewMatrix().TransformDir((cTel.lastIncomingFireOriginWorld - player.position).Normalized());
            Vec2 dir2D = Vec2{incLocal.x, -incLocal.y}.Normalized();
            float alpha = Saturate(cTel.incomingFireIndicatorSec * 1.5f) * 0.72f;
            float arcR = 88.0f * uiScale;
            float baseAng = std::atan2(dir2D.y, dir2D.x);
            Vec2 center{W * 0.5f, H * 0.52f};
            for (int a = -3; a < 3; ++a) {
                float a0 = baseAng + static_cast<float>(a) * 0.11f;
                float a1 = baseAng + static_cast<float>(a + 1) * 0.11f;
                AddLine(outVertices,
                        center + Vec2{std::cos(a0), std::sin(a0)} * arcR,
                        center + Vec2{std::cos(a1), std::sin(a1)} * arcR,
                        3.2f * uiScale, {0.95f, 0.22f, 0.16f, alpha});
            }
        }
    }

    // =========================================================================
    // 2. URGENT FLIGHT WARNINGS (Prioritized & NEVER stacked over the gunsight!)
    // =========================================================================
    float iasKmh = player.indicatedAirspeedMps * 3.6f;
    float altM = player.altitudeM;
    float aglM = player.heightAboveGroundM;
    float hdgDeg = HeadingDegFromForward(player.orientation.Forward());

    // Place warning banner safely above or away from gunsightPx!
    float warnY = H * 0.22f;
    if (sightOnScreen && std::fabs(gunsightPx.y - warnY) < 52.0f * uiScale) {
        warnY = (gunsightPx.y > H * 0.28f) ? (gunsightPx.y - 62.0f * uiScale) : (gunsightPx.y + 62.0f * uiScale);
    }
    warnY = Clamp(warnY, 88.0f * uiScale, H * 0.76f);

    if (!isBenchmarkMode &&
        sim.GetPhase() != MissionPhase::Ready &&
        sim.GetPhase() != MissionPhase::MissionComplete &&
        sim.GetPhase() != MissionPhase::MissionFailed) {
        std::string urgentWarn;
        Vec4 warnCol = kRedWarn;

        if (sim.IsOutsidePatrolArea()) {
            std::snprintf(buf, sizeof(buf), "RETURN TO PATROL AREA - %.0f S", std::ceil(sim.GetBoundaryCountdownSec()));
            urgentWarn = buf;

            // Direction arrow pointing back into patrol area
            Vec3 retDir = sim.GetCamera().GetViewMatrix().TransformDir(sim.GetReturnToPatrolDirectionWorld());
            Vec2 d2 = Vec2{retDir.x, -retDir.y}.Normalized();
            if (d2.LengthSq() < 0.01f) d2 = {0.0f, -1.0f};
            Vec2 arrowCenter{W * 0.5f, warnY + 34.0f * uiScale};
            Vec2 perp{-d2.y, d2.x};
            float sz = 12.0f * uiScale;
            AddTriangle(outVertices, arrowCenter + d2 * sz, arrowCenter - d2 * sz + perp * (sz * 0.7f), arrowCenter - d2 * sz - perp * (sz * 0.7f), kRedWarn);
        } else if (!player.weightOnWheels && aglM < 85.0f && player.verticalSpeedMps < -11.0f && sim.GetPhase() != MissionPhase::ReturnToBase) {
            urgentWarn = "PULL UP";
        } else if (!player.weightOnWheels && player.stallAmount > 0.18f) {
            urgentWarn = "STALL";
        } else if (sim.IsNearBoundaryWarning()) {
            urgentWarn = "APPROACHING PATROL BOUNDARY";
            warnCol = kAmber;
        } else if (player.engines[0].IntegrityFraction() < 0.60f) {
            urgentWarn = player.engines[0].failed ? "ENGINE FAILED" : "ENGINE DAMAGED";
            warnCol = player.engines[0].failed ? kRedWarn : kAmber;
        } else if (!player.weightOnWheels && player.gearExtension > 0.5f && iasKmh > 250.0f) {
            urgentWarn = "GEAR DOWN";
            warnCol = kAmber;
        } else if (sim.GetEnemiesDestroyed() < 4 && player.gunAmmoRemaining < 240) {
            urgentWarn = "LOW AMMO";
            warnCol = kAmber;
        } else if (sim.GetPhase() == MissionPhase::ReturnToBase && aglM > 40.0f && cleanCaptureModeF2) {
            urgentWarn = "RETURN TO BASE";
            warnCol = kGreenConfirm;
        }

        if (!urgentWarn.empty()) {
            float tw = font.MeasureTextWidth(urgentWarn, 17.5f * uiScale) + 28.0f * uiScale;
            AddPanel(outVertices, W * 0.5f - tw * 0.5f, warnY - 7.0f * uiScale, tw, 31.0f * uiScale, kPanelBgSolid, warnCol);
            AddTextCentered(outVertices, font, W * 0.5f, warnY, 17.5f * uiScale, urgentWarn, warnCol);
        }
    }

    // =========================================================================
    // 3. F2 CLEAN CAPTURE MODE (Minimalist top corner pills, bottom 15% completely clear!)
    // =========================================================================
    if (cleanCaptureModeF2) {
        // Keep speed, altitude and ammunition outside the aircraft silhouette and leave bottom 15% completely clear!
        float pillW = 195.0f * uiScale;
        float pillH = 54.0f * uiScale;
        AddPanel(outVertices, pad, pad, pillW, pillH, kPanelBg, kPanelBorder);
        std::snprintf(buf, sizeof(buf), "SPD  %3.0f KM/H", iasKmh);
        AddText(outVertices, font, pad + 12.0f * uiScale, pad + 9.0f * uiScale, 13.5f * uiScale, buf, kWarmWhite);
        std::snprintf(buf, sizeof(buf), "ALT %4.0f M", altM);
        AddText(outVertices, font, pad + 12.0f * uiScale, pad + 30.0f * uiScale, 13.5f * uiScale, buf, kWarmWhite);

        AddPanel(outVertices, W - pad - pillW, pad, pillW, pillH, kPanelBg, kPanelBorder);
        std::snprintf(buf, sizeof(buf), "GUNS %4d", player.gunAmmoRemaining);
        AddText(outVertices, font, W - pad - pillW + 12.0f * uiScale, pad + 9.0f * uiScale, 13.5f * uiScale, buf, kWarmWhite);
        std::snprintf(buf, sizeof(buf), "RKTS    %d / 8", player.rocketsRemaining);
        AddText(outVertices, font, W - pad - pillW + 12.0f * uiScale, pad + 30.0f * uiScale, 13.5f * uiScale, buf, kAmber);
    } else if (!isBenchmarkMode) {
        // =====================================================================
        // 4. FULL RESTRAINED AVIATION INSTRUMENT HUD
        // =====================================================================

        // --- TOP-LEFT: HARBOR PATROL, Objective & Enemies Destroyed out of 4 ---
        float tlW = (isPortrait ? (W * 0.56f) : 335.0f * uiScale);
        float tlH = 78.0f * uiScale;
        AddPanel(outVertices, pad, pad, tlW, tlH, kPanelBg, kPanelBorder);
        AddText(outVertices, font, pad + 12.0f * uiScale, pad + 9.0f * uiScale, 15.0f * uiScale, "HARBOR PATROL", kAmber);
        AddText(outVertices, font, pad + 12.0f * uiScale, pad + 32.0f * uiScale, 11.5f * uiScale, sim.GetObjectiveText(), kWarmWhite);
        std::snprintf(buf, sizeof(buf), "HOSTILES DESTROYED: %d / 4", sim.GetEnemiesDestroyed());
        AddText(outVertices, font, pad + 12.0f * uiScale, pad + 54.0f * uiScale, 12.0f * uiScale, buf,
                sim.GetEnemiesDestroyed() == 4 ? kGreenConfirm : kMutedLabel);

        // --- TOP-RIGHT: Mission Time & Score ---
        float trW = (isPortrait ? (W * 0.36f) : 210.0f * uiScale);
        float trH = 62.0f * uiScale;
        AddPanel(outVertices, W - pad - trW, pad, trW, trH, kPanelBg, kPanelBorder);
        int mins = static_cast<int>(sim.GetMissionTimeSec()) / 60;
        float secs = std::fmod(sim.GetMissionTimeSec(), 60.0f);
        std::snprintf(buf, sizeof(buf), "TIME  %02d:%04.1f", mins, secs);
        AddText(outVertices, font, W - pad - trW + 12.0f * uiScale, pad + 10.0f * uiScale, 13.5f * uiScale, buf, kWarmWhite);
        std::snprintf(buf, sizeof(buf), "SCORE %5d", sim.GetScore());
        AddText(outVertices, font, W - pad - trW + 12.0f * uiScale, pad + 34.0f * uiScale, 13.5f * uiScale, buf, kAmber);

        // --- TOP-CENTER: Compact Heading Tape & Brief Event Messages ---
        float tapeW = isPortrait ? (W - 2.0f * pad) : 290.0f * uiScale;
        float tapeH = 34.0f * uiScale;
        float tapeX = W * 0.5f - tapeW * 0.5f;
        float tapeY = isPortrait ? (pad + tlH + 10.0f * uiScale) : pad;
        AddPanel(outVertices, tapeX, tapeY, tapeW, tapeH, kPanelBg, kPanelBorder);

        // Heading ticks every 15 deg across +/- 55 deg FOV on tape
        const float pxPerDeg = (tapeW * 0.44f) / 55.0f;
        int centerTen = static_cast<int>(std::round(hdgDeg / 15.0f)) * 15;
        for (int deg = centerTen - 60; deg <= centerTen + 60; deg += 15) {
            float delta = static_cast<float>(deg) - hdgDeg;
            while (delta > 180.0f) delta -= 360.0f;
            while (delta < -180.0f) delta += 360.0f;
            if (std::fabs(delta) > 52.0f) continue;

            float tx = W * 0.5f + delta * pxPerDeg;
            int normDeg = ((deg % 360) + 360) % 360;
            bool major = (normDeg % 30) == 0;
            AddLine(outVertices, {tx, tapeY + tapeH - (major ? 10.0f : 5.0f) * uiScale}, {tx, tapeY + tapeH}, 1.4f * uiScale, kMutedLabel);
            if (major) {
                const char* card = nullptr;
                if (normDeg == 0) card = "N";
                else if (normDeg == 90) card = "E";
                else if (normDeg == 180) card = "S";
                else if (normDeg == 270) card = "W";
                if (card) {
                    AddTextCentered(outVertices, font, tx, tapeY + 5.0f * uiScale, 11.5f * uiScale, card, kAmber);
                } else {
                    std::snprintf(buf, sizeof(buf), "%02d", normDeg / 10);
                    AddTextCentered(outVertices, font, tx, tapeY + 6.0f * uiScale, 10.5f * uiScale, buf, kWarmWhite);
                }
            }
        }
        // Center lubber caret
        AddTriangle(outVertices,
                    {W * 0.5f, tapeY + tapeH - 2.0f * uiScale},
                    {W * 0.5f - 5.0f * uiScale, tapeY + tapeH + 5.0f * uiScale},
                    {W * 0.5f + 5.0f * uiScale, tapeY + tapeH + 5.0f * uiScale}, kAmber);

        // Top-center Event Message & Contextual Takeoff/Landing Prompt
        float msgY = tapeY + tapeH + 14.0f * uiScale;
        if (sim.GetBannerTimerSec() > 0.0f && !sim.GetBannerMessage().empty()) {
            float bw = font.MeasureTextWidth(sim.GetBannerMessage(), 15.0f * uiScale) + 26.0f * uiScale;
            AddPanel(outVertices, W * 0.5f - bw * 0.5f, msgY, bw, 28.0f * uiScale, kPanelBgSolid, kAmber);
            AddTextCentered(outVertices, font, W * 0.5f, msgY + 6.0f * uiScale, 15.0f * uiScale, sim.GetBannerMessage(), kAmber);
            msgY += 34.0f * uiScale;
        }
        if (!sim.GetContextPromptText().empty() &&
            sim.GetPhase() != MissionPhase::Ready &&
            sim.GetPhase() != MissionPhase::MissionComplete &&
            sim.GetPhase() != MissionPhase::MissionFailed) {
            float pw = font.MeasureTextWidth(sim.GetContextPromptText(), 13.0f * uiScale) + 24.0f * uiScale;
            AddPanel(outVertices, W * 0.5f - pw * 0.5f, msgY, pw, 25.0f * uiScale, kPanelBg, kGreenConfirm);
            AddTextCentered(outVertices, font, W * 0.5f, msgY + 5.5f * uiScale, 13.0f * uiScale, sim.GetContextPromptText(), kGreenConfirm);
        }

        // --- LOWER-LEFT: Flight Instruments (IAS, ALT ASL, AGL low alt, VS, HDG, THR & RPM) ---
        float llW = isPortrait ? (W * 0.46f) : 246.0f * uiScale;
        float llH = 162.0f * uiScale;
        float llX = pad;
        float llY = H - pad - llH;
        AddPanel(outVertices, llX, llY, llW, llH, kPanelBg, kPanelBorder);

        float rowY = llY + 10.0f * uiScale;
        const float rowStep = 23.0f * uiScale;

        AddText(outVertices, font, llX + 12.0f * uiScale, rowY, 12.0f * uiScale, "IAS", kMutedLabel);
        std::snprintf(buf, sizeof(buf), "%3.0f KM/H", iasKmh);
        AddTextRight(outVertices, font, llX + llW - 12.0f * uiScale, rowY, 14.0f * uiScale, buf, kWarmWhite);
        rowY += rowStep;

        AddText(outVertices, font, llX + 12.0f * uiScale, rowY, 12.0f * uiScale, "ALT ASL", kMutedLabel);
        std::snprintf(buf, sizeof(buf), "%4.0f M", altM);
        AddTextRight(outVertices, font, llX + llW - 12.0f * uiScale, rowY, 14.0f * uiScale, buf, kWarmWhite);
        rowY += rowStep;

        if (aglM < 350.0f) {
            AddText(outVertices, font, llX + 12.0f * uiScale, rowY, 12.0f * uiScale, "AGL", kMutedLabel);
            std::snprintf(buf, sizeof(buf), "%3.0f M", aglM);
            AddTextRight(outVertices, font, llX + llW - 12.0f * uiScale, rowY, 13.5f * uiScale, buf, aglM < 35.0f && !player.weightOnWheels ? kAmber : kGreenConfirm);
        } else {
            AddText(outVertices, font, llX + 12.0f * uiScale, rowY, 12.0f * uiScale, "AGL", kMutedLabel);
            AddTextRight(outVertices, font, llX + llW - 12.0f * uiScale, rowY, 13.0f * uiScale, ">350 M", kMutedLabel);
        }
        rowY += rowStep;

        AddText(outVertices, font, llX + 12.0f * uiScale, rowY, 12.0f * uiScale, "V/S", kMutedLabel);
        std::snprintf(buf, sizeof(buf), "%+5.1f M/S", player.verticalSpeedMps);
        AddTextRight(outVertices, font, llX + llW - 12.0f * uiScale, rowY, 13.5f * uiScale, buf, kWarmWhite);
        rowY += rowStep;

        AddText(outVertices, font, llX + 12.0f * uiScale, rowY, 12.0f * uiScale, "HDG", kMutedLabel);
        std::snprintf(buf, sizeof(buf), "%03d DEG", static_cast<int>(std::round(hdgDeg)) % 360);
        AddTextRight(outVertices, font, llX + llW - 12.0f * uiScale, rowY, 13.5f * uiScale, buf, kWarmWhite);
        rowY += rowStep;

        // Throttle percentage + bar + RPM
        std::snprintf(buf, sizeof(buf), "THR %3.0f%%", player.controls.throttle * 100.0f);
        AddText(outVertices, font, llX + 12.0f * uiScale, rowY, 12.0f * uiScale, buf, kAmber);
        std::snprintf(buf, sizeof(buf), "%4.0f RPM", player.engines[0].rpm);
        AddTextRight(outVertices, font, llX + llW - 12.0f * uiScale, rowY, 12.0f * uiScale, buf, kWarmWhite);
        float barX = llX + 12.0f * uiScale;
        float barY = llY + llH - 12.0f * uiScale;
        float barW = llW - 24.0f * uiScale;
        AddQuad(outVertices, barX, barY, barX + barW, barY + 5.0f * uiScale, {0.15f, 0.17f, 0.20f, 0.9f});
        AddQuad(outVertices, barX, barY, barX + barW * Saturate(player.controls.throttle), barY + 5.0f * uiScale, kAmber);

        // --- COMPACT TACTICAL RADAR (Clearly stated 5.0 KM range, heading-up, airfield, waypoint & contacts) ---
        float radR = (isPortrait ? 56.0f : 66.0f) * uiScale;
        float radCx = isPortrait ? (pad + radR + 6.0f * uiScale) : (llX + llW + 22.0f * uiScale + radR);
        float radCy = isPortrait ? (llY - radR - 26.0f * uiScale) : (H - pad - radR - 6.0f * uiScale);
        const float kRadarRangeM = 5000.0f;

        AddPanel(outVertices, radCx - radR - 8.0f * uiScale, radCy - radR - 20.0f * uiScale,
                 (radR + 8.0f * uiScale) * 2.0f, (radR + 14.0f * uiScale) * 2.0f, kPanelBg, kPanelBorder);
        AddTextCentered(outVertices, font, radCx, radCy - radR - 15.0f * uiScale, 10.0f * uiScale, "RADAR 5.0 KM", kMutedLabel);
        AddCircleOutline(outVertices, {radCx, radCy}, radR, 32, 1.3f * uiScale, kPanelBorder);
        AddCircleOutline(outVertices, {radCx, radCy}, radR * 0.5f, 24, 1.0f * uiScale, {0.4f, 0.42f, 0.44f, 0.35f});

        // Player heading-up forward line & center aircraft chevron
        AddLine(outVertices, {radCx, radCy}, {radCx, radCy - radR * 0.25f}, 1.4f * uiScale, kGreenConfirm);
        AddTriangle(outVertices, {radCx, radCy - 5.0f * uiScale}, {radCx - 4.0f * uiScale, radCy + 4.0f * uiScale}, {radCx + 4.0f * uiScale, radCy + 4.0f * uiScale}, kWarmWhite);

        float hdgRad = hdgDeg * kDegToRad;
        float cosH = std::cos(hdgRad);
        float sinH = std::sin(hdgRad);
        auto worldToRadarPx = [&](const Vec3& wp, bool clampToRim) -> Vec2 {
            float dEast  = wp.x - player.position.x;
            float dNorth = (-wp.z) - (-player.position.z);
            // Rotate world (east, north) by -playerHeading so player forward is UP (-Y on screen)!
            float rx = ( dEast * cosH - dNorth * sinH) / kRadarRangeM;
            float ry = (-dEast * sinH - dNorth * cosH) / kRadarRangeM;
            Vec2 v{rx, ry};
            float len = v.Length();
            if (len > 0.94f && clampToRim) v = v * (0.94f / len);
            return {radCx + v.x * radR, radCy + v.y * radR};
        };

        // North cardinal 'N' tick on radar ring
        Vec2 northRim{radCx - sinH * (radR - 7.0f * uiScale), radCy - cosH * (radR - 7.0f * uiScale)};
        AddTextCentered(outVertices, font, northRim.x, northRim.y - 4.0f * uiScale, 9.5f * uiScale, "N", kAmber);

        // Home Airfield runway symbol on radar
        Vec2 rwyS = worldToRadarPx(GeoToWorld(0.0f, -800.0f, 18.0f), false);
        Vec2 rwyN = worldToRadarPx(GeoToWorld(0.0f,  800.0f, 18.0f), false);
        if ((rwyS - Vec2{radCx, radCy}).Length() < radR && (rwyN - Vec2{radCx, radCy}).Length() < radR) {
            AddLine(outVertices, rwyS, rwyN, 2.6f * uiScale, {0.65f, 0.72f, 0.80f, 0.85f});
        }

        // Active Waypoint on radar
        if (sim.HasActiveWaypoint()) {
            Vec2 wpR = worldToRadarPx(sim.GetWaypointWorld(), true);
            float s = 4.0f * uiScale;
            AddQuad(outVertices, wpR.x - s, wpR.y - s, wpR.x + s, wpR.y + s, kGreenConfirm);
        }

        // Hostile Contacts (Selected target distinguished by BOTH diamond shape + amber color;
        // occluded contacts freeze and fade as hollow uncertain marks!)
        for (const auto& rc : sim.GetRadarContacts()) {
            if (rc.uncertaintyFade <= 0.01f) continue;
            Vec2 cp = worldToRadarPx(rc.displayWorldPos, true);
            float alpha = rc.currentlyVisible ? 0.96f : (rc.uncertaintyFade * 0.65f);
            if (rc.isSelected) {
                Vec4 col{kAmber.x, kAmber.y, kAmber.z, alpha};
                float s = 5.5f * uiScale;
                if (rc.currentlyVisible) {
                    AddTriangle(outVertices, {cp.x, cp.y - s}, {cp.x + s, cp.y}, {cp.x, cp.y + s}, col);
                    AddTriangle(outVertices, {cp.x, cp.y - s}, {cp.x, cp.y + s}, {cp.x - s, cp.y}, col);
                } else {
                    AddCircleOutline(outVertices, cp, s, 4, 1.4f * uiScale, col); // Hollow uncertain diamond!
                }
            } else {
                Vec4 col{kRedWarn.x, kRedWarn.y, kRedWarn.z, alpha};
                float s = 4.0f * uiScale;
                if (rc.currentlyVisible) {
                    AddCircleOutline(outVertices, cp, s * 0.6f, 10, s, col);
                } else {
                    AddCircleOutline(outVertices, cp, s, 8, 1.2f * uiScale, col); // Hollow uncertain circle!
                }
            }
        }

        // --- LOWER-RIGHT: Ammunition, 8 Individual Rocket Indicators, Gear, Flaps & Component Damage Diagram ---
        float lrW = isPortrait ? (W * 0.48f) : 272.0f * uiScale;
        float lrH = 162.0f * uiScale;
        float lrX = W - pad - lrW;
        float lrY = H - pad - lrH;
        AddPanel(outVertices, lrX, lrY, lrW, lrH, kPanelBg, kPanelBorder);

        // Guns ammo + bar
        AddText(outVertices, font, lrX + 12.0f * uiScale, lrY + 10.0f * uiScale, 12.0f * uiScale, "GUNS", kMutedLabel);
        std::snprintf(buf, sizeof(buf), "%4d / 1600", player.gunAmmoRemaining);
        AddTextRight(outVertices, font, lrX + lrW - 12.0f * uiScale, lrY + 10.0f * uiScale, 13.5f * uiScale, buf,
                     player.gunAmmoRemaining < 240 ? kAmber : kWarmWhite);

        // 8 Individual Rocket Rail Indicators (4 Left wing + 4 Right wing matching actual rail bitmask!)
        AddText(outVertices, font, lrX + 12.0f * uiScale, lrY + 36.0f * uiScale, 12.0f * uiScale, "ROCKETS", kMutedLabel);
        float rktStartX = lrX + lrW - 12.0f * uiScale - (8.0f * 11.0f + 6.0f) * uiScale;
        for (int r = 0; r < 8; ++r) {
            // Order left-to-right visually across wings: Left 0,1,2,3 | gap | Right 7,6,5,4
            int railBit = (r < 4) ? r : (11 - r);
            bool present = (player.rocketRailMask & (1u << railBit)) != 0u;
            if (railBit < 4 && player.leftWingDetached) present = false;
            if (railBit >= 4 && player.rightWingDetached) present = false;

            float rx = rktStartX + static_cast<float>(r) * 11.0f * uiScale + (r >= 4 ? 6.0f * uiScale : 0.0f);
            float ry = lrY + 34.0f * uiScale;
            Vec4 rCol = present ? kAmber : Vec4{0.20f, 0.22f, 0.25f, 0.65f};
            AddQuad(outVertices, rx, ry + 3.0f * uiScale, rx + 6.5f * uiScale, ry + 16.0f * uiScale, rCol);
            if (present) {
                AddTriangle(outVertices, {rx + 3.25f * uiScale, ry - 1.5f * uiScale}, {rx, ry + 3.0f * uiScale}, {rx + 6.5f * uiScale, ry + 3.0f * uiScale}, kWarmWhite);
            }
        }

        // Gear & Flap state indicators (showing requested flap setting while moving!)
        const char* gearStr = (player.gearExtension > 0.98f) ? "DOWN"
                            : (player.gearExtension < 0.02f) ? "UP" : "TRANSIT";
        Vec4 gearCol = (player.gearExtension > 0.98f) ? kGreenConfirm
                     : (player.gearExtension < 0.02f) ? kWarmWhite : kAmber;
        AddText(outVertices, font, lrX + 12.0f * uiScale, lrY + 64.0f * uiScale, 11.5f * uiScale, "GEAR", kMutedLabel);
        AddText(outVertices, font, lrX + 68.0f * uiScale, lrY + 64.0f * uiScale, 12.5f * uiScale, gearStr, gearCol);

        float targetFlapExt = (player.flapTarget == FlapMode::Up) ? 0.0f : (player.flapTarget == FlapMode::Takeoff ? 0.5f : 1.0f);
        bool flapsMoving = std::fabs(player.flapExtension - targetFlapExt) > 0.03f;
        std::snprintf(buf, sizeof(buf), "%s%s", FlapModeName(player.flapTarget), flapsMoving ? "*" : "");
        AddText(outVertices, font, lrX + 12.0f * uiScale, lrY + 88.0f * uiScale, 11.5f * uiScale, "FLAPS", kMutedLabel);
        AddText(outVertices, font, lrX + 68.0f * uiScale, lrY + 88.0f * uiScale, 12.5f * uiScale, buf, flapsMoving ? kAmber : kWarmWhite);

        AddText(outVertices, font, lrX + 12.0f * uiScale, lrY + 134.0f * uiScale, 10.0f * uiScale, "H: HELP  F2: CLEAN  F3: DIAG", kMutedLabel);

        // Small Aircraft Damage Diagram with Separate Components (Engine, Fuselage, Left Wing, Right Wing, Tail)
        Vec2 dmgC{lrX + lrW - 52.0f * uiScale, lrY + 104.0f * uiScale};
        float ds = 1.0f * uiScale;
        Vec4 engCol  = IntegrityToColor(player.engines[0].IntegrityFraction(), player.engines[0].failed);
        Vec4 fusCol  = IntegrityToColor(player.fuselageIntegrity / kTuning.maxFuselageHp, player.catastrophicallyDestroyed);
        Vec4 lwCol   = IntegrityToColor(player.leftWingIntegrity / kTuning.maxWingHp, player.leftWingDetached);
        Vec4 rwCol   = IntegrityToColor(player.rightWingIntegrity / kTuning.maxWingHp, player.rightWingDetached);
        Vec4 tailCol = IntegrityToColor(player.tailIntegrity / kTuning.maxTailHp, player.tailDetached);

        // Engine nose block
        AddQuad(outVertices, dmgC.x - 4.5f * ds, dmgC.y - 26.0f * ds, dmgC.x + 4.5f * ds, dmgC.y - 17.0f * ds, engCol);
        // Fuselage spine
        AddQuad(outVertices, dmgC.x - 4.5f * ds, dmgC.y - 15.5f * ds, dmgC.x + 4.5f * ds, dmgC.y + 13.0f * ds, fusCol);
        // Left wing & Right wing
        if (!player.leftWingDetached) {
            AddQuad(outVertices, dmgC.x - 32.0f * ds, dmgC.y - 7.0f * ds, dmgC.x - 6.0f * ds, dmgC.y + 2.0f * ds, lwCol);
        } else {
            AddQuad(outVertices, dmgC.x - 14.0f * ds, dmgC.y - 7.0f * ds, dmgC.x - 6.0f * ds, dmgC.y + 2.0f * ds, lwCol);
        }
        if (!player.rightWingDetached) {
            AddQuad(outVertices, dmgC.x + 6.0f * ds, dmgC.y - 7.0f * ds, dmgC.x + 32.0f * ds, dmgC.y + 2.0f * ds, rwCol);
        } else {
            AddQuad(outVertices, dmgC.x + 6.0f * ds, dmgC.y - 7.0f * ds, dmgC.x + 14.0f * ds, dmgC.y + 2.0f * ds, rwCol);
        }
        // Tailplane
        if (!player.tailDetached) {
            AddQuad(outVertices, dmgC.x - 13.0f * ds, dmgC.y + 14.5f * ds, dmgC.x + 13.0f * ds, dmgC.y + 21.0f * ds, tailCol);
        }
    }

    // Benchmark progress subtle badge (only during --benchmark)
    if (isBenchmarkMode && !cleanCaptureModeF2) {
        AddPanel(outVertices, pad, pad, 265.0f * uiScale, 34.0f * uiScale, kPanelBg, kAmber);
        if (benchmarkTimeSec < 0.0f) {
            std::snprintf(buf, sizeof(buf), "BENCHMARK WARM-UP %.1f S", -benchmarkTimeSec);
        } else {
            std::snprintf(buf, sizeof(buf), "BENCHMARK %04.1f / 60.0 S", benchmarkTimeSec);
        }
        AddText(outVertices, font, pad + 12.0f * uiScale, pad + 9.0f * uiScale, 13.0f * uiScale, buf, kAmber);
    }

    // =========================================================================
    // 5. F3 DIAGNOSTIC TELEMETRY OVERLAY (All 21 required metrics!)
    // =========================================================================
    if (showDiagnosticsF3) {
        float dw = 345.0f * uiScale;
        float dh = 338.0f * uiScale;
        float dx = pad;
        float dy = 108.0f * uiScale;
        AddPanel(outVertices, dx, dy, dw, dh, kPanelBgSolid, kAmber);

        float ly = dy + 8.0f * uiScale;
        const float ls = 15.2f * uiScale;
        const float fs = 10.6f * uiScale;
        auto line = [&](const char* s, const Vec4& c = kWarmWhite) {
            AddText(outVertices, font, dx + 10.0f * uiScale, ly, fs, s, c);
            ly += ls;
        };

        const char* qNames[3] = {"LOW", "MEDIUM", "HIGH"};
        std::snprintf(buf, sizeof(buf), "DIAGNOSTICS [F3]  QUALITY: %s [F4]", qNames[std::clamp(diag.qualityPreset, 0, 2)]);
        line(buf, kAmber);

        if (diag.gpuTimeAvailable && diag.gpuFrameMs >= 0.0f) {
            std::snprintf(buf, sizeof(buf), "FPS: %.1f  CPU: %.2f MS  GPU: %.2f MS", diag.fps, diag.cpuFrameMs, diag.gpuFrameMs);
        } else {
            std::snprintf(buf, sizeof(buf), "FPS: %.1f  CPU: %.2f MS  GPU: UNAVAILABLE", diag.fps, diag.cpuFrameMs);
        }
        line(buf);

        std::snprintf(buf, sizeof(buf), "PHYS STEPS: %llu  DROPPED: %llu",
                      static_cast<unsigned long long>(sim.GetPhysicsTickCount()),
                      static_cast<unsigned long long>(sim.GetDroppedStepsCount()));
        line(buf);

        GeoPos gp = WorldToGeo(player.position);
        std::snprintf(buf, sizeof(buf), "POS E:%.0fM N:%.0fM ALT:%.1fM", gp.east, gp.north, gp.altitude);
        line(buf);

        std::snprintf(buf, sizeof(buf), "IAS: %.1f KM/H  TAS: %.1f  GS: %.1f KM/H",
                      iasKmh, player.trueAirspeedMps * 3.6f, player.groundSpeedMps * 3.6f);
        line(buf);

        std::snprintf(buf, sizeof(buf), "AOA: %+5.1f DEG  BETA: %+5.1f DEG",
                      player.alphaRad * kRadToDeg, player.betaRad * kRadToDeg);
        line(buf);

        std::snprintf(buf, sizeof(buf), "LOAD: %+4.2f G   V/S: %+5.1f M/S",
                      player.loadFactorG, player.verticalSpeedMps);
        line(buf);

        std::snprintf(buf, sizeof(buf), "POWER: %4.0f KW  RPM: %4.0f  THR: %3.0f%%",
                      player.engines[0].currentPowerKw, player.engines[0].rpm, player.controls.throttle * 100.0f);
        line(buf);

        std::snprintf(buf, sizeof(buf), "GEAR: %.2f (%s)  FLAPS: %.2f (%s)",
                      player.gearExtension, player.gearTargetDown ? "DN" : "UP",
                      player.flapExtension, FlapModeName(player.flapTarget));
        line(buf);

        const AircraftState* sel = sim.GetSelectedTarget();
        if (sel) {
            float tDist = (sel->position - player.position).Length();
            const AIController* aiCtrl = sim.GetAI().FindController(sel->id);
            const char* aiStr = aiCtrl ? AIStateToString(aiCtrl->state) : "NONE";
            std::snprintf(buf, sizeof(buf), "TGT #%d DIST: %.0f M  AI: %s", sel->id, tDist, aiStr);
            line(buf, kAmber);
        } else {
            line("TGT DIST: N/A (NO TARGET)  AI: N/A", kMutedLabel);
        }

        std::snprintf(buf, sizeof(buf), "PROJECTILES: %d  PARTICLES: %d",
                      sim.GetCombat().CountLiveProjectiles(), sim.GetCombat().CountActiveParticles());
        line(buf);

        std::snprintf(buf, sizeof(buf), "ACTIVE DEBRIS: %d", sim.GetCombat().CountActiveDebris());
        line(buf);

        std::snprintf(buf, sizeof(buf), "VISIBLE TRIS: %u  DRAW CALLS: %u", diag.visibleTriangles, diag.drawCalls);
        line(buf, kGreenConfirm);
    }

    // =========================================================================
    // 6. H EXPANDED CONTROLS REFERENCE PANEL
    // =========================================================================
    if (showControlsHelpH) {
        float hw = 390.0f * uiScale;
        float hh = 296.0f * uiScale;
        float hx = W - pad - hw;
        float hy = 90.0f * uiScale;
        AddPanel(outVertices, hx, hy, hw, hh, kPanelBgSolid, kAmber);
        float ly = hy + 10.0f * uiScale;
        const float ls = 17.0f * uiScale;
        auto hline = [&](const char* k, const char* desc) {
            AddText(outVertices, font, hx + 12.0f * uiScale, ly, 11.2f * uiScale, k, kAmber);
            AddText(outVertices, font, hx + 135.0f * uiScale, ly, 11.2f * uiScale, desc, kWarmWhite);
            ly += ls;
        };
        AddText(outVertices, font, hx + 12.0f * uiScale, ly, 13.0f * uiScale, "FLIGHT & COMBAT CONTROLS [H]", kAmber);
        ly += ls + 4.0f * uiScale;
        hline("W / S",        "THROTTLE UP / DOWN");
        hline("UP / DOWN",    "PITCH NOSE DOWN / PULL UP");
        hline("A / D",        "ROLL LEFT / RIGHT");
        hline("Q / E",        "YAW LEFT / RIGHT");
        hline("B",            "HOLD WHEEL BRAKES");
        hline("G",            "TOGGLE LANDING GEAR");
        hline("F",            "CYCLE FLAPS (TO / UP / LND)");
        hline("SPACE",        "FIRE WING GUNS");
        hline("R",            "FIRE UNGUIDED ROCKET");
        hline("TAB",          "CYCLE ENEMY TARGET");
        hline("C / HOLD V",   "CAMERA VIEW / LOOK BACK");
        hline("F2 / F3 / F4", "CLEAN HUD / DIAG / QUALITY");
        hline("ESC",          "PAUSE MENU");
    }

    // =========================================================================
    // 7. PHASE 1 READY PANEL, MISSION COMPLETE, MISSION FAILED & PAUSE MENU
    // =========================================================================
    if (sim.GetPhase() == MissionPhase::Ready && !isBenchmarkMode) {
        // Compact READY panel positioned cleanly at upper-center so the silver Kestrel K-1,
        // runway numbers, windsock, hangars, glittering sea and East Head lighthouse remain on full display!
        float rw = std::min(W - 2.0f * pad, 460.0f * uiScale);
        float rh = 132.0f * uiScale;
        float rx = W * 0.5f - rw * 0.5f;
        float ry = H * 0.14f;
        AddPanel(outVertices, rx, ry, rw, rh, kPanelBgSolid, kAmber);
        AddTextCentered(outVertices, font, W * 0.5f, ry + 12.0f * uiScale, 22.0f * uiScale, "BREAKWATER", kWarmWhite);
        AddTextCentered(outVertices, font, W * 0.5f, ry + 42.0f * uiScale, 14.0f * uiScale, "MISSION: HARBOR PATROL", kAmber);
        AddTextCentered(outVertices, font, W * 0.5f, ry + 68.0f * uiScale, 11.5f * uiScale, "TAKE OFF, CLEAR THE CHANNEL, INTERCEPT STRIKE & LAND", kMutedLabel);
        AddTextCentered(outVertices, font, W * 0.5f, ry + 98.0f * uiScale, 15.0f * uiScale, "PRESS ENTER TO START", kGreenConfirm);
    }

    if (sim.GetPhase() == MissionPhase::MissionComplete) {
        float mw = std::min(W - 2.0f * pad, 470.0f * uiScale);
        float mh = 295.0f * uiScale;
        float mx = W * 0.5f - mw * 0.5f;
        float my = H * 0.5f - mh * 0.5f;
        AddPanel(outVertices, mx, my, mw, mh, kPanelBgSolid, kGreenConfirm);
        AddTextCentered(outVertices, font, W * 0.5f, my + 14.0f * uiScale, 21.0f * uiScale, "MISSION COMPLETE", kGreenConfirm);

        const auto& tel = sim.GetCombat().GetTelemetry();
        float gunAcc = (tel.playerRoundsFired > 0)
            ? (100.0f * static_cast<float>(tel.playerRoundsHitEnemy) / static_cast<float>(tel.playerRoundsFired))
            : 0.0f;

        float ry = my + 52.0f * uiScale;
        const float rs = 23.0f * uiScale;
        auto statRow = [&](const char* label, const char* val, const Vec4& vc = kWarmWhite) {
            AddText(outVertices, font, mx + 24.0f * uiScale, ry, 13.0f * uiScale, label, kMutedLabel);
            AddTextRight(outVertices, font, mx + mw - 24.0f * uiScale, ry, 13.5f * uiScale, val, vc);
            ry += rs;
        };

        int mins = static_cast<int>(sim.GetMissionTimeSec()) / 60;
        float secs = std::fmod(sim.GetMissionTimeSec(), 60.0f);
        std::snprintf(buf, sizeof(buf), "%02d:%04.1f", mins, secs);
        statRow("ELAPSED TIME", buf);

        std::snprintf(buf, sizeof(buf), "%d / 4", sim.GetEnemiesDestroyed());
        statRow("AIRCRAFT DESTROYED", buf);

        std::snprintf(buf, sizeof(buf), "%.1f%% (%d / %d)", gunAcc, tel.playerRoundsHitEnemy, tel.playerRoundsFired);
        statRow("GUN ACCURACY", buf);

        std::snprintf(buf, sizeof(buf), "%d FIRED / %d HITS", tel.playerRocketsFired, tel.playerRocketsHitEnemy);
        statRow("ROCKETS", buf);

        std::snprintf(buf, sizeof(buf), "%.0f PTS", tel.playerDamageTaken);
        statRow("DAMAGE TAKEN", buf);

        std::snprintf(buf, sizeof(buf), "%d%s", sim.GetLandingScore(), sim.GetLandingScore() > 1000 ? " (PRECISION BONUS!)" : "");
        statRow("LANDING SCORE", buf, kGreenConfirm);

        std::snprintf(buf, sizeof(buf), "%d / 6500", sim.GetScore());
        statRow("TOTAL SCORE", buf, kAmber);

        std::snprintf(buf, sizeof(buf), "%d", sim.GetBestScore());
        statRow("BEST LOCAL SCORE", buf, kAmber);

        AddTextCentered(outVertices, font, W * 0.5f, my + mh - 30.0f * uiScale, 14.5f * uiScale, "PRESS ENTER TO FLY AGAIN", kWarmWhite);
    }

    if (sim.GetPhase() == MissionPhase::MissionFailed) {
        // Show live aftermath clearly on screen with compact upper-center failure card & immediate Enter retry!
        float fw = std::min(W - 2.0f * pad, 440.0f * uiScale);
        float fh = 138.0f * uiScale;
        float fx = W * 0.5f - fw * 0.5f;
        float fy = H * 0.18f;
        AddPanel(outVertices, fx, fy, fw, fh, kPanelBgSolid, kRedWarn);
        AddTextCentered(outVertices, font, W * 0.5f, fy + 14.0f * uiScale, 20.0f * uiScale, "MISSION FAILED", kRedWarn);
        AddTextCentered(outVertices, font, W * 0.5f, fy + 48.0f * uiScale, 14.0f * uiScale, sim.GetFailureReason(), kWarmWhite);
        std::snprintf(buf, sizeof(buf), "SCORE: %d   BEST LOCAL SCORE: %d", sim.GetScore(), sim.GetBestScore());
        AddTextCentered(outVertices, font, W * 0.5f, fy + 76.0f * uiScale, 12.0f * uiScale, buf, kMutedLabel);
        AddTextCentered(outVertices, font, W * 0.5f, fy + 104.0f * uiScale, 14.5f * uiScale, "PRESS ENTER TO RETRY IMMEDIATELY", kAmber);
    }

    if (sim.IsPaused()) {
        // Dim backdrop slightly
        AddQuad(outVertices, 0.0f, 0.0f, W, H, {0.01f, 0.015f, 0.025f, 0.45f});

        float pw = 340.0f * uiScale;
        float ph = 205.0f * uiScale;
        float px = W * 0.5f - pw * 0.5f;
        float py = H * 0.5f - ph * 0.5f;
        AddPanel(outVertices, px, py, pw, ph, kPanelBgSolid, kAmber);
        AddTextCentered(outVertices, font, W * 0.5f, py + 16.0f * uiScale, 20.0f * uiScale, "PAUSED", kAmber);

        const char* items[3] = {"RESUME", "RESTART MISSION", "EXIT"};
        for (int i = 0; i < 3; ++i) {
            float iy = py + 62.0f * uiScale + static_cast<float>(i) * 38.0f * uiScale;
            bool sel = (sim.GetPauseMenuIndex() == i);
            if (sel) {
                AddPanel(outVertices, px + 26.0f * uiScale, iy - 6.0f * uiScale, pw - 52.0f * uiScale, 30.0f * uiScale,
                         {0.18f, 0.14f, 0.06f, 0.85f}, kAmber);
            }
            AddTextCentered(outVertices, font, W * 0.5f, iy, 14.5f * uiScale, items[i], sel ? kAmber : kWarmWhite);
        }
        AddTextCentered(outVertices, font, W * 0.5f, py + ph - 22.0f * uiScale, 10.5f * uiScale, "UP / DOWN AND ENTER TO CONFIRM", kMutedLabel);
    }
}

} // namespace bw
