// BREAKWATER - procedural aircraft: geometry of the three original designs, their moving parts and
// levels of detail. Surfaces are lofted from analytic section functions; the paint lives in a baked atlas
// (see aircraft_paint.cpp).
#include "render/aircraft_models.h"

#include <algorithm>
#include <map>

#include "core/noise.h"
#include "core/util.h"
#include "render/aircraft_paint.h"

namespace bw {
namespace {

// ---- Part indices (identical for all three aircraft; unused parts simply have no geometry) ----
enum PartIndex : int {
    P_BODY = 0, P_WINGL, P_WINGR, P_TAIL, P_AILL, P_AILR, P_FLAPL, P_FLAPR, P_ELEV, P_RUD0, P_RUD1,
    P_PROP0, P_PROP1, P_DISK0, P_DISK1, P_LEGL, P_LEGR, P_WHEELL, P_WHEELR, P_TAILLEG, P_TAILWHEEL,
    P_DOORL, P_DOORR, P_ROCKET0, P_ROCKET7 = P_ROCKET0 + 7, P_NAC0, P_NAC1, P_STUBL, P_STUBR, P_STUBTAIL, P_COUNT
};

struct Station { float z, hw, top, bot, yc, n; };

struct WingDef {
    float rootX, tipX;           // span stations of the root (inside the fuselage) and the tip
    float rootLe, rootChord;     // leading edge z and chord at the root
    float tipLe, tipChord;       // the same at the tip station
    float rootY, dihedral;       // height of the chord plane at the root, dihedral in radians
    float thickRoot, thickTip;   // thickness to chord ratios
    float roundFrom;             // span station where the rounded tip begins (>= tipX: clipped tip)
    float camber;
};

struct Design {
    AircraftType type = AircraftType::Kestrel;
    std::vector<Station> fus;
    WingDef wing{}, stab{};
    float flapX0 = 0, flapX1 = 0, ailX0 = 0, ailX1 = 0, hinge = 0.74f;
    float elevHinge = 0.6f;
    // Vertical tail(s).
    int finCount = 1;
    float finX = 0.0f, finBaseY = 0.3f, finTopY = 1.9f, finRootLe = 4.65f, finRootChord = 1.55f, finTipLe = 5.5f, finTipChord = 0.75f;
    float finRoundFrom = 1.5f, rudHinge = 0.62f, finThick = 0.09f, finLowY = 0.05f;
    // Canopy.
    float canZ0 = -0.7f, canZ1 = 1.35f, canPeakZ = 0.1f, canTop = 1.1f, canHalfW = 0.36f, canSquare = 2.0f;
    int canFrames = 2;
    // Propeller and spinner.
    float spinnerLen = 0.42f, spinnerR = 0.30f;
    int blades = 3;
    // Landing gear.
    Vec3 gearPivot;              // right side pivot (x > 0)
    float gearTravel = 1.5f;     // retraction angle
    Vec3 gearAxis{0.0f, 0.0f, 1.0f};
    Vec3 tailPivot;
    float tailTravel = 1.2f;
    // Nacelles for wing engines.
    bool nacelles = false;
    bool glazedNose = false;
};

float superSign(float v, float e) { return signf(v) * std::pow(absf(v), e); }

Station stationAt(const std::vector<Station>& st, float z) {
    if (z <= st.front().z) return st.front();
    if (z >= st.back().z) return st.back();
    size_t i = 0;
    while (i + 2 < st.size() && z > st[i + 1].z) ++i;
    const Station& a = st[i];
    const Station& b = st[i + 1];
    const Station& p = st[i > 0 ? i - 1 : i];
    const Station& q = st[i + 2 < st.size() ? i + 2 : i + 1];
    float t = (z - a.z) / (b.z - a.z);
    // Cubic Hermite with Catmull-Rom tangents (non-uniform spacing handled by finite differences).
    auto interp = [&](float fp, float fa, float fb, float fq) {
        float ma = (fb - fp) / maxf(b.z - p.z, 1e-4f) * (b.z - a.z);
        float mb = (fq - fa) / maxf(q.z - a.z, 1e-4f) * (b.z - a.z);
        if (i == 0) ma = fb - fa;
        if (i + 2 >= st.size()) mb = fb - fa;
        float t2 = t * t, t3 = t2 * t;
        return (2 * t3 - 3 * t2 + 1) * fa + (t3 - 2 * t2 + t) * ma + (-2 * t3 + 3 * t2) * fb + (t3 - t2) * mb;
    };
    Station r;
    r.z = z;
    r.hw = maxf(interp(p.hw, a.hw, b.hw, q.hw), 0.005f);
    r.top = maxf(interp(p.top, a.top, b.top, q.top), 0.005f);
    r.bot = maxf(interp(p.bot, a.bot, b.bot, q.bot), 0.005f);
    r.yc = interp(p.yc, a.yc, b.yc, q.yc);
    r.n = lerpf(a.n, b.n, t);
    return r;
}

// Point on the fuselage skin: 'around' in [0, 1] starts at the bottom center line and runs up the right side.
Vec3 fuselagePoint(const std::vector<Station>& st, float z, float around) {
    Station s = stationAt(st, z);
    float th = -kHalfPi + kTwoPi * around;
    float c = std::cos(th), sn = std::sin(th);
    float e = 2.0f / s.n;
    return {s.hw * superSign(c, e), s.yc + (sn > 0.0f ? s.top : s.bot) * superSign(sn, e), z};
}

float fuselageTop(const std::vector<Station>& st, float z) { Station s = stationAt(st, z); return s.yc + s.top; }
float fuselageBottom(const std::vector<Station>& st, float z) { Station s = stationAt(st, z); return s.yc - s.bot; }
float fuselageHalfWidth(const std::vector<Station>& st, float z, float y) {
    Station s = stationAt(st, z);
    float v = (y - s.yc) / (y > s.yc ? s.top : s.bot);
    v = clampf(absf(v), 0.0f, 1.0f);
    return s.hw * std::pow(maxf(1.0f - std::pow(v, s.n), 0.0f), 1.0f / s.n);
}

// Symmetric airfoil half thickness (fraction of chord) at chord fraction x for thickness ratio t.
float airfoilHalfThickness(float x, float t) {
    x = clampf(x, 0.0f, 1.0f);
    return 5.0f * t * (0.2969f * std::sqrt(x) - 0.1260f * x - 0.3516f * x * x + 0.2843f * x * x * x - 0.1036f * x * x * x * x);
}

struct WingSection { float le, chord, y, thick; };

WingSection wingSection(const WingDef& w, float x) {
    float f = clampf((x - w.rootX) / (w.tipX - w.rootX), 0.0f, 1.0f);
    WingSection s;
    s.le = lerpf(w.rootLe, w.tipLe, f);
    s.chord = lerpf(w.rootChord, w.tipChord, f);
    s.y = w.rootY + std::tan(w.dihedral) * (x - w.rootX);
    s.thick = lerpf(w.thickRoot, w.thickTip, f);
    if (x > w.roundFrom && w.tipX > w.roundFrom) {
        // Rounded tip: the chord shrinks elliptically around the 40% chord line.
        float k = saturate((x - w.roundFrom) / (w.tipX - w.roundFrom));
        float scale = std::sqrt(maxf(1.0f - k * k, 0.0f));
        float mid = s.le + s.chord * 0.42f;
        s.chord *= maxf(scale, 0.02f);
        s.le = mid - s.chord * 0.42f;
        s.thick *= maxf(std::sqrt(scale), 0.2f);
    }
    return s;
}

// Wing surface point for the right wing: 'around' 0..1 runs from the trailing edge over the upper surface
// to the leading edge (0.5) and back along the lower surface. c0..c1 limit the chord range that is used.
Vec3 wingPoint(const WingDef& w, float x, float around, float c0, float c1) {
    WingSection s = wingSection(w, x);
    bool upper = around < 0.5f;
    float u = upper ? 1.0f - around * 2.0f : (around - 0.5f) * 2.0f; // 1 at the trailing edge, 0 at the leading edge
    // Cosine spacing concentrates points at the leading edge.
    float cf = c0 + (c1 - c0) * (1.0f - std::cos(u * kHalfPi));
    if (c0 > 0.0f) cf = c0 + (c1 - c0) * u;
    float camber = w.camber * (cf < 0.4f ? (2.0f * 0.4f * cf - cf * cf) / 0.16f : (1.0f - 2.0f * 0.4f + 2.0f * 0.4f * cf - cf * cf) / 0.36f);
    float ht = airfoilHalfThickness(cf, s.thick);
    float yy = s.y + (camber + (upper ? ht : -ht)) * s.chord;
    return {x, yy, s.le + cf * s.chord};
}

// ---- Atlas layout ----------------------------------------------------------------------------------
struct RectAlloc { int x = 0, y = 0, w = 0, h = 0; };

struct BuildCtx {
    const Design* d = nullptr;
    const AircraftSpec* spec = nullptr;
    int lod = 0;
    bool measure = false;
    MeshData comp[CompCount];
    MeshData glass, disk;
    std::vector<PaintPatch>* patches = nullptr; // filled in the measure pass
    int patchCursor = 0;
    bool skipGeometry = false; // patches are still counted so that every level of detail uses the same atlas rectangles
    int atlasSize = 1024;
    std::map<uint64_t, Vec2> swatches;
    std::vector<PaintSwatch>* swatchList = nullptr;

    int tess(int n) const {
        if (lod == 0) return n;
        if (lod == 1) return std::max(3, (n + 1) / 2);
        return std::max(2, (n + 2) / 4);
    }

    // Emits a painted surface. 'inside' is a point on the inner side of the surface (used to orient it).
    void skin(Component c, int part, const SurfaceFn& fn, int nu, int nv, PaintKind kind, Vec3 inside, bool toGlass = false) {
        int index = patchCursor++;
        if (measure) {
            PaintPatch p;
            p.fn = fn;
            p.kind = kind;
            // Physical size along both parameters.
            float ls = 0.0f, lt = 0.0f;
            for (int k = 0; k < 3; ++k) {
                float f = 0.25f + 0.25f * static_cast<float>(k);
                for (int i = 0; i < 8; ++i) {
                    float a = static_cast<float>(i) / 8.0f, b = static_cast<float>(i + 1) / 8.0f;
                    ls += length(fn(b, f) - fn(a, f));
                    lt += length(fn(f, b) - fn(f, a));
                }
            }
            p.lengthS = maxf(ls / 3.0f, 0.02f);
            p.lengthT = maxf(lt / 3.0f, 0.02f);
            Vec3 n = cross(fn(0.52f, 0.5f) - fn(0.48f, 0.5f), fn(0.5f, 0.52f) - fn(0.5f, 0.48f));
            p.flip = dot(n, fn(0.5f, 0.5f) - inside) < 0.0f;
            patches->push_back(p);
            return;
        }
        if (skipGeometry) return;
        const PaintPatch& p = (*patches)[static_cast<size_t>(index)];
        MeshBuilder b(toGlass ? glass : comp[c]);
        b.part = static_cast<uint32_t>(part);
        float inv = 1.0f / static_cast<float>(atlasSize);
        Vec4 rect{(static_cast<float>(p.px) + 0.5f) * inv, (static_cast<float>(p.py) + 0.5f) * inv,
                  (static_cast<float>(p.px + p.pw) - 0.5f) * inv, (static_cast<float>(p.py + p.ph) - 0.5f) * inv};
        b.patch(fn, tess(nu), tess(nv), rect, p.flip);
    }

