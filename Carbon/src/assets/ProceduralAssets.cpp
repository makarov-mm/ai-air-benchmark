#include "assets/ProceduralAssets.h"
#include "core/Noise.h"

namespace bw {

void MeshData::FinalizeBoundsAndTangents() {
    bounds = AABB{};
    for (auto& v : vertices) {
        bounds.Expand(v.pos);
        v.tangent = {1.0f, 0.0f, 0.0f, 1.0f};
    }
    if (vertices.empty()) {
        boundingRadius = 0.0f;
        return;
    }

    float maxR2 = 0.0f;
    for (const auto& v : vertices) {
        maxR2 = std::max(maxR2, v.pos.LengthSq());
    }
    boundingRadius = std::sqrt(maxR2);

    // Ensure every triangle winding is strictly consistent with its outward normal:
    // (p1 - p0) x (p2 - p0) must have positive dot product with average vertex normal!
    std::vector<Vec3> tan1(vertices.size(), Vec3{0.0f, 0.0f, 0.0f});
    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        uint32_t i0 = indices[i + 0];
        uint32_t i1 = indices[i + 1];
        uint32_t i2 = indices[i + 2];

        const Vec3& p0 = vertices[i0].pos;
        const Vec3& p1 = vertices[i1].pos;
        const Vec3& p2 = vertices[i2].pos;
        Vec3 e1 = p1 - p0;
        Vec3 e2 = p2 - p0;
        Vec3 faceN = e1.Cross(e2);
        Vec3 avgN = vertices[i0].normal + vertices[i1].normal + vertices[i2].normal;
        if (faceN.Dot(avgN) < 0.0f) {
            std::swap(indices[i + 1], indices[i + 2]);
            std::swap(i1, i2);
            e1 = vertices[i1].pos - p0;
            e2 = vertices[i2].pos - p0;
        }

        Vec2 uv0 = vertices[i0].uv;
        Vec2 uv1 = vertices[i1].uv;
        Vec2 uv2 = vertices[i2].uv;
        float du1 = uv1.x - uv0.x;
        float dv1 = uv1.y - uv0.y;
        float du2 = uv2.x - uv0.x;
        float dv2 = uv2.y - uv0.y;
        float det = du1 * dv2 - du2 * dv1;
        if (std::fabs(det) > 1e-8f) {
            float invDet = 1.0f / det;
            Vec3 sdir = (e1 * dv2 - e2 * dv1) * invDet;
            tan1[i0] += sdir;
            tan1[i1] += sdir;
            tan1[i2] += sdir;
        }
    }

