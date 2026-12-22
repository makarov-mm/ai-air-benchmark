// BREAKWATER - head-up display, menus and diagnostics.
#include "game/hud.h"

#include <cstdio>

#include "sim/ai.h"

namespace bw {
namespace {

const uint32_t kWhite = rgba(0.92f, 0.86f, 0.74f);
const uint32_t kDim = rgba(0.62f, 0.60f, 0.54f);
const uint32_t kAmber = rgba(1.0f, 0.56f, 0.10f);
const uint32_t kGreen = rgba(0.22f, 0.90f, 0.32f);
const uint32_t kRed = rgba(1.0f, 0.14f, 0.09f);
const uint32_t kPanel = rgba(0.012f, 0.018f, 0.024f, 0.58f);
const uint32_t kPanelEdge = rgba(0.92f, 0.86f, 0.74f, 0.22f);

// Vertical layout of the messages in the center column (event message, landing guidance, warnings). The blocks
// are placed from top to bottom. A block that would cover the gunsight is moved below it and the following blocks
// move with it, so no message is ever stacked over the gunsight.
struct CenterColumn {
    bool sight = false;
    float sightX = 0.0f, sightY = 0.0f, sightR = 0.0f;
    float nextTop = 0.0f;
    // Returns the top edge for a block of the given height that is centered on cx.
    float place(float cx, float halfWidth, float top, float height, float gap) {
        top = maxf(top, nextTop);
        if (sight && absf(sightX - cx) < halfWidth + sightR && top < sightY + sightR && top + height > sightY - sightR) top = sightY + sightR + gap;
        nextTop = top + height + gap;
        return top;
    }
};

struct Ctx {
    UiDraw& ui;
    const Sim& sim;
    const HudInfo& info;
    float w, h, s;
    bool portrait;
    CenterColumn& column;
};

bool project(const Ctx& c, Vec3 world, float& x, float& y) {
    Vec4 clip = c.info.viewProj * Vec4{world - c.info.camPos, 1.0f};
    if (clip.w <= 0.05f) return false;
    x = (clip.x / clip.w * 0.5f + 0.5f) * c.w;
    y = (clip.y / clip.w * 0.5f + 0.5f) * c.h;
    return true;
}

void panel(const Ctx& c, float x0, float y0, float x1, float y1) {
    c.ui.rect(x0, y0, x1, y1, kPanel);
    c.ui.rectOutline(x0, y0, x1, y1, 1.0f, kPanelEdge);
}

void labelValue(const Ctx& c, float x, float y, float valueX, const char* label, const char* value, uint32_t valueColor = kWhite) {
    c.ui.text(x, y, 9.5f * c.s, kDim, Align::Left, label);
    c.ui.text(valueX, y, 13.0f * c.s, valueColor, Align::Right, value);
}

uint32_t healthColor(float hp, bool lost) {
    if (lost) return rgba(0.10f, 0.10f, 0.10f, 0.9f);
    return hp > 0.6f ? kGreen : (hp > 0.25f ? kAmber : kRed);
}

// Arrow at the edge of an ellipse around the screen center pointing toward a direction given in view space.
void edgeArrow(const Ctx& c, Vec3 viewDir, uint32_t color, float size) {
    float ang = std::atan2(viewDir.x, viewDir.y); // 0 = up, clockwise
    float cx = c.w * 0.5f, cy = c.h * 0.5f;
    float rx = c.w * 0.42f, ry = c.h * 0.36f;
    float sx = std::sin(ang), sy = -std::cos(ang);
    Vec2 tip{cx + sx * rx, cy + sy * ry};
    Vec2 dir{sx, sy};
    Vec2 side{-dir.y, dir.x};
    Vec2 base = tip - dir * size;
    c.ui.triangle(tip, base + side * (size * 0.55f), base - side * (size * 0.55f), color);
}

Vec3 toView(const Ctx& c, Vec3 worldDir) {
    return {dot(worldDir, c.info.camRight), dot(worldDir, c.info.camUp), dot(worldDir, c.info.camForward)};
}

int totalRounds(const Aircraft& a) {
    int n = 0;
    for (int i = 0; i < a.spec->gunCount; ++i) n += a.ammo[i];
    return n;
}

const char* typeLabel(AircraftType t) { return t == AircraftType::Manta ? "MANTA" : (t == AircraftType::Viper ? "VIPER" : "KESTREL"); }

// ---- World-anchored symbology: gunsight, lead indicator, targets, markers ----------------------------------
void drawSymbology(const Ctx& c) {
    const Sim& sim = c.sim;
    const Aircraft& p = sim.player();
    const Mission& m = sim.mission;
    float s = c.s;
    bool alive = p.active() && p.state == AircraftState::Flying;
    // Gunsight at the projected convergence point of the guns.
    if (c.info.forwardView && alive) {
        Aircraft interp = p;
        interp.pos = lerp(p.prevPos, p.pos, c.info.alpha);
        interp.rot = nlerp(p.prevRot, p.rot, c.info.alpha);
        float gx, gy;
        if (project(c, sim.convergencePoint(interp), gx, gy)) {
            uint32_t col = rgba(1.0f, 0.74f, 0.30f, 0.95f);
            float r = 20.0f * s;
            c.column.sight = true;
            c.column.sightX = gx;
            c.column.sightY = gy;
            c.column.sightR = r * 1.75f + 3.0f * s;
            c.ui.circle(gx, gy, r, 1.6f * s, col, 40);
            c.ui.disc(gx, gy, 1.9f * s, col, 12);
            for (int k = 0; k < 4; ++k) {
                float a = static_cast<float>(k) * kHalfPi;
                float dx = std::cos(a), dy = std::sin(a);
                c.ui.line(gx + dx * r * 1.15f, gy + dy * r * 1.15f, gx + dx * r * 1.75f, gy + dy * r * 1.75f, 1.6f * s, col);
            }
            // Brief hit confirmation.
            float since = m.clock - m.hitMarkerTime;
            if (since >= 0.0f && since < 0.22f) {
                uint32_t hc = withAlpha(kWhite, 1.0f - since / 0.22f);
                for (int k = 0; k < 4; ++k) {
                    float a = kPi * 0.25f + static_cast<float>(k) * kHalfPi;
                    float dx = std::cos(a), dy = std::sin(a);
                    c.ui.line(gx + dx * r * 0.45f, gy + dy * r * 0.45f, gx + dx * r * 0.95f, gy + dy * r * 0.95f, 2.2f * s, hc);
                }
            }
        }
    }
    // Hostile aircraft: designator on the selected target, small marks on other visible contacts, edge arrows.
    for (int i = 1; i < kMaxAircraft; ++i) {
        const Aircraft& e = sim.aircraft[static_cast<size_t>(i)];
        if (!sim.enemyAlive(i) || !m.contactVisible[static_cast<size_t>(i)]) continue;
        bool selected = i == m.selectedTarget;
        Vec3 epos = lerp(e.prevPos, e.pos, c.info.alpha);
        float dist = distance(epos, p.pos);
        float x, y;
        bool on = project(c, epos, x, y) && x > 8.0f && x < c.w - 8.0f && y > 8.0f && y < c.h - 8.0f;
        uint32_t col = selected ? kAmber : kRed;
        if (on) {
            float half = clampf(e.spec->wingSpan * 0.7f / maxf(dist, 1.0f) * c.h, 9.0f * s, 60.0f * s);
            if (selected) {
                float k = half * 0.45f;
                for (int q = 0; q < 4; ++q) {
                    float sx = (q & 1) ? 1.0f : -1.0f, sy = (q & 2) ? 1.0f : -1.0f;
                    c.ui.line(x + sx * half, y + sy * half, x + sx * (half - k), y + sy * half, 1.6f * s, col);
                    c.ui.line(x + sx * half, y + sy * half, x + sx * half, y + sy * (half - k), 1.6f * s, col);
                }
                char buf[48];
                std::snprintf(buf, sizeof(buf), "%s %d M", typeLabel(e.spec->type), static_cast<int>(dist + 0.5f));
                if (!c.info.cleanMode) c.ui.text(x, y + half + 15.0f * s, 9.5f * s, col, Align::Center, buf);
            } else {
                Vec2 pts[3] = {{x, y - half - 4.0f * s}, {x - 5.0f * s, y - half - 12.0f * s}, {x + 5.0f * s, y - half - 12.0f * s}};
                c.ui.polyline(pts, 3, 1.4f * s, col, true);
            }
        } else {
            edgeArrow(c, toView(c, epos - c.info.camPos), col, (selected ? 20.0f : 15.0f) * s);
        }
        // Lead indicator for the selected target: where to put the gunsight for the current geometry.
        if (selected && alive && c.info.forwardView && dist < 1000.0f) {
            Vec3 lead;
            float tof = 0.0f;
            if (sim.computeLead(p, e, lead, tof)) {
                float lx, ly;
                // The lead point is computed at tick time; shift it with the interpolated shooter position.
                lead += lerp(p.prevPos, p.pos, c.info.alpha) - p.pos;
                if (project(c, lead, lx, ly)) {
                    uint32_t lc = rgba(0.30f, 0.95f, 0.55f, 0.85f);
                    c.ui.circle(lx, ly, 6.0f * s, 1.4f * s, lc, 20);
                    c.ui.line(lx - 10.0f * s, ly, lx - 6.0f * s, ly, 1.4f * s, lc);
                    c.ui.line(lx + 6.0f * s, ly, lx + 10.0f * s, ly, 1.4f * s, lc);
                }
            }
        }
    }
    // Navigation marker.
    if (m.marker.active && !c.info.cleanMode && alive) {
        float x, y;
        float dist = distance(m.marker.pos, p.pos);
        if (project(c, m.marker.pos, x, y) && x > 20.0f && x < c.w - 20.0f && y > 20.0f && y < c.h - 20.0f) {
            float r = 9.0f * s;
            Vec2 pts[4] = {{x, y - r}, {x + r, y}, {x, y + r}, {x - r, y}};
            c.ui.polyline(pts, 4, 1.5f * s, kWhite, true);
            char buf[64];
            if (dist >= 1000.0f) std::snprintf(buf, sizeof(buf), "%s %.1f KM", m.marker.label, static_cast<double>(dist / 1000.0f));
            else std::snprintf(buf, sizeof(buf), "%s %d M", m.marker.label, static_cast<int>(dist));
            // The label sits above the marker. When the aircraft points at the marker, the label moves below the gunsight.
            const CenterColumn& col = c.column;
            float size = 9.5f * s;
            float labelY = y - r - 7.0f * s;
            float halfW = UiDraw::textWidth(size, buf) * 0.5f;
            if (col.sight && absf(x - col.sightX) < halfW + col.sightR && labelY - size < col.sightY + col.sightR && labelY > col.sightY - col.sightR)
                labelY = maxf(y + r, col.sightY + col.sightR) + size + 3.0f * s;
            c.ui.text(x, labelY, size, kWhite, Align::Center, buf);
        } else {
            edgeArrow(c, toView(c, m.marker.pos - c.info.camPos), withAlpha(kWhite, 0.8f), 14.0f * s);
        }
    }
    // Direction of incoming fire.
    float sinceHit = m.clock - m.incomingTime;
    if (sinceHit >= 0.0f && sinceHit < 1.4f && alive) {
        Vec3 v = toView(c, m.incomingDir);
        float ang = std::atan2(v.x, v.y);
        float a0 = ang - 0.32f - kHalfPi, a1 = ang + 0.32f - kHalfPi;
        c.ui.arc(c.w * 0.5f, c.h * 0.5f, minf(c.w, c.h) * 0.30f, a0, a1, 4.0f * s, withAlpha(kRed, 0.75f * (1.0f - sinceHit / 1.4f)), 14);
    }
}

// ---- Fixed panels ----------------------------------------------------------------------------------------
void drawTopPanels(const Ctx& c) {
    const Mission& m = c.sim.mission;
    float s = c.s;
    float pad = 14.0f * s;
    // Top left: mission, objective, kills.
    float pw = (c.portrait ? 250.0f : 318.0f) * s;
    panel(c, pad, pad, pad + pw, pad + 62.0f * s);
    c.ui.text(pad + 10.0f * s, pad + 18.0f * s, 11.5f * s, kAmber, Align::Left, "HARBOR PATROL");
    c.ui.text(pad + 10.0f * s, pad + 36.0f * s, c.portrait ? 8.0f * s : 9.5f * s, kWhite, Align::Left, missionObjective(m));
    c.ui.textf(pad + 10.0f * s, pad + 53.0f * s, 9.5f * s, kDim, Align::Left, "DESTROYED %d / 4", m.kills);
    // Top right: time and score.
    float rw = 150.0f * s;
    panel(c, c.w - pad - rw, pad, c.w - pad, pad + 46.0f * s);
    float clock = c.sim.missionOver() ? m.endClock : m.clock;
    int secs = static_cast<int>(clock);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", secs / 60, secs % 60);
    labelValue(c, c.w - pad - rw + 10.0f * s, pad + 19.0f * s, c.w - pad - 10.0f * s, "TIME", buf);
    std::snprintf(buf, sizeof(buf), "%d", m.score);
    labelValue(c, c.w - pad - rw + 10.0f * s, pad + 38.0f * s, c.w - pad - 10.0f * s, "SCORE", buf);
}

void drawHeadingTape(const Ctx& c) {
    const Aircraft& p = c.sim.player();
    float s = c.s;
    float heading = aircraftHeading(p) * kRadToDeg;
    float cx = c.w * 0.5f;
    float y = (c.portrait ? 96.0f : 30.0f) * s;
    float halfW = minf(150.0f * s, c.w * 0.26f);
    float pxPerDeg = halfW / 45.0f;
    c.ui.rect(cx - halfW, y - 13.0f * s, cx + halfW, y + 9.0f * s, rgba(0.012f, 0.018f, 0.024f, 0.38f));
    int first = static_cast<int>(std::floor((heading - 45.0f) / 10.0f)) * 10;
    for (int d = first; d <= static_cast<int>(heading + 46.0f); d += 10) {
        float x = cx + (static_cast<float>(d) - heading) * pxPerDeg;
        if (x < cx - halfW + 2.0f || x > cx + halfW - 2.0f) continue;
        int deg = ((d % 360) + 360) % 360;
        bool major = deg % 30 == 0;
        c.ui.line(x, y + 9.0f * s, x, y + (major ? 2.0f : 5.0f) * s, 1.2f * s, withAlpha(kWhite, 0.8f));
        if (major) {
            const char* txt = nullptr;
            char buf[8];
            if (deg == 0) txt = "N"; else if (deg == 90) txt = "E"; else if (deg == 180) txt = "S"; else if (deg == 270) txt = "W";
            else { std::snprintf(buf, sizeof(buf), "%02d", deg / 10); txt = buf; }
            c.ui.text(x, y - 2.0f * s, 8.5f * s, (deg % 90 == 0) ? kAmber : kWhite, Align::Center, txt);
        }
    }
    c.ui.triangle({cx, y + 10.0f * s}, {cx - 5.0f * s, y + 17.0f * s}, {cx + 5.0f * s, y + 17.0f * s}, kAmber);
}

void drawFlightPanel(const Ctx& c) {
    const Aircraft& p = c.sim.player();
    float s = c.s;
    float pad = 14.0f * s;
    float pw = (c.portrait ? 190.0f : 196.0f) * s, ph = 136.0f * s;
    float x0 = pad, y1 = c.h - pad - (c.portrait ? c.h * 0.02f : 0.0f), y0 = y1 - ph;
    panel(c, x0, y0, x0 + pw, y1);
    char buf[48];
    float lx = x0 + 10.0f * s, vx = x0 + pw - 10.0f * s;
    float row = 18.0f * s, y = y0 + 19.0f * s;
    std::snprintf(buf, sizeof(buf), "%d KM/H", static_cast<int>(p.ias * kMsToKmh + 0.5f));
    labelValue(c, lx, y, vx, "IAS", buf, p.stall > 0.5f && !p.weightOnWheels ? kRed : kWhite); y += row;
    std::snprintf(buf, sizeof(buf), "%d M ASL", static_cast<int>(p.pos.y + 0.5f));
    labelValue(c, lx, y, vx, "ALT", buf); y += row;
    if (p.agl < 300.0f) std::snprintf(buf, sizeof(buf), "%d M AGL", static_cast<int>(maxf(p.agl, 0.0f) + 0.5f));
    else std::snprintf(buf, sizeof(buf), "---");
    labelValue(c, lx, y, vx, "HEIGHT", buf, p.agl < 60.0f && !p.weightOnWheels ? kAmber : kWhite); y += row;
    std::snprintf(buf, sizeof(buf), "%+.1f M/S", static_cast<double>(p.verticalSpeed));
    labelValue(c, lx, y, vx, "V/S", buf); y += row;
    int hdg = static_cast<int>(aircraftHeading(p) * kRadToDeg + 0.5f) % 360;
    std::snprintf(buf, sizeof(buf), "%03d", hdg);
    labelValue(c, lx, y, vx, "HDG", buf); y += row;
    std::snprintf(buf, sizeof(buf), "%d %%", static_cast<int>(c.sim.throttleLever * 100.0f + 0.5f));
    labelValue(c, lx, y, vx, "THR", buf); y += row;
    std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(p.engineRpm[0] + 0.5f));
    labelValue(c, lx, y, vx, "RPM", buf, componentHealth(p, CompEngine0) < 0.6f ? kAmber : kWhite);
}

void drawWeaponPanel(const Ctx& c) {
    const Aircraft& p = c.sim.player();
    float s = c.s;
    float pad = 14.0f * s;
    float pw = (c.portrait ? 176.0f : 236.0f) * s, ph = 136.0f * s;
    float x1 = c.w - pad, y1 = c.h - pad - (c.portrait ? c.h * 0.02f : 0.0f), x0 = x1 - pw, y0 = y1 - ph;
    panel(c, x0, y0, x1, y1);
    char buf[48];
    float lx = x0 + 10.0f * s;
    float vx = x0 + pw * (c.portrait ? 0.98f : 0.66f) - 4.0f * s;
    float row = 18.0f * s, y = y0 + 19.0f * s;
    int rounds = totalRounds(p);
    std::snprintf(buf, sizeof(buf), "%d", rounds);
    labelValue(c, lx, y, vx, "GUNS", buf, rounds == 0 ? kRed : (rounds < 240 ? kAmber : kWhite)); y += row;
    // Eight individual rocket indicators: left wing outboard to right wing outboard.
    c.ui.text(lx, y, 9.5f * s, kDim, Align::Left, "RKT");
    {
        const int order[8] = {0, 2, 4, 6, 7, 5, 3, 1}; // rails from the left tip inward, then right inward to tip
        float bx = lx + 34.0f * s;
        for (int k = 0; k < 8; ++k) {
            bool on = order[k] < p.spec->rocketCount && p.rocketOnRail[order[k]];
            float x = bx + static_cast<float>(k) * 8.6f * s + (k >= 4 ? 5.0f * s : 0.0f);
            if (on) c.ui.rect(x, y - 10.0f * s, x + 5.0f * s, y + 1.0f * s, kWhite);
            else c.ui.rectOutline(x, y - 10.0f * s, x + 5.0f * s, y + 1.0f * s, 1.0f, withAlpha(kDim, 0.7f));
        }
    }
    y += row;
    const char* gear = p.gearBroken ? "DAMAGED" : (p.gearPos > 0.97f ? "DOWN" : (p.gearPos < 0.03f ? "UP" : "MOVING"));
    labelValue(c, lx, y, vx, "GEAR", gear, p.gearBroken ? kRed : (p.gearPos > 0.97f ? kGreen : (p.gearPos < 0.03f ? kWhite : kAmber))); y += row;
    labelValue(c, lx, y, vx, "FLAPS", flapName(p.flapSetting), absf(p.flapPos - flapTarget(p.flapSetting)) > 0.03f ? kAmber : kWhite); y += row;
    // Damage diagram: plan view with one shape per component.
    float cx = c.portrait ? x0 + pw * 0.5f : x0 + pw * 0.84f;
    float cy = c.portrait ? y1 - 26.0f * s : y0 + ph * 0.52f;
    float u = (c.portrait ? 2.6f : 4.4f) * s;
    auto comp = [&](Component k) { return healthColor(componentHealth(p, k), p.detached[k]); };
    auto quadU = [&](float ax, float ay, float bx, float by, float ex, float ey, float fx, float fy, uint32_t col) {
        c.ui.quad({cx + ax * u, cy + ay * u}, {cx + bx * u, cy + by * u}, {cx + ex * u, cy + ey * u}, {cx + fx * u, cy + fy * u}, withAlpha(col, 0.9f));
    };
    quadU(-0.9f, -7.0f, 0.9f, -7.0f, 1.0f, -4.6f, -1.0f, -4.6f, comp(CompEngine0));           // engine (nose)
    quadU(-1.0f, -4.3f, 1.0f, -4.3f, 0.45f, 6.6f, -0.45f, 6.6f, comp(CompFuselage));          // fuselage
    quadU(-1.3f, -2.6f, -1.3f, 0.6f, -8.0f, -0.2f, -8.0f, -1.9f, comp(CompWingL));            // left wing
    quadU(1.3f, -2.6f, 8.0f, -1.9f, 8.0f, -0.2f, 1.3f, 0.6f, comp(CompWingR));                // right wing
    quadU(-3.0f, 6.0f, 3.0f, 6.0f, 3.0f, 7.6f, -3.0f, 7.6f, comp(CompTail));                  // tail
    if (!c.portrait) c.ui.text(cx, y1 - 8.0f * s, 8.0f * s, kDim, Align::Center, "DAMAGE");
    (void)y;
}

void drawRadar(const Ctx& c) {
    const Sim& sim = c.sim;
    const Aircraft& p = sim.player();
    const Mission& m = sim.mission;
    float s = c.s;
    float pad = 14.0f * s;
    float R = (c.portrait ? 46.0f : 58.0f) * s;
    float cx = pad + R + 4.0f * s;
    float cy = c.h - pad - 136.0f * s - R - 30.0f * s - (c.portrait ? c.h * 0.02f : 0.0f);
    const float range = 6000.0f;
    c.ui.disc(cx, cy, R, rgba(0.012f, 0.018f, 0.024f, 0.5f), 40);
    c.ui.circle(cx, cy, R, 1.2f * s, kPanelEdge, 48);
    c.ui.circle(cx, cy, R * 0.5f, 1.0f, withAlpha(kPanelEdge, 0.6f), 32);
    c.ui.text(cx, cy + R + 13.0f * s, 8.5f * s, kDim, Align::Center, "RADAR 6 KM");
    float hdg = aircraftHeading(p);
    Vec3 fwd = headingDir(hdg);
    Vec3 right{std::cos(hdg), 0.0f, std::sin(hdg)};
    auto place = [&](Vec3 world, float& x, float& y) {
        Vec3 d = world - p.pos;
        float f = dot(d, fwd) / range, r = dot(d, right) / range;
        float len = std::sqrt(f * f + r * r);
        bool inside = len <= 0.96f;
        if (!inside) { f *= 0.96f / len; r *= 0.96f / len; }
        x = cx + r * R;
        y = cy - f * R;
        return inside;
    };
    // North mark on the rim.
    {
        float nx = -std::sin(hdg), ny = -std::cos(hdg); // screen direction of north when the heading is up
        c.ui.text(cx + nx * (R - 9.0f * s), cy + ny * (R - 9.0f * s) + 3.5f * s, 8.0f * s, kAmber, Align::Center, "N");
    }
    // Own aircraft: heading up.
    c.ui.triangle({cx, cy - 6.0f * s}, {cx - 4.0f * s, cy + 4.0f * s}, {cx + 4.0f * s, cy + 4.0f * s}, kWhite);
    // Airfield.
    float x, y;
    place(enu(0.0f, 0.0f, kRunwayAltitude), x, y);
    c.ui.rectOutline(x - 3.5f * s, y - 3.5f * s, x + 3.5f * s, y + 3.5f * s, 1.3f * s, rgba(0.45f, 0.80f, 1.0f));
    // Waypoint.
    if (m.marker.active) {
        place(m.marker.pos, x, y);
        Vec2 pts[4] = {{x, y - 4.5f * s}, {x + 4.5f * s, y}, {x, y + 4.5f * s}, {x - 4.5f * s, y}};
        c.ui.polyline(pts, 4, 1.3f * s, kWhite, true);
    }
    // Hostile contacts.
    for (int i = 1; i < kMaxAircraft; ++i) {
        if (!sim.enemyAlive(i)) continue;
        bool visible = m.contactVisible[static_cast<size_t>(i)];
        float age = m.clock - m.contactLastSeen[static_cast<size_t>(i)];
        if (!visible && (m.contactLastSeen[static_cast<size_t>(i)] < -50.0f || age > 25.0f)) continue;
        Vec3 pos = visible ? sim.aircraft[static_cast<size_t>(i)].pos : m.contactLastPos[static_cast<size_t>(i)];
        place(pos, x, y);
        bool selected = i == m.selectedTarget;
        if (visible) {
            if (selected) {
                c.ui.quad({x, y - 5.5f * s}, {x + 5.5f * s, y}, {x, y + 5.5f * s}, {x - 5.5f * s, y}, kAmber);
                c.ui.circle(x, y, 8.5f * s, 1.2f * s, kAmber, 20);
            } else {
                c.ui.triangle({x, y - 4.5f * s}, {x - 4.0f * s, y + 3.5f * s}, {x + 4.0f * s, y + 3.5f * s}, kRed);
            }
        } else {
            // Last known position: hollow, fading mark.
            float fade = saturate(1.0f - age / 25.0f);
            uint32_t col = withAlpha(selected ? kAmber : kRed, 0.25f + 0.5f * fade);
            c.ui.circle(x, y, 4.5f * s, 1.2f * s, col, 14);
            c.ui.text(x, y + 3.2f * s, 6.5f * s, col, Align::Center, "?");
        }
    }
}

// ---- Warnings, prompts, messages --------------------------------------------------------------------------
void drawWarnings(const Ctx& c) {
    const Sim& sim = c.sim;
    const Aircraft& p = sim.player();
    const Mission& m = sim.mission;
    float s = c.s;
    if (sim.missionOver() || m.phase == MissionPhase::Ready) return;
    struct Line { const char* text; uint32_t color; char buf[64]; };
    Line lines[2];
    int count = 0;
    auto add = [&](const char* text, uint32_t color) {
        if (count < 2) { lines[count].text = text; lines[count].color = color; ++count; }
    };
    bool airborne = !p.weightOnWheels && p.active();
    bool blink = std::fmod(c.info.uiTime, 0.7f) < 0.45f;
    bool landingConfig = p.gearPos > 0.9f && p.ias < 75.0f;
    if (m.outside) {
        std::snprintf(lines[count].buf, sizeof(lines[count].buf), "RETURN TO PATROL AREA  %d", static_cast<int>(std::ceil(maxf(m.boundaryCountdown, 0.0f))));
        add(lines[count].buf, kRed);
    }
    if (airborne && p.verticalSpeed < -8.0f && p.agl < 450.0f && p.agl / maxf(-p.verticalSpeed, 0.1f) < 4.0f && !landingConfig) add("PULL UP", kRed);
    if (airborne && p.stall > 0.5f) add("STALL", kRed);
    if (!m.outside && (m.boundaryWarning || m.ceilingWarning)) add(m.ceilingWarning ? "CEILING 4000 M" : "PATROL AREA BOUNDARY", kAmber);
    if (componentHealth(p, CompEngine0) < 0.6f && p.active()) add("ENGINE DAMAGED", kAmber);
    if (airborne && p.gearPos > 0.5f && p.ias > 92.0f) add("GEAR DOWN", kAmber);
    if (totalRounds(p) < 240 && sim.livingEnemies() > 0) add("LOW AMMO", kAmber);
    float nominal = c.h * (c.portrait ? 0.20f : 0.235f);
    for (int i = 0; i < count; ++i) {
        bool urgent = lines[i].color == kRed;
        float size = (i == 0 ? 17.0f : 12.0f) * s;
        float tw = UiDraw::textWidth(size, lines[i].text);
        float half = tw * 0.5f + 12.0f * s;
        float top = c.column.place(c.w * 0.5f, half, nominal - size - 6.0f * s, size + 13.0f * s, 4.0f * s);
        nominal += 30.0f * s;
        if (urgent && !blink) continue; // blinking: the place stays reserved
        float y = top + size + 6.0f * s;
        c.ui.rect(c.w * 0.5f - half, top, c.w * 0.5f + half, y + 7.0f * s, rgba(0.012f, 0.018f, 0.024f, 0.5f));
        c.ui.text(c.w * 0.5f, y, size, lines[i].color, Align::Center, lines[i].text, 0.03f);
    }
    // Direction back into the patrol area.
    if (m.outside) {
        Vec3 toCenter = enu(kPatrolCenterEast, kPatrolCenterNorth, p.pos.y) - p.pos;
        edgeArrow(c, toView(c, toCenter), kRed, 26.0f * s);
    }
}

void drawMessages(const Ctx& c) {
    const Mission& m = c.sim.mission;
    float s = c.s;
    // Event message: top center, below the heading tape.
    if (m.eventMessageTime > 0.0f && m.eventMessage[0]) {
        float a = saturate(m.eventMessageTime / 0.5f);
        float size = (c.portrait ? 12.0f : 14.0f) * s;
        float tw = UiDraw::textWidth(size, m.eventMessage);
        float half = tw * 0.5f + 12.0f * s;
        float top = c.column.place(c.w * 0.5f, half, (c.portrait ? 150.0f : 84.0f) * s - size - 6.0f * s, size + 13.0f * s, 4.0f * s);
        float y = top + size + 6.0f * s;
        c.ui.rect(c.w * 0.5f - half, top, c.w * 0.5f + half, y + 7.0f * s, rgba(0.012f, 0.018f, 0.024f, 0.5f * a));
        c.ui.text(c.w * 0.5f, y, size, withAlpha(kAmber, a), Align::Center, m.eventMessage);
    }
    // Control prompts during the takeoff: low center, clear of the aircraft.
    const char* prompt = m.gearBlockedTime > 0.0f ? promptText(Prompt::GearBlocked) : promptText(m.prompt);
    if (prompt[0] && !c.sim.missionOver() && m.phase != MissionPhase::Ready) {
        float y = c.h * (c.portrait ? 0.80f : 0.86f);
        float size = 14.0f * s;
        float tw = UiDraw::textWidth(size, prompt);
        c.ui.rect(c.w * 0.5f - tw * 0.5f - 14.0f * s, y - size - 7.0f * s, c.w * 0.5f + tw * 0.5f + 14.0f * s, y + 8.0f * s, kPanel);
        c.ui.text(c.w * 0.5f, y, size, kWhite, Align::Center, prompt);
    }
}

// Return to base: status, runway heading, distance to the threshold, gear and flap reminders. The panel uses the
// event message position at the top center (above the band where the edge arrows travel) and waits until the
// AREA CLEAR message has gone.
void drawLandingGuidance(const Ctx& c) {
    const Mission& m = c.sim.mission;
    const Aircraft& p = c.sim.player();
    if (m.phase != MissionPhase::ReturnToBase || c.sim.missionOver() || !p.active()) return;
    if (m.eventMessageTime > 0.0f && m.eventMessage[0]) return;
    float s = c.s;
    float size = (c.portrait ? 9.0f : 10.0f) * s;
    float lineStep = (c.portrait ? 14.0f : 15.0f) * s;
    float nominalTop = (c.portrait ? 132.0f : 58.0f) * s;
    float cx = c.w * 0.5f;
    if (p.weightOnWheels) {
        // On the ground: the mission ends below 25 km/h on the runway.
        if (length(p.vel) * kMsToKmh < 25.0f) return;
        const char* text = "B \xE2\x80\x94 WHEEL BRAKES";
        float half = UiDraw::textWidth(size, text) * 0.5f + 12.0f * s;
        float top = c.column.place(cx, half, nominalTop, size + 13.0f * s, 4.0f * s);
        c.ui.rect(cx - half, top, cx + half, top + size + 13.0f * s, kPanel);
        c.ui.text(cx, top + size + 6.0f * s, size, kWhite, Align::Center, text);
        return;
    }
    // The approach marker lies south of the field, so the suggested landing direction is north: runway 36, heading 000.
    Vec3 threshold = enu(0.0f, -kRunwayHalfLength, kRunwayAltitude);
    float dx = p.pos.x - threshold.x, dz = p.pos.z - threshold.z;
    float dist = std::sqrt(dx * dx + dz * dz);
    const char* status = "RETURN TO BASE";
    char runway[64];
    std::snprintf(runway, sizeof(runway), "RUNWAY 36   HEADING 000   %.1f KM", static_cast<double>(dist / 1000.0f));
    // Reminders: green when set for landing, amber with the key once the field is near, dim while still far out.
    bool gearSet = p.gearDown && p.gearPos >= 0.99f;
    bool flapsSet = p.flapSetting == FlapSetting::Landing;
    bool closeIn = dist < 6000.0f;
    char flapNow[32];
    std::snprintf(flapNow, sizeof(flapNow), "FLAPS %s", flapName(p.flapSetting));
    const char* gearText = gearSet ? "GEAR DOWN" : (p.gearDown ? "GEAR IN TRANSIT" : (closeIn ? "G \xE2\x80\x94 LOWER GEAR" : "GEAR UP"));
    const char* flapText = flapsSet ? "FLAPS LANDING" : (closeIn ? "F \xE2\x80\x94 SET FLAPS LANDING" : flapNow);
    uint32_t gearColor = gearSet ? kGreen : (p.gearDown ? kWhite : (closeIn ? kAmber : kDim));
    uint32_t flapColor = flapsSet ? kGreen : (closeIn ? kAmber : kDim);
    float gap = (c.portrait ? 14.0f : 22.0f) * s;
    float ws = UiDraw::textWidth(size, status), wr = UiDraw::textWidth(size, runway);
    float wg = UiDraw::textWidth(size, gearText), wf = UiDraw::textWidth(size, flapText);
    float w1 = ws + gap + wr, w2 = wg + gap + wf;
    float half = maxf(w1, w2) * 0.5f + 12.0f * s;
    float height = size + lineStep + 13.0f * s;
    float top = c.column.place(cx, half, nominalTop, height, 4.0f * s);
    float y1 = top + size + 6.0f * s, y2 = y1 + lineStep;
    c.ui.rect(cx - half, top, cx + half, top + height, kPanel);
    c.ui.text(cx - w1 * 0.5f, y1, size, kGreen, Align::Left, status);
    c.ui.text(cx - w1 * 0.5f + ws + gap, y1, size, kWhite, Align::Left, runway);
    c.ui.text(cx - w2 * 0.5f, y2, size, gearColor, Align::Left, gearText);
    c.ui.text(cx - w2 * 0.5f + wg + gap, y2, size, flapColor, Align::Left, flapText);
}

void drawCleanReadouts(const Ctx& c) {
    // F2: speed, altitude and ammunition stay, placed beside the aircraft and above the bottom 15% of the frame.
    const Aircraft& p = c.sim.player();
    float s = c.s;
    float y = c.h * 0.50f;
    float lx = c.w * (c.portrait ? 0.06f : 0.12f), rx = c.w * (c.portrait ? 0.94f : 0.88f);
    c.ui.textf(lx, y, 15.0f * s, kWhite, Align::Left, "%d", static_cast<int>(p.ias * kMsToKmh + 0.5f));
    c.ui.text(lx, y + 15.0f * s, 8.5f * s, kDim, Align::Left, "KM/H");
    c.ui.textf(rx, y, 15.0f * s, kWhite, Align::Right, "%d", static_cast<int>(p.pos.y + 0.5f));
    c.ui.text(rx, y + 15.0f * s, 8.5f * s, kDim, Align::Right, "M ASL");
    int rockets = 0;
    for (int i = 0; i < p.spec->rocketCount; ++i) rockets += p.rocketOnRail[i] ? 1 : 0;
    c.ui.textf(rx, y + 44.0f * s, 11.0f * s, kWhite, Align::Right, "%d / %d", totalRounds(p), rockets);
    c.ui.text(rx, y + 58.0f * s, 8.5f * s, kDim, Align::Right, "GUNS / RKT");
}

// ---- Full screen panels ------------------------------------------------------------------------------------
void centeredPanel(const Ctx& c, float pw, float ph, float& x0, float& y0) {
    x0 = (c.w - pw) * 0.5f;
    y0 = (c.h - ph) * 0.5f;
    c.ui.rect(x0, y0, x0 + pw, y0 + ph, rgba(0.010f, 0.015f, 0.020f, 0.80f));
    c.ui.rectOutline(x0, y0, x0 + pw, y0 + ph, 1.2f, withAlpha(kWhite, 0.35f));
}

void drawReady(const Ctx& c) {
    // Compact panel in the upper part of the frame: the aircraft on the runway stays in full view below it.
    float s = c.s;
    float pw = minf(520.0f * s, c.w - 24.0f), ph = 228.0f * s;
    float x0 = (c.w - pw) * 0.5f;
    float y0 = (c.portrait ? 84.0f : 46.0f) * s;
    c.ui.rect(x0, y0, x0 + pw, y0 + ph, rgba(0.010f, 0.015f, 0.020f, 0.78f));
    c.ui.rectOutline(x0, y0, x0 + pw, y0 + ph, 1.2f, withAlpha(kWhite, 0.35f));
    float cx = c.w * 0.5f;
    c.ui.text(cx, y0 + 42.0f * s, 30.0f * s, kWhite, Align::Center, "BREAKWATER", 0.06f);
    c.ui.text(cx, y0 + 66.0f * s, 13.0f * s, kAmber, Align::Center, "HARBOR PATROL");
    float size = (c.portrait ? 8.5f : 10.0f) * s;
    c.ui.text(cx, y0 + 92.0f * s, size, kWhite, Align::Center, "Raiders are inbound across the channel.");
    c.ui.text(cx, y0 + 108.0f * s, size, kWhite, Align::Center, "Take off, destroy all four aircraft and land back at the field.");
    c.ui.text(cx, y0 + 132.0f * s, size, kDim, Align::Center, "W / S throttle   Arrows pitch   A / D roll   Q / E rudder");
    c.ui.text(cx, y0 + 148.0f * s, size, kDim, Align::Center, "Space guns   R rocket   G gear   F flaps   B brakes   H all controls");
    bool blink = std::fmod(c.info.uiTime, 1.2f) < 0.8f;
    c.ui.text(cx, y0 + 184.0f * s, 16.0f * s, blink ? kGreen : withAlpha(kGreen, 0.45f), Align::Center, "PRESS ENTER TO START");
    c.ui.textf(cx, y0 + 212.0f * s, 10.0f * s, kDim, Align::Center, "BEST SCORE %d", c.sim.mission.bestScore);
}

void drawResults(const Ctx& c) {
    const Sim& sim = c.sim;
    const Mission& m = sim.mission;
    const Aircraft& p = sim.player();
    float s = c.s;
    float pw = minf(470.0f * s, c.w - 24.0f), ph = 354.0f * s;
    float x0, y0;
    centeredPanel(c, pw, ph, x0, y0);
    float cx = c.w * 0.5f;
    bool won = m.phase == MissionPhase::Complete;
    c.ui.text(cx, y0 + 46.0f * s, 24.0f * s, won ? kGreen : kRed, Align::Center, won ? "MISSION COMPLETE" : "MISSION FAILED", 0.05f);
    if (!won) c.ui.text(cx, y0 + 72.0f * s, 12.0f * s, kAmber, Align::Center, failReasonText(m.failReason));
    else c.ui.text(cx, y0 + 72.0f * s, 12.0f * s, kAmber, Align::Center, m.precision ? "PRECISION LANDING" : "AIRCRAFT RECOVERED");
    float lx = x0 + 36.0f * s, vx = x0 + pw - 36.0f * s;
    float y = y0 + 108.0f * s, row = 24.0f * s;
    char buf[64];
    int secs = static_cast<int>(m.endClock);
    std::snprintf(buf, sizeof(buf), "%02d:%02d", secs / 60, secs % 60);
    labelValue(c, lx, y, vx, "MISSION TIME", buf); y += row;
    std::snprintf(buf, sizeof(buf), "%d / 4", m.kills);
    labelValue(c, lx, y, vx, "AIRCRAFT DESTROYED", buf); y += row;
    if (p.roundsFired > 0) std::snprintf(buf, sizeof(buf), "%d / %d  (%d %%)", p.roundsHit, p.roundsFired, static_cast<int>(100.0f * static_cast<float>(p.roundsHit) / static_cast<float>(p.roundsFired) + 0.5f));
    else std::snprintf(buf, sizeof(buf), "NO ROUNDS FIRED");
    labelValue(c, lx, y, vx, "GUN ACCURACY", buf); y += row;
    std::snprintf(buf, sizeof(buf), "%d HIT / %d FIRED", m.rocketHits, m.rocketsFired);
    labelValue(c, lx, y, vx, "ROCKETS", buf); y += row;
    {
        float total = 0.0f;
        for (int k = 0; k < CompCount; ++k) total += p.spec->integrity[static_cast<size_t>(k)];
        std::snprintf(buf, sizeof(buf), "%d OF %d POINTS", static_cast<int>(p.damageTaken + 0.5f), static_cast<int>(total + 0.5f));
    }
    labelValue(c, lx, y, vx, "DAMAGE TAKEN", buf, p.damageTaken > 0.5f ? kAmber : kWhite); y += row;
    std::snprintf(buf, sizeof(buf), "%d", m.landingScore);
    labelValue(c, lx, y, vx, "LANDING AND PRECISION BONUS", buf); y += row;
    std::snprintf(buf, sizeof(buf), "%d", m.score);
    labelValue(c, lx, y, vx, "SCORE", buf, kAmber); y += row;
    std::snprintf(buf, sizeof(buf), m.newBest ? "%d  NEW BEST" : "%d", m.bestScore);
    labelValue(c, lx, y, vx, "BEST SCORE", buf, m.newBest ? kGreen : kWhite);
    bool blink = std::fmod(c.info.uiTime, 1.2f) < 0.8f;
    c.ui.text(cx, y0 + ph - 22.0f * s, 14.0f * s, blink ? kWhite : withAlpha(kWhite, 0.45f), Align::Center, "PRESS ENTER TO RETRY");
}

void drawPause(const Ctx& c) {
    float s = c.s;
    float pw = minf(360.0f * s, c.w - 24.0f), ph = 250.0f * s;
    float x0, y0;
    centeredPanel(c, pw, ph, x0, y0);
    float cx = c.w * 0.5f;
    c.ui.text(cx, y0 + 44.0f * s, 22.0f * s, kWhite, Align::Center, "PAUSED", 0.05f);
    if (c.info.pausedByFocus) c.ui.text(cx, y0 + 64.0f * s, 9.0f * s, kDim, Align::Center, "THE WINDOW LOST FOCUS");
    const char* quality = c.info.quality >= 2 ? "GRAPHICS QUALITY: HIGH" : (c.info.quality == 1 ? "GRAPHICS QUALITY: MEDIUM" : "GRAPHICS QUALITY: LOW");
    const char* entries[kPauseEntries] = {"RESUME", "RESTART MISSION", quality, "EXIT"};
    for (int i = 0; i < kPauseEntries; ++i) {
        float y = y0 + (100.0f + 32.0f * static_cast<float>(i)) * s;
        bool sel = i == c.info.pauseIndex;
        if (sel) {
            c.ui.rect(x0 + 24.0f * s, y - 18.0f * s, x0 + pw - 24.0f * s, y + 8.0f * s, rgba(1.0f, 0.56f, 0.10f, 0.18f));
            c.ui.triangle({x0 + 34.0f * s, y - 11.0f * s}, {x0 + 44.0f * s, y - 5.0f * s}, {x0 + 34.0f * s, y + 1.0f * s}, kAmber);
        }
        c.ui.text(cx, y, 13.0f * s, sel ? kAmber : kWhite, Align::Center, entries[i]);
    }
    c.ui.text(cx, y0 + ph - 14.0f * s, 8.5f * s, kDim, Align::Center, "UP / DOWN SELECT   ENTER CONFIRM   ESC RESUME");
}

void drawHelp(const Ctx& c) {
    float s = c.s;
    static const char* const rows[][2] = {
        {"ENTER", "Start the mission / retry"}, {"W / S", "Throttle up / down (stays where you leave it)"},
        {"UP ARROW", "Nose down"}, {"DOWN ARROW", "Pull up"}, {"A / D", "Roll left / right"}, {"Q / E", "Rudder left / right"},
        {"B", "Wheel brakes"}, {"G", "Landing gear"}, {"F", "Flaps: TAKEOFF, UP, LANDING"}, {"SPACE", "Fire guns"},
        {"R", "Fire one rocket"}, {"TAB", "Next target"}, {"C", "Chase view / cowling view"}, {"V (HOLD)", "Look back"},
        {"H", "Show or hide this list"}, {"F2", "Clean screen mode"}, {"F3", "Diagnostics"}, {"ESC", "Pause menu"},
    };
    const int n = static_cast<int>(sizeof(rows) / sizeof(rows[0]));
    float row = 19.0f * s;
    float pw = minf(480.0f * s, c.w - 24.0f), ph = 62.0f * s + row * static_cast<float>(n);
    float x0, y0;
    centeredPanel(c, pw, ph, x0, y0);
    c.ui.text(c.w * 0.5f, y0 + 30.0f * s, 15.0f * s, kAmber, Align::Center, "CONTROLS");
    for (int i = 0; i < n; ++i) {
        float y = y0 + 58.0f * s + row * static_cast<float>(i);
        c.ui.text(x0 + 28.0f * s, y, 10.0f * s, kWhite, Align::Left, rows[i][0]);
        c.ui.text(x0 + (c.portrait ? 128.0f : 150.0f) * s, y, (c.portrait ? 8.5f : 10.0f) * s, kDim, Align::Left, rows[i][1]);
    }
}

void drawDiagnostics(const Ctx& c) {
    const Sim& sim = c.sim;
    const Aircraft& p = sim.player();
    const HudInfo& in = c.info;
    float s = c.s;
    float size = 8.5f * s, row = 13.5f * s;
    float x = 16.0f * s, y = (c.portrait ? 200.0f : 96.0f) * s;
    float pw = 292.0f * s;
    int lines = 21;
    c.ui.rect(x - 6.0f * s, y - row, x + pw, y + row * static_cast<float>(lines) - 4.0f * s, rgba(0.0f, 0.0f, 0.0f, 0.62f));
    auto line = [&](const char* fmt, auto... args) {
        c.ui.textf(x, y, size, kWhite, Align::Left, fmt, args...);
        y += row;
    };
    line("FPS %.1f   CPU FRAME %.2f MS   SIM %.2f MS", static_cast<double>(in.fps), static_cast<double>(in.cpuFrameMs), static_cast<double>(in.simMs));
    if (in.gpuTimingAvailable) line("GPU FRAME %.2f MS", static_cast<double>(in.stats.gpuMs[7]));
    else line("GPU FRAME: NOT AVAILABLE ON THIS DEVICE");
    if (in.gpuTimingAvailable) {
        line("GPU SHADOW %.2f ENV %.2f CLOUD %.2f", static_cast<double>(in.stats.gpuMs[0]), static_cast<double>(in.stats.gpuMs[1]), static_cast<double>(in.stats.gpuMs[2]));
        line("GPU SCENE %.2f FX %.2f POST %.2f UI %.2f", static_cast<double>(in.stats.gpuMs[3]), static_cast<double>(in.stats.gpuMs[4]), static_cast<double>(in.stats.gpuMs[5]),
             static_cast<double>(in.stats.gpuMs[6]));
    } else {
        line("GPU PASS TIMES: NOT AVAILABLE");
        line("RENDER SUBMIT CPU %.2f MS", static_cast<double>(in.stats.cpuRenderMs));
    }
    line("PHYSICS STEPS %d   DROPPED STEPS %llu", in.physicsSteps, static_cast<unsigned long long>(in.droppedSteps));
    line("POSITION E %.0f  N %.0f  ALT %.0f M", static_cast<double>(p.pos.x), static_cast<double>(-p.pos.z), static_cast<double>(p.pos.y));
    float ground = std::sqrt(p.vel.x * p.vel.x + p.vel.z * p.vel.z);
    line("AIRSPEED %.0f KM/H   GROUND SPEED %.0f KM/H", static_cast<double>(p.ias * kMsToKmh), static_cast<double>(ground * kMsToKmh));
    line("AOA %.1f DEG   SIDESLIP %.1f DEG", static_cast<double>(p.aoa * kRadToDeg), static_cast<double>(p.beta * kRadToDeg));
    line("LOAD FACTOR %.2f G   VERTICAL SPEED %+.1f M/S", static_cast<double>(p.loadFactor), static_cast<double>(p.verticalSpeed));
    line("ENGINE POWER %.0f KW (%.0f %%)   RPM %.0f", static_cast<double>(p.enginePower[0] * p.spec->engines[0].maxPower / 1000.0f), static_cast<double>(p.enginePower[0] * 100.0f),
         static_cast<double>(p.engineRpm[0]));
    line("GEAR %.0f %% %s   FLAPS %s %.0f %%", static_cast<double>(p.gearPos * 100.0f), p.gearDown ? "DOWN" : "UP", flapName(p.flapSetting), static_cast<double>(p.flapPos * 100.0f));
    int sel = sim.mission.selectedTarget;
    if (sel >= 1 && sim.enemyAlive(sel)) line("TARGET %s  %.0f M", typeLabel(sim.aircraft[static_cast<size_t>(sel)].spec->type), static_cast<double>(distance(sim.aircraft[static_cast<size_t>(sel)].pos, p.pos)));
    else line("TARGET: NONE");
    for (int i = 1; i < kMaxAircraft; ++i) {
        const Aircraft& e = sim.aircraft[static_cast<size_t>(i)];
        if (!e.active() || !e.spec) line("AI %d: INACTIVE", i);
        else line("AI %d %s: %s  %.0f KM/H", i, typeLabel(e.spec->type), aiStateName(sim.pilots[static_cast<size_t>(i)].state), static_cast<double>(e.ias * kMsToKmh));
    }
    line("PROJECTILES %d   PARTICLES %d   DEBRIS %d", sim.liveBullets, sim.liveParticles, sim.liveDebris);
    line("TRIANGLES %u   DRAW CALLS %u   SHADOW DRAWS %u", in.stats.triangles, in.stats.drawCalls, in.stats.shadowDraws);
    line("TERRAIN NODES %u   TREES %u   %dx%d", in.stats.terrainNodes, in.stats.treeInstances, static_cast<int>(in.width), static_cast<int>(in.height));
    line("PRESENT: %s", in.presentMode);
    line("DEVICE: %s", in.deviceName);
}

} // namespace