    // Builder for small solid details that use a flat color swatch.
    MeshBuilder solid(Component c, int part, Vec3 color, float roughness, float metal, float emissive = 0.0f) {
        auto q = [](float v) { return static_cast<uint64_t>(clampf(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
        uint64_t key = q(color.x) | (q(color.y) << 8) | (q(color.z) << 16) | (q(roughness) << 24) | (q(metal) << 32) | (q(emissive) << 40);
        Vec2 uv{0.0f, 0.0f};
        auto it = swatches.find(key);
        if (it != swatches.end()) {
            uv = it->second;
        } else if (measure) {
            PaintSwatch s;
            s.color = color; s.roughness = roughness; s.metal = metal; s.emissive = emissive;
            s.key = key;
            swatchList->push_back(s);
            swatches[key] = uv;
        }
        MeshBuilder b(measure ? scratch : comp[c]);
        b.part = static_cast<uint32_t>(part);
        b.uv = uv;
        return b;
    }
    MeshBuilder solidGlass(int part, float diskFlag) {
        MeshBuilder b(measure ? scratch : (diskFlag > 0.5f ? disk : glass));
        b.part = static_cast<uint32_t>(part);
        b.color = diskFlag > 0.5f ? (diskFlag > 1.5f ? 0xFF0000FFu : 0xFF000000u) : 0x00000000u;
        return b;
    }
    MeshData scratch;
};

// Mirrors a right-side surface function to the left side.
SurfaceFn mirrored(const SurfaceFn& fn) {
    return [fn](float s, float t) { Vec3 p = fn(s, t); return Vec3{-p.x, p.y, p.z}; };
}

// ---- Wings, tail planes and their control surfaces -----------------------------------------------------
struct SurfaceSpan { float x0, x1; int part; bool movable; };

void buildLiftingSurface(BuildCtx& c, const WingDef& w, Component compR, Component compL, int fixedR, int fixedL,
                         const std::vector<SurfaceSpan>& spansR, const std::vector<SurfaceSpan>& spansL, float hinge, PaintKind kind, PaintKind movableKind) {
    for (int side = 0; side < 2; ++side) {
        Component comp = side == 0 ? compR : compL;
        const std::vector<SurfaceSpan>& spans = side == 0 ? spansR : spansL;
        auto place = [&](const SurfaceFn& fn) { return side == 0 ? fn : mirrored(fn); };
        auto inside = [&](float x) {
            WingSection s = wingSection(w, x);
            return Vec3{side == 0 ? x : -x, s.y, s.le + s.chord * 0.4f};
        };
        for (const SurfaceSpan& sp : spans) {
            float x0 = sp.x0, x1 = sp.x1;
            int nu = std::max(2, static_cast<int>((x1 - x0) * 3.2f));
            float xm = 0.5f * (x0 + x1);
            if (!sp.movable) {
                c.skin(comp, side == 0 ? fixedR : fixedL, place([=](float s, float t) { return wingPoint(w, lerpf(x0, x1, s), t, 0.0f, 1.0f); }), nu, 20, kind, inside(xm));
            } else {
                // Fixed part ahead of the hinge line, closed by a shroud.
                c.skin(comp, side == 0 ? fixedR : fixedL, place([=](float s, float t) { return wingPoint(w, lerpf(x0, x1, s), t, 0.0f, hinge); }), nu, 18, kind, inside(xm));
                c.skin(comp, side == 0 ? fixedR : fixedL, place([=](float s, float t) {
                    float x = lerpf(x0, x1, s);
                    return lerp(wingPoint(w, x, 0.0f, 0.0f, hinge), wingPoint(w, x, 1.0f, 0.0f, hinge), t);
                }), nu, 1, PaintKind::Structure, inside(xm));
                // The movable surface with a rounded nose.
                float gap = 0.012f;
                c.skin(comp, sp.part, place([=](float s, float t) {
                    float x = lerpf(x0 + gap, x1 - gap, s);
                    Vec3 p = wingPoint(w, x, t, hinge + 0.012f, 1.0f);
                    // Round the nose of the surface: pull the first part of both sides toward the chord line.
                    float u = t < 0.5f ? 1.0f - t * 2.0f : (t - 0.5f) * 2.0f;
                    float nose = 1.0f - smoothstep(0.0f, 0.22f, u);
                    Vec3 other = wingPoint(w, x, 1.0f - t, hinge + 0.012f, 1.0f);
                    p.y = lerpf(p.y, 0.5f * (p.y + other.y), nose * nose * 0.92f);
                    return p;
                }), nu, 12, movableKind, Vec3{side == 0 ? xm : -xm, wingSection(w, xm).y, wingSection(w, xm).le + wingSection(w, xm).chord * 0.88f});
                // End ribs of the movable surface.
                for (float xe : {x0 + gap, x1 - gap}) {
                    c.skin(comp, sp.part, place([=](float s, float t) {
                        return lerp(wingPoint(w, xe, s * 0.5f, hinge + 0.012f, 1.0f), wingPoint(w, xe, 1.0f - s * 0.5f, hinge + 0.012f, 1.0f), t);
                    }), 4, 1, PaintKind::Structure, Vec3{side == 0 ? xm : -xm, wingSection(w, xm).y, wingSection(w, xm).le + wingSection(w, xm).chord * 0.88f});
                }
            }
        }
        // Tip cap for clipped tips.
        if (w.roundFrom >= w.tipX) {
            float xe = w.tipX;
            c.skin(comp, side == 0 ? fixedR : fixedL, place([=](float s, float t) {
                return lerp(wingPoint(w, xe, s * 0.5f, 0.0f, 1.0f), wingPoint(w, xe, 1.0f - s * 0.5f, 0.0f, 1.0f), t);
            }), 10, 1, kind, inside(xe - 0.3f));
        }
    }
}

// ---- Vertical fin: a wing standing upright -----------------------------------------------------------
Vec3 finPoint(const Design& d, float y, float around, float c0, float c1) {
    float f = saturate((y - d.finBaseY) / (d.finTopY - d.finBaseY));
    float le = lerpf(d.finRootLe, d.finTipLe, f), chord = lerpf(d.finRootChord, d.finTipChord, f), thick = d.finThick;
    if (y > d.finRoundFrom && d.finTopY > d.finRoundFrom) {
        float k = saturate((y - d.finRoundFrom) / (d.finTopY - d.finRoundFrom));
        float scale = std::sqrt(maxf(1.0f - k * k, 0.0f));
        float te = le + chord;
        chord *= maxf(scale, 0.02f);
        le = te - chord; // the trailing edge (rudder post) stays straight
        thick *= maxf(std::sqrt(scale), 0.2f);
    }
    if (y < d.finBaseY) {
        // Below the root the rudder continues down behind the tail cone.
        float k = saturate((d.finBaseY - y) / maxf(d.finBaseY - d.finLowY, 0.01f));
        float te = le + chord;
        chord *= lerpf(1.0f, 0.42f, k);
        le = te - chord;
    }
    bool right = around < 0.5f;
    float u = right ? 1.0f - around * 2.0f : (around - 0.5f) * 2.0f;
    float cf = c0 > 0.0f ? c0 + (c1 - c0) * u : c0 + (c1 - c0) * (1.0f - std::cos(u * kHalfPi));
    float ht = airfoilHalfThickness(cf, thick) * chord;
    return {right ? ht : -ht, y, le + cf * chord};
}

void buildFin(BuildCtx& c, float xOffset, int rudderPart) {
    const Design& d = *c.d;
    auto shift = [=](const SurfaceFn& fn) { return [=](float s, float t) { Vec3 p = fn(s, t); p.x += xOffset; return p; }; };
    Vec3 in{xOffset, 0.5f * (d.finBaseY + d.finTopY), d.finRootLe + d.finRootChord * 0.4f};
    float y0 = d.finBaseY - 0.12f, y1 = d.finTopY;
    c.skin(CompTail, P_TAIL, shift([=](float s, float t) { return finPoint(d, lerpf(y0, y1, s), t, 0.0f, d.rudHinge); }), 8, 16, PaintKind::Fin, in);
    c.skin(CompTail, P_TAIL, shift([=](float s, float t) {
        float y = lerpf(y0, y1, s);
        return lerp(finPoint(d, y, 0.0f, 0.0f, d.rudHinge), finPoint(d, y, 1.0f, 0.0f, d.rudHinge), t);
    }), 6, 1, PaintKind::Structure, in);
    float r0 = d.finLowY, r1 = d.finTopY - 0.01f;
    Vec3 rin{xOffset, 0.5f * (r0 + r1), d.finRootLe + d.finRootChord * 0.85f};
    c.skin(CompTail, rudderPart, shift([=](float s, float t) {
        float y = lerpf(r0, r1, s);
        Vec3 p = finPoint(d, y, t, d.rudHinge + 0.012f, 1.0f);
        float u = t < 0.5f ? 1.0f - t * 2.0f : (t - 0.5f) * 2.0f;
        float nose = 1.0f - smoothstep(0.0f, 0.2f, u);
        p.x *= 1.0f - nose * nose * 0.9f;
        return p;
    }), 8, 12, PaintKind::Rudder, rin);
    // Bottom rib of the rudder.
    c.skin(CompTail, rudderPart, shift([=](float s, float t) {
        return lerp(finPoint(d, r0, s * 0.5f, d.rudHinge + 0.012f, 1.0f), finPoint(d, r0, 1.0f - s * 0.5f, d.rudHinge + 0.012f, 1.0f), t);
    }), 4, 1, PaintKind::Structure, rin);
}

// ---- Propeller -------------------------------------------------------------------------------------
void buildPropeller(BuildCtx& c, int engine, Vec3 hub, Component comp) {
    const Design& d = *c.d;
    float radius = c.spec->engines[static_cast<size_t>(engine)].propDiameter * 0.5f;
    int part = engine == 0 ? P_PROP0 : P_PROP1;
    // Spinner.
    {
        Vec3 col = d.type == AircraftType::Kestrel ? Vec3{0.86f, 0.62f, 0.05f} : (d.type == AircraftType::Viper ? Vec3{0.85f, 0.32f, 0.03f} : Vec3{0.10f, 0.11f, 0.12f});
        MeshBuilder b = c.solid(comp, part, col, 0.38f, 0.0f);
        std::vector<Vec2> prof;
        const int n = c.lod == 0 ? 8 : 4;
        for (int i = 0; i <= n; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(n);
            prof.push_back({-d.spinnerLen * (1.0f - t), d.spinnerR * std::pow(std::sin(t * kHalfPi), 0.75f)});
        }
        prof.push_back({0.06f, d.spinnerR});
        b.lathe(hub, {0, 0, 1}, prof.data(), static_cast<int>(prof.size()), c.lod == 0 ? 16 : 8);
    }
    // Blades: twisted, tapered sections from the spinner to the tip (omitted in the lowest level of detail).
    c.skipGeometry = c.lod == 2;
    for (int k = 0; k < d.blades; ++k) {
        float ang = kTwoPi * static_cast<float>(k) / static_cast<float>(d.blades);
        Vec3 radial{std::cos(ang), std::sin(ang), 0.0f};
        Vec3 tangent{-std::sin(ang), std::cos(ang), 0.0f};
        Vec3 bladeHub = hub + Vec3{0, 0, -d.spinnerLen * 0.35f};
        SurfaceFn fn = [=](float s, float t) {
            float r = lerpf(d.spinnerR * 0.7f, radius, s);
            float chord = 0.30f * (0.45f + 2.4f * s * (1.0f - s) * (1.0f - s) + 0.25f * (1.0f - s)) * (s > 0.92f ? std::sqrt(maxf(1.0f - sqr((s - 0.92f) / 0.08f), 0.0f)) * 0.9f + 0.1f : 1.0f);
            float pitch = lerpf(1.05f, 0.36f, std::sqrt(s));
            bool front = t < 0.5f;
            float u = front ? 1.0f - t * 2.0f : (t - 0.5f) * 2.0f;
            float cf = 1.0f - std::cos(u * kHalfPi);
            float ht = airfoilHalfThickness(cf, 0.11f + 0.2f * (1.0f - s) * (1.0f - s)) * chord * (front ? 1.0f : -1.0f);
            float along = (cf - 0.4f) * chord;
            // Section plane spanned by the tangent (rotation direction) and the propeller axis.
            Vec3 chordDir = tangent * std::cos(pitch) + Vec3{0, 0, 1} * std::sin(pitch);
            Vec3 normalDir = tangent * (-std::sin(pitch)) + Vec3{0, 0, 1} * std::cos(pitch);
            return bladeHub + radial * r + chordDir * along + normalDir * ht;
        };
        c.skin(comp, part, fn, 8, 8, PaintKind::Blade, bladeHub + radial * (radius * 0.5f));
    }
    c.skipGeometry = false;
}

void buildPropDisk(BuildCtx& c, int engine, Vec3 hub) {
    if (c.measure) return;
    float radius = c.spec->engines[static_cast<size_t>(engine)].propDiameter * 0.5f;
    MeshBuilder b = c.solidGlass(engine == 0 ? P_DISK0 : P_DISK1, engine == 0 ? 1.0f : 2.0f);
    Vec3 center = hub + Vec3{0, 0, -c.d->spinnerLen * 0.35f};
    const int segs = c.lod == 0 ? 40 : 20;
    uint32_t ci = b.addVertex(center, {0, 0, -1}, {0.0f, 0.0f});
    uint32_t first = static_cast<uint32_t>(b.mesh.vertices.size());
    for (int i = 0; i <= segs; ++i) {
        float a = kTwoPi * static_cast<float>(i) / static_cast<float>(segs);
        b.addVertex(center + Vec3{std::cos(a) * radius, std::sin(a) * radius, 0.0f}, {0, 0, -1}, {1.0f, static_cast<float>(i) / static_cast<float>(segs)});
    }
    for (int i = 0; i < segs; ++i) b.addTriangle(ci, first + static_cast<uint32_t>(i) + 1, first + static_cast<uint32_t>(i));
}

// ---- Landing gear ------------------------------------------------------------------------------------
void buildWheel(MeshBuilder& tire, MeshBuilder& hubB, Vec3 center, float radius, float halfWidth, int segs) {
    // Tire with rounded shoulders (lathe around the axle, which runs along X).
    const Vec2 prof[] = {{-halfWidth, radius * 0.62f}, {-halfWidth, radius * 0.86f}, {-halfWidth * 0.62f, radius}, {halfWidth * 0.62f, radius},
                         {halfWidth, radius * 0.86f}, {halfWidth, radius * 0.62f}};
    tire.lathe(center, {1, 0, 0}, prof, 6, segs);
    const Vec2 hub[] = {{-halfWidth * 0.9f, 0.0f}, {-halfWidth * 0.95f, radius * 0.3f}, {-halfWidth * 0.8f, radius * 0.62f}, {halfWidth * 0.8f, radius * 0.62f},
                        {halfWidth * 0.95f, radius * 0.3f}, {halfWidth * 0.9f, 0.0f}};
    hubB.lathe(center, {1, 0, 0}, hub, 6, segs, false);
}

void buildGear(BuildCtx& c) {
    const Design& d = *c.d;
    if (c.lod == 2) return;
    int segs = c.lod == 0 ? 16 : 8;
    for (int side = 0; side < 2; ++side) {
        float sx = side == 0 ? 1.0f : -1.0f;
        const WheelSpec& ws = c.spec->wheels[side == 0 ? 1 : 0];
        Component comp = d.nacelles ? (side == 0 ? CompEngine1 : CompEngine0) : (side == 0 ? CompWingR : CompWingL);
        int legPart = side == 0 ? P_LEGR : P_LEGL, wheelPart = side == 0 ? P_WHEELR : P_WHEELL;
        Vec3 pivot{sx * d.gearPivot.x, d.gearPivot.y, d.gearPivot.z};
        Vec3 axle{ws.pos.x, ws.pos.y + ws.radius, ws.pos.z};
        MeshBuilder leg = c.solid(comp, legPart, {0.55f, 0.56f, 0.58f}, 0.35f, 0.9f);
        Vec3 knee = lerp(pivot, axle, 0.55f);
        leg.cylinder(pivot, knee, 0.075f, 0.07f, 8, true, false);
        MeshBuilder oleo = c.solid(comp, legPart, {0.85f, 0.86f, 0.88f}, 0.15f, 1.0f);
        oleo.cylinder(knee, axle + Vec3{-sx * 0.16f, 0.0f, 0.0f}, 0.05f, 0.05f, 8, false, true);
        // Axle stub, torque link and brake line.
        leg.cylinder(axle + Vec3{-sx * 0.20f, 0.0f, 0.0f}, axle, 0.04f, 0.04f, 6, false, false);
        leg.cylinder(knee + Vec3{0, 0, 0.07f}, knee + Vec3{0, -0.22f, 0.2f}, 0.022f, 0.022f, 4, false, false);
        leg.cylinder(knee + Vec3{0, -0.22f, 0.2f}, axle + Vec3{-sx * 0.16f, 0.1f, 0.06f}, 0.022f, 0.022f, 4, false, false);
        // Leg fairing door carried by the strut (single-engine fighters).
        if (!d.nacelles) {
            MeshBuilder door = c.solid(comp, legPart, d.type == AircraftType::Kestrel ? Vec3{0.74f, 0.75f, 0.77f} : Vec3{0.50f, 0.54f, 0.56f}, 0.4f, d.type == AircraftType::Kestrel ? 0.9f : 0.0f);
            Vec3 o = pivot + Vec3{sx * 0.10f, -0.05f, 0.0f};
            Vec3 e = axle + Vec3{sx * 0.10f, 0.30f, 0.0f};
            door.quad(o + Vec3{0, 0, -0.13f}, o + Vec3{0, 0, 0.13f}, e + Vec3{0, 0, 0.16f}, e + Vec3{0, 0, -0.16f});
            door.quad(o + Vec3{0, 0, 0.13f}, o + Vec3{0, 0, -0.13f}, e + Vec3{0, 0, -0.16f}, e + Vec3{0, 0, 0.16f});
        }
        MeshBuilder tire = c.solid(comp, wheelPart, {0.025f, 0.025f, 0.027f}, 0.9f, 0.0f);
        MeshBuilder hub = c.solid(comp, wheelPart, {0.42f, 0.43f, 0.45f}, 0.4f, 0.8f);
        buildWheel(tire, hub, axle, ws.radius, ws.radius * 0.3f, segs);
        // Inner door hinged near the center line (fighters) or nacelle doors (twin).
        int doorPart = side == 0 ? P_DOORR : P_DOORL;
        MeshBuilder inner = c.solid(d.nacelles ? comp : CompFuselage, doorPart, d.type == AircraftType::Kestrel ? Vec3{0.72f, 0.73f, 0.75f} : Vec3{0.48f, 0.52f, 0.55f}, 0.45f, d.type == AircraftType::Kestrel ? 0.9f : 0.0f);
        if (!d.nacelles) {
            float y = fuselageBottom(d.fus, pivot.z) + 0.045f;
            Vec3 a{sx * 0.06f, y - 0.05f, pivot.z - 0.38f}, b2{sx * 0.06f, y - 0.05f, pivot.z + 0.38f};
            Vec3 e{sx * 0.56f, y + 0.02f, pivot.z + 0.38f}, f{sx * 0.56f, y + 0.02f, pivot.z - 0.38f};
            inner.quad(a, b2, e, f);
            inner.quad(b2, a, f, e);
        } else {
            Vec3 a{pivot.x + sx * 0.32f, pivot.y - 0.02f, pivot.z - 0.3f}, b2{pivot.x + sx * 0.32f, pivot.y - 0.02f, pivot.z + 1.9f};
            Vec3 e{pivot.x + sx * 0.02f, pivot.y - 0.14f, pivot.z + 1.9f}, f{pivot.x + sx * 0.02f, pivot.y - 0.14f, pivot.z - 0.3f};
            inner.quad(a, b2, e, f);
            inner.quad(b2, a, f, e);
        }
    }
    // Tail wheel.
    {
        const WheelSpec& ws = c.spec->wheels[2];
        Vec3 axle{0.0f, ws.pos.y + ws.radius, ws.pos.z};
        MeshBuilder leg = c.solid(CompFuselage, P_TAILLEG, {0.5f, 0.51f, 0.53f}, 0.4f, 0.9f);
        leg.cylinder(d.tailPivot, axle + Vec3{0.0f, 0.05f, -0.05f}, 0.035f, 0.03f, 6, true, false);
        leg.cylinder(axle + Vec3{-ws.radius * 0.45f, 0, 0}, axle + Vec3{ws.radius * 0.45f, 0, 0}, 0.02f, 0.02f, 4, true, true);
        MeshBuilder tire = c.solid(CompFuselage, P_TAILWHEEL, {0.025f, 0.025f, 0.027f}, 0.9f, 0.0f);
        MeshBuilder hub = c.solid(CompFuselage, P_TAILWHEEL, {0.42f, 0.43f, 0.45f}, 0.4f, 0.8f);
        buildWheel(tire, hub, axle, ws.radius, ws.radius * 0.36f, c.lod == 0 ? 12 : 6);
    }
}

// ---- Fuselage, canopy, cockpit ---------------------------------------------------------------------------
Vec3 canopyPoint(const Design& d, float s, float t) {
    // s along the length, t from the left rail over the top to the right rail.
    float z = lerpf(d.canZ0, d.canZ1, s);
    float base = fuselageTop(d.fus, z) - 0.06f;
    // Height profile: steep windshield, long sloping rear.
    float k = z < d.canPeakZ ? (z - d.canZ0) / (d.canPeakZ - d.canZ0) : 1.0f - (z - d.canPeakZ) / (d.canZ1 - d.canPeakZ);
    float rise = z < d.canPeakZ ? std::pow(saturate(k), 0.62f) : std::pow(saturate(k), d.canSquare > 2.5f ? 0.8f : 0.6f);
    float h = (d.canTop - (fuselageTop(d.fus, d.canPeakZ) - 0.06f)) * rise;
    float hw = d.canHalfW * (0.55f + 0.45f * std::pow(saturate(rise), 0.5f));
    float a = (t - 0.5f) * kPi; // -90 deg .. +90 deg
    float e = 2.0f / d.canSquare;
    return {hw * superSign(std::sin(a), e), base + maxf(h, 0.0f) * std::pow(maxf(std::cos(a), 0.0f), e), z};
}

void buildCockpit(BuildCtx& c, Vec3 eye) {
    if (c.lod == 2) return;
    const Design& d = *c.d;
    // Seat and headrest.
    MeshBuilder dark = c.solid(CompFuselage, P_BODY, {0.045f, 0.05f, 0.045f}, 0.8f, 0.0f);
    dark.box(eye + Vec3{0.0f, -0.42f, 0.34f}, {0.22f, 0.36f, 0.05f});
    dark.box(eye + Vec3{0.0f, -0.02f, 0.36f}, {0.11f, 0.1f, 0.04f});
    // Instrument coaming and reflector sight.
    dark.box(eye + Vec3{0.0f, -0.2f, -0.62f}, {d.canHalfW * 0.78f, 0.08f, 0.16f});
    MeshBuilder sight = c.solid(CompFuselage, P_BODY, {0.15f, 0.16f, 0.16f}, 0.3f, 0.6f);
    sight.box(eye + Vec3{0.0f, -0.08f, -0.56f}, {0.035f, 0.05f, 0.045f});
    // Pilot: torso, shoulders, head with a leather helmet and goggles.
    MeshBuilder jacket = c.solid(CompFuselage, P_BODY, {0.19f, 0.13f, 0.08f}, 0.75f, 0.0f);
    jacket.ellipsoid(eye + Vec3{0.0f, -0.42f, 0.12f}, {0.2f, 0.3f, 0.15f}, 6, 8);
    jacket.ellipsoid(eye + Vec3{0.0f, -0.27f, 0.12f}, {0.25f, 0.1f, 0.13f}, 5, 8);
    MeshBuilder helmet = c.solid(CompFuselage, P_BODY, {0.13f, 0.085f, 0.05f}, 0.6f, 0.0f);
    helmet.ellipsoid(eye + Vec3{0.0f, -0.01f, 0.08f}, {0.105f, 0.125f, 0.12f}, 6, 10);
    MeshBuilder skinTone = c.solid(CompFuselage, P_BODY, {0.50f, 0.34f, 0.25f}, 0.6f, 0.0f);
    skinTone.ellipsoid(eye + Vec3{0.0f, -0.04f, -0.01f}, {0.075f, 0.09f, 0.06f}, 5, 8);
    MeshBuilder goggles = c.solid(CompFuselage, P_BODY, {0.02f, 0.02f, 0.025f}, 0.1f, 0.0f);
    goggles.box(eye + Vec3{0.0f, 0.0f, -0.065f}, {0.07f, 0.022f, 0.012f});
    if (c.lod != 0) return;
    // Harness: two shoulder straps over the chest and a lap belt.
    MeshBuilder strap = c.solid(CompFuselage, P_BODY, {0.42f, 0.37f, 0.25f}, 0.8f, 0.0f);
    for (int side = -1; side <= 1; side += 2) {
        float x = static_cast<float>(side) * 0.085f;
        strap.box(eye + Vec3{x, -0.26f, 0.015f}, {0.02f, 0.075f, 0.008f});
        strap.box(eye + Vec3{x, -0.42f, -0.035f}, {0.02f, 0.085f, 0.008f});
    }
    strap.box(eye + Vec3{0.0f, -0.58f, 0.0f}, {0.19f, 0.022f, 0.012f});
    // Instrument panel under the coaming with two rows of dials.
    dark.box(eye + Vec3{0.0f, -0.36f, -0.66f}, {d.canHalfW * 0.70f, 0.12f, 0.012f});
    MeshBuilder dial = c.solid(CompFuselage, P_BODY, {0.55f, 0.56f, 0.52f}, 0.4f, 0.0f);
    for (int row = 0; row < 2; ++row) {
        for (int i = -2; i <= 2; ++i) {
            float x = static_cast<float>(i) * d.canHalfW * 0.27f;
            float y = -0.30f - 0.10f * static_cast<float>(row);
            dial.cylinder(eye + Vec3{x, y, -0.645f}, eye + Vec3{x, y, -0.640f}, 0.03f, 0.03f, 8, false, true);
        }
    }
    // Control stick with its grip.
    MeshBuilder stick = c.solid(CompFuselage, P_BODY, {0.07f, 0.07f, 0.075f}, 0.5f, 0.5f);
    stick.cylinder(eye + Vec3{0.0f, -0.80f, -0.30f}, eye + Vec3{0.0f, -0.47f, -0.36f}, 0.014f, 0.014f, 5, false, false);
    stick.ellipsoid(eye + Vec3{0.0f, -0.45f, -0.365f}, {0.022f, 0.045f, 0.022f}, 4, 6);
}

void buildCanopy(BuildCtx& c) {
    const Design& d = *c.d;
    // Glass (drawn in the transparent pass).
    c.skin(CompFuselage, P_BODY, [=](float s, float t) { return canopyPoint(d, s, t); }, 14, 12, PaintKind::Glass,
           Vec3{0.0f, fuselageTop(d.fus, d.canPeakZ), d.canPeakZ}, true);
    if (c.lod == 2) return;
    // Frames: hoops across the canopy and the two base rails, as thin strips slightly outside the glass.
    Vec3 frameColor = d.type == AircraftType::Kestrel ? Vec3{0.05f, 0.075f, 0.18f} : (d.type == AircraftType::Viper ? Vec3{0.13f, 0.17f, 0.09f} : Vec3{0.2f, 0.25f, 0.3f});
    MeshBuilder fr = c.solid(CompFuselage, P_BODY, frameColor, 0.5f, 0.0f);
    auto hoop = [&](float s, float halfWidthS) {
        const int n = 12;
        for (int i = 0; i < n; ++i) {
            float t0 = static_cast<float>(i) / n, t1 = static_cast<float>(i + 1) / n;
            Vec3 a = canopyPoint(d, s - halfWidthS, t0), b = canopyPoint(d, s + halfWidthS, t0), e = canopyPoint(d, s + halfWidthS, t1), f = canopyPoint(d, s - halfWidthS, t1);
            Vec3 ctr{0.0f, fuselageTop(d.fus, a.z) - 0.1f, a.z};
            auto out = [&](Vec3 p) { return p + normalizeOr(p - ctr, Vec3{0, 1, 0}) * 0.008f; };
            fr.quad(out(a), out(f), out(e), out(b));
        }
    };
    float len = d.canZ1 - d.canZ0;
    float windshield = (d.canPeakZ - d.canZ0) * 0.72f / len;
    hoop(windshield, 0.018f / len * 1.6f);
    if (d.canFrames >= 2) hoop((d.canPeakZ - d.canZ0 + 0.55f) / len, 0.016f / len * 1.6f);
    for (int k = 2; k < d.canFrames; ++k) hoop(lerpf(windshield, 0.92f, static_cast<float>(k - 1) / static_cast<float>(d.canFrames - 1)), 0.014f / len * 1.6f);
    if (d.canFrames >= 4) {
        // Longitudinal top frames of a framed greenhouse.
        for (float t : {0.33f, 0.67f}) {
            const int n = 10;
            for (int i = 0; i < n; ++i) {
                float s0 = lerpf(windshield, 0.95f, static_cast<float>(i) / n), s1 = lerpf(windshield, 0.95f, static_cast<float>(i + 1) / n);
                Vec3 a = canopyPoint(d, s0, t - 0.012f), b = canopyPoint(d, s0, t + 0.012f), e = canopyPoint(d, s1, t + 0.012f), f = canopyPoint(d, s1, t - 0.012f);
                Vec3 up{0.0f, 0.008f, 0.0f};
                fr.quad(a + up, b + up, e + up, f + up);
            }
        }
    }
    // Base rails.
    for (float t : {0.0f, 1.0f}) {
        const int n = 10;
        for (int i = 0; i < n; ++i) {
            float s0 = static_cast<float>(i) / n, s1 = static_cast<float>(i + 1) / n;
            float tt = t < 0.5f ? 0.035f : 0.965f;
            Vec3 a = canopyPoint(d, s0, t), b = canopyPoint(d, s0, tt), e = canopyPoint(d, s1, tt), f = canopyPoint(d, s1, t);
            float sgn = t < 0.5f ? -1.0f : 1.0f;
            Vec3 o{sgn * 0.008f, 0.0f, 0.0f};
            if (t < 0.5f) fr.quad(a + o, f + o, e + o, b + o);
            else fr.quad(a + o, b + o, e + o, f + o);
        }
    }
}

// Exposed structure at a break: spar stubs, a rib outline and torn skin (shown only once the section is gone).
void buildBreakStructure(BuildCtx& c, Component comp, int part, Vec3 center, Vec3 outward, Vec3 along, float chord, float thickness, uint32_t seed) {
    if (c.lod == 2) return;
    Rng rng(seed);
    Vec3 up = normalize(cross(along, outward));
    MeshBuilder primer = c.solid(comp, part, {0.30f, 0.36f, 0.20f}, 0.7f, 0.0f);
    MeshBuilder bare = c.solid(comp, part, {0.62f, 0.63f, 0.65f}, 0.35f, 1.0f);
    // Spars.
    for (float f : {-0.22f, 0.18f}) {
        Vec3 p = center + along * (f * chord);
        Vec3 tip = p + outward * rng.range(0.18f, 0.42f) + up * rng.range(-0.03f, 0.03f);
        Vec3 h = up * (thickness * 0.42f), w = along * 0.035f;
        primer.quad(p - h - w, p + h - w, tip + h * 0.8f - w, tip - h * 0.8f - w);
        primer.quad(p + h + w, p - h + w, tip - h * 0.8f + w, tip + h * 0.8f + w);
        primer.quad(p + h - w, p + h + w, tip + h * 0.8f + w, tip + h * 0.8f - w);
        primer.quad(p - h + w, p - h - w, tip - h * 0.8f - w, tip - h * 0.8f + w);
    }
    // Root rib plate.
    {
        Vec3 a = center - along * (chord * 0.42f), b = center + along * (chord * 0.5f);
        Vec3 h = up * (thickness * 0.4f);
        primer.quad(a - h * 0.6f, a + h * 0.6f, b + h * 0.35f, b - h * 0.35f);
        primer.quad(a + h * 0.6f, a - h * 0.6f, b - h * 0.35f, b + h * 0.35f);
    }
    // Torn skin: irregular triangles bent outward along the upper and lower edges.
    const int shards = 9;
    for (int i = 0; i < shards; ++i) {
        float f0 = -0.45f + 0.95f * static_cast<float>(i) / shards, f1 = f0 + 0.95f / shards * rng.range(0.6f, 1.0f);
        for (float sgn : {-1.0f, 1.0f}) {
            Vec3 a = center + along * (f0 * chord) + up * (sgn * thickness * 0.46f);
            Vec3 b = center + along * (f1 * chord) + up * (sgn * thickness * 0.46f);
            Vec3 tip = (a + b) * 0.5f + outward * rng.range(0.08f, 0.34f) + up * (sgn * rng.range(-0.02f, 0.14f));
            bare.tri(a, b, tip);
            bare.tri(b, a, tip);
        }
    }
    // Dangling control cable and a hydraulic line.
    MeshBuilder cable = c.solid(comp, part, {0.05f, 0.05f, 0.05f}, 0.6f, 0.5f);
    Vec3 q = center + along * (0.05f * chord);
    cable.cylinder(q, q + outward * 0.3f - up * 0.18f, 0.008f, 0.008f, 3, false, false);
    cable.cylinder(q + outward * 0.3f - up * 0.18f, q + outward * 0.36f - up * 0.42f, 0.008f, 0.008f, 3, false, false);
}

void buildRocket(BuildCtx& c, int index) {
    if (c.lod == 2) return;
    Vec3 p = c.spec->rocketRails[static_cast<size_t>(index)];
    Component comp = p.x < 0.0f ? CompWingL : CompWingR;
    int part = P_ROCKET0 + index;
    MeshBuilder body = c.solid(comp, part, {0.20f, 0.22f, 0.19f}, 0.5f, 0.3f);
    const Vec2 prof[] = {{0.0f, 0.0f}, {0.10f, 0.045f}, {0.24f, 0.06f}, {1.25f, 0.06f}, {1.3f, 0.04f}};
    body.lathe(p + Vec3{0, 0, -0.65f}, {0, 0, 1}, prof, 5, c.lod == 0 ? 8 : 5);
    MeshBuilder head = c.solid(comp, part, {0.45f, 0.08f, 0.05f}, 0.45f, 0.0f);
    const Vec2 nose[] = {{0.0f, 0.0f}, {0.10f, 0.047f}, {0.2f, 0.061f}};
    head.lathe(p + Vec3{0, 0, -0.652f}, {0, 0, 1}, nose, 3, c.lod == 0 ? 8 : 5);
    MeshBuilder fin = c.solid(comp, part, {0.10f, 0.10f, 0.10f}, 0.5f, 0.4f);
    for (int i = 0; i < 4; ++i) {
        float a = static_cast<float>(i) * kHalfPi + 0.785f;
        Vec3 r{std::cos(a), std::sin(a), 0.0f};
        Vec3 q0 = p + r * 0.06f + Vec3{0, 0, 0.35f}, q1 = p + r * 0.17f + Vec3{0, 0, 0.55f}, q2 = p + r * 0.17f + Vec3{0, 0, 0.65f}, q3 = p + r * 0.06f + Vec3{0, 0, 0.65f};
        fin.quad(q0, q1, q2, q3);
        fin.quad(q3, q2, q1, q0);
    }
    // Launch rail fixed under the wing.
    MeshBuilder rail = c.solid(comp, p.x < 0.0f ? P_WINGL : P_WINGR, {0.16f, 0.17f, 0.17f}, 0.5f, 0.6f);
    rail.box(p + Vec3{0.0f, 0.085f, 0.0f}, {0.018f, 0.022f, 0.6f});
    for (float z : {-0.35f, 0.35f}) rail.box(p + Vec3{0.0f, 0.17f, z}, {0.014f, 0.07f, 0.03f});
}

// ---- Designs ---------------------------------------------------------------------------------------------
Design makeDesign(AircraftType type) {
    Design d;
    d.type = type;
    const AircraftSpec& spec = aircraftSpec(type);
    if (type == AircraftType::Kestrel) {
        d.fus = {{-2.62f, 0.50f, 0.50f, 0.52f, 0.00f, 2.1f}, {-2.30f, 0.57f, 0.57f, 0.60f, 0.00f, 2.2f}, {-1.40f, 0.585f, 0.60f, 0.68f, 0.00f, 2.4f},
                 {-0.60f, 0.56f, 0.60f, 0.74f, 0.00f, 2.5f}, {0.30f, 0.54f, 0.58f, 0.76f, 0.00f, 2.5f}, {1.30f, 0.48f, 0.55f, 0.70f, 0.02f, 2.4f},
                 {2.60f, 0.36f, 0.46f, 0.52f, 0.06f, 2.3f}, {4.00f, 0.24f, 0.36f, 0.34f, 0.12f, 2.2f}, {5.20f, 0.13f, 0.27f, 0.20f, 0.18f, 2.1f},
                 {6.02f, 0.035f, 0.14f, 0.08f, 0.25f, 2.0f}};
        d.wing = {0.40f, 5.70f, -1.00f, 2.62f, -0.44f, 1.48f, -0.43f, 5.5f * kDegToRad, 0.150f, 0.105f, 5.08f, 0.018f};
        d.flapX0 = 0.80f; d.flapX1 = 2.74f; d.ailX0 = 2.80f; d.ailX1 = 5.04f; d.hinge = 0.74f;
        d.stab = {0.06f, 1.92f, 4.72f, 1.30f, 5.06f, 0.78f, 0.30f, 0.0f, 0.09f, 0.08f, 1.60f, 0.0f};
        d.elevHinge = 0.58f;
        d.finBaseY = 0.36f; d.finTopY = 1.92f; d.finRootLe = 4.62f; d.finRootChord = 1.62f; d.finTipLe = 5.52f; d.finTipChord = 0.74f;
        d.finRoundFrom = 1.50f; d.rudHinge = 0.60f; d.finLowY = 0.06f;
        d.canZ0 = -0.72f; d.canZ1 = 1.38f; d.canPeakZ = 0.12f; d.canTop = 1.10f; d.canHalfW = 0.37f; d.canSquare = 2.0f; d.canFrames = 2;
        d.spinnerLen = 0.44f; d.spinnerR = 0.30f;
        d.gearPivot = {1.55f, -0.46f, -0.74f};
        d.gearTravel = 86.0f * kDegToRad;
        d.gearAxis = {0, 0, 1};
        d.tailPivot = {0.0f, -0.12f, 5.36f};
    } else if (type == AircraftType::Viper) {
        d.fus = {{-2.52f, 0.33f, 0.34f, 0.36f, 0.00f, 2.3f}, {-2.10f, 0.42f, 0.44f, 0.52f, -0.02f, 2.8f}, {-1.30f, 0.46f, 0.52f, 0.70f, -0.02f, 3.2f},
                 {-0.55f, 0.47f, 0.56f, 0.74f, 0.00f, 3.2f}, {0.30f, 0.46f, 0.58f, 0.72f, 0.00f, 3.2f}, {1.25f, 0.42f, 0.58f, 0.64f, 0.02f, 3.0f},
                 {2.50f, 0.32f, 0.46f, 0.48f, 0.06f, 2.7f}, {3.80f, 0.22f, 0.34f, 0.32f, 0.12f, 2.4f}, {4.95f, 0.12f, 0.25f, 0.19f, 0.17f, 2.2f},
                 {5.74f, 0.035f, 0.13f, 0.08f, 0.23f, 2.0f}};
        d.wing = {0.36f, 5.30f, -0.98f, 2.52f, -0.42f, 1.50f, -0.41f, 5.0f * kDegToRad, 0.145f, 0.105f, 9.0f, 0.016f};
        d.flapX0 = 0.74f; d.flapX1 = 2.58f; d.ailX0 = 2.64f; d.ailX1 = 5.22f; d.hinge = 0.75f;
        d.stab = {0.06f, 1.82f, 4.50f, 1.22f, 4.78f, 0.80f, 0.28f, 0.0f, 0.09f, 0.08f, 9.0f, 0.0f};
        d.elevHinge = 0.58f;
        d.finBaseY = 0.34f; d.finTopY = 2.12f; d.finRootLe = 4.34f; d.finRootChord = 1.66f; d.finTipLe = 5.30f; d.finTipChord = 0.70f;
        d.finRoundFrom = 9.0f; d.rudHinge = 0.60f; d.finLowY = 0.04f;
        d.canZ0 = -0.70f; d.canZ1 = 1.55f; d.canPeakZ = 0.0f; d.canTop = 1.06f; d.canHalfW = 0.34f; d.canSquare = 4.5f; d.canFrames = 5;
        d.spinnerLen = 0.50f; d.spinnerR = 0.31f;
        d.gearPivot = {1.45f, -0.44f, -0.71f};
        d.gearTravel = 86.0f * kDegToRad;
        d.tailPivot = {0.0f, -0.12f, 5.08f};
    } else {
        d.fus = {{-4.85f, 0.30f, 0.34f, 0.36f, -0.10f, 2.2f}, {-4.30f, 0.56f, 0.58f, 0.62f, -0.06f, 2.4f}, {-3.40f, 0.74f, 0.78f, 0.80f, 0.00f, 2.6f},
                 {-2.00f, 0.80f, 0.86f, 0.86f, 0.03f, 2.8f}, {0.00f, 0.80f, 0.86f, 0.86f, 0.05f, 2.8f}, {2.20f, 0.74f, 0.80f, 0.78f, 0.08f, 2.7f},
                 {4.60f, 0.56f, 0.62f, 0.56f, 0.18f, 2.5f}, {6.80f, 0.36f, 0.42f, 0.34f, 0.32f, 2.3f}, {8.20f, 0.20f, 0.26f, 0.20f, 0.44f, 2.1f},
                 {8.85f, 0.06f, 0.10f, 0.08f, 0.50f, 2.0f}};
        d.wing = {0.70f, 9.30f, -1.25f, 3.55f, -0.40f, 1.75f, 0.02f, 4.5f * kDegToRad, 0.16f, 0.11f, 8.55f, 0.02f};
        d.flapX0 = 3.75f; d.flapX1 = 5.50f; d.ailX0 = 5.56f; d.ailX1 = 8.50f; d.hinge = 0.76f;
        d.stab = {0.10f, 2.90f, 7.20f, 1.60f, 7.42f, 1.22f, 0.55f, 0.0f, 0.09f, 0.085f, 9.0f, 0.0f};
        d.elevHinge = 0.62f;
        d.finCount = 2; d.finX = 2.40f;
        d.finBaseY = 0.05f; d.finTopY = 2.05f; d.finRootLe = 7.30f; d.finRootChord = 1.55f; d.finTipLe = 7.70f; d.finTipChord = 0.95f;
        d.finRoundFrom = 1.60f; d.rudHinge = 0.62f; d.finLowY = 0.05f; d.finThick = 0.08f;
        d.canZ0 = -2.95f; d.canZ1 = -0.25f; d.canPeakZ = -2.0f; d.canTop = 1.36f; d.canHalfW = 0.50f; d.canSquare = 3.6f; d.canFrames = 5;
        d.spinnerLen = 0.40f; d.spinnerR = 0.26f;
        d.nacelles = true;
        d.glazedNose = true;
        d.gearPivot = {2.9f, -0.52f, -0.95f};
        d.gearTravel = -92.0f * kDegToRad;
        d.gearAxis = {1, 0, 0};
        d.tailPivot = {0.0f, -0.25f, 7.3f};
    }
    (void)spec;
    return d;
}

Vec3 nacellePoint(const Design& d, Vec3 hub, float s, float around) {
    // Nacelle body from the cowling front (just behind the propeller) to a point behind the trailing edge.
    float z0 = hub.z + 0.10f, z1 = hub.z + 4.3f;
    float z = lerpf(z0, z1, s);
    float f = s;
    float r = 0.60f * (f < 0.12f ? lerpf(0.84f, 1.0f, std::sqrt(f / 0.12f)) : (f < 0.5f ? 1.0f : std::sqrt(maxf(1.0f - sqr((f - 0.5f) / 0.5f), 0.0f)) * 0.96f + 0.04f));
    float th = -kHalfPi + kTwoPi * around;
    WingSection ws = wingSection(d.wing, absf(hub.x));
    float yc = lerpf(hub.y, ws.y - 0.02f, smoothstep(0.1f, 0.6f, f));
    float bulge = 1.0f + 0.22f * smoothstep(0.15f, 0.4f, f) * (1.0f - smoothstep(0.6f, 0.95f, f)) * maxf(-std::sin(th), 0.0f);
    return {hub.x + r * std::cos(th), yc + r * std::sin(th) * bulge, z};
}

// Builds one level of detail (or measures the patches when ctx.measure is set).
void buildAircraft(BuildCtx& c) {
    const Design& d = *c.d;
    const AircraftSpec& spec = *c.spec;
    bool fighter = !d.nacelles;
    float zNose = d.fus.front().z, zTail = d.fus.back().z;

    // --- Fuselage skin ---
    c.skin(CompFuselage, P_BODY, [=](float s, float t) { return fuselagePoint(d.fus, lerpf(zNose, zTail, s), t); }, 44, 24, PaintKind::Fuselage, Vec3{0.0f, 0.0f, 1.0f});
    // Nose and tail closures.
    {
        MeshBuilder front = c.solid(CompFuselage, P_BODY, {0.03f, 0.03f, 0.032f}, 0.6f, 0.3f);
        Station s0 = d.fus.front();
        if (!c.measure || true) {
            const int n = c.lod == 0 ? 20 : 10;
            for (int i = 0; i < n; ++i) {
                Vec3 a = fuselagePoint(d.fus, zNose, static_cast<float>(i) / static_cast<float>(n)), b = fuselagePoint(d.fus, zNose, static_cast<float>(i + 1) / static_cast<float>(n));
                front.tri({0.0f, s0.yc, zNose + 0.06f}, a, b);
            }
        }
    }
    if (fighter && d.type == AircraftType::Kestrel && c.lod < 2) {
        // Radial engine: cylinders visible inside the cowling opening and a row of short exhaust stubs.
        MeshBuilder eng = c.solid(CompEngine0, P_BODY, {0.12f, 0.12f, 0.125f}, 0.5f, 0.7f);
        for (int i = 0; i < 9; ++i) {
            float a = static_cast<float>(i) * kTwoPi / 9.0f;
            Vec3 r{std::cos(a), std::sin(a), 0.0f};
            eng.cylinder(Vec3{0, 0, zNose + 0.1f} + r * 0.2f, Vec3{0, 0, zNose + 0.1f} + r * 0.44f, 0.07f, 0.06f, 6, false, true);
        }
    }
    if (fighter && c.lod < 2) {
        MeshBuilder ex = c.solid(CompEngine0, P_BODY, {0.14f, 0.10f, 0.08f}, 0.6f, 0.6f);
        for (int side = 0; side < 2; ++side) {
            Vec3 e = spec.exhaust[static_cast<size_t>(side)];
            for (int i = 0; i < 6; ++i) {
                float z = e.z - 0.35f + 0.16f * static_cast<float>(i);
                float hw = fuselageHalfWidth(d.fus, z, e.y) - 0.03f;
                Vec3 p{signf(e.x) * hw, e.y, z};
                ex.cylinder(p, p + Vec3{signf(e.x) * 0.10f, -0.02f, 0.07f}, 0.035f, 0.03f, 6, false, false);
            }
        }
    }
    if (fighter && d.type == AircraftType::Kestrel) {
        // Oil cooler: a small scoop under the cowling with a dark inlet.
        c.skipGeometry = c.lod == 2;
        c.skin(CompEngine0, P_BODY, [=](float s, float t) {
            float z = lerpf(-1.95f, -0.95f, s);
            float a = (t - 0.5f) * kPi;
            float depth = 0.13f * std::sin(saturate(s) * kPi) + 0.035f;
            return Vec3{0.15f * std::sin(a), fuselageBottom(d.fus, z) + 0.04f - depth * std::cos(a), z};
        }, 6, 8, PaintKind::Fuselage, Vec3{0.0f, -0.6f, -1.45f});
        c.skipGeometry = false;
        if (c.lod < 2) {
            MeshBuilder inlet = c.solid(CompEngine0, P_BODY, {0.02f, 0.02f, 0.02f}, 0.7f, 0.0f);
            inlet.ellipsoid({0.0f, fuselageBottom(d.fus, -1.9f) - 0.035f, -1.91f}, {0.115f, 0.055f, 0.03f}, 4, 8);
        }
    }
    if (fighter && d.type == AircraftType::Viper) {
        {
            // Chin radiator scoop.
            c.skipGeometry = c.lod == 2;
            c.skin(CompEngine0, P_BODY, [=](float s, float t) {
                float z = lerpf(-1.9f, -0.3f, s);
                float a = (t - 0.5f) * kPi;
                float depth = 0.22f * std::sin(saturate(s) * kPi) + 0.06f;
                return Vec3{0.26f * std::sin(a), fuselageBottom(d.fus, z) + 0.05f - depth * std::cos(a), z};
            }, 8, 8, PaintKind::Fuselage, Vec3{0.0f, -0.5f, -1.1f});
            c.skipGeometry = false;
            MeshBuilder inlet = c.solid(CompEngine0, P_BODY, {0.02f, 0.02f, 0.02f}, 0.7f, 0.0f);
            inlet.ellipsoid({0.0f, fuselageBottom(d.fus, -1.85f) - 0.04f, -1.86f}, {0.2f, 0.09f, 0.04f}, 4, 8);
        }
    }

    // --- Wings ---
    {
        std::vector<SurfaceSpan> spR, spL;
        const WingDef& w = d.wing;
        auto add = [&](float x0, float x1, int partR, int partL, bool movable) {
            spR.push_back({x0, x1, partR, movable});
            spL.push_back({x0, x1, partL, movable});
        };
        if (fighter) {
            add(w.rootX, d.flapX0, P_WINGR, P_WINGL, false);
            add(d.flapX0, d.flapX1, P_FLAPR, P_FLAPL, true);
            add(d.flapX1, d.ailX0, P_WINGR, P_WINGL, false);
            add(d.ailX0, d.ailX1, P_AILR, P_AILL, true);
            add(d.ailX1, w.tipX, P_WINGR, P_WINGL, false);
        } else {
            add(w.rootX, d.flapX0, P_WINGR, P_WINGL, false);
            add(d.flapX0, d.flapX1, P_FLAPR, P_FLAPL, true);
            add(d.flapX1, d.ailX0, P_WINGR, P_WINGL, false);
            add(d.ailX0, d.ailX1, P_AILR, P_AILL, true);
            add(d.ailX1, w.tipX, P_WINGR, P_WINGL, false);
        }
        buildLiftingSurface(c, w, CompWingR, CompWingL, P_WINGR, P_WINGL, spR, spL, d.hinge, PaintKind::Wing, PaintKind::Aileron);
        // Wing root fillets (single-engine fighters): a concave strip between the fuselage side and the upper wing.
        if (fighter) {
            c.skipGeometry = c.lod == 2;
            for (int side = 0; side < 2; ++side) {
                float sx = side == 0 ? 1.0f : -1.0f;
                SurfaceFn fn = [=](float s, float t) {
                    float cf = lerpf(0.05f, 0.98f, s);
                    WingSection sec = wingSection(w, 0.75f);
                    float z = sec.le + cf * sec.chord;
                    float grow = 0.10f + 0.20f * smoothstep(0.3f, 1.0f, cf);
                    float xo = fuselageHalfWidth(d.fus, z, sec.y + 0.08f) + grow;
                    Vec3 onWing = wingPoint(w, xo, (1.0f - cf) * 0.5f, 0.0f, 1.0f);
                    float yTop = onWing.y + grow * 1.1f;
                    float xi = fuselageHalfWidth(d.fus, z, yTop) - 0.01f;
                    Vec3 onFus{xi, yTop, z};
                    // Quarter-circle blend between the two.
                    float a = t * kHalfPi;
                    Vec3 corner{xi, onWing.y, z};
                    Vec3 p = corner + (onWing - corner) * (1.0f - std::sin(a)) + (onFus - corner) * (1.0f - std::cos(a));
                    return Vec3{sx * p.x, p.y, p.z};
                };
                c.skin(CompFuselage, P_BODY, fn, 10, 5, PaintKind::Fuselage, Vec3{sx * 0.3f, w.rootY - 0.2f, 0.3f});
            }
            c.skipGeometry = false;
        }
        // Break structure at the wing roots.
        for (int side = 0; side < 2; ++side) {
            float sx = side == 0 ? 1.0f : -1.0f;
            float xr = fighter ? fuselageHalfWidth(d.fus, 0.3f, w.rootY) + 0.05f : 0.95f;
            WingSection sec = wingSection(w, xr);
            Vec3 center{sx * xr, sec.y + 0.02f, sec.le + sec.chord * 0.45f};
            buildBreakStructure(c, CompFuselage, side == 0 ? P_STUBR : P_STUBL, center, {sx, 0.05f, 0}, {0, 0, 1}, sec.chord * 0.8f, sec.chord * sec.thick, 91u + static_cast<uint32_t>(side));
            buildBreakStructure(c, side == 0 ? CompWingR : CompWingL, side == 0 ? P_WINGR : P_WINGL, center + Vec3{sx * 0.1f, 0, 0}, {-sx, 0.05f, 0}, {0, 0, 1}, sec.chord * 0.8f, sec.chord * sec.thick,
                                17u + static_cast<uint32_t>(side));
        }
    }

    // --- Horizontal tail ---
    {
        std::vector<SurfaceSpan> spR, spL;
        const WingDef& w = d.stab;
        float x0 = fighter ? 0.14f : 0.10f;
        spR.push_back({w.rootX, x0, P_TAIL, false});
        spL.push_back({w.rootX, x0, P_TAIL, false});
        spR.push_back({x0, w.roundFrom < w.tipX ? w.roundFrom : w.tipX, P_ELEV, true});
        spL.push_back({x0, w.roundFrom < w.tipX ? w.roundFrom : w.tipX, P_ELEV, true});
        if (w.roundFrom < w.tipX) {
            spR.push_back({w.roundFrom, w.tipX, P_TAIL, false});
            spL.push_back({w.roundFrom, w.tipX, P_TAIL, false});
        }
        buildLiftingSurface(c, w, CompTail, CompTail, P_TAIL, P_TAIL, spR, spL, d.elevHinge, PaintKind::Stabilizer, PaintKind::Elevator);
    }
    // --- Vertical tail(s) ---
    if (d.finCount == 1) {
        buildFin(c, 0.0f, P_RUD0);
    } else {
        buildFin(c, d.finX, P_RUD0);
        buildFin(c, -d.finX, P_RUD1);
    }
    buildBreakStructure(c, CompFuselage, P_STUBTAIL, {0.0f, fuselageTop(d.fus, d.finRootLe + 0.3f) - 0.1f, d.finRootLe + 0.5f}, {0, 0.25f, 1}, {1, 0, 0}, 0.5f, 0.3f, 53u);

    // --- Canopy and cockpit ---
    buildCanopy(c);
    buildCockpit(c, spec.pilotEye);
    if (d.glazedNose) {
        // Glazed bombardier nose with frames.
        float zg = -3.55f;
        c.skin(CompFuselage, P_BODY, [=](float s, float t) {
            Vec3 p = fuselagePoint(d.fus, lerpf(zNose, zg, s), t);
            Station st = stationAt(d.fus, p.z);
            Vec3 ctr{0.0f, st.yc, p.z};
            return ctr + (p - ctr) * 1.012f;
        }, 8, 16, PaintKind::Glass, Vec3{0.0f, 0.0f, -3.0f}, true);
        if (c.lod < 2) {
            MeshBuilder fr = c.solid(CompFuselage, P_BODY, {0.2f, 0.25f, 0.3f}, 0.5f, 0.0f);
            for (int k = 0; k < 8; ++k) {
                float t = static_cast<float>(k) / 8.0f;
                for (int i = 0; i < 6; ++i) {
                    float z0 = lerpf(zNose, zg, static_cast<float>(i) / 6.0f), z1 = lerpf(zNose, zg, static_cast<float>(i + 1) / 6.0f);
                    Vec3 a = fuselagePoint(d.fus, z0, t - 0.006f), b = fuselagePoint(d.fus, z0, t + 0.006f), e = fuselagePoint(d.fus, z1, t + 0.006f), f = fuselagePoint(d.fus, z1, t - 0.006f);
                    auto out = [&](Vec3 p) { Station st = stationAt(d.fus, p.z); Vec3 ctr{0.0f, st.yc, p.z}; return ctr + (p - ctr) * 1.03f; };
                    fr.quad(out(a), out(b), out(e), out(f));
                }
            }
        }
    }

    // --- Engines, propellers ---
    for (int e = 0; e < spec.engineCount; ++e) {
        Vec3 hub = spec.engines[static_cast<size_t>(e)].pos;
        Component comp = e == 0 ? CompEngine0 : CompEngine1;
        if (d.nacelles) {
            int part = e == 0 ? P_NAC0 : P_NAC1;
            c.skin(comp, part, [=](float s, float t) { return nacellePoint(d, hub, s, t); }, 18, 16, PaintKind::Nacelle, hub + Vec3{0, 0, 1.5f});
            MeshBuilder front = c.solid(comp, part, {0.03f, 0.03f, 0.032f}, 0.6f, 0.3f);
            const int n = c.lod == 0 ? 16 : 8;
            for (int i = 0; i < n; ++i) {
                Vec3 a = nacellePoint(d, hub, 0.0f, static_cast<float>(i) / static_cast<float>(n)), b = nacellePoint(d, hub, 0.0f, static_cast<float>(i + 1) / static_cast<float>(n));
                front.tri(hub + Vec3{0, 0, 0.16f}, a, b);
            }
            if (c.lod < 2) {
                MeshBuilder ex = c.solid(comp, part, {0.14f, 0.10f, 0.08f}, 0.6f, 0.6f);
                Vec3 x = spec.exhaust[static_cast<size_t>(e)];
                ex.cylinder(x, x + Vec3{0.0f, 0.06f, 0.45f}, 0.07f, 0.06f, 8, false, false);
            }
        }
        buildPropeller(c, e, hub, comp);
        buildPropDisk(c, e, hub);
    }

    // --- Landing gear, weapons, small details ---
    buildGear(c);
    for (int i = 0; i < spec.rocketCount; ++i) buildRocket(c, i);
    if (c.lod < 2) {
        // Gun muzzles in the wing leading edges.
        for (int g = 0; g < spec.gunCount; ++g) {
            Vec3 p = spec.guns[static_cast<size_t>(g)];
            Component comp = p.x < 0.0f ? CompWingL : CompWingR;
            MeshBuilder gun = c.solid(comp, p.x < 0.0f ? P_WINGL : P_WINGR, {0.06f, 0.06f, 0.065f}, 0.4f, 0.8f);
            WingSection sec = wingSection(d.wing, absf(p.x));
            gun.cylinder({p.x, sec.y + 0.01f, sec.le + 0.18f}, {p.x, sec.y + 0.01f, sec.le - 0.16f}, 0.032f, 0.026f, 8, false, false);
            MeshBuilder bore = c.solid(comp, p.x < 0.0f ? P_WINGL : P_WINGR, {0.0f, 0.0f, 0.0f}, 1.0f, 0.0f);
            bore.cylinder({p.x, sec.y + 0.01f, sec.le - 0.155f}, {p.x, sec.y + 0.01f, sec.le - 0.16f}, 0.019f, 0.019f, 6, false, true);
        }
        // Radio mast and aerial wire, pitot tube, navigation lights.
        float mz = d.canZ1 + (fighter ? 0.25f : 1.4f);
        float my = fuselageTop(d.fus, mz);
        MeshBuilder mast = c.solid(CompFuselage, P_BODY, {0.10f, 0.10f, 0.11f}, 0.5f, 0.5f);
        mast.cylinder({0, my - 0.03f, mz}, {0, my + 0.55f, mz + 0.12f}, 0.022f, 0.012f, 5, false, true);
        MeshBuilder wire = c.solid(CompTail, P_TAIL, {0.03f, 0.03f, 0.03f}, 0.5f, 0.5f);
        Vec3 finTop{d.finCount == 1 ? 0.0f : d.finX, d.finTopY - 0.08f, d.finTipLe + 0.1f};
        wire.cylinder({0, my + 0.54f, mz + 0.12f}, finTop, 0.004f, 0.004f, 3, false, false);
        if (d.finCount == 2) wire.cylinder({0, my + 0.54f, mz + 0.12f}, {-finTop.x, finTop.y, finTop.z}, 0.004f, 0.004f, 3, false, false);
        float px = -(d.wing.tipX - 0.9f);
        WingSection ps = wingSection(d.wing, -px);
        MeshBuilder pitot = c.solid(CompWingL, P_WINGL, {0.35f, 0.36f, 0.37f}, 0.3f, 0.9f);
        pitot.cylinder({px, ps.y - 0.05f, ps.le + 0.25f}, {px, ps.y - 0.16f, ps.le + 0.2f}, 0.012f, 0.012f, 4, false, false);
        pitot.cylinder({px, ps.y - 0.16f, ps.le + 0.2f}, {px, ps.y - 0.16f, ps.le - 0.32f}, 0.012f, 0.008f, 4, false, true);
        float tipX = d.wing.tipX - 0.05f;
        WingSection ts = wingSection(d.wing, d.wing.roundFrom < d.wing.tipX ? d.wing.tipX - 0.12f : d.wing.tipX);
        MeshBuilder red = c.solid(CompWingL, P_WINGL, {1.0f, 0.06f, 0.03f}, 0.2f, 0.0f, 1.0f);
        red.ellipsoid({-tipX, ts.y, ts.le + ts.chord * 0.3f}, {0.035f, 0.03f, 0.06f}, 4, 6);
        MeshBuilder green = c.solid(CompWingR, P_WINGR, {0.05f, 1.0f, 0.25f}, 0.2f, 0.0f, 1.0f);
        green.ellipsoid({tipX, ts.y, ts.le + ts.chord * 0.3f}, {0.035f, 0.03f, 0.06f}, 4, 6);
        MeshBuilder white = c.solid(CompTail, P_TAIL, {1.0f, 0.95f, 0.85f}, 0.2f, 0.0f, 1.0f);
        white.ellipsoid({0.0f, d.fus.back().yc, zTail + 0.02f}, {0.03f, 0.03f, 0.04f}, 4, 6);
    }
}

} // namespace

// -----------------------------------------------------------------------------------------------------------
void buildAircraftModel(AircraftType type, int atlasSize, AircraftModel& model, MeshData& mesh, PaintAtlas& atlas) {
    Design d = makeDesign(type);
    const AircraftSpec& spec = aircraftSpec(type);
    std::vector<PaintPatch> patches;
    std::vector<PaintSwatch> swatchList;

    // Pass 1: measure the painted patches, then lay out the atlas.
    {
        BuildCtx c;
        c.d = &d; c.spec = &spec; c.lod = 0; c.measure = true;
        c.patches = &patches; c.swatchList = &swatchList;
        buildAircraft(c);
    }
    layoutPaintAtlas(patches, swatchList, atlasSize);
    std::map<uint64_t, Vec2> swatchUv;
    for (const PaintSwatch& s : swatchList) swatchUv[s.key] = {(static_cast<float>(s.px) + 0.5f * static_cast<float>(kSwatchSize)) / static_cast<float>(atlasSize),
                                                               (static_cast<float>(s.py) + 0.5f * static_cast<float>(kSwatchSize)) / static_cast<float>(atlasSize)};

    // Pass 2: build the levels of detail.
    model = AircraftModel{};
    model.type = type;
    model.radius = spec.boundingRadius + 1.5f;
    for (int lod = 0; lod < kModelLods; ++lod) {
        BuildCtx c;
        c.d = &d; c.spec = &spec; c.lod = lod; c.measure = false;
        c.patches = &patches; c.swatchList = &swatchList;
        c.atlasSize = atlasSize;
        c.swatches = swatchUv;
        buildAircraft(c);
        ModelLod& ml = model.lods[lod];
        auto append = [&](const MeshData& src, uint32_t& first, uint32_t& count) {
            uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
            first = static_cast<uint32_t>(mesh.indices.size());
            mesh.vertices.insert(mesh.vertices.end(), src.vertices.begin(), src.vertices.end());
            for (uint32_t i : src.indices) mesh.indices.push_back(base + i);
            count = static_cast<uint32_t>(src.indices.size());
        };
        ml.opaqueFirst = static_cast<uint32_t>(mesh.indices.size());
        for (int comp = 0; comp < CompCount; ++comp) append(c.comp[comp], ml.firstIndex[comp], ml.indexCount[comp]);
        ml.opaqueCount = static_cast<uint32_t>(mesh.indices.size()) - ml.opaqueFirst;
        append(c.glass, ml.glassFirst, ml.glassCount);
        append(c.disk, ml.diskFirst, ml.diskCount);
        ml.triangles = (ml.opaqueCount + ml.glassCount + ml.diskCount) / 3;
    }

    // Part table.
    model.parts.assign(P_COUNT, ModelPart{});
    auto part = [&](int index, PartRole role, Component comp, Vec3 pivot, Vec3 axis, float travel, int idx = 0) {
        ModelPart& p = model.parts[static_cast<size_t>(index)];
        p.role = role; p.component = comp; p.pivot = pivot; p.axis = normalizeOr(axis, Vec3{1, 0, 0}); p.travel = travel; p.index = idx;
    };
    part(P_BODY, PartRole::Fixed, CompFuselage, {}, {1, 0, 0}, 0.0f);
    part(P_WINGL, PartRole::Fixed, CompWingL, {}, {1, 0, 0}, 0.0f);
    part(P_WINGR, PartRole::Fixed, CompWingR, {}, {1, 0, 0}, 0.0f);
    part(P_TAIL, PartRole::Fixed, CompTail, {}, {1, 0, 0}, 0.0f);
    auto hingeLine = [&](const WingDef& w, float x0, float x1, float hingeFrac, float side, Vec3& pivot, Vec3& axis) {
        WingSection a = wingSection(w, x0), b = wingSection(w, x1);
        Vec3 pa{side * x0, a.y, a.le + a.chord * hingeFrac}, pb{side * x1, b.y, b.le + b.chord * hingeFrac};
        pivot = (pa + pb) * 0.5f;
        axis = (pb - pa) * side; // always points toward +X
    };
    Vec3 pv, ax;
    hingeLine(d.wing, d.ailX0, d.ailX1, d.hinge + 0.012f, 1.0f, pv, ax);
    part(P_AILR, PartRole::AileronR, CompWingR, pv, ax, 22.0f * kDegToRad);
    hingeLine(d.wing, d.ailX0, d.ailX1, d.hinge + 0.012f, -1.0f, pv, ax);
    part(P_AILL, PartRole::AileronL, CompWingL, pv, ax, 22.0f * kDegToRad);
    hingeLine(d.wing, d.flapX0, d.flapX1, d.hinge + 0.012f, 1.0f, pv, ax);
    part(P_FLAPR, PartRole::FlapR, CompWingR, pv, ax, 42.0f * kDegToRad);
    hingeLine(d.wing, d.flapX0, d.flapX1, d.hinge + 0.012f, -1.0f, pv, ax);
    part(P_FLAPL, PartRole::FlapL, CompWingL, pv, ax, 42.0f * kDegToRad);
    {
        WingSection s = wingSection(d.stab, 0.8f);
        part(P_ELEV, PartRole::Elevator, CompTail, {0.0f, s.y, d.stab.rootLe + d.stab.rootChord * (d.elevHinge + 0.012f)},
             Vec3{1.0f, 0.0f, 0.0f}, 26.0f * kDegToRad);
    }
    for (int f = 0; f < d.finCount; ++f) {
        float x = d.finCount == 1 ? 0.0f : (f == 0 ? d.finX : -d.finX);
        // The hinge line follows the leading edge of the rudder.
        Vec3 ha{x, d.finBaseY, d.finRootLe + d.finRootChord * (d.rudHinge + 0.012f)};
        float yt = d.finRoundFrom < d.finTopY ? d.finRoundFrom : d.finTopY;
        float ft = (yt - d.finBaseY) / (d.finTopY - d.finBaseY);
        Vec3 hb{x, yt, lerpf(d.finRootLe, d.finTipLe, ft) + lerpf(d.finRootChord, d.finTipChord, ft) * (d.rudHinge + 0.012f)};
        part(f == 0 ? P_RUD0 : P_RUD1, PartRole::Rudder, CompTail, (ha + hb) * 0.5f, hb - ha, 28.0f * kDegToRad);
    }
    for (int e = 0; e < 2; ++e) {
        Vec3 hub = spec.engines[static_cast<size_t>(e)].pos;
        Component comp = e == 0 ? CompEngine0 : CompEngine1;
        part(e == 0 ? P_PROP0 : P_PROP1, PartRole::Propeller, comp, hub, {0, 0, 1}, spec.engines[static_cast<size_t>(e)].rotationSign, e);
        part(e == 0 ? P_DISK0 : P_DISK1, PartRole::Fixed, comp, hub, {0, 0, 1}, 0.0f, e);
        part(e == 0 ? P_NAC0 : P_NAC1, PartRole::Fixed, comp, {}, {1, 0, 0}, 0.0f, e);
        model.diskPart[e] = e == 0 ? P_DISK0 : P_DISK1;
    }
    for (int side = 0; side < 2; ++side) {
        float sx = side == 0 ? 1.0f : -1.0f;
        Component comp = d.nacelles ? (side == 0 ? CompEngine1 : CompEngine0) : (side == 0 ? CompWingR : CompWingL);
        int wheelIndex = side == 0 ? 1 : 0;
        Vec3 pivot{sx * d.gearPivot.x, d.gearPivot.y, d.gearPivot.z};
        // Fighters fold the legs inward (toward the center line); the twin folds them back into the nacelles.
        float travel = d.nacelles ? d.gearTravel : -sx * d.gearTravel;
        int legPart = side == 0 ? P_LEGR : P_LEGL;
        part(legPart, PartRole::GearLeg, comp, pivot, d.gearAxis, travel, wheelIndex);
        model.parts[static_cast<size_t>(legPart)].extra = d.nacelles ? 0.0f : 0.10f;
        const WheelSpec& ws = spec.wheels[static_cast<size_t>(wheelIndex)];
        int wheelPart = side == 0 ? P_WHEELR : P_WHEELL;
        part(wheelPart, PartRole::Wheel, comp, {ws.pos.x, ws.pos.y + ws.radius, ws.pos.z}, {1, 0, 0}, 0.0f, wheelIndex);
        model.parts[static_cast<size_t>(wheelPart)].parent = legPart;
        int doorPart = side == 0 ? P_DOORR : P_DOORL;
        if (!d.nacelles) {
            float y = fuselageBottom(d.fus, pivot.z) + 0.045f;
            part(doorPart, PartRole::GearDoor, CompFuselage, {sx * 0.06f, y - 0.05f, pivot.z}, {0, 0, 1}, -sx * 80.0f * kDegToRad, wheelIndex);
        } else {
            part(doorPart, PartRole::GearDoor, comp, {pivot.x + sx * 0.32f, pivot.y - 0.02f, pivot.z}, {0, 0, 1}, sx * 85.0f * kDegToRad, wheelIndex);
        }
    }
    {
        const WheelSpec& ws = spec.wheels[2];
        part(P_TAILLEG, PartRole::TailLeg, CompFuselage, d.tailPivot, {1, 0, 0}, d.tailTravel, 2);
        part(P_TAILWHEEL, PartRole::TailWheel, CompFuselage, {0.0f, ws.pos.y + ws.radius, ws.pos.z}, {1, 0, 0}, 0.0f, 2);
        model.parts[P_TAILWHEEL].parent = P_TAILLEG;
    }
    for (int i = 0; i < 8; ++i) {
        Vec3 p = spec.rocketRails[static_cast<size_t>(i)];
        part(P_ROCKET0 + i, PartRole::Rocket, p.x < 0.0f ? CompWingL : CompWingR, p, {0, 0, 1}, 0.0f, i);
    }
    auto stub = [&](int index, Component shownWhenGone) {
        ModelPart& p = model.parts[static_cast<size_t>(index)];
        p.role = PartRole::Fixed; p.component = CompFuselage; p.show = PartShow::WhenDetached; p.showComponent = shownWhenGone;
    };
    stub(P_STUBL, CompWingL);
    stub(P_STUBR, CompWingR);
    stub(P_STUBTAIL, CompTail);
    {
        WingSection r = wingSection(d.wing, 1.0f);
        model.wingRootL = {-1.0f, r.y, r.le + r.chord * 0.45f};
        model.wingRootR = {1.0f, r.y, r.le + r.chord * 0.45f};
        WingSection ts = wingSection(d.wing, d.wing.tipX - 0.12f);
        model.navLights[0] = {-(d.wing.tipX - 0.05f), ts.y, ts.le + ts.chord * 0.3f};
        model.navLights[1] = {d.wing.tipX - 0.05f, ts.y, ts.le + ts.chord * 0.3f};
        model.navLights[2] = {0.0f, d.fus.back().yc, d.fus.back().z + 0.02f};
    }

    // Paint.
    bakePaintAtlas(type, patches, swatchList, atlasSize, atlas);
}

// -----------------------------------------------------------------------------------------------------------
static Mat4 zeroMatrix() {
    Mat4 m;
    for (float& v : m.m) v = 0.0f;
    return m;
}

void aircraftPartMatrices(const AircraftModel& model, const Aircraft& a, float presentationTime, Mat4 out[kMaxModelParts]) {
    (void)presentationTime;
    const AircraftSpec& spec = *a.spec;
    size_t count = std::min(model.parts.size(), static_cast<size_t>(kMaxModelParts));
    // Sequencing: doors open first (gear position 0 -> 0.2), then the legs swing down (0.15 -> 1).
    float g = a.gearBroken ? 0.0f : a.gearPos;
    float legDown = smoothstep(0.15f, 1.0f, g);
    float doorOpen = smoothstep(0.0f, 0.2f, g);
    for (size_t i = 0; i < count; ++i) {
        const ModelPart& p = model.parts[i];
        bool hidden = a.detached[p.component];
        if (p.show == PartShow::WhenDetached) hidden = !a.detached[p.showComponent];
        if (hidden) { out[i] = zeroMatrix(); continue; }
        Mat4 m;
        switch (p.role) {
            case PartRole::AileronR: m = mat4RotationAbout(p.pivot, p.axis, -a.aileron * p.travel * a.controlHealth[static_cast<int>(ControlKind::AileronR)]); break;
            case PartRole::AileronL: m = mat4RotationAbout(p.pivot, p.axis, a.aileron * p.travel * a.controlHealth[static_cast<int>(ControlKind::AileronL)]); break;
            case PartRole::FlapR:
            case PartRole::FlapL: m = mat4RotationAbout(p.pivot, p.axis, a.flapPos * p.travel); break;
            case PartRole::Elevator: m = mat4RotationAbout(p.pivot, p.axis, -a.elevator * p.travel); break;
            case PartRole::Rudder: m = mat4RotationAbout(p.pivot, p.axis, a.rudder * p.travel); break;
            case PartRole::Propeller: {
                int e = p.index;
                bool blur = a.engineRpm[e] > 420.0f;
                if (blur) { out[i] = zeroMatrix(); continue; }
                m = mat4RotationAbout(p.pivot, p.axis, -a.propAngle[e] * p.travel);
                break;
            }
            case PartRole::GearLeg: {
                int w = p.index;
                float comp = a.wheelComp[w] * legDown;
                Mat4 swing = mat4RotationAbout(p.pivot, p.axis, (1.0f - legDown) * p.travel);
                // Oleo compression (and shortening while retracting) along the leg.
                Vec3 axle{spec.wheels[static_cast<size_t>(w)].pos.x, spec.wheels[static_cast<size_t>(w)].pos.y + spec.wheels[static_cast<size_t>(w)].radius, spec.wheels[static_cast<size_t>(w)].pos.z};
                Vec3 dir = normalizeOr(p.pivot - axle, Vec3{0, 1, 0});
                m = swing * mat4Translation(dir * (comp * 0.45f + (1.0f - legDown) * p.extra));
                if (g < 0.02f) { out[i] = zeroMatrix(); continue; }
                break;
            }
            case PartRole::Wheel:
            case PartRole::TailWheel: {
                int w = p.index;
                const ModelPart& leg = model.parts[static_cast<size_t>(p.parent)];
                float down = p.role == PartRole::Wheel ? legDown : smoothstep(0.1f, 1.0f, g);
                Mat4 swing = mat4RotationAbout(leg.pivot, leg.axis, (1.0f - down) * leg.travel);
                Vec3 dir = normalizeOr(leg.pivot - p.pivot, Vec3{0, 1, 0});
                float comp = a.wheelComp[w] * down;
                Mat4 spin = mat4RotationAbout(p.pivot, {1, 0, 0}, -a.wheelAngle[w]);
                Mat4 lift = mat4Translation(p.role == PartRole::Wheel ? dir * (comp + (1.0f - down) * leg.extra) : Vec3{0.0f, comp, 0.0f});
                m = swing * lift * spin;
                if (g < 0.02f) { out[i] = zeroMatrix(); continue; }
                break;
            }
            case PartRole::TailLeg: {
                float down = smoothstep(0.1f, 1.0f, g);
                m = mat4RotationAbout(p.pivot, p.axis, (1.0f - down) * p.travel) * mat4Translation({0.0f, a.wheelComp[2] * down, 0.0f});
                if (g < 0.02f) { out[i] = zeroMatrix(); continue; }
                break;
            }
            case PartRole::GearDoor: m = mat4RotationAbout(p.pivot, p.axis, doorOpen * p.travel); break;
            case PartRole::Rocket:
                if (p.index >= spec.rocketCount || !a.rocketOnRail[p.index]) { out[i] = zeroMatrix(); continue; }
                break;
            default: break;
        }
        out[i] = m;
    }
    for (size_t i = count; i < static_cast<size_t>(kMaxModelParts); ++i) out[i] = zeroMatrix();
    // The translucent disks replace the blades at speed (their opacity is set by the renderer).
    for (int e = 0; e < 2; ++e) {
        int dp = model.diskPart[e];
        if (dp < 0) continue;
        bool show = e < spec.engineCount && a.engineRpm[e] > 420.0f && !a.detached[model.parts[static_cast<size_t>(dp)].component];
        out[dp] = show ? Mat4{} : zeroMatrix();
    }
}

void debrisPartMatrices(const AircraftModel& model, DebrisKind kind, uint32_t detachedMask, Mat4 out[kMaxModelParts]) {
    size_t count = std::min(model.parts.size(), static_cast<size_t>(kMaxModelParts));
    for (size_t i = 0; i < static_cast<size_t>(kMaxModelParts); ++i) out[i] = zeroMatrix();
    for (size_t i = 0; i < count; ++i) {
        const ModelPart& p = model.parts[i];
        bool show = false;
        bool isProp = p.role == PartRole::Propeller;
        bool isDisk = static_cast<int>(i) == model.diskPart[0] || static_cast<int>(i) == model.diskPart[1];
        if (isDisk || p.role == PartRole::Rocket) continue;
        switch (kind) {
            case DebrisKind::Fuselage:
                show = p.component == CompFuselage && p.role != PartRole::TailLeg && p.role != PartRole::TailWheel && p.role != PartRole::GearDoor;
                if (p.show == PartShow::WhenDetached) show = true; // every attachment is broken on a fuselage wreck piece
                // The nose engine of the single-engine types stays with the fuselage unless it left as its own piece.
                if (p.component == CompEngine0 && !isProp && model.type != AircraftType::Manta && !(detachedMask & (1u << CompEngine0))) show = true;
                break;
            case DebrisKind::WingL: show = p.component == CompWingL && p.role != PartRole::GearLeg && p.role != PartRole::Wheel; break;
            case DebrisKind::WingR: show = p.component == CompWingR && p.role != PartRole::GearLeg && p.role != PartRole::Wheel; break;
            case DebrisKind::Tail: show = p.component == CompTail; break;
            case DebrisKind::Engine0: show = model.type == AircraftType::Manta && p.component == CompEngine0 && !isProp && p.role == PartRole::Fixed; break;
            case DebrisKind::Engine1: show = model.type == AircraftType::Manta && p.component == CompEngine1 && !isProp && p.role == PartRole::Fixed; break;
            case DebrisKind::Propeller: show = isProp && p.index == 0; break;
            default: break;
        }
        if (show) out[i] = Mat4{};
    }
}

} // namespace bw