    for (size_t v = 0; v < vertices.size(); ++v) {
        Vec3 n = vertices[v].normal.Normalized({0.0f, 1.0f, 0.0f});
        vertices[v].normal = n;
        Vec3 t = tan1[v];
        if (t.LengthSq() < 1e-8f) {
            Vec3 ref = (std::fabs(n.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
            t = ref.Cross(n);
        }
        t = (t - n * n.Dot(t)).Normalized({1.0f, 0.0f, 0.0f});
        vertices[v].tangent = {t.x, t.y, t.z, 1.0f};
    }
}

namespace geom {

static void EmitQuad(MeshData& dst, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    dst.indices.push_back(a);
    dst.indices.push_back(b);
    dst.indices.push_back(c);
    dst.indices.push_back(a);
    dst.indices.push_back(c);
    dst.indices.push_back(d);
}

void AppendBox(
    MeshData& dst,
    const Vec3& center,
    const Vec3& halfExtents,
    const Vec4& color,
    const Vec4& pbr,
    const Quat& rot,
    const Vec2& uvMin,
    const Vec2& uvMax) {
    struct FaceDef {
        Vec3 normal;
        Vec3 uAxis;
        Vec3 vAxis;
    };
    static constexpr FaceDef kFaces[6] = {
        {{ 1, 0, 0}, { 0, 0,-1}, { 0, 1, 0}},
        {{-1, 0, 0}, { 0, 0, 1}, { 0, 1, 0}},
        {{ 0, 1, 0}, { 1, 0, 0}, { 0, 0,-1}},
        {{ 0,-1, 0}, { 1, 0, 0}, { 0, 0, 1}},
        {{ 0, 0, 1}, { 1, 0, 0}, { 0, 1, 0}},
        {{ 0, 0,-1}, {-1, 0, 0}, { 0, 1, 0}}
    };

    for (const auto& f : kFaces) {
        uint32_t base = static_cast<uint32_t>(dst.vertices.size());
        Vec3 wn = rot.Rotate(f.normal).Normalized();
        const float su[4] = {-1.0f,  1.0f,  1.0f, -1.0f};
        const float sv[4] = {-1.0f, -1.0f,  1.0f,  1.0f};
        for (int k = 0; k < 4; ++k) {
            Vec3 local = ComponentMul(f.normal + f.uAxis * su[k] + f.vAxis * sv[k], halfExtents);
            MeshVertex mv{};
            mv.pos = center + rot.Rotate(local);
            mv.normal = wn;
            mv.uv = {
                Lerp(uvMin.x, uvMax.x, su[k] * 0.5f + 0.5f),
                Lerp(uvMax.y, uvMin.y, sv[k] * 0.5f + 0.5f)
            };
            mv.color = color;
            mv.pbr = pbr;
            dst.vertices.push_back(mv);
        }
        EmitQuad(dst, base + 0, base + 1, base + 2, base + 3);
    }
}

void AppendCylinder(
    MeshData& dst,
    const Vec3& p0,
    const Vec3& p1,
    float r0,
    float r1,
    int slices,
    const Vec4& color,
    const Vec4& pbr,
    bool capStart,
    bool capEnd) {
    Vec3 axis = p1 - p0;
    float len = axis.Length();
    if (len < 1e-6f || slices < 3) return;
    Vec3 fwd = axis / len;
    Vec3 ref = (std::fabs(fwd.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
    Vec3 uAxis = ref.Cross(fwd).Normalized();
    Vec3 vAxis = fwd.Cross(uAxis).Normalized();

    float slope = (r0 - r1) / len;
    uint32_t ringStart = static_cast<uint32_t>(dst.vertices.size());

    for (int i = 0; i <= slices; ++i) {
        float frac = static_cast<float>(i) / static_cast<float>(slices);
        float a = frac * kTwoPi;
        Vec3 radial = uAxis * std::cos(a) + vAxis * std::sin(a);
        Vec3 sideNormal = (radial + fwd * slope).Normalized();

        MeshVertex v0{}, v1{};
        v0.pos = p0 + radial * r0;
        v0.normal = sideNormal;
        v0.uv = {frac, 0.0f};
        v0.color = color;
        v0.pbr = pbr;

        v1.pos = p1 + radial * r1;
        v1.normal = sideNormal;
        v1.uv = {frac, 1.0f};
        v1.color = color;
        v1.pbr = pbr;

        dst.vertices.push_back(v0);
        dst.vertices.push_back(v1);
    }

    for (int i = 0; i < slices; ++i) {
        uint32_t a = ringStart + static_cast<uint32_t>(i * 2);
        EmitQuad(dst, a, a + 2, a + 3, a + 1);
    }

    if (capStart && r0 > 1e-4f) {
        uint32_t cIdx = static_cast<uint32_t>(dst.vertices.size());
        MeshVertex cv{};
        cv.pos = p0;
        cv.normal = -fwd;
        cv.color = color;
        cv.pbr = pbr;
        dst.vertices.push_back(cv);
        for (int i = 0; i <= slices; ++i) {
            float a = (static_cast<float>(i) / static_cast<float>(slices)) * kTwoPi;
            MeshVertex rv = cv;
            rv.pos = p0 + (uAxis * std::cos(a) + vAxis * std::sin(a)) * r0;
            dst.vertices.push_back(rv);
        }
        for (int i = 0; i < slices; ++i) {
            dst.indices.push_back(cIdx);
            dst.indices.push_back(cIdx + 1 + static_cast<uint32_t>(i + 1));
            dst.indices.push_back(cIdx + 1 + static_cast<uint32_t>(i));
        }
    }

    if (capEnd && r1 > 1e-4f) {
        uint32_t cIdx = static_cast<uint32_t>(dst.vertices.size());
        MeshVertex cv{};
        cv.pos = p1;
        cv.normal = fwd;
        cv.color = color;
        cv.pbr = pbr;
        dst.vertices.push_back(cv);
        for (int i = 0; i <= slices; ++i) {
            float a = (static_cast<float>(i) / static_cast<float>(slices)) * kTwoPi;
            MeshVertex rv = cv;
            rv.pos = p1 + (uAxis * std::cos(a) + vAxis * std::sin(a)) * r1;
            dst.vertices.push_back(rv);
        }
        for (int i = 0; i < slices; ++i) {
            dst.indices.push_back(cIdx);
            dst.indices.push_back(cIdx + 1 + static_cast<uint32_t>(i));
            dst.indices.push_back(cIdx + 1 + static_cast<uint32_t>(i + 1));
        }
    }
}

static Vec3 EvalLoftPoint(const LoftSection& s, float theta) {
    // theta = 0 at top dorsal (+Y), pi/2 at right (+X), pi at belly (-Y), 3pi/2 at left (-X)
    float sinT = std::sin(theta);
    float cosT = std::cos(theta);
    float p = Clamp(s.roundness, 0.55f, 1.6f);
    float sx = (sinT >= 0.0f ? 1.0f : -1.0f) * std::pow(std::fabs(sinT), p);
    float sy = (cosT >= 0.0f ? 1.0f : -1.0f) * std::pow(std::fabs(cosT), p);
    float x = sx * s.halfWidth;
    float y = s.centerY + (sy >= 0.0f ? sy * s.topHeight : sy * s.bottomDepth);
    return {x, y, s.z};
}

void AppendLoftedFuselage(
    MeshData& dst,
    const LoftSection* sections,
    int numSections,
    int radialSegments,
    const Vec4& baseColor,
    const Vec4& pbr,
    const Vec2& atlasUvMin,
    const Vec2& atlasUvMax,
    bool capFront,
    bool capBack) {
    if (numSections < 2 || radialSegments < 6) return;

    float zMin = sections[0].z;
    float zMax = sections[numSections - 1].z;
    float zSpan = std::max(std::fabs(zMax - zMin), 1e-4f);

    uint32_t baseVert = static_cast<uint32_t>(dst.vertices.size());
    const int ringStride = radialSegments + 1;

    for (int s = 0; s < numSections; ++s) {
        float uFrac = Saturate((sections[s].z - zMin) / zSpan);
        int sPrev = std::max(0, s - 1);
        int sNext = std::min(numSections - 1, s + 1);

        for (int r = 0; r <= radialSegments; ++r) {
            float theta = (static_cast<float>(r) / static_cast<float>(radialSegments)) * kTwoPi;
            Vec3 pos = EvalLoftPoint(sections[s], theta);

            // Finite-difference smooth surface normal
            Vec3 pNextTheta = EvalLoftPoint(sections[s], theta + 0.04f);
            Vec3 pPrevTheta = EvalLoftPoint(sections[s], theta - 0.04f);
            Vec3 dTheta = pNextTheta - pPrevTheta;
            Vec3 dZ = EvalLoftPoint(sections[sNext], theta) - EvalLoftPoint(sections[sPrev], theta);
            Vec3 n = dTheta.Cross(dZ);
            if (n.LengthSq() < 1e-8f) {
                n = {std::sin(theta), std::cos(theta), 0.0f};
            } else {
                // Ensure outward from centerline (0, centerY, z)
                Vec3 radialOut = pos - Vec3{0.0f, sections[s].centerY, sections[s].z};
                if (n.Dot(radialOut) < 0.0f) n = -n;
                n = n.Normalized();
            }

            // Mirror UV vertically from dorsal spine (theta=0 -> v=0) down both sides to belly (theta=pi -> v=1)!
            // That way left & right sides of fuselage share symmetric markings, spine, red band & "07"!
            float sideVFrac = 1.0f - std::fabs(1.0f - (theta / kPi));
            MeshVertex mv{};
            mv.pos = pos;
            mv.normal = n;
            mv.uv = {
                Lerp(atlasUvMin.x, atlasUvMax.x, uFrac),
                Lerp(atlasUvMin.y, atlasUvMax.y, Saturate(sideVFrac))
            };
            mv.color = baseColor;
            mv.pbr = pbr;
            dst.vertices.push_back(mv);
        }
    }

    for (int s = 0; s < numSections - 1; ++s) {
        for (int r = 0; r < radialSegments; ++r) {
            uint32_t a = baseVert + static_cast<uint32_t>(s * ringStride + r);
            uint32_t b = a + 1;
            uint32_t c = baseVert + static_cast<uint32_t>((s + 1) * ringStride + r + 1);
            uint32_t d = c - 1;
            EmitQuad(dst, a, b, c, d);
        }
    }

    if (capFront && sections[0].halfWidth > 0.01f) {
        uint32_t centerIdx = static_cast<uint32_t>(dst.vertices.size());
        MeshVertex cv{};
        cv.pos = {0.0f, sections[0].centerY, sections[0].z};
        cv.normal = {0.0f, 0.0f, -1.0f};
        cv.uv = atlasUvMin;
        cv.color = baseColor;
        cv.pbr = pbr;
        dst.vertices.push_back(cv);
        for (int r = 0; r <= radialSegments; ++r) {
            float theta = (static_cast<float>(r) / static_cast<float>(radialSegments)) * kTwoPi;
            MeshVertex rv = cv;
            rv.pos = EvalLoftPoint(sections[0], theta);
            dst.vertices.push_back(rv);
        }
        for (int r = 0; r < radialSegments; ++r) {
            dst.indices.push_back(centerIdx);
            dst.indices.push_back(centerIdx + 1 + static_cast<uint32_t>(r));
            dst.indices.push_back(centerIdx + 1 + static_cast<uint32_t>(r + 1));
        }
    }

    if (capBack && sections[numSections - 1].halfWidth > 0.01f) {
        const auto& last = sections[numSections - 1];
        uint32_t centerIdx = static_cast<uint32_t>(dst.vertices.size());
        MeshVertex cv{};
        cv.pos = {0.0f, last.centerY, last.z};
        cv.normal = {0.0f, 0.0f, 1.0f};
        cv.uv = atlasUvMax;
        cv.color = baseColor;
        cv.pbr = pbr;
        dst.vertices.push_back(cv);
        for (int r = 0; r <= radialSegments; ++r) {
            float theta = (static_cast<float>(r) / static_cast<float>(radialSegments)) * kTwoPi;
            MeshVertex rv = cv;
            rv.pos = EvalLoftPoint(last, theta);
            dst.vertices.push_back(rv);
        }
        for (int r = 0; r < radialSegments; ++r) {
            dst.indices.push_back(centerIdx);
            dst.indices.push_back(centerIdx + 1 + static_cast<uint32_t>(r + 1));
            dst.indices.push_back(centerIdx + 1 + static_cast<uint32_t>(r));
        }
    }
}

static void EvalAirfoilProfile(float uAround, float thicknessFrac, float camberFrac, float& outChordX, float& outY, bool& outIsTop) {
    // uAround in [0, 1]: 0 = trailing edge top, 0.5 = leading edge nose, 1.0 = trailing edge bottom
    // Cosine spacing clusters vertices smoothly around curved leading edge!
    float angle = uAround * kTwoPi;
    float xc = 0.5f * (1.0f + std::cos(angle)); // 1 at TE (0), 0 at LE (pi), 1 at TE (2pi)
    outIsTop = (uAround <= 0.5f);

    // Classic NACA 4-digit thickness distribution
    float yt = 5.0f * thicknessFrac * (
        0.2969f * std::sqrt(std::max(0.0f, xc)) -
        0.1260f * xc -
        0.3516f * xc * xc +
        0.2843f * xc * xc * xc -
        0.1015f * xc * xc * xc * xc);

    // Parabolic camber line peaking at 35% chord
    float yc = (xc < 0.35f)
        ? (camberFrac / (0.35f * 0.35f)) * (0.70f * xc - xc * xc)
        : (camberFrac / (0.65f * 0.65f)) * ((1.0f - 0.70f) + 0.70f * xc - xc * xc);

    outChordX = xc;
    outY = yc + (outIsTop ? yt : -yt);
}

void AppendAirfoilWing(
    MeshData& dst,
    const Vec3& rootChordLeadPos,
    float rootChord,
    float rootThicknessFrac,
    const Vec3& tipChordLeadPos,
    float tipChord,
    float tipThicknessFrac,
    float camberFrac,
    bool roundedTip,
    int spanSegments,
    int profileSegments,
    const Vec4& topColor,
    const Vec4& bottomColor,
    const Vec4& pbr,
    const Vec2& atlasUvMin,
    const Vec2& atlasUvMax) {
    if (spanSegments < 2 || profileSegments < 8) return;

    int totalSpanRings = spanSegments + (roundedTip ? 3 : 0);
    int profStride = profileSegments + 1;
    uint32_t baseVert = static_cast<uint32_t>(dst.vertices.size());

    auto evalSpanStation = [&](int s, Vec3& leadPos, float& chord, float& thick, float& spanFrac) {
        if (s <= spanSegments) {
            spanFrac = static_cast<float>(s) / static_cast<float>(spanSegments);
            leadPos = Lerp(rootChordLeadPos, tipChordLeadPos, spanFrac);
            chord = Lerp(rootChord, tipChord, spanFrac);
            thick = Lerp(rootThicknessFrac, tipThicknessFrac, spanFrac);
        } else {
            // Rounded elliptical wingtip cap stations!
            int capIdx = s - spanSegments; // 1..3
            float capFrac = static_cast<float>(capIdx) / 3.0f;
            Vec3 spanDir = (tipChordLeadPos - rootChordLeadPos).Normalized({1.0f, 0.0f, 0.0f});
            float tipCapLen = tipChord * 0.22f;
            float ellipseScale = std::sqrt(std::max(0.02f, 1.0f - capFrac * capFrac));
            leadPos = tipChordLeadPos + spanDir * (tipCapLen * capFrac) + Vec3{0.0f, 0.0f, tipChord * 0.35f * (1.0f - ellipseScale)};
            chord = std::max(0.05f, tipChord * ellipseScale);
            thick = tipThicknessFrac * ellipseScale;
            spanFrac = 0.96f + 0.04f * capFrac;
        }
    };

    Vec3 spanAxis = (tipChordLeadPos - rootChordLeadPos).Normalized({1.0f, 0.0f, 0.0f});

    for (int s = 0; s <= totalSpanRings; ++s) {
        Vec3 leadPos{};
        float chord = 1.0f, thick = 0.12f, spanFrac = 0.0f;
        evalSpanStation(s, leadPos, chord, thick, spanFrac);

        Vec3 prevLead{}, nextLead{};
        float prevChord = 1.0f, nextChord = 1.0f, tmpT = 0.0f, tmpS = 0.0f;
        evalSpanStation(std::max(0, s - 1), prevLead, prevChord, tmpT, tmpS);
        evalSpanStation(std::min(totalSpanRings, s + 1), nextLead, nextChord, tmpT, tmpS);

        for (int p = 0; p <= profileSegments; ++p) {
            float uProf = static_cast<float>(p) / static_cast<float>(profileSegments);
            float xc = 0.0f, yc = 0.0f;
            bool isTop = true;
            EvalAirfoilProfile(uProf, thick, camberFrac, xc, yc, isTop);

            Vec3 pos = leadPos + Vec3{0.0f, yc * chord, xc * chord};

            // Compute profile tangent & span tangent for true curved airfoil normal
            float xcNext = 0.0f, ycNext = 0.0f, xcPrev = 0.0f, ycPrev = 0.0f;
            bool bTmp = false;
            EvalAirfoilProfile(std::fmod(uProf + 0.015f, 1.0f), thick, camberFrac, xcNext, ycNext, bTmp);
            EvalAirfoilProfile(std::fmod(uProf + 0.985f, 1.0f), thick, camberFrac, xcPrev, ycPrev, bTmp);
            Vec3 dProf{0.0f, (ycNext - ycPrev) * chord, (xcNext - xcPrev) * chord};
            Vec3 dSpan = (nextLead + Vec3{0.0f, yc * nextChord, xc * nextChord}) -
                         (prevLead + Vec3{0.0f, yc * prevChord, xc * prevChord});

            Vec3 n = dSpan.Cross(dProf);
            Vec3 expectedOut{0.0f, isTop ? 1.0f : -1.0f, (xc < 0.08f) ? -1.0f : 0.0f};
            if (n.Dot(expectedOut) < 0.0f) n = -n;
            n = n.Normalized({0.0f, isTop ? 1.0f : -1.0f, 0.0f});

            MeshVertex mv{};
            mv.pos = pos;
            mv.normal = n;
            mv.uv = {
                Lerp(atlasUvMin.x, atlasUvMax.x, spanFrac),
                Lerp(atlasUvMin.y, atlasUvMax.y, xc)
            };
            mv.color = isTop ? topColor : bottomColor;
            mv.pbr = pbr;
            // Underside on olive/camo planes uses vertex underside color cleanly if topColor != bottomColor
            if (!isTop && (std::fabs(topColor.x - bottomColor.x) > 0.08f || std::fabs(topColor.y - bottomColor.y) > 0.08f)) {
                mv.pbr.z = 0.18f; // Keep panel rivets/roughness while preserving pale gray underside paint!
            }
            dst.vertices.push_back(mv);
        }
    }

    for (int s = 0; s < totalSpanRings; ++s) {
        for (int p = 0; p < profileSegments; ++p) {
            uint32_t a = baseVert + static_cast<uint32_t>(s * profStride + p);
            uint32_t b = a + 1;
            uint32_t c = baseVert + static_cast<uint32_t>((s + 1) * profStride + p + 1);
            uint32_t d = c - 1;
            EmitQuad(dst, a, b, c, d);
        }
    }

    // Clipped flat wingtip cap when roundedTip == false (e.g., Viper V-3 clipped wingtips!)
    if (!roundedTip) {
        Vec3 leadPos{};
        float chord = 1.0f, thick = 0.1f, spanFrac = 1.0f;
        evalSpanStation(spanSegments, leadPos, chord, thick, spanFrac);

        uint32_t cIdx = static_cast<uint32_t>(dst.vertices.size());
        MeshVertex cv{};
        cv.pos = leadPos + Vec3{0.0f, 0.0f, chord * 0.45f};
        cv.normal = spanAxis;
        cv.uv = atlasUvMax;
        cv.color = topColor;
        cv.pbr = pbr;
        dst.vertices.push_back(cv);

        for (int p = 0; p <= profileSegments; ++p) {
            float uProf = static_cast<float>(p) / static_cast<float>(profileSegments);
            float xc = 0.0f, yc = 0.0f;
            bool isTop = true;
            EvalAirfoilProfile(uProf, thick, camberFrac, xc, yc, isTop);
            MeshVertex rv = cv;
            rv.pos = leadPos + Vec3{0.0f, yc * chord, xc * chord};
            dst.vertices.push_back(rv);
        }
        for (int p = 0; p < profileSegments; ++p) {
            dst.indices.push_back(cIdx);
            dst.indices.push_back(cIdx + 1 + static_cast<uint32_t>(p));
            dst.indices.push_back(cIdx + 1 + static_cast<uint32_t>(p + 1));
        }
    }
}

} // namespace geom

// ============================================================================
// 2048x2048 Procedural PBR Atlas (Albedo sRGB, Normal Map, Metallic-Roughness-AO)
// ============================================================================
namespace {

uint8_t FloatToSrgbByte(float linearVal) {
    float c = Saturate(linearVal);
    float s = (c <= 0.0031308f) ? (12.92f * c) : (1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f);
    return static_cast<uint8_t>(Clamp(s * 255.0f, 0.0f, 255.0f));
}

uint8_t FloatToUnormByte(float v) {
    return static_cast<uint8_t>(Clamp(v * 255.0f, 0.0f, 255.0f));
}

// 7-segment / block stencil digit SDF for crisp painted aircraft numbers ("07") and runway numbers ("36", "18")
float SampleBlockDigitMask(int digit, float ux, float uy) {
    // ux in [0, 1] left-to-right, uy in [0, 1] top-to-bottom
    if (ux < 0.0f || ux > 1.0f || uy < 0.0f || uy > 1.0f) return 0.0f;

    // 7 segments: 0=top, 1=top-left, 2=top-right, 3=mid, 4=bot-left, 5=bot-right, 6=bot
    static constexpr uint8_t kSegMask[10] = {
        0b1110111, // 0
        0b0100100, // 1
        0b1011101, // 2
        0b1101101, // 3
        0b0101110, // 4
        0b1101011, // 5
        0b1111011, // 6
        0b0100101, // 7
        0b1111111, // 8
        0b1101111  // 9
    };
    uint8_t m = kSegMask[std::clamp(digit, 0, 9)];
    const float w = 0.19f;

    auto box = [&](float x0, float y0, float x1, float y1) {
        float dx = std::max(x0 - ux, ux - x1);
        float dy = std::max(y0 - uy, uy - y1);
        return SmoothStep(0.018f, -0.018f, std::max(dx, dy));
    };

    float a = 0.0f;
    if (m & (1u << 0)) a = std::max(a, box(0.08f, 0.04f, 0.92f, 0.04f + w * 0.72f)); // Top
    if (m & (1u << 1)) a = std::max(a, box(0.08f, 0.06f, 0.08f + w, 0.50f));         // Top-Left
    if (m & (1u << 2)) a = std::max(a, box(0.92f - w, 0.06f, 0.92f, 0.50f));         // Top-Right
    if (m & (1u << 3)) a = std::max(a, box(0.10f, 0.50f - w * 0.36f, 0.90f, 0.50f + w * 0.36f)); // Mid
    if (m & (1u << 4)) a = std::max(a, box(0.08f, 0.50f, 0.08f + w, 0.94f));         // Bot-Left
    if (m & (1u << 5)) a = std::max(a, box(0.92f - w, 0.50f, 0.92f, 0.94f));         // Bot-Right
    if (m & (1u << 6)) a = std::max(a, box(0.08f, 0.96f - w * 0.72f, 0.92f, 0.96f)); // Bot
    return a;
}

// Player Emblem: White 8-point compass star inside a navy circle!
void ApplyPlayerCompassStarEmblem(float dx, float dy, float radius, Vec3& albedo, float& metallic, float& roughness) {
    float r = std::sqrt(dx * dx + dy * dy) / radius;
    if (r > 1.06f) return;

    float circleMask = SmoothStep(1.03f, 0.97f, r);
    Vec3 navy{0.025f, 0.055f, 0.145f};
    Vec3 white{0.90f, 0.90f, 0.88f};

    // White outer ring trim + navy disk
    albedo = Lerp(albedo, navy, circleMask);
    metallic = Lerp(metallic, 0.08f, circleMask);
    roughness = Lerp(roughness, 0.38f, circleMask);

    // 8-point compass rose star (4 major cardinal points + 4 minor intercardinal points)
    float angle = std::atan2(dy, dx);
    float majorCos = std::fabs(std::cos(angle * 2.0f)); // Peaks at 0, 90, 180, 270
    float minorCos = std::fabs(std::sin(angle * 2.0f)); // Peaks at 45, 135, 225, 315
    float starR = std::max(0.18f + 0.74f * std::pow(majorCos, 5.0f),
                           0.16f + 0.44f * std::pow(minorCos, 6.0f));
    float starMask = SmoothStep(starR + 0.035f, starR - 0.035f, r);
    // Crisp navy center dot inside compass rose
    float centerDot = SmoothStep(0.13f, 0.09f, r);
    starMask = Saturate(starMask - centerDot);

    albedo = Lerp(albedo, white, starMask);
}

// Opponent Emblem: Orange diamond with a narrow dark border!
void ApplyOpponentDiamondEmblem(float dx, float dy, float radius, Vec3& albedo, float& metallic, float& roughness) {
    // Manhattan distance |dx|*1.15 + |dy| gives a sharp tactical diamond!
    float d = (std::fabs(dx) * 1.15f + std::fabs(dy)) / radius;
    if (d > 1.08f) return;

    Vec3 darkBorder{0.035f, 0.035f, 0.038f};
    Vec3 brightOrange{0.84f, 0.28f, 0.03f};

    float outerMask = SmoothStep(1.04f, 0.98f, d);
    float innerMask = SmoothStep(0.84f, 0.78f, d);

    albedo = Lerp(albedo, darkBorder, outerMask);
    albedo = Lerp(albedo, brightOrange, innerMask);
    metallic = Lerp(metallic, 0.06f, outerMask);
    roughness = Lerp(roughness, 0.42f, outerMask);
}

} // namespace

void GenerateProceduralTextureSet(ProceduralTextureSet& outTextures) {
    constexpr int W = 2048;
    constexpr int H = 2048;

    outTextures.albedoSrgb.width = W;
    outTextures.albedoSrgb.height = H;
    outTextures.albedoSrgb.pixels.resize(static_cast<size_t>(W * H * 4));

    outTextures.normalLinear.width = W;
    outTextures.normalLinear.height = H;
    outTextures.normalLinear.pixels.resize(static_cast<size_t>(W * H * 4));

    outTextures.metallicRoughnessAo.width = W;
    outTextures.metallicRoughnessAo.height = H;
    outTextures.metallicRoughnessAo.pixels.resize(static_cast<size_t>(W * H * 4));

    // Temporary heightfield for normal-map panel lines & rivets
    std::vector<float> heightField(static_cast<size_t>(W * H), 0.0f);

    for (int py = 0; py < H; ++py) {
        float v = (static_cast<float>(py) + 0.5f) / static_cast<float>(H);
        for (int px = 0; px < W; ++px) {
            float u = (static_cast<float>(px) + 0.5f) / static_cast<float>(W);
            size_t idx = static_cast<size_t>(py * W + px);

            Vec3 albedo{0.6f, 0.6f, 0.6f};
            float metallic = 0.1f;
            float roughness = 0.5f;
            float ao = 1.0f;
            float bumpH = 0.0f;

            // Fine multi-scale surface noise for roughness breakup
            float grainU = noise::Value2D(u * 680.0f, v * 120.0f, kFixedWorldSeed + 901u);
            float microNoise = noise::Value2D(u * 260.0f, v * 260.0f, kFixedWorldSeed + 919u);

            if (u < 0.5f && v < 0.5f) {
                // =========================================================
                // QUADRANT 0: KESTREL K-1 (Brushed silver, navy, yellow, red band, "07", compass star)
                // =========================================================
                float qu = u * 2.0f; // [0, 1]
                float qv = v * 2.0f; // [0, 1]

                // Panel grid & rivet rows
                float panelGridX = std::fabs(std::fmod(qu * 14.0f, 1.0f) - 0.5f);
                float panelGridY = std::fabs(std::fmod(qv * 10.0f, 1.0f) - 0.5f);
                float seam = SmoothStep(0.475f, 0.495f, std::max(panelGridX, panelGridY));

                // Restrained rivet dots running parallel to panel seams
                float nearSeam = SmoothStep(0.42f, 0.455f, std::max(panelGridX, panelGridY)) * (1.0f - seam);
                float rivetCell = std::sin(qu * 14.0f * kTwoPi * 11.0f) * std::sin(qv * 10.0f * kTwoPi * 8.0f);
                float rivet = nearSeam * SmoothStep(0.72f, 0.92f, rivetCell);
                bumpH = -0.75f * seam + 0.35f * rivet;
                ao = 1.0f - 0.28f * seam;

                // Checkerboard subtle aluminum sheet brightness & roughness shift so sun rolls realistically over panels!
                int sheetId = (static_cast<int>(qu * 14.0f) * 7 + static_cast<int>(qv * 10.0f) * 13) & 3;
                float sheetTone = 0.94f + 0.03f * static_cast<float>(sheetId);

                albedo = Vec3{0.73f, 0.75f, 0.78f} * (sheetTone + 0.035f * grainU) * (1.0f - 0.22f * seam);
                metallic = 0.88f;
                roughness = Clamp(0.24f + 0.06f * microNoise + 0.03f * static_cast<float>(sheetId & 1) + 0.25f * seam, 0.14f, 0.75f);

                if (qv < 0.5f) {
                    // Fuselage half (fv in [0, 1]: 0=dorsal spine, 1=belly; qu: 0=nose, 1=tail)
                    float fv = qv * 2.0f;

                    // Yellow forward cowling ring
                    float yellowMask = SmoothStep(0.165f, 0.150f, qu);
                    albedo = Lerp(albedo, Vec3{0.92f, 0.68f, 0.05f}, yellowMask);
                    metallic = Lerp(metallic, 0.10f, yellowMask);
                    roughness = Lerp(roughness, 0.28f + 0.05f * microNoise, yellowMask);

                    // Navy blue upper fuselage anti-glare spine
                    float spineEdge = 0.27f + 0.01f * microNoise;
                    float navyMask = SmoothStep(0.155f, 0.170f, qu) * SmoothStep(spineEdge + 0.02f, spineEdge - 0.02f, fv);
                    albedo = Lerp(albedo, Vec3{0.028f, 0.058f, 0.155f}, navyMask);
                    metallic = Lerp(metallic, 0.12f, navyMask);
                    roughness = Lerp(roughness, 0.42f + 0.06f * microNoise, navyMask);

                    // Red tail band
                    float redBand = SmoothStep(0.73f, 0.742f, qu) * SmoothStep(0.822f, 0.810f, qu);
                    albedo = Lerp(albedo, Vec3{0.72f, 0.07f, 0.06f}, redBand);
                    metallic = Lerp(metallic, 0.10f, redBand);
                    roughness = Lerp(roughness, 0.36f, redBand);

                    // Exhaust staining & subtle oil streaks behind exhaust stacks
                    float exhDistY = (fv - 0.50f) / 0.13f;
                    float exhMask = SmoothStep(0.19f, 0.25f, qu) * SmoothStep(0.56f, 0.26f, qu) *
                                    std::exp(-exhDistY * exhDistY) * (0.65f + 0.35f * grainU);
                    albedo = Lerp(albedo, Vec3{0.09f, 0.08f, 0.075f}, exhMask * 0.72f);
                    roughness = Lerp(roughness, 0.78f, exhMask * 0.72f);
                    metallic = Lerp(metallic, 0.15f, exhMask * 0.65f);

                    // White tactical number "07" on fuselage side
                    float d0 = SampleBlockDigitMask(0, (qu - 0.55f) / 0.065f, (fv - 0.34f) / 0.34f);
                    float d7 = SampleBlockDigitMask(7, (qu - 0.63f) / 0.065f, (fv - 0.34f) / 0.34f);
                    float numMask = Saturate(std::max(d0, d7));
                    if (numMask > 0.01f) {
                        // Dark outline + crisp white "07" so legible against brushed silver!
                        albedo = Lerp(albedo, Vec3{0.94f, 0.94f, 0.92f}, numMask);
                        metallic = Lerp(metallic, 0.08f, numMask);
                        roughness = Lerp(roughness, 0.38f, numMask);
                    }

                    // Player Compass Star Emblem on fuselage
                    ApplyPlayerCompassStarEmblem(qu - 0.45f, (fv - 0.50f) * 0.46f, 0.068f, albedo, metallic, roughness);
                } else {
                    // Wing half (wv in [0, 1]: 0=leading edge, 1=trailing edge; qu: 0=root, 1=wingtip)
                    float wv = (qv - 0.5f) * 2.0f;

                    // Navy blue wing tips
                    float tipMask = SmoothStep(0.83f, 0.85f, qu);
                    albedo = Lerp(albedo, Vec3{0.028f, 0.058f, 0.155f}, tipMask);
                    metallic = Lerp(metallic, 0.12f, tipMask);
                    roughness = Lerp(roughness, 0.38f, tipMask);

                    // Subtle leading-edge chipped bare-metal wear & cordite gun streaks
                    float gunSoot = SmoothStep(0.02f, 0.12f, wv) * SmoothStep(0.45f, 0.12f, wv) *
                                    (std::exp(-std::pow((qu - 0.38f) / 0.035f, 2.0f)) +
                                     std::exp(-std::pow((qu - 0.47f) / 0.035f, 2.0f)));
                    albedo = Lerp(albedo, Vec3{0.10f, 0.095f, 0.09f}, Saturate(gunSoot * 0.55f));

                    // Player Compass Star Emblem on wing
                    ApplyPlayerCompassStarEmblem(qu - 0.64f, (wv - 0.48f) * 0.72f, 0.115f, albedo, metallic, roughness);
                }
            } else if (u >= 0.5f && v < 0.5f) {
                // =========================================================
                // QUADRANT 1: VIPER V-3 (Dark olive upper, pale gray under, orange nose, 2 diagonal white tail stripes, orange diamond)
                // =========================================================
                float qu = (u - 0.5f) * 2.0f;
                float qv = v * 2.0f;

                float panelGridX = std::fabs(std::fmod(qu * 12.0f, 1.0f) - 0.5f);
                float panelGridY = std::fabs(std::fmod(qv * 9.0f, 1.0f) - 0.5f);
                float seam = SmoothStep(0.475f, 0.495f, std::max(panelGridX, panelGridY));
                bumpH = -0.70f * seam;
                ao = 1.0f - 0.25f * seam;

                Vec3 darkOlive{0.115f, 0.145f, 0.085f};
                Vec3 paleGray{0.55f, 0.59f, 0.61f};
                Vec3 orangeNose{0.86f, 0.30f, 0.035f};

                albedo = darkOlive * (0.94f + 0.10f * microNoise) * (1.0f - 0.22f * seam);
                metallic = 0.07f;
                roughness = Clamp(0.54f + 0.09f * microNoise, 0.35f, 0.85f);

                // Chipped aluminum highlights along panel seams
                float chip = seam * SmoothStep(0.35f, 0.65f, grainU);
                albedo = Lerp(albedo, Vec3{0.68f, 0.70f, 0.72f}, chip * 0.45f);
                metallic = Lerp(metallic, 0.82f, chip * 0.45f);

                if (qv < 0.5f) {
                    float fv = qv * 2.0f;
                    // Wavy demarcation to pale gray underside
                    float camoLine = 0.64f + 0.04f * std::sin(qu * 18.0f);
                    float bellyMask = SmoothStep(camoLine - 0.03f, camoLine + 0.03f, fv);
                    albedo = Lerp(albedo, paleGray * (0.95f + 0.06f * microNoise), bellyMask);

                    // Orange nose
                    float noseMask = SmoothStep(0.19f, 0.175f, qu);
                    albedo = Lerp(albedo, orangeNose, noseMask);
                    roughness = Lerp(roughness, 0.34f, noseMask);

                    // Two diagonal white tail stripes!
                    float diagCoord = (qu - 0.78f) + (fv - 0.45f) * 0.18f;
                    float stripe1 = SmoothStep(0.024f, 0.014f, std::fabs(diagCoord));
                    float stripe2 = SmoothStep(0.024f, 0.014f, std::fabs(diagCoord - 0.075f));
                    float stripes = Saturate(std::max(stripe1, stripe2));
                    albedo = Lerp(albedo, Vec3{0.90f, 0.90f, 0.88f}, stripes);

                    // Exhaust stain
                    float exh = SmoothStep(0.20f, 0.26f, qu) * SmoothStep(0.55f, 0.26f, qu) *
                                std::exp(-std::pow((fv - 0.52f) / 0.12f, 2.0f));
                    albedo = Lerp(albedo, Vec3{0.07f, 0.07f, 0.07f}, exh * 0.7f);

                    // Opponent Orange Diamond Emblem
                    ApplyOpponentDiamondEmblem(qu - 0.54f, (fv - 0.46f) * 0.46f, 0.068f, albedo, metallic, roughness);
                } else {
                    float wv = (qv - 0.5f) * 2.0f;
                    ApplyOpponentDiamondEmblem(qu - 0.65f, (wv - 0.48f) * 0.72f, 0.115f, albedo, metallic, roughness);
                }
            } else if (u < 0.5f && v >= 0.5f) {
                // =========================================================
                // QUADRANT 2: MANTA M-2 (Blue-gray camouflage, orange engine rings, white fin chevrons, orange diamond)
                // =========================================================
                float qu = u * 2.0f;
                float qv = (v - 0.5f) * 2.0f;

                float panelGridX = std::fabs(std::fmod(qu * 16.0f, 1.0f) - 0.5f);
                float panelGridY = std::fabs(std::fmod(qv * 11.0f, 1.0f) - 0.5f);
                float seam = SmoothStep(0.475f, 0.495f, std::max(panelGridX, panelGridY));
                bumpH = -0.70f * seam;
                ao = 1.0f - 0.25f * seam;

                // Two-tone blue-gray maritime splinter/wave camouflage
                float camoNoise = noise::Fbm2D(qu * 7.5f, qv * 7.5f, 3, 2.0f, 0.5f, kFixedWorldSeed + 953u);
                float camoPatch = SmoothStep(-0.06f, 0.06f, camoNoise);
                Vec3 blueGrayDark{0.16f, 0.22f, 0.28f};
                Vec3 blueGrayMid{0.30f, 0.38f, 0.45f};
                Vec3 lightBelly{0.62f, 0.66f, 0.69f};

                albedo = Lerp(blueGrayDark, blueGrayMid, camoPatch) * (0.95f + 0.08f * microNoise) * (1.0f - 0.20f * seam);
                metallic = 0.09f;
                roughness = Clamp(0.48f + 0.08f * microNoise, 0.32f, 0.82f);

                if (qv < 0.5f) {
                    float fv = qv * 2.0f;
                    float bellyMask = SmoothStep(0.62f, 0.68f, fv);
                    albedo = Lerp(albedo, lightBelly, bellyMask);

                    // White chevrons on the tail fins (mapped to qu in [0.80, 0.98])
                    if (qu > 0.76f) {
                        float cx = (qu - 0.87f);
                        float cy = std::fabs(fv - 0.42f);
                        float chev1 = SmoothStep(0.022f, 0.012f, std::fabs(cx + cy * 0.35f - 0.02f)) * SmoothStep(0.36f, 0.30f, cy);
                        float chev2 = SmoothStep(0.022f, 0.012f, std::fabs(cx + cy * 0.35f + 0.045f)) * SmoothStep(0.36f, 0.30f, cy);
                        albedo = Lerp(albedo, Vec3{0.92f, 0.92f, 0.90f}, Saturate(std::max(chev1, chev2)));
                    }

                    ApplyOpponentDiamondEmblem(qu - 0.52f, (fv - 0.46f) * 0.46f, 0.068f, albedo, metallic, roughness);
                } else {
                    float wv = (qv - 0.5f) * 2.0f;
                    // Engine nacelle exhaust streak along inner wing (qu ~ 0.31)
                    float nacelleSoot = SmoothStep(0.22f, 0.35f, wv) * std::exp(-std::pow((qu - 0.31f) / 0.045f, 2.0f));
                    albedo = Lerp(albedo, Vec3{0.08f, 0.08f, 0.08f}, nacelleSoot * 0.65f);

                    ApplyOpponentDiamondEmblem(qu - 0.68f, (wv - 0.48f) * 0.72f, 0.110f, albedo, metallic, roughness);
                }
            } else {
                // =========================================================
                // QUADRANT 3: RUNWAY 36 / 18 ASPHALT, NUMBERS & DARK TIRE TOUCHDOWN STREAKS
                // qu in [0, 1] across 44m width (-22..+22), qv in [0, 1] along 1600m south-to-north (-800..+800)
                // =========================================================
                float qu = (u - 0.5f) * 2.0f;
                float qv = (v - 0.5f) * 2.0f;

                float aggr = noise::Fbm2D(qu * 120.0f, qv * 650.0f, 3, 2.1f, 0.5f, kFixedWorldSeed + 977u);
                albedo = Vec3{0.135f, 0.138f, 0.145f} * (0.90f + 0.18f * aggr);
                metallic = 0.02f;
                roughness = Clamp(0.76f + 0.10f * aggr, 0.55f, 0.95f);
                bumpH = aggr * 0.25f;

                // White runway markings paint
                float paintMask = 0.0f;

                // Continuous edge lines near qu = 0.04 and qu = 0.96
                if (qv > 0.015f && qv < 0.985f) {
                    paintMask = std::max(paintMask, SmoothStep(0.016f, 0.008f, std::fabs(qu - 0.045f)));
                    paintMask = std::max(paintMask, SmoothStep(0.016f, 0.008f, std::fabs(qu - 0.955f)));
                }

                // Threshold piano keys at South end (qv in [0.012, 0.036]) and North end (qv in [0.964, 0.988])
                if ((qv > 0.012f && qv < 0.036f) || (qv > 0.964f && qv < 0.988f)) {
                    if (qu > 0.10f && qu < 0.90f && std::fabs(qu - 0.5f) > 0.06f) {
                        float barPhase = std::sin(qu * kTwoPi * 7.0f);
                        paintMask = std::max(paintMask, SmoothStep(0.15f, 0.35f, barPhase));
                    }
                }

                // Runway Numbers:
                // South end (qv in [0.096, 0.126] -> north -646..-598m, directly ahead of player start at -690m!) marked "36"
                if (qv >= 0.096f && qv <= 0.126f) {
                    float uy = 1.0f - (qv - 0.096f) / 0.030f;
                    float m3 = SampleBlockDigitMask(3, (qu - 0.33f) / 0.14f, uy);
                    float m6 = SampleBlockDigitMask(6, (qu - 0.53f) / 0.14f, uy);
                    paintMask = std::max(paintMask, std::max(m3, m6));
                }

                // North end (qv in [0.874, 0.904]) marked "18" upright when approaching Southbound!
                if (qv >= 0.874f && qv <= 0.904f) {
                    float uy = (qv - 0.874f) / 0.030f;
                    float m1 = SampleBlockDigitMask(1, (0.67f - qu) / 0.14f, uy);
                    float m8 = SampleBlockDigitMask(8, (0.47f - qu) / 0.14f, uy);
                    paintMask = std::max(paintMask, std::max(m1, m8));
                }

                // Aiming point blocks around 300 m from each threshold (qv ~ 0.215 and qv ~ 0.785)
                if ((qv > 0.200f && qv < 0.232f) || (qv > 0.768f && qv < 0.800f)) {
                    float blockL = SmoothStep(0.065f, 0.055f, std::fabs(qu - 0.24f));
                    float blockR = SmoothStep(0.065f, 0.055f, std::fabs(qu - 0.76f));
                    paintMask = std::max(paintMask, std::max(blockL, blockR));
                }

                // Centerline dashes between numbers (qv in [0.14, 0.86])
                if (qv > 0.14f && qv < 0.86f) {
                    float centerDist = std::fabs(qu - 0.50f);
                    if (centerDist < 0.022f) {
                        float dash = std::fmod(qv * 30.0f, 1.0f);
                        if (dash < 0.56f) {
                            paintMask = std::max(paintMask, SmoothStep(0.018f, 0.010f, centerDist));
                        }
                    }
                }

                albedo = Lerp(albedo, Vec3{0.86f, 0.85f, 0.82f}, paintMask * 0.94f);
                roughness = Lerp(roughness, 0.62f, paintMask);

                // Dark rubber tire streaks leading from threshold across player start (-690m) toward "36" & aiming zone!
                float centerSpread = (qu - 0.50f) / 0.20f;
                float streakNoise = 0.5f + 0.5f * noise::Fbm2D(qu * 65.0f, qv * 22.0f, 3, 2.2f, 0.55f, kFixedWorldSeed + 991u);
                float southTouchZone = SmoothStep(0.015f, 0.055f, qv) * SmoothStep(0.38f, 0.11f, qv);
                float northTouchZone = SmoothStep(0.985f, 0.945f, qv) * SmoothStep(0.62f, 0.89f, qv);
                float tireSkids = (southTouchZone + northTouchZone) * std::exp(-centerSpread * centerSpread) * SmoothStep(0.28f, 0.74f, streakNoise);

                albedo = Lerp(albedo, Vec3{0.035f, 0.035f, 0.038f}, Saturate(tireSkids * 0.85f));
                roughness = Lerp(roughness, 0.52f, Saturate(tireSkids * 0.7f));
            }

            heightField[idx] = bumpH;

            outTextures.albedoSrgb.pixels[idx * 4 + 0] = FloatToSrgbByte(albedo.x);
            outTextures.albedoSrgb.pixels[idx * 4 + 1] = FloatToSrgbByte(albedo.y);
            outTextures.albedoSrgb.pixels[idx * 4 + 2] = FloatToSrgbByte(albedo.z);
            outTextures.albedoSrgb.pixels[idx * 4 + 3] = 255u;

            outTextures.metallicRoughnessAo.pixels[idx * 4 + 0] = FloatToUnormByte(metallic);
            outTextures.metallicRoughnessAo.pixels[idx * 4 + 1] = FloatToUnormByte(roughness);
            outTextures.metallicRoughnessAo.pixels[idx * 4 + 2] = FloatToUnormByte(ao);
            outTextures.metallicRoughnessAo.pixels[idx * 4 + 3] = 255u;
        }
    }

    // Derive tangent-space normal map from heightField
    for (int py = 0; py < H; ++py) {
        int ym = std::max(0, py - 1);
        int yp = std::min(H - 1, py + 1);
        for (int px = 0; px < W; ++px) {
            int xm = std::max(0, px - 1);
            int xp = std::min(W - 1, px + 1);
            float dhdx = (heightField[static_cast<size_t>(py * W + xp)] - heightField[static_cast<size_t>(py * W + xm)]) * 1.35f;
            float dhdy = (heightField[static_cast<size_t>(yp * W + px)] - heightField[static_cast<size_t>(ym * W + px)]) * 1.35f;
            Vec3 n = Vec3{-dhdx, -dhdy, 1.0f}.Normalized();
            size_t idx = static_cast<size_t>(py * W + px);
            outTextures.normalLinear.pixels[idx * 4 + 0] = FloatToUnormByte(n.x * 0.5f + 0.5f);
            outTextures.normalLinear.pixels[idx * 4 + 1] = FloatToUnormByte(n.y * 0.5f + 0.5f);
            outTextures.normalLinear.pixels[idx * 4 + 2] = FloatToUnormByte(n.z * 0.5f + 0.5f);
            outTextures.normalLinear.pixels[idx * 4 + 3] = 255u;
        }
    }
}

void GenerateAllProceduralAssets(const World& world, AllProceduralAssets& outAssets) {
    GenerateProceduralTextureSet(outAssets.textures);

    GenerateAircraftModel(AircraftType::KestrelK1, outAssets.aircraft[0], outAssets.detachedWingMesh[0], outAssets.detachedTailMesh[0]);
    GenerateAircraftModel(AircraftType::ViperV3,   outAssets.aircraft[1], outAssets.detachedWingMesh[1], outAssets.detachedTailMesh[1]);
    GenerateAircraftModel(AircraftType::MantaM2,   outAssets.aircraft[2], outAssets.detachedWingMesh[2], outAssets.detachedTailMesh[2]);

    GenerateWorldAndSceneryMeshes(world, outAssets);
}

} // namespace bw