void hudDraw(UiDraw& ui, const Sim& sim, const HudInfo& info) {
    float w = info.width, h = info.height;
    bool portrait = h > w * 1.1f;
    float s = portrait ? clampf(w / 620.0f, 0.75f, 2.4f) : clampf(minf(w / 1280.0f, h / 720.0f), 0.8f, 2.6f);
    CenterColumn column;
    Ctx c{ui, sim, info, w, h, s, portrait, column};
    const Mission& m = sim.mission;
    bool ready = m.phase == MissionPhase::Ready;
    bool over = sim.missionOver();

    if (!ready && !(over && info.resultsVisible)) drawSymbology(c);
    if (!info.cleanMode) {
        drawTopPanels(c);
        if (!ready) {
            drawHeadingTape(c);
            drawFlightPanel(c);
            drawWeaponPanel(c);
            drawRadar(c);
            drawMessages(c);
            drawLandingGuidance(c);
        }
    } else if (!ready && !over) {
        drawCleanReadouts(c);
    }
    drawWarnings(c);

    if (ready && !info.paused) drawReady(c);
    if (over && info.resultsVisible && !info.paused) drawResults(c);
    if (info.showHelp && !info.paused) drawHelp(c);
    if (info.paused) drawPause(c);
    if (info.showDiagnostics) drawDiagnostics(c);

    if (info.banner && info.banner[0]) {
        char buf[96];
        if (info.bannerValue >= 0.0f) std::snprintf(buf, sizeof(buf), "%s  %.1f S", info.banner, static_cast<double>(info.bannerValue));
        else std::snprintf(buf, sizeof(buf), "%s", info.banner);
        ui.text(w * 0.5f, h - 10.0f * s, 9.0f * s, withAlpha(kDim, 0.9f), Align::Center, buf);
    }
    if (info.recording) {
        ui.disc(w - 24.0f * s, 76.0f * s, 4.5f * s, kRed, 16);
        ui.text(w - 34.0f * s, 80.0f * s, 8.5f * s, kDim, Align::Right, "RECORDING INPUT");
    }
}

} // namespace bw
