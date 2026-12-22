#include "MeshGen.h"
#include <cmath>
#include <algorithm>

namespace bw {

void MeshData::ComputeBounds() {
    boundsMin = Vec3{ 1e9f,  1e9f,  1e9f};
    boundsMax = Vec3{-1e9f, -1e9f, -1e9f};
    for (const auto& v : vertices) {
        boundsMin = Min(boundsMin, v.pos);
        boundsMax = Max(boundsMax, v.pos);
    }
    if (vertices.empty()) {
        boundsMin = Vec3{0.0f};
        boundsMax = Vec3{0.0f};
    }
}

void MeshData::ComputeTangents() {
    std::vector<Vec3> tan1(vertices.size(), Vec3{0.0f});
    std::vector<Vec3> tan2(vertices.size(), Vec3{0.0f});

    for (size_t i = 0; i + 2 < indices.size(); i += 3) {
        uint32_t i0 = indices[i + 0];
        uint32_t i1 = indices[i + 1];
        uint32_t i2 = indices[i + 2];
        const Vertex& v0 = vertices[i0];
        const Vertex& v1 = vertices[i1];
        const Vertex& v2 = vertices[i2];

        Vec3 e1 = v1.pos - v0.pos;
        Vec3 e2 = v2.pos - v0.pos;
        float du1 = v1.uv.x - v0.uv.x;
        float dv1 = v1.uv.y - v0.uv.y;
        float du2 = v2.uv.x - v0.uv.x;
        float dv2 = v2.uv.y - v0.uv.y;

        float det = du1 * dv2 - du2 * dv1;
        float invDet = (std::fabs(det) > 1e-8f) ? (1.0f / det) : 0.0f;
        Vec3 sdir = (e1 * dv2 - e2 * dv1) * invDet;
        Vec3 tdir = (e2 * du1 - e1 * du2) * invDet;

        tan1[i0] += sdir; tan1[i1] += sdir; tan1[i2] += sdir;
        tan2[i0] += tdir; tan2[i1] += tdir; tan2[i2] += tdir;
    }

    for (size_t i = 0; i < vertices.size(); ++i) {
        Vec3 n = NormalizeOr(vertices[i].normal, {0.0f, 1.0f, 0.0f});
        Vec3 t = tan1[i] - n * Dot(n, tan1[i]);
        if (t.LengthSq() < 1e-8f) {
            Vec3 up = (std::fabs(n.y) < 0.9f) ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
            t = Normalize(Cross(up, n));
        } else {
            t = Normalize(t);
        }
        float w = (Dot(Cross(n, t), tan2[i]) < 0.0f) ? -1.0f : 1.0f;
        vertices[i].normal = n;
        vertices[i].tangent = {t.x, t.y, t.z, w};
    }
}

namespace {

// ----------------------------------------------------------------------------
// Reusable Geometry Builder Primitives (strictly CCW outward normals)
// ----------------------------------------------------------------------------
class MeshBuilder {
public:
    MeshData& dst;
    explicit MeshBuilder(MeshData& m) : dst(m) {}

    uint32_t AddVert(const Vec3& p, const Vec3& n, const Vec2& uv, const Vec4& col = {1, 1, 1, 1}) {
        uint32_t idx = static_cast<uint32_t>(dst.vertices.size());
        dst.vertices.push_back({p, NormalizeOr(n, {0, 1, 0}), {1, 0, 0, 1}, uv, col});
        return idx;
    }

    void AddTri(uint32_t a, uint32_t b, uint32_t c) {
        dst.indices.push_back(a);
        dst.indices.push_back(b);
        dst.indices.push_back(c);
    }

    // Quad with guaranteed outward winding against reference normal refN
    void AddQuadAuto(const Vec3& p0, const Vec3& p1, const Vec3& p2, const Vec3& p3,
                     const Vec2& uv0, const Vec2& uv1, const Vec2& uv2, const Vec2& uv3,
                     const Vec3& refN, const Vec4& col = {1, 1, 1, 1}) {
        Vec3 geoN = Cross(p1 - p0, p2 - p0);
        Vec3 n = NormalizeOr(refN, NormalizeOr(geoN, {0, 1, 0}));
        uint32_t i0 = AddVert(p0, n, uv0, col);
        uint32_t i1 = AddVert(p1, n, uv1, col);
        uint32_t i2 = AddVert(p2, n, uv2, col);
        uint32_t i3 = AddVert(p3, n, uv3, col);
        if (Dot(geoN, n) >= 0.0f) {
            AddTri(i0, i1, i2);
            AddTri(i0, i2, i3);
        } else {
            AddTri(i0, i2, i1);
            AddTri(i0, i3, i2);
        }
    }

    void AddBox(const Vec3& center, const Vec3& halfExt, const Vec2& uvMin, const Vec2& uvMax,
                const Vec4& col = {1, 1, 1, 1}, const Quat& rot = Quat::Identity()) {
        auto T = [&](float sx, float sy, float sz) -> Vec3 {
            return center + rot.Rotate({sx * halfExt.x, sy * halfExt.y, sz * halfExt.z});
        };
        Vec3 p000 = T(-1, -1, -1), p100 = T(1, -1, -1), p110 = T(1, 1, -1), p010 = T(-1, 1, -1);
        Vec3 p001 = T(-1, -1,  1), p101 = T(1, -1,  1), p111 = T(1, 1,  1), p011 = T(-1, 1,  1);
        Vec2 u00{uvMin.x, uvMin.y}, u10{uvMax.x, uvMin.y}, u11{uvMax.x, uvMax.y}, u01{uvMin.x, uvMax.y};

        AddQuadAuto(p001, p101, p111, p011, u00, u10, u11, u01, rot.Rotate({0, 0,  1}), col); // +Z
        AddQuadAuto(p100, p000, p010, p110, u00, u10, u11, u01, rot.Rotate({0, 0, -1}), col); // -Z
        AddQuadAuto(p101, p100, p110, p111, u00, u10, u11, u01, rot.Rotate({ 1, 0, 0}), col); // +X
        AddQuadAuto(p000, p001, p011, p010, u00, u10, u11, u01, rot.Rotate({-1, 0, 0}), col); // -X
        AddQuadAuto(p011, p111, p110, p010, u00, u10, u11, u01, rot.Rotate({0,  1, 0}), col); // +Y
        AddQuadAuto(p000, p100, p101, p001, u00, u10, u11, u01, rot.Rotate({0, -1, 0}), col); // -Y
    }

    // Cylinder / tapered frustum along local +Y (or arbitrary axis via rot)
    void AddFrustumY(const Vec3& baseCenter, float rBot, float rTop, float height, int segs,
                     const Vec2& uvMin, const Vec2& uvMax, const Vec4& col = {1, 1, 1, 1},
                     bool capBot = true, bool capTop = true, const Quat& rot = Quat::Identity()) {
        uint32_t baseStart = static_cast<uint32_t>(dst.vertices.size());
        float slope = (rBot - rTop) / std::max(0.001f, height);

        for (int i = 0; i <= segs; ++i) {
            float u = static_cast<float>(i) / static_cast<float>(segs);
            float ang = u * kTwoPi;
            float cs = std::cos(ang), sn = std::sin(ang);
            Vec3 nLoc = Normalize({cs, slope, sn});
            Vec3 pBot = baseCenter + rot.Rotate({cs * rBot, 0.0f,   sn * rBot});
            Vec3 pTop = baseCenter + rot.Rotate({cs * rTop, height, sn * rTop});
            Vec3 nW = rot.Rotate(nLoc);
            AddVert(pBot, nW, {Lerp(uvMin.x, uvMax.x, u), uvMin.y}, col);
            AddVert(pTop, nW, {Lerp(uvMin.x, uvMax.x, u), uvMax.y}, col);
        }
        for (int i = 0; i < segs; ++i) {
            uint32_t b0 = baseStart + static_cast<uint32_t>(i * 2);
            uint32_t t0 = b0 + 1;
            uint32_t b1 = b0 + 2;
            uint32_t t1 = b0 + 3;
            // Verify CCW outward (looking from +X, angle 0 -> +X, angle +pi/2 -> +Z, so b0->t0->b1 points inward? Let's check!)
            // At ang=0: pBot=(r,0,0), pTop=(r,h,0), next=(r,0,+dz). (pTop-pBot)=(0,h,0), (next-pBot)=(0,0,+dz).
            // Cross(next-pBot, pTop-pBot) = (0,0,+dz) x (0,h,0) = (-h*dz, 0, 0) INWARD!
            // Cross(pTop-pBot, next-pBot) = (0,h,0) x (0,0,+dz) = (+h*dz, 0, 0) OUTWARD!
            AddTri(b0, t0, b1);
            AddTri(t0, t1, b1);
        }

        Vec2 uvMid = 0.5f * (uvMin + uvMax);
        if (capTop && rTop > 1e-4f) {
            Vec3 nTop = rot.Rotate({0, 1, 0});
            uint32_t cIdx = AddVert(baseCenter + rot.Rotate({0, height, 0}), nTop, uvMid, col);
            uint32_t ringStart = static_cast<uint32_t>(dst.vertices.size());
            for (int i = 0; i <= segs; ++i) {
                float ang = static_cast<float>(i) / static_cast<float>(segs) * kTwoPi;
                AddVert(baseCenter + rot.Rotate({std::cos(ang) * rTop, height, std::sin(ang) * rTop}), nTop, uvMid, col);
            }
            for (int i = 0; i < segs; ++i) {
                // ang increases from +X toward +Z: cross(+Z, +X) = +Y -> (c, next, curr) is +Y!
                AddTri(cIdx, ringStart + static_cast<uint32_t>(i + 1), ringStart + static_cast<uint32_t>(i));
            }
        }
        if (capBot && rBot > 1e-4f) {
            Vec3 nBot = rot.Rotate({0, -1, 0});
            uint32_t cIdx = AddVert(baseCenter, nBot, uvMid, col);
            uint32_t ringStart = static_cast<uint32_t>(dst.vertices.size());
            for (int i = 0; i <= segs; ++i) {
                float ang = static_cast<float>(i) / static_cast<float>(segs) * kTwoPi;
                AddVert(baseCenter + rot.Rotate({std::cos(ang) * rBot, 0.0f, std::sin(ang) * rBot}), nBot, uvMid, col);
            }
            for (int i = 0; i < segs; ++i) {
                AddTri(cIdx, ringStart + static_cast<uint32_t>(i), ringStart + static_cast<uint32_t>(i + 1));
            }
        }
    }

    void AddSphere(const Vec3& center, const Vec3& radii, int slices, int stacks,
                   const Vec2& uvMin, const Vec2& uvMax, const Vec4& col = {1, 1, 1, 1}) {
        uint32_t base = static_cast<uint32_t>(dst.vertices.size());
        for (int st = 0; st <= stacks; ++st) {
            float v = static_cast<float>(st) / static_cast<float>(stacks);
            float phi = v * kPi; // 0 = +Y pole, pi = -Y pole
            float sp = std::sin(phi), cp = std::cos(phi);
            for (int sl = 0; sl <= slices; ++sl) {
                float u = static_cast<float>(sl) / static_cast<float>(slices);
                float th = u * kTwoPi;
                Vec3 dir{sp * std::cos(th), cp, sp * std::sin(th)};
                Vec3 p = center + dir * radii;
                Vec3 n = NormalizeOr({dir.x / std::max(0.01f, radii.x),
                                      dir.y / std::max(0.01f, radii.y),
                                      dir.z / std::max(0.01f, radii.z)}, dir);
                AddVert(p, n, {Lerp(uvMin.x, uvMax.x, u), Lerp(uvMin.y, uvMax.y, v)}, col);
            }
        }
        int stride = slices + 1;
        for (int st = 0; st < stacks; ++st) {
            for (int sl = 0; sl < slices; ++sl) {
                uint32_t a = base + static_cast<uint32_t>(st * stride + sl);
                uint32_t b = a + 1;
                uint32_t c = a + static_cast<uint32_t>(stride);
                uint32_t d = c + 1;
                // a=(st,sl) upper, c=(st+1,sl) lower, b=(st,sl+1) toward +Z at th=0
                // (c-a) goes -Y, (b-a) goes +Z => cross(-Y, +Z) = -X inward -> flip: (a, b, c)!
                // Check: (b-a)=(0,0,+dz), (c-a)=(0,-dy,0) => cross((0,0,+dz),(0,-dy,0)) = (+dy*dz,0,0) OUTWARD!
                AddTri(a, b, c);
                AddTri(b, d, c);
            }
        }
    }

    // Lofted shaped fuselage along Z axis (nose at negative Z -> tail at positive Z)
    struct FuseStation {
        float z;
        float rx;     // Half-width
        float ryTop;  // Top height above centerline
        float ryBot;  // Bottom depth below centerline
        float yOff;   // Vertical centerline offset
        float uCoord; // Texture U along fuselage length [0..1]
        float pinchTop = 1.0f; // >1 sharpens dorsal spine slightly
    };

    void AddLoftedFuselage(const std::vector<FuseStation>& stations, int ringSegs,
                           float vBelly = 0.0f, float vSpine = 0.50f, const Vec4& col = {1, 1, 1, 1}) {
        if (stations.size() < 2) return;
        int nSt = static_cast<int>(stations.size());
        std::vector<std::vector<Vec3>> rings(static_cast<size_t>(nSt), std::vector<Vec3>(static_cast<size_t>(ringSegs + 1)));

        for (int s = 0; s < nSt; ++s) {
            const auto& st = stations[static_cast<size_t>(s)];
            for (int k = 0; k <= ringSegs; ++k) {
                // Angle theta: 0 = bottom belly (-Y), pi/2 = right (+X), pi = top spine (+Y), 3pi/2 = left (-X), 2pi = belly
                float t = static_cast<float>(k) / static_cast<float>(ringSegs);
                float ang = t * kTwoPi;
                float sn = std::sin(ang);
                float cs = std::cos(ang);
                float x = sn * st.rx;
                float y;
                if (cs <= 0.0f) {
                    // Upper half (cos in [-1, 0] -> up +Y)
                    float upFrac = -cs;
                    x *= Lerp(1.0f, 1.0f / st.pinchTop, upFrac * upFrac);
                    y = st.yOff + upFrac * st.ryTop;
                } else {
                    // Lower belly half (cos in [0, +1] -> down -Y)
                    y = st.yOff - cs * st.ryBot;
                }
                rings[static_cast<size_t>(s)][static_cast<size_t>(k)] = {x, y, st.z};
            }
        }

        uint32_t base = static_cast<uint32_t>(dst.vertices.size());
        for (int s = 0; s < nSt; ++s) {
            const auto& st = stations[static_cast<size_t>(s)];
            for (int k = 0; k <= ringSegs; ++k) {
                Vec3 p = rings[static_cast<size_t>(s)][static_cast<size_t>(k)];
                // Smooth outward normal from neighbor tangent cross product
                int sPrev = std::max(0, s - 1);
                int sNext = std::min(nSt - 1, s + 1);
                int kPrev = (k - 1 + ringSegs) % ringSegs;
                int kNext = (k + 1) % ringSegs;
                Vec3 dZ = rings[static_cast<size_t>(sNext)][static_cast<size_t>(k)] -
                          rings[static_cast<size_t>(sPrev)][static_cast<size_t>(k)];
                Vec3 dT = rings[static_cast<size_t>(s)][static_cast<size_t>(kNext)] -
                          rings[static_cast<size_t>(s)][static_cast<size_t>(kPrev)];
                // Check: at k=ringSegs/4 (right side +X), dZ = +Z (aft), dT = +Y (up) -> Cross(dT, dZ) = +Y x +Z = +X OUTWARD!
                Vec3 n = NormalizeOr(Cross(dT, dZ), NormalizeOr({p.x, p.y - st.yOff, 0.0f}, {0, 1, 0}));

                // Symmetric V mapping: 0=belly -> 0.50=spine -> 0=belly so both sides get identical livery!
                float frac = static_cast<float>(k) / static_cast<float>(ringSegs);
                float symV = (frac <= 0.5f) ? (frac * 2.0f) : ((1.0f - frac) * 2.0f);
                float v = Lerp(vBelly, vSpine, symV);
                AddVert(p, n, {st.uCoord, v}, col);
            }
        }

        int stride = ringSegs + 1;
        for (int s = 0; s < nSt - 1; ++s) {
            for (int k = 0; k < ringSegs; ++k) {
                uint32_t a = base + static_cast<uint32_t>(s * stride + k);
                uint32_t b = a + 1;                    // +dT
                uint32_t c = a + static_cast<uint32_t>(stride); // +dZ
                uint32_t d = c + 1;
                // (b-a)=dT, (c-a)=dZ -> Cross(b-a, c-a) = Cross(dT, dZ) = OUTWARD!
                AddTri(a, b, c);
                AddTri(b, d, c);
            }
        }
    }

    // Cambered NACA-style airfoil wing / tail surface lofted between spanwise stations!
    struct WingStation {
        Vec3 lePos;     // Leading edge position in local space
        float chord;    // Chord along +Z
        float thickness;// Max airfoil thickness in meters
        float camber;   // Camber height in meters
        float uSpan;    // UV u [0..1] root -> tip
    };

    void AddAirfoilSurface(const std::vector<WingStation>& stations, bool isLeftWing,
                           float vUpperMin, float vUpperMax, float vLowerMin, float vLowerMax,
                           bool capRoot, bool capTip, bool verticalFin = false, const Vec4& col = {1, 1, 1, 1}) {
        // 16 airfoil profile points wrapping: TE(0) -> upper surface -> LE(8) -> lower surface -> TE(16)
        constexpr int kProf = 16;
        // x/c along chord [0=LE..1=TE]
        auto EvalProfile = [&](int k, float chord, float thick, float camber, float& outZ, float& outY, bool& outUpper) {
            // k=0..8: TE(1) -> LE(0) on upper surface; k=8..16: LE(0) -> TE(1) on lower surface
            float s = (k <= 8) ? (1.0f - static_cast<float>(k) / 8.0f) : (static_cast<float>(k - 8) / 8.0f);
            // Cosine spacing clusters points smoothly around rounded leading edge!
            float xc = 0.5f * (1.0f - std::cos(s * kPi));
            // Classic NACA 4-digit half-thickness distribution
            float yt = 5.0f * thick * (0.2969f * std::sqrt(std::max(0.0f, xc)) - 0.1260f * xc -
                                       0.3516f * xc * xc + 0.2843f * xc * xc * xc - 0.1036f * xc * xc * xc * xc);
            float yc = camber * std::sin(xc * kPi);
            outUpper = (k <= 8);
            outZ = xc * chord;
            outY = yc + (outUpper ? yt : -yt);
        };

        int nSt = static_cast<int>(stations.size());
        std::vector<std::vector<Vec3>> rings(static_cast<size_t>(nSt), std::vector<Vec3>(kProf + 1));

        for (int s = 0; s < nSt; ++s) {
            const auto& st = stations[static_cast<size_t>(s)];
            for (int k = 0; k <= kProf; ++k) {
                float dz, dy;
                bool up;
                EvalProfile(k, st.chord, st.thickness, st.camber, dz, dy, up);
                if (verticalFin) {
                    // Vertical fin: stations advance along +Y, thickness along +-X
                    rings[static_cast<size_t>(s)][static_cast<size_t>(k)] = {st.lePos.x + dy, st.lePos.y, st.lePos.z + dz};
                } else {
                    rings[static_cast<size_t>(s)][static_cast<size_t>(k)] = {st.lePos.x, st.lePos.y + dy, st.lePos.z + dz};
                }
            }
        }

        // Compute outward orientation sign for span direction
        // For right wing (+X span): dSpan = +X. On upper surface k goes TE(+Z)->LE(-Z), so dProf = -Z.
        // Cross(dSpan=+X, dProf=-Z) = +Y OUTWARD!
        // For left wing (-X span): dSpan = -X, dProf = -Z -> Cross(dProf, dSpan) = +Y OUTWARD!
        // For vertical fin (+Y span): at upper (k<=8, +X thickness), dProf = -Z, dSpan = +Y -> Cross(dSpan=+Y, dProf=-Z) = -X (inward), so Cross(dProf, dSpan) = +X OUTWARD!
        bool flipWinding = isLeftWing || verticalFin;

        uint32_t base = static_cast<uint32_t>(dst.vertices.size());
        for (int s = 0; s < nSt; ++s) {
            const auto& st = stations[static_cast<size_t>(s)];
            for (int k = 0; k <= kProf; ++k) {
                Vec3 p = rings[static_cast<size_t>(s)][static_cast<size_t>(k)];
                int sPrev = std::max(0, s - 1);
                int sNext = std::min(nSt - 1, s + 1);
                int kPrev = std::max(0, k - 1);
                int kNext = std::min(kProf, k + 1);
                Vec3 dSpan = rings[static_cast<size_t>(sNext)][static_cast<size_t>(k)] -
                             rings[static_cast<size_t>(sPrev)][static_cast<size_t>(k)];
                Vec3 dProf = rings[static_cast<size_t>(s)][static_cast<size_t>(kNext)] -
                             rings[static_cast<size_t>(s)][static_cast<size_t>(kPrev)];
                Vec3 n = flipWinding ? Cross(dProf, dSpan) : Cross(dSpan, dProf);
                n = NormalizeOr(n, verticalFin ? Vec3{1, 0, 0} : Vec3{0, 1, 0});

                bool isUp = (k <= 8);
                float chordFrac = isUp ? (1.0f - static_cast<float>(k) / 8.0f) : (static_cast<float>(k - 8) / 8.0f);
                float v = isUp ? Lerp(vUpperMin, vUpperMax, chordFrac) : Lerp(vLowerMin, vLowerMax, chordFrac);
                float u = verticalFin ? chordFrac : st.uSpan;
                if (verticalFin) v = Lerp(vUpperMin, vUpperMax, st.uSpan);
                AddVert(p, n, {u, v}, col);
            }
        }

        int stride = kProf + 1;
        for (int s = 0; s < nSt - 1; ++s) {
            for (int k = 0; k < kProf; ++k) {
                uint32_t a = base + static_cast<uint32_t>(s * stride + k);
                uint32_t b = a + 1;
                uint32_t c = a + static_cast<uint32_t>(stride);
                uint32_t d = c + 1;
                if (flipWinding) {
                    AddTri(a, b, c);
                    AddTri(b, d, c);
                } else {
                    AddTri(a, c, b);
                    AddTri(b, c, d);
                }
            }
        }

        auto AddEndCap = [&](int sIdx, bool isTipCap) {
            const auto& ring = rings[static_cast<size_t>(sIdx)];
            Vec3 cen{0.0f};
            for (int k = 0; k < kProf; ++k) cen += ring[static_cast<size_t>(k)];
            cen /= static_cast<float>(kProf);
            Vec3 nCap = verticalFin ? Vec3{0, isTipCap ? 1.0f : -1.0f, 0} :
                        Vec3{(isLeftWing ? -1.0f : 1.0f) * (isTipCap ? 1.0f : -1.0f), 0, 0};
            uint32_t ci = AddVert(cen, nCap, {stations[static_cast<size_t>(sIdx)].uSpan, 0.5f * (vUpperMin + vUpperMax)}, col);
            uint32_t rStart = static_cast<uint32_t>(dst.vertices.size());
            for (int k = 0; k <= kProf; ++k) {
                AddVert(ring[static_cast<size_t>(k)], nCap, {stations[static_cast<size_t>(sIdx)].uSpan, vUpperMin}, col);
            }
            bool capFlip = (isTipCap != flipWinding);
            for (int k = 0; k < kProf; ++k) {
                if (capFlip) AddTri(ci, rStart + static_cast<uint32_t>(k + 1), rStart + static_cast<uint32_t>(k));
                else         AddTri(ci, rStart + static_cast<uint32_t>(k),     rStart + static_cast<uint32_t>(k + 1));
            }
        };

        if (capRoot) AddEndCap(0, false);
        if (capTip)  AddEndCap(nSt - 1, true);
    }

    void AppendMesh(const MeshData& src, const Vec3& offset = {0, 0, 0}) {
        uint32_t base = static_cast<uint32_t>(dst.vertices.size());
        for (auto v : src.vertices) {
            v.pos += offset;
            dst.vertices.push_back(v);
        }
        for (uint32_t idx : src.indices) {
            dst.indices.push_back(base + idx);
        }
    }
};

void FinalizePart(AircraftPartInfo& part, const Vec3& pivot) {
    part.pivotLocal = pivot;
    part.hasMesh = !part.mesh.vertices.empty();
    if (part.hasMesh) {
        part.mesh.ComputeBounds();
        part.mesh.ComputeTangents();
    }
}

// Build exposed damaged wing root interior (main I-beam spar, broken aluminum ribs, jagged torn skin, dark interior)
void BuildBrokenWingStub(MeshData& m, float sideSign, float splitX, float chord, float thick, float yAtSplit, float zLE) {
    MeshBuilder b(m);
    Vec4 darkInterior{0.11f, 0.12f, 0.13f, 1.0f};
    Vec4 bareAlum{0.78f, 0.80f, 0.82f, 1.0f};
    Vec4 zincPrimer{0.34f, 0.42f, 0.24f, 1.0f}; // Classic interior zinc-chromate primer ribs!

    // Dark recessed hollow box cap at fracture plane
    b.AddBox({0.0f, 0.0f, chord * 0.48f}, {0.10f, thick * 0.42f, chord * 0.40f}, {0.42f, 0.92f}, {0.58f, 0.98f}, darkInterior);

    // Protruding main structural I-beam spar (top & bottom flanges + web)
    float sparLen = 0.62f;
    float sparX = sideSign * sparLen * 0.5f;
    b.AddBox({sparX, 0.0f, chord * 0.30f}, {sparLen * 0.5f, thick * 0.40f, 0.035f}, {0.72f, 0.92f}, {0.92f, 0.98f}, bareAlum);
    b.AddBox({sparX,  thick * 0.38f, chord * 0.30f}, {sparLen * 0.5f, 0.025f, 0.11f}, {0.72f, 0.92f}, {0.92f, 0.98f}, bareAlum);
    b.AddBox({sparX, -thick * 0.38f, chord * 0.30f}, {sparLen * 0.5f, 0.025f, 0.11f}, {0.72f, 0.92f}, {0.92f, 0.98f}, bareAlum);

    // Secondary rear spar stub
    b.AddBox({sideSign * 0.24f, 0.0f, chord * 0.68f}, {0.24f, thick * 0.28f, 0.04f}, {0.72f, 0.92f}, {0.92f, 0.98f}, zincPrimer);

    // Jagged broken ribs & torn skin strips
    for (int i = 0; i < 4; ++i) {
        float ribZ = chord * (0.16f + 0.20f * static_cast<float>(i));
        float ext = 0.18f + 0.14f * ((i % 2 == 0) ? 1.0f : 0.4f);
        Quat twist = Quat::FromHeadingPitchBank(sideSign * (i * 12.0f - 18.0f), (i - 1.5f) * 9.0f, sideSign * 14.0f);
        b.AddBox({sideSign * ext * 0.5f, (i % 2 == 0 ? 0.05f : -0.05f), ribZ},
                 {ext * 0.5f, thick * 0.26f, 0.03f}, {0.72f, 0.92f}, {0.90f, 0.98f}, zincPrimer, twist);
    }
    (void)splitX; (void)yAtSplit; (void)zLE;
}

// Build twisted 3-blade propeller + spinner + translucent swept prop disk
void BuildPropellerGroup(AircraftModelSet& model, int idx, const Vec3& hubPos, float propRadius,
                         float spinnerLen, float spinnerRad, AircraftType type) {
    PartMeshId spId   = (idx == 0) ? PartMeshId::Spinner0    : PartMeshId::Spinner1;
    PartMeshId blId   = (idx == 0) ? PartMeshId::PropBlades0 : PartMeshId::PropBlades1;
    PartMeshId dkId   = (idx == 0) ? PartMeshId::PropDisk0   : PartMeshId::PropDisk1;

    // 1. Pointed aerodynamic spinner (UV in [0.02..0.30, 0.91..0.99] = yellow for Kestrel, orange for Viper/Manta!)
    {
        MeshBuilder b(model.parts[static_cast<size_t>(spId)].mesh);
        std::vector<MeshBuilder::FuseStation> st = {
            {-spinnerLen,          0.02f, 0.02f, 0.02f, 0.0f, 0.05f},
            {-spinnerLen * 0.72f,  spinnerRad * 0.45f, spinnerRad * 0.45f, spinnerRad * 0.45f, 0.0f, 0.10f},
            {-spinnerLen * 0.35f,  spinnerRad * 0.82f, spinnerRad * 0.82f, spinnerRad * 0.82f, 0.0f, 0.18f},
            { 0.0f,                spinnerRad,         spinnerRad,         spinnerRad,         0.0f, 0.26f},
            { 0.08f,               spinnerRad * 0.96f, spinnerRad * 0.96f, spinnerRad * 0.96f, 0.0f, 0.29f}
        };
        b.AddLoftedFuselage(st, 16, 0.91f, 0.98f);
        FinalizePart(model.parts[static_cast<size_t>(spId)], hubPos);
    }

    // 2. Three twisted tapered airfoil blades with bright yellow/white painted tips!
    {
        MeshBuilder b(model.parts[static_cast<size_t>(blId)].mesh);
        Vec4 bladeDark{0.10f, 0.10f, 0.11f, 1.0f};
        Vec4 tipYellow = (type == AircraftType::Kestrel) ? Vec4{0.96f, 0.78f, 0.12f, 1.0f} : Vec4{0.94f, 0.88f, 0.78f, 1.0f};

        for (int blade = 0; blade < 3; ++blade) {
            float baseAng = static_cast<float>(blade) * (kTwoPi / 3.0f);
            Quat qBlade = Quat::FromAxisAngle({0, 0, -1}, baseAng);
            // Build blade in 5 segments radially with aerodynamic pitch twist (38 deg root -> 16 deg tip)
            constexpr int segs = 5;
            for (int i = 0; i < segs; ++i) {
                float r0 = Lerp(spinnerRad * 0.65f, propRadius, static_cast<float>(i) / segs);
                float r1 = Lerp(spinnerRad * 0.65f, propRadius, static_cast<float>(i + 1) / segs);
                float rm = 0.5f * (r0 + r1);
                float u = (static_cast<float>(i) + 0.5f) / segs;
                float chord = propRadius * (0.065f + 0.055f * std::sin(u * kPi * 0.85f));
                float thick = propRadius * Lerp(0.022f, 0.006f, u);
                float twistRad = Lerp(36.0f, 16.0f, u) * kDegToRad;
                Quat qSeg = qBlade * Quat::FromAxisAngle({0, 1, 0}, twistRad);
                Vec3 center = qBlade.Rotate({0.0f, rm, -spinnerLen * 0.20f});
                bool isTip = (i == segs - 1);
                b.AddBox(center, {chord * 0.5f, (r1 - r0) * 0.52f, thick * 0.5f},
                         isTip ? Vec2{0.05f, 0.92f} : Vec2{0.38f, 0.92f},
                         isTip ? Vec2{0.25f, 0.98f} : Vec2{0.58f, 0.98f},
                         isTip ? tipYellow : bladeDark, qSeg);
            }
        }
        FinalizePart(model.parts[static_cast<size_t>(blId)], hubPos);
    }

    // 3. Translucent swept motion-blur propeller disk (UV encodes radial coordinates [-1..1] for procedural shader blur!)
    {
        MeshBuilder b(model.parts[static_cast<size_t>(dkId)].mesh);
        constexpr int segs = 32;
        Vec4 diskTint = (type == AircraftType::Kestrel) ? Vec4{0.96f, 0.80f, 0.16f, 1.0f} : Vec4{0.92f, 0.42f, 0.12f, 1.0f};
        float zPos = -spinnerLen * 0.22f;
        // Double-sided thin disk (front + back) so visible from both chase view & rear/front views!
        auto AddSide = [&](float normalZ) {
            uint32_t cIdx = b.AddVert({0, 0, zPos}, {0, 0, normalZ}, {0.5f, 0.5f}, diskTint);
            uint32_t start = static_cast<uint32_t>(b.dst.vertices.size());
            for (int i = 0; i <= segs; ++i) {
                float ang = static_cast<float>(i) / static_cast<float>(segs) * kTwoPi;
                float cs = std::cos(ang), sn = std::sin(ang);
                b.AddVert({cs * propRadius, sn * propRadius, zPos}, {0, 0, normalZ},
                          {0.5f + 0.5f * cs, 0.5f + 0.5f * sn}, diskTint);
            }
            for (int i = 0; i < segs; ++i) {
                if (normalZ > 0.0f) b.AddTri(cIdx, start + static_cast<uint32_t>(i), start + static_cast<uint32_t>(i + 1));
                else                b.AddTri(cIdx, start + static_cast<uint32_t>(i + 1), start + static_cast<uint32_t>(i));
            }
        };
        AddSide(-1.0f);
        AddSide( 1.0f);
        FinalizePart(model.parts[static_cast<size_t>(dkId)], hubPos);
    }
}

// Build retractable main gear strut, hydraulic brace, wheel, gear door, and tailwheel
void BuildLandingGear(AircraftModelSet& model, const AircraftSpec& s) {
    Vec4 strutMetal{0.58f, 0.60f, 0.64f, 1.0f};
    Vec4 doorColor{0.68f, 0.70f, 0.73f, 1.0f};
    Vec4 tireRubber{0.10f, 0.10f, 0.11f, 1.0f};
    Vec4 hubAlum{0.76f, 0.78f, 0.80f, 1.0f};

    auto BuildMainSide = [&](float sideSign, PartMeshId doorId, PartMeshId strutId, PartMeshId wheelId, const Vec3& wheelPos) {
        Vec3 pivot{wheelPos.x, -0.22f, wheelPos.z};
        float strutLen = pivot.y - wheelPos.y;

        // Gear well door hinged at wing root/outer lip
        {
            MeshBuilder b(model.parts[static_cast<size_t>(doorId)].mesh);
            b.AddBox({sideSign * 0.06f, -strutLen * 0.42f, 0.0f}, {0.035f, strutLen * 0.44f, 0.34f},
                     {0.70f, 0.92f}, {0.95f, 0.98f}, doorColor);
            FinalizePart(model.parts[static_cast<size_t>(doorId)], pivot + Vec3{sideSign * 0.16f, 0.0f, 0.0f});
        }

        // Oleo shock strut + diagonal hydraulic brace + brake drum
        {
            MeshBuilder b(model.parts[static_cast<size_t>(strutId)].mesh);
            // Main vertical oleo cylinder
            b.AddFrustumY({0.0f, -strutLen, 0.0f}, 0.075f, 0.095f, strutLen, 10, {0.72f, 0.92f}, {0.95f, 0.98f}, strutMetal);
            // Lower polished chrome piston
            b.AddFrustumY({0.0f, -strutLen - 0.04f, 0.0f}, 0.055f, 0.058f, strutLen * 0.42f, 10, {0.78f, 0.92f}, {0.96f, 0.98f}, hubAlum);
            // Diagonal hydraulic drag brace going inward/aft
            Quat braceRot = Quat::FromAxisAngle({0, 0, 1}, sideSign * 38.0f * kDegToRad);
            b.AddFrustumY({-sideSign * 0.48f, -strutLen * 0.55f, 0.08f}, 0.038f, 0.042f, strutLen * 0.72f, 8,
                          {0.70f, 0.92f}, {0.95f, 0.98f}, strutMetal, true, true, braceRot);
            // Axle & brake backing plate
            Quat axleRot = Quat::FromAxisAngle({0, 0, 1}, kHalfPi);
            b.AddFrustumY({sideSign * 0.16f, -strutLen, 0.0f}, 0.05f, 0.05f, 0.24f, 8, {0.70f, 0.92f}, {0.92f, 0.98f}, strutMetal, true, true, axleRot);
            FinalizePart(model.parts[static_cast<size_t>(strutId)], pivot);
        }

        // Rotating rubber tire + machined aluminum wheel hub
        {
            MeshBuilder b(model.parts[static_cast<size_t>(wheelId)].mesh);
            Quat wRot = Quat::FromAxisAngle({0, 0, 1}, kHalfPi);
            float r = s.wheelRadius;
            float w = r * 0.56f;
            b.AddFrustumY({w * 0.5f, 0.0f, 0.0f}, r, r, w, 18, {0.36f, 0.91f}, {0.62f, 0.98f}, tireRubber, true, true, wRot);
            b.AddFrustumY({w * 0.54f, 0.0f, 0.0f}, r * 0.52f, r * 0.52f, w * 1.08f, 14, {0.72f, 0.91f}, {0.95f, 0.98f}, hubAlum, true, true, wRot);
            FinalizePart(model.parts[static_cast<size_t>(wheelId)], wheelPos + Vec3{-sideSign * 0.12f, 0.0f, 0.0f});
        }
    };

    BuildMainSide(-1.0f, PartMeshId::LeftGearDoor,  PartMeshId::LeftGearStrut,  PartMeshId::LeftWheel,  s.leftMainWheelPos);
    BuildMainSide(+1.0f, PartMeshId::RightGearDoor, PartMeshId::RightGearStrut, PartMeshId::RightWheel, s.rightMainWheelPos);

    // Tailwheel strut & small solid rubber wheel
    {
        Vec3 tPivot{0.0f, -0.25f, s.tailWheelPos.z};
        float tLen = tPivot.y - s.tailWheelPos.y;
        MeshBuilder bs(model.parts[static_cast<size_t>(PartMeshId::TailGearStrut)].mesh);
        bs.AddFrustumY({0, -tLen, 0}, 0.045f, 0.055f, tLen, 8, {0.70f, 0.92f}, {0.94f, 0.98f}, strutMetal);
        FinalizePart(model.parts[static_cast<size_t>(PartMeshId::TailGearStrut)], tPivot);

        MeshBuilder bw(model.parts[static_cast<size_t>(PartMeshId::TailWheel)].mesh);
        Quat wRot = Quat::FromAxisAngle({0, 0, 1}, kHalfPi);
        float tr = s.wheelRadius * 0.46f;
        bw.AddFrustumY({tr * 0.35f, 0.0f, 0.0f}, tr, tr, tr * 0.7f, 12, {0.36f, 0.91f}, {0.62f, 0.98f}, tireRubber, true, true, wRot);
        FinalizePart(model.parts[static_cast<size_t>(PartMeshId::TailWheel)], s.tailWheelPos);
    }
}

void BuildKestrelOrViperModel(AircraftModelSet& model, AircraftType type) {
    const AircraftSpec& s = GetAircraftSpec(type);
    const bool isKestrel = (type == AircraftType::Kestrel);
    const float L = s.length;
    const float halfSpan = s.wingspan * 0.5f;

    // 1. FUSELAGE (shaped 14-station lofted cross-sections + oil cooler chin scoop + exhaust pipes + cockpit + pilot + antenna + pitot + guns!)
    {
        MeshBuilder b(model.parts[static_cast<size_t>(PartMeshId::Fuselage)].mesh);
        float zNose = -L * 0.42f;
        float zTail =  L * 0.52f;
        std::vector<MeshBuilder::FuseStation> st;
        if (isKestrel) {
            // Sleek brushed-silver P-51/Tempest-inspired bubble-canopy fighter
            st = {
                {zNose + 0.00f, 0.40f, 0.42f, 0.40f,  0.00f, 0.02f, 1.00f},
                {zNose + 0.35f, 0.53f, 0.56f, 0.54f, -0.02f, 0.08f, 1.02f}, // Yellow cowling lip
                {zNose + 0.85f, 0.57f, 0.62f, 0.58f, -0.02f, 0.14f, 1.04f},
                {zNose + 1.85f, 0.59f, 0.66f, 0.62f, -0.02f, 0.25f, 1.06f},
                {zNose + 2.85f, 0.58f, 0.54f, 0.64f, -0.04f, 0.36f, 1.05f}, // Cockpit sill drops slightly for bubble canopy!
                {zNose + 3.95f, 0.54f, 0.52f, 0.60f, -0.03f, 0.48f, 1.08f}, // Aft of seat
                {zNose + 5.05f, 0.46f, 0.54f, 0.50f,  0.00f, 0.60f, 1.15f}, // Tapered rear turtledeck
                {zNose + 6.25f, 0.36f, 0.46f, 0.40f,  0.03f, 0.73f, 1.22f}, // '07' & red tail band section
                {zNose + 7.35f, 0.25f, 0.36f, 0.28f,  0.06f, 0.85f, 1.28f},
                {zTail - 0.35f, 0.14f, 0.24f, 0.18f,  0.08f, 0.94f, 1.32f},
                {zTail,         0.04f, 0.12f, 0.09f,  0.08f, 0.99f, 1.35f}
            };
        } else {
            // Viper V-3: sharper, slightly narrower nose & angular high razorback dorsal spine
            st = {
                {zNose + 0.00f, 0.36f, 0.38f, 0.36f,  0.00f, 0.02f, 1.00f},
                {zNose + 0.40f, 0.50f, 0.52f, 0.50f, -0.02f, 0.09f, 1.04f}, // Orange cowling
                {zNose + 1.00f, 0.54f, 0.58f, 0.54f, -0.02f, 0.16f, 1.08f},
                {zNose + 2.00f, 0.55f, 0.61f, 0.56f, -0.02f, 0.28f, 1.10f},
                {zNose + 3.00f, 0.53f, 0.54f, 0.56f, -0.03f, 0.39f, 1.10f}, // Cockpit
                {zNose + 4.15f, 0.49f, 0.64f, 0.52f, -0.01f, 0.52f, 1.28f}, // High razorback behind canopy!
                {zNose + 5.45f, 0.39f, 0.52f, 0.42f,  0.02f, 0.67f, 1.32f},
                {zNose + 6.75f, 0.26f, 0.38f, 0.28f,  0.05f, 0.81f, 1.36f},
                {zTail - 0.30f, 0.13f, 0.24f, 0.16f,  0.07f, 0.94f, 1.40f},
                {zTail,         0.03f, 0.11f, 0.08f,  0.07f, 0.99f, 1.42f}
            };
        }
        b.AddLoftedFuselage(st, 20, 0.0f, 0.49f);

        // Belly radiator / oil cooler scoop under fuselage
        b.AddBox({0.0f, -0.66f, isKestrel ? 0.35f : -1.55f}, {0.32f, 0.18f, 0.72f}, {0.30f, 0.04f}, {0.48f, 0.16f});
        // Dark cooling radiator lip opening
        b.AddBox({0.0f, -0.66f, (isKestrel ? 0.35f : -1.55f) - 0.73f}, {0.26f, 0.13f, 0.03f}, {0.40f, 0.92f}, {0.58f, 0.98f}, {0.06f, 0.06f, 0.07f, 1.0f});

        // Six angled exhaust stacks per side along engine nose flanks
        Vec4 exhaustCol{0.24f, 0.17f, 0.14f, 1.0f};
        for (int side = -1; side <= 1; side += 2) {
            for (int e = 0; e < 6; ++e) {
                float ez = zNose + 0.88f + static_cast<float>(e) * 0.20f;
                Quat qEx = Quat::FromHeadingPitchBank(side * 65.0f, 0.0f, side * 15.0f);
                b.AddBox({side * 0.56f, 0.04f, ez}, {0.04f, 0.045f, 0.13f}, {0.38f, 0.92f}, {0.58f, 0.98f}, exhaustCol, qEx);
            }
        }

        // Visible cockpit interior: dark tub, armored headrest, seat, instrument panel, stick & helmeted pilot silhouette!
        Vec4 darkCockpit{0.10f, 0.12f, 0.11f, 1.0f};
        Vec4 pilotSuit{0.22f, 0.25f, 0.20f, 1.0f};
        Vec4 helmetLeather{0.24f, 0.16f, 0.11f, 1.0f};
        Vec4 goggles{0.78f, 0.82f, 0.86f, 1.0f};
        float zCockpit = zNose + 3.20f;
        b.AddBox({0.0f, 0.44f, zCockpit}, {0.36f, 0.10f, 0.72f}, {0.40f, 0.92f}, {0.55f, 0.98f}, darkCockpit);
        // Instrument glare shield & panel
        b.AddBox({0.0f, 0.62f, zCockpit - 0.58f}, {0.30f, 0.14f, 0.14f}, {0.40f, 0.92f}, {0.55f, 0.98f}, darkCockpit);
        // Armored headrest behind pilot
        b.AddBox({0.0f, 0.74f, zCockpit + 0.46f}, {0.16f, 0.26f, 0.08f}, {0.70f, 0.92f}, {0.90f, 0.98f}, {0.26f, 0.28f, 0.30f, 1.0f});
        // Control stick
        b.AddFrustumY({0.0f, 0.48f, zCockpit - 0.30f}, 0.02f, 0.025f, 0.26f, 6, {0.40f, 0.92f}, {0.55f, 0.98f}, darkCockpit);
        // Pilot shoulders/torso + helmeted head + goggles!
        b.AddBox({0.0f, 0.64f, zCockpit + 0.14f}, {0.24f, 0.18f, 0.14f}, {0.40f, 0.92f}, {0.55f, 0.98f}, pilotSuit);
        b.AddSphere({0.0f, 0.90f, zCockpit + 0.10f}, {0.13f, 0.15f, 0.14f}, 10, 8, {0.40f, 0.92f}, {0.58f, 0.98f}, helmetLeather);
        b.AddBox({0.0f, 0.94f, zCockpit - 0.02f}, {0.10f, 0.035f, 0.03f}, {0.74f, 0.92f}, {0.94f, 0.98f}, goggles);

        // Dorsal radio antenna mast + stretched aerial wire to vertical fin!
        float zMast = zNose + 4.85f;
        b.AddBox({0.0f, 0.85f, zMast}, {0.018f, 0.36f, 0.045f}, {0.70f, 0.92f}, {0.90f, 0.98f}, {0.25f, 0.27f, 0.30f, 1.0f});
        // Thin aerial wire from mast top to vertical fin top
        Vec3 w0{0.0f, 1.18f, zMast};
        Vec3 w1{0.0f, 1.65f, zTail - 0.45f};
        Vec3 wMid = 0.5f * (w0 + w1);
        float wLen = (w1 - w0).Length();
        Quat wRot = Quat::FromAxisAngle({1, 0, 0}, std::atan2(w1.y - w0.y, w1.z - w0.z));
        b.AddBox(wMid, {0.008f, 0.008f, wLen * 0.5f}, {0.40f, 0.92f}, {0.50f, 0.98f}, {0.12f, 0.12f, 0.12f, 1.0f}, wRot);

        FinalizePart(model.parts[static_cast<size_t>(PartMeshId::Fuselage)], {0, 0, 0});
    }

    // 2. CANOPY GLASS & METAL FRAMES (Bubble canopy for Kestrel, angular framed greenhouse for Viper!)
    {
        float zCanopy = -L * 0.42f + 3.25f;
        MeshBuilder bg(model.parts[static_cast<size_t>(PartMeshId::CanopyGlass)].mesh);
        MeshBuilder bf(model.parts[static_cast<size_t>(PartMeshId::CanopyFrame)].mesh);

        Vec4 glassTint{0.72f, 0.84f, 0.92f, 0.34f};
        Vec4 frameCol = isKestrel ? Vec4{0.12f, 0.18f, 0.30f, 1.0f} : Vec4{0.20f, 0.24f, 0.16f, 1.0f};

        if (isKestrel) {
            // Smooth teardrop bubble canopy!
            std::vector<MeshBuilder::FuseStation> cst = {
                {zCanopy - 0.82f, 0.16f, 0.20f, 0.02f, 0.56f, 0.30f},
                {zCanopy - 0.48f, 0.38f, 0.52f, 0.02f, 0.54f, 0.35f},
                {zCanopy + 0.05f, 0.42f, 0.60f, 0.02f, 0.53f, 0.40f},
                {zCanopy + 0.65f, 0.34f, 0.46f, 0.02f, 0.52f, 0.46f},
                {zCanopy + 1.25f, 0.16f, 0.18f, 0.02f, 0.50f, 0.52f}
            };
            bg.AddLoftedFuselage(cst, 14, 0.92f, 0.98f, glassTint);
            // Front windscreen arch + rear sliding hoop
            bf.AddBox({0.0f, 0.84f, zCanopy - 0.48f}, {0.39f, 0.03f, 0.04f}, {0.70f, 0.92f}, {0.95f, 0.98f}, frameCol);
            bf.AddBox({-0.38f, 0.66f, zCanopy - 0.45f}, {0.028f, 0.20f, 0.04f}, {0.70f, 0.92f}, {0.95f, 0.98f}, frameCol);
            bf.AddBox({ 0.38f, 0.66f, zCanopy - 0.45f}, {0.028f, 0.20f, 0.04f}, {0.70f, 0.92f}, {0.95f, 0.98f}, frameCol);
            bf.AddBox({0.0f, 0.52f, zCanopy + 0.05f}, {0.43f, 0.03f, 0.95f}, {0.70f, 0.92f}, {0.95f, 0.98f}, frameCol);
        } else {
            // Angular framed greenhouse canopy for Viper V-3
            std::vector<MeshBuilder::FuseStation> cst = {
                {zCanopy - 0.78f, 0.15f, 0.18f, 0.02f, 0.55f, 0.30f},
                {zCanopy - 0.42f, 0.36f, 0.50f, 0.02f, 0.54f, 0.36f},
                {zCanopy + 0.35f, 0.36f, 0.50f, 0.02f, 0.54f, 0.44f},
                {zCanopy + 0.92f, 0.28f, 0.36f, 0.02f, 0.54f, 0.50f}
            };
            bg.AddLoftedFuselage(cst, 6, 0.92f, 0.98f, glassTint); // 6 segments = crisp faceted greenhouse!
            for (float fz : {zCanopy - 0.42f, zCanopy - 0.02f, zCanopy + 0.35f}) {
                bf.AddBox({0.0f, 1.02f, fz}, {0.34f, 0.03f, 0.04f}, {0.70f, 0.92f}, {0.95f, 0.98f}, frameCol);
                bf.AddBox({-0.35f, 0.78f, fz}, {0.03f, 0.24f, 0.04f}, {0.70f, 0.92f}, {0.95f, 0.98f}, frameCol);
                bf.AddBox({ 0.35f, 0.78f, fz}, {0.03f, 0.24f, 0.04f}, {0.70f, 0.92f}, {0.95f, 0.98f}, frameCol);
            }
        }
        FinalizePart(model.parts[static_cast<size_t>(PartMeshId::CanopyGlass)], {0, 0, 0});
        FinalizePart(model.parts[static_cast<size_t>(PartMeshId::CanopyFrame)], {0, 0, 0});
    }

    // 3. CAMBERED AIRFOIL WINGS: Split cleanly at 42% halfSpan into Inner (survives) & Outer (detachable!) + Stub + Gun Barrels + Pitot + Nav Lights
    float wingSplitX = halfSpan * 0.42f;
    float rootChord  = isKestrel ? 2.48f : 2.34f;
    float tipChord   = isKestrel ? 1.18f : 1.24f;
    float zRootLE    = -1.58f;
    float yRoot      = -0.26f;
    float dihedral   = std::tan(5.2f * kDegToRad);

    auto WingChordAt  = [&](float t) { return Lerp(rootChord, tipChord, t); };
    auto WingThickAt  = [&](float t) { return WingChordAt(t) * Lerp(0.145f, 0.095f, t); };
    auto WingZLeAt    = [&](float t) { return zRootLE + t * 0.56f; };
    auto WingYAt      = [&](float t) { return yRoot + t * halfSpan * dihedral; };

    auto BuildWingSide = [&](bool isLeft) {
        float sg = isLeft ? -1.0f : 1.0f;
        PartMeshId innerId = isLeft ? PartMeshId::LeftWingInner : PartMeshId::RightWingInner;
        PartMeshId outerId = isLeft ? PartMeshId::LeftWingOuter : PartMeshId::RightWingOuter;
        PartMeshId stubId  = isLeft ? PartMeshId::LeftWingStub  : PartMeshId::RightWingStub;
        PartMeshId flapId  = isLeft ? PartMeshId::LeftFlap      : PartMeshId::RightFlap;
        PartMeshId ailId   = isLeft ? PartMeshId::LeftAileron   : PartMeshId::RightAileron;

        // Inner wing (0.08..0.42 span) + wing-root fairing fillet + gun barrel fairings
        {
            MeshBuilder b(model.parts[static_cast<size_t>(innerId)].mesh);
            std::vector<MeshBuilder::WingStation> st = {
                {{sg * 0.40f,        WingYAt(0.07f), WingZLeAt(0.07f)}, WingChordAt(0.07f) * 1.08f, WingThickAt(0.07f) * 1.15f, 0.07f, 0.05f},
                {{sg * 0.85f,        WingYAt(0.15f), WingZLeAt(0.15f)}, WingChordAt(0.15f),         WingThickAt(0.15f),         0.06f, 0.15f},
                {{sg * wingSplitX,   WingYAt(0.42f), WingZLeAt(0.42f)}, WingChordAt(0.42f),         WingThickAt(0.42f),         0.05f, 0.42f}
            };
            b.AddAirfoilSurface(st, isLeft, 0.50f, 0.64f, 0.64f, 0.78f, true, true);

            // Wing gun muzzles protruding from leading edge
            for (int g = 0; g < s.gunCount; ++g) {
                if ((isLeft && s.gunMuzzlePos[g].x < 0.0f) || (!isLeft && s.gunMuzzlePos[g].x > 0.0f)) {
                    if (std::fabs(s.gunMuzzlePos[g].x) <= wingSplitX + 0.15f) {
                        Quat qG = Quat::FromAxisAngle({1, 0, 0}, kHalfPi);
                        b.AddFrustumY(s.gunMuzzlePos[g] + Vec3{0, 0, 0.25f}, 0.042f, 0.032f, 0.55f, 8,
                                      {0.38f, 0.92f}, {0.58f, 0.98f}, {0.14f, 0.14f, 0.15f, 1.0f}, true, true, qG);
                    }
                }
            }
            FinalizePart(model.parts[static_cast<size_t>(innerId)], {0, 0, 0});
        }

        // Outer wing (0.42..1.00 span, pivoted at fracture plane so detachment matches geometry 1:1!)
        Vec3 splitOrigin{sg * wingSplitX, WingYAt(0.42f), WingZLeAt(0.42f)};
        {
            MeshBuilder b(model.parts[static_cast<size_t>(outerId)].mesh);
            std::vector<MeshBuilder::WingStation> st;
            if (isKestrel) {
                // Smooth rounded elliptical wingtips!
                for (float t : {0.42f, 0.62f, 0.80f, 0.91f, 0.97f, 1.00f}) {
                    float tipRound = (t > 0.88f) ? std::sqrt(std::max(0.05f, 1.0f - std::pow((t - 0.88f) / 0.12f, 2.0f))) : 1.0f;
                    float ch = WingChordAt(t) * tipRound;
                    float zShift = (WingChordAt(t) - ch) * 0.42f;
                    st.push_back({{sg * t * halfSpan - splitOrigin.x, WingYAt(t) - splitOrigin.y, WingZLeAt(t) + zShift - splitOrigin.z},
                                  std::max(0.24f, ch), std::max(0.04f, WingThickAt(t) * tipRound), 0.04f * tipRound, t});
                }
            } else {
                // Clipped angular wingtips for Viper V-3!
                for (float t : {0.42f, 0.72f, 0.98f, 1.00f}) {
                    st.push_back({{sg * t * halfSpan - splitOrigin.x, WingYAt(t) - splitOrigin.y, WingZLeAt(t) - splitOrigin.z},
                                  WingChordAt(t), WingThickAt(t) * (t > 0.99f ? 0.65f : 1.0f), 0.04f, t});
                }
            }
            b.AddAirfoilSurface(st, isLeft, 0.50f, 0.64f, 0.64f, 0.78f, true, true);

            // Outer gun barrel (if mounted outside splitX)
            for (int g = 0; g < s.gunCount; ++g) {
                if ((isLeft && s.gunMuzzlePos[g].x < -wingSplitX - 0.15f) ||
                    (!isLeft && s.gunMuzzlePos[g].x >  wingSplitX + 0.15f)) {
                    Quat qG = Quat::FromAxisAngle({1, 0, 0}, kHalfPi);
                    b.AddFrustumY(s.gunMuzzlePos[g] - splitOrigin + Vec3{0, 0, 0.25f}, 0.042f, 0.032f, 0.52f, 8,
                                  {0.38f, 0.92f}, {0.58f, 0.98f}, {0.14f, 0.14f, 0.15f, 1.0f}, true, true, qG);
                }
            }

            // Wingtip navigation light housing (red port, green starboard)
            Vec4 navCol = isLeft ? Vec4{0.96f, 0.12f, 0.10f, 1.0f} : Vec4{0.12f, 0.92f, 0.24f, 1.0f};
            b.AddSphere({sg * (halfSpan - wingSplitX) - sg * 0.06f, WingYAt(0.98f) - splitOrigin.y, WingZLeAt(0.98f) + 0.30f - splitOrigin.z},
                        {0.07f, 0.05f, 0.10f}, 8, 6, {0.75f, 0.92f}, {0.95f, 0.98f}, navCol);

            // Pitot tube under left outer wing
            if (isLeft) {
                Quat qP = Quat::FromAxisAngle({1, 0, 0}, kHalfPi);
                b.AddFrustumY({-1.35f, -0.14f, -0.15f}, 0.016f, 0.012f, 0.65f, 6,
                              {0.72f, 0.92f}, {0.94f, 0.98f}, {0.80f, 0.82f, 0.84f, 1.0f}, true, true, qP);
            }
            FinalizePart(model.parts[static_cast<size_t>(outerId)], splitOrigin);
        }

        // Broken wing root stub (revealed when Outer detaches!)
        BuildBrokenWingStub(model.parts[static_cast<size_t>(stubId)].mesh, sg, wingSplitX, WingChordAt(0.42f), WingThickAt(0.42f), splitOrigin.y, splitOrigin.z);
        FinalizePart(model.parts[static_cast<size_t>(stubId)], splitOrigin);

        // Articulated Flap (pivoted along its actual hinge line at ~76% chord on inner wing!)
        {
            float tIn = 0.13f, tOut = 0.41f;
            Vec3 hinge{sg * 0.5f * (tIn + tOut) * halfSpan, WingYAt(0.27f) - 0.04f, WingZLeAt(0.27f) + WingChordAt(0.27f) * 0.78f};
            MeshBuilder b(model.parts[static_cast<size_t>(flapId)].mesh);
            float w = (tOut - tIn) * halfSpan;
            b.AddBox({0.0f, 0.0f, 0.24f}, {w * 0.48f, 0.045f, 0.24f}, {0.15f, 0.60f}, {0.40f, 0.64f});
            FinalizePart(model.parts[static_cast<size_t>(flapId)], hinge);
        }

        // Articulated Aileron (pivoted along its hinge line at ~78% chord on outer wing!)
        {
            float tIn = 0.48f, tOut = 0.88f;
            Vec3 hinge{sg * 0.5f * (tIn + tOut) * halfSpan, WingYAt(0.68f), WingZLeAt(0.68f) + WingChordAt(0.68f) * 0.79f};
            MeshBuilder b(model.parts[static_cast<size_t>(ailId)].mesh);
            float w = (tOut - tIn) * halfSpan;
            b.AddBox({0.0f, 0.0f, 0.19f}, {w * 0.48f, 0.036f, 0.19f}, {0.48f, 0.60f}, {0.84f, 0.64f});
            FinalizePart(model.parts[static_cast<size_t>(ailId)], hinge);
        }
    };

    BuildWingSide(true);
    BuildWingSide(false);

    // 4. TAIL SECTION (Horizontal stabilizers + Vertical Fin, detachable as a unit) + Hinged Elevator & Rudder
    Vec3 tailPivot{0.0f, 0.14f, L * 0.41f};
    {
        MeshBuilder b(model.parts[static_cast<size_t>(PartMeshId::TailSection)].mesh);
        float hSpan = isKestrel ? 1.92f : 1.78f;
        // Left & right horizontal stabilizer halves
        for (bool isLeft : {true, false}) {
            float sg = isLeft ? -1.0f : 1.0f;
            std::vector<MeshBuilder::WingStation> hst = {
                {{sg * 0.12f,  0.0f, -0.58f}, 0.92f, 0.12f, 0.0f, 0.08f},
                {{sg * hSpan,  0.0f, -0.32f}, 0.52f, 0.06f, 0.0f, 0.95f}
            };
            b.AddAirfoilSurface(hst, isLeft, 0.78f, 0.89f, 0.78f, 0.89f, true, true);
        }
        // Vertical fin (tall angular fin for Viper, sleek swept fin for Kestrel)
        float finH = isKestrel ? 1.62f : 1.88f;
        std::vector<MeshBuilder::WingStation> vst = {
            {{0.0f, 0.00f, -0.78f}, 1.24f, 0.16f, 0.0f, 0.0f},
            {{0.0f, finH * 0.60f, -0.44f}, 0.88f, 0.11f, 0.0f, 0.6f},
            {{0.0f, finH,  -0.18f}, isKestrel ? 0.48f : 0.64f, 0.06f, 0.0f, 1.0f}
        };
        b.AddAirfoilSurface(vst, false, 0.78f, 0.89f, 0.78f, 0.89f, false, true, true);
        FinalizePart(model.parts[static_cast<size_t>(PartMeshId::TailSection)], tailPivot);

        // Hinged Elevator (pivots at horizontal stabilizer trailing edge!)
        {
            MeshBuilder be(model.parts[static_cast<size_t>(PartMeshId::Elevator)].mesh);
            be.AddBox({-hSpan * 0.52f, 0.0f, 0.18f}, {hSpan * 0.42f, 0.032f, 0.18f}, {0.65f, 0.80f}, {0.95f, 0.88f});
            be.AddBox({ hSpan * 0.52f, 0.0f, 0.18f}, {hSpan * 0.42f, 0.032f, 0.18f}, {0.65f, 0.80f}, {0.95f, 0.88f});
            FinalizePart(model.parts[static_cast<size_t>(PartMeshId::Elevator)], tailPivot + Vec3{0.0f, 0.0f, 0.30f});
        }

        // Hinged Rudder (pivots at vertical fin trailing edge!)
        {
            MeshBuilder br(model.parts[static_cast<size_t>(PartMeshId::Rudder)].mesh);
            br.AddBox({0.0f, finH * 0.48f, 0.22f}, {0.034f, finH * 0.46f, 0.22f}, {0.68f, 0.79f}, {0.98f, 0.89f});
            // White tail navigation light at rudder rear tip
            br.AddSphere({0.0f, 0.12f, 0.46f}, {0.045f, 0.045f, 0.06f}, 8, 6, {0.75f, 0.92f}, {0.95f, 0.98f}, {1.0f, 0.98f, 0.90f, 1.0f});
            FinalizePart(model.parts[static_cast<size_t>(PartMeshId::Rudder)], tailPivot + Vec3{0.0f, 0.0f, 0.46f});
        }
    }

    // 5. LANDING GEAR + PROPELLER
    BuildLandingGear(model, s);
    BuildPropellerGroup(model, 0, s.enginePos[0] + Vec3{0.0f, 0.0f, -0.18f}, isKestrel ? 1.62f : 1.54f, 0.68f, 0.40f, type);

    // 6. KESTREL UNDERWING ROCKET RAILS & INDIVIDUAL ROCKETS (8 total, 4 per wing)
    if (isKestrel) {
        {
            MeshBuilder br(model.parts[static_cast<size_t>(PartMeshId::RocketRailPod)].mesh);
            Vec4 railSteel{0.34f, 0.36f, 0.39f, 1.0f};
            for (int i = 0; i < 8; ++i) {
                Vec3 rp = s.rocketRailPos[i];
                br.AddBox(rp + Vec3{0, 0.09f, 0.0f}, {0.03f, 0.07f, 0.65f}, {0.70f, 0.92f}, {0.92f, 0.98f}, railSteel);
            }
            FinalizePart(model.parts[static_cast<size_t>(PartMeshId::RocketRailPod)], {0, 0, 0});
        }
        {
            MeshBuilder bm(model.parts[static_cast<size_t>(PartMeshId::RocketMissile)].mesh);
            Quat qFwd = Quat::FromAxisAngle({1, 0, 0}, kHalfPi);
            Vec4 oliveTube{0.26f, 0.30f, 0.22f, 1.0f};
            Vec4 warheadCol{0.82f, 0.24f, 0.14f, 1.0f};
            bm.AddFrustumY({0, 0,  0.55f}, 0.055f, 0.055f, 1.10f, 10, {0.40f, 0.92f}, {0.60f, 0.98f}, oliveTube, true, true, qFwd);
            bm.AddFrustumY({0, 0, -0.55f}, 0.068f, 0.012f, 0.38f, 10, {0.06f, 0.92f}, {0.26f, 0.98f}, warheadCol, true, true, qFwd);
            // Four stabilizing tail fins
            bm.AddBox({0, 0, 0.46f}, {0.14f, 0.012f, 0.12f}, {0.70f, 0.92f}, {0.90f, 0.98f}, {0.45f, 0.46f, 0.48f, 1.0f});
            bm.AddBox({0, 0, 0.46f}, {0.012f, 0.14f, 0.12f}, {0.70f, 0.92f}, {0.90f, 0.98f}, {0.45f, 0.46f, 0.48f, 1.0f});
            FinalizePart(model.parts[static_cast<size_t>(PartMeshId::RocketMissile)], {0, 0, 0});
        }
    }
}

void BuildMantaModel(AircraftModelSet& model) {
    const AircraftSpec& s = GetAircraftSpec(AircraftType::Manta);
    const float L = s.length;       // 13.8 m
    const float halfSpan = s.wingspan * 0.5f; // 9.3 m

    // 1. FUSELAGE (broad twin-engine strike aircraft with multi-pane glazed nose & stepped cockpit)
    {
        MeshBuilder b(model.parts[static_cast<size_t>(PartMeshId::Fuselage)].mesh);
        std::vector<MeshBuilder::FuseStation> st = {
            {-6.45f, 0.32f, 0.32f, 0.30f, -0.05f, 0.02f, 1.00f}, // Glazed nose collar
            {-5.60f, 0.68f, 0.68f, 0.64f, -0.04f, 0.09f, 1.02f},
            {-4.10f, 0.86f, 0.88f, 0.84f, -0.02f, 0.21f, 1.04f},
            {-2.20f, 0.92f, 0.96f, 0.90f,  0.00f, 0.35f, 1.06f}, // Center fuselage / bomb bay
            { 0.00f, 0.88f, 0.92f, 0.84f,  0.02f, 0.50f, 1.08f},
            { 2.20f, 0.72f, 0.78f, 0.68f,  0.08f, 0.66f, 1.12f},
            { 4.30f, 0.50f, 0.58f, 0.46f,  0.16f, 0.82f, 1.16f},
            { 6.10f, 0.30f, 0.38f, 0.28f,  0.22f, 0.94f, 1.20f},
            { 6.85f, 0.10f, 0.16f, 0.12f,  0.24f, 0.99f, 1.22f}
        };
        b.AddLoftedFuselage(st, 20, 0.0f, 0.49f);

        // Pilot & navigator silhouettes inside greenhouse cockpit
        b.AddSphere({-0.24f, 1.12f, -2.95f}, {0.14f, 0.16f, 0.15f}, 8, 6, {0.40f, 0.92f}, {0.58f, 0.98f}, {0.22f, 0.16f, 0.12f, 1.0f});
        b.AddSphere({ 0.24f, 1.12f, -2.95f}, {0.14f, 0.16f, 0.15f}, 8, 6, {0.40f, 0.92f}, {0.58f, 0.98f}, {0.22f, 0.16f, 0.12f, 1.0f});
        // Dorsal antenna mast
        b.AddBox({0.0f, 1.18f, -0.4f}, {0.025f, 0.42f, 0.06f}, {0.70f, 0.92f}, {0.90f, 0.98f}, {0.26f, 0.30f, 0.34f, 1.0f});

        FinalizePart(model.parts[static_cast<size_t>(PartMeshId::Fuselage)], {0, 0, 0});
    }

    // 2. GLAZED NOSE + STEPPED COCKPIT CANOPY GLASS & METAL FRAMES
    {
        MeshBuilder bg(model.parts[static_cast<size_t>(PartMeshId::CanopyGlass)].mesh);
        MeshBuilder bf(model.parts[static_cast<size_t>(PartMeshId::CanopyFrame)].mesh);
        Vec4 glassTint{0.70f, 0.82f, 0.90f, 0.38f};
        Vec4 frameCol{0.22f, 0.28f, 0.34f, 1.0f};

        // Glazed multi-pane bomber nose cone
        bg.AddSphere({0.0f, -0.05f, -6.30f}, {0.52f, 0.50f, 0.82f}, 10, 8, {0.72f, 0.92f}, {0.94f, 0.98f}, glassTint);
        bf.AddBox({0.0f, -0.05f, -6.45f}, {0.54f, 0.03f, 0.04f}, {0.70f, 0.92f}, {0.90f, 0.98f}, frameCol);
        bf.AddBox({0.0f, -0.05f, -6.45f}, {0.03f, 0.52f, 0.04f}, {0.70f, 0.92f}, {0.90f, 0.98f}, frameCol);

        // Stepped upper cockpit greenhouse
        std::vector<MeshBuilder::FuseStation> cst = {
            {-3.95f, 0.30f, 0.24f, 0.02f, 0.86f, 0.22f},
            {-3.45f, 0.62f, 0.56f, 0.02f, 0.84f, 0.28f},
            {-2.35f, 0.64f, 0.58f, 0.02f, 0.84f, 0.36f},
            {-1.45f, 0.42f, 0.30f, 0.02f, 0.84f, 0.44f}
        };
        bg.AddLoftedFuselage(cst, 8, 0.92f, 0.98f, glassTint);
        for (float fz : {-3.45f, -2.90f, -2.35f}) {
            bf.AddBox({0.0f, 1.38f, fz}, {0.56f, 0.04f, 0.05f}, {0.70f, 0.92f}, {0.90f, 0.98f}, frameCol);
            bf.AddBox({-0.58f, 1.12f, fz}, {0.04f, 0.28f, 0.05f}, {0.70f, 0.92f}, {0.90f, 0.98f}, frameCol);
            bf.AddBox({ 0.58f, 1.12f, fz}, {0.04f, 0.28f, 0.05f}, {0.70f, 0.92f}, {0.90f, 0.98f}, frameCol);
        }
        FinalizePart(model.parts[static_cast<size_t>(PartMeshId::CanopyGlass)], {0, 0, 0});
        FinalizePart(model.parts[static_cast<size_t>(PartMeshId::CanopyFrame)], {0, 0, 0});
    }

    // 3. BROAD TAPERED WINGS + TWIN WING-MOUNTED ENGINE NACELLES WITH ORANGE COWLING RINGS!
    float splitX = 4.45f; // Split just outboard of the engine nacelles at x = +-3.15 m!
    auto WingChordAt = [&](float t) { return Lerp(3.45f, 1.48f, t); };
    auto WingThickAt = [&](float t) { return WingChordAt(t) * Lerp(0.15f, 0.095f, t); };
    auto WingZLeAt   = [&](float t) { return -2.05f + t * 0.95f; };
    auto WingYAt     = [&](float t) { return -0.08f + t * halfSpan * std::tan(4.0f * kDegToRad); };

    auto BuildMantaWing = [&](bool isLeft) {
        float sg = isLeft ? -1.0f : 1.0f;
        PartMeshId innerId = isLeft ? PartMeshId::LeftWingInner : PartMeshId::RightWingInner;
        PartMeshId outerId = isLeft ? PartMeshId::LeftWingOuter : PartMeshId::RightWingOuter;
        PartMeshId stubId  = isLeft ? PartMeshId::LeftWingStub  : PartMeshId::RightWingStub;
        PartMeshId flapId  = isLeft ? PartMeshId::LeftFlap      : PartMeshId::RightFlap;
        PartMeshId ailId   = isLeft ? PartMeshId::LeftAileron   : PartMeshId::RightAileron;

        // Inner wing + heavy wing-mounted engine nacelle + bright orange cowling ring!
        {
            MeshBuilder b(model.parts[static_cast<size_t>(innerId)].mesh);
            std::vector<MeshBuilder::WingStation> st = {
                {{sg * 0.72f,  WingYAt(0.08f), WingZLeAt(0.08f)}, WingChordAt(0.08f), WingThickAt(0.08f), 0.08f, 0.08f},
                {{sg * 3.15f,  WingYAt(0.34f), WingZLeAt(0.34f)}, WingChordAt(0.34f), WingThickAt(0.34f), 0.07f, 0.34f},
                {{sg * splitX, WingYAt(0.48f), WingZLeAt(0.48f)}, WingChordAt(0.48f), WingThickAt(0.48f), 0.06f, 0.48f}
            };
            b.AddAirfoilSurface(st, isLeft, 0.50f, 0.64f, 0.64f, 0.78f, true, true);

            // Wing-mounted radial engine nacelle at x = +-3.15 m
            Vec3 engC = s.enginePos[isLeft ? 0 : 1];
            Quat qNac = Quat::FromAxisAngle({1, 0, 0}, kHalfPi);
            // Bright orange engine cowling ring (UV in [0.04..0.28, 0.91..0.98] = bright orange!)
            b.AddFrustumY({engC.x, engC.y, engC.z + 0.55f}, 0.64f, 0.58f, 0.68f, 16, {0.05f, 0.91f}, {0.28f, 0.98f}, {1, 1, 1, 1}, true, true, qNac);
            // Nacelle body fairing extending through wing trailing edge
            b.AddFrustumY({engC.x, engC.y, engC.z + 3.15f}, 0.32f, 0.64f, 2.65f, 14, {0.20f, 0.26f}, {0.46f, 0.44f}, {1, 1, 1, 1}, true, true, qNac);
            // Dark engine cooling face recessed behind spinner
            b.AddFrustumY({engC.x, engC.y, engC.z - 0.06f}, 0.52f, 0.52f, 0.08f, 14, {0.40f, 0.92f}, {0.58f, 0.98f}, {0.08f, 0.08f, 0.09f, 1.0f}, true, true, qNac);

            FinalizePart(model.parts[static_cast<size_t>(innerId)], {0, 0, 0});
        }

        // Detachable outer wing
        Vec3 splitOrigin{sg * splitX, WingYAt(0.48f), WingZLeAt(0.48f)};
        {
            MeshBuilder b(model.parts[static_cast<size_t>(outerId)].mesh);
            std::vector<MeshBuilder::WingStation> st;
            for (float t : {0.48f, 0.70f, 0.88f, 0.96f, 1.00f}) {
                float tr = (t > 0.90f) ? std::sqrt(std::max(0.08f, 1.0f - std::pow((t - 0.90f) / 0.10f, 2.0f))) : 1.0f;
                float ch = WingChordAt(t) * tr;
                st.push_back({{sg * t * halfSpan - splitOrigin.x, WingYAt(t) - splitOrigin.y, WingZLeAt(t) + (WingChordAt(t) - ch) * 0.4f - splitOrigin.z},
                              std::max(0.32f, ch), std::max(0.05f, WingThickAt(t) * tr), 0.05f * tr, t});
            }
            b.AddAirfoilSurface(st, isLeft, 0.50f, 0.64f, 0.64f, 0.78f, true, true);
            Vec4 navCol = isLeft ? Vec4{0.96f, 0.12f, 0.10f, 1.0f} : Vec4{0.12f, 0.92f, 0.24f, 1.0f};
            b.AddSphere({sg * (halfSpan - splitX) - sg * 0.08f, WingYAt(0.98f) - splitOrigin.y, WingZLeAt(0.98f) + 0.35f - splitOrigin.z},
                        {0.09f, 0.06f, 0.12f}, 8, 6, {0.75f, 0.92f}, {0.95f, 0.98f}, navCol);
            FinalizePart(model.parts[static_cast<size_t>(outerId)], splitOrigin);
        }

        BuildBrokenWingStub(model.parts[static_cast<size_t>(stubId)].mesh, sg, splitX, WingChordAt(0.48f), WingThickAt(0.48f), splitOrigin.y, splitOrigin.z);
        FinalizePart(model.parts[static_cast<size_t>(stubId)], splitOrigin);

        // Articulated flap & aileron
        {
            Vec3 hinge{sg * 2.05f, WingYAt(0.22f) - 0.05f, WingZLeAt(0.22f) + WingChordAt(0.22f) * 0.80f};
            MeshBuilder b(model.parts[static_cast<size_t>(flapId)].mesh);
            b.AddBox({0, 0, 0.32f}, {1.25f, 0.055f, 0.32f}, {0.14f, 0.58f}, {0.42f, 0.64f});
            FinalizePart(model.parts[static_cast<size_t>(flapId)], hinge);
        }
        {
            Vec3 hinge{sg * 6.85f, WingYAt(0.74f), WingZLeAt(0.74f) + WingChordAt(0.74f) * 0.80f};
            MeshBuilder b(model.parts[static_cast<size_t>(ailId)].mesh);
            b.AddBox({0, 0, 0.24f}, {1.85f, 0.045f, 0.24f}, {0.55f, 0.58f}, {0.88f, 0.64f});
            FinalizePart(model.parts[static_cast<size_t>(ailId)], hinge);
        }
    };

    BuildMantaWing(true);
    BuildMantaWing(false);

    // 4. TWIN-FIN TAIL SECTION (wide horizontal stabilizer + left & right endplate vertical fins with white chevrons!)
    Vec3 tailPivot{0.0f, 0.28f, L * 0.43f};
    {
        MeshBuilder b(model.parts[static_cast<size_t>(PartMeshId::TailSection)].mesh);
        float hSpan = 2.95f;
        for (bool isLeft : {true, false}) {
            float sg = isLeft ? -1.0f : 1.0f;
            std::vector<MeshBuilder::WingStation> hst = {
                {{sg * 0.22f, 0.0f, -0.78f}, 1.32f, 0.16f, 0.0f, 0.08f},
                {{sg * hSpan, 0.08f, -0.58f}, 1.02f, 0.12f, 0.0f, 0.96f}
            };
            b.AddAirfoilSurface(hst, isLeft, 0.78f, 0.89f, 0.78f, 0.89f, true, true);

            // Endplate vertical fin on each tip (x = +-2.88 m) showing the iconic twin-tail Manta silhouette + white chevrons!
            std::vector<MeshBuilder::WingStation> vst = {
                {{sg * (hSpan - 0.08f), -0.32f, -0.78f}, 1.48f, 0.15f, 0.0f, 0.0f},
                {{sg * (hSpan - 0.08f),  0.75f, -0.68f}, 1.32f, 0.13f, 0.0f, 0.5f},
                {{sg * (hSpan - 0.08f),  1.78f, -0.42f}, 0.92f, 0.09f, 0.0f, 1.0f}
            };
            b.AddAirfoilSurface(vst, false, 0.78f, 0.89f, 0.78f, 0.89f, true, true, true);
        }
        FinalizePart(model.parts[static_cast<size_t>(PartMeshId::TailSection)], tailPivot);

        // Hinged Elevator & Twin Rudders
        {
            MeshBuilder be(model.parts[static_cast<size_t>(PartMeshId::Elevator)].mesh);
            be.AddBox({0.0f, 0.04f, 0.26f}, {2.65f, 0.045f, 0.26f}, {0.65f, 0.80f}, {0.95f, 0.88f});
            FinalizePart(model.parts[static_cast<size_t>(PartMeshId::Elevator)], tailPivot + Vec3{0.0f, 0.0f, 0.46f});
        }
        {
            MeshBuilder br(model.parts[static_cast<size_t>(PartMeshId::Rudder)].mesh);
            br.AddBox({-2.87f, 0.72f, 0.26f}, {0.045f, 0.98f, 0.26f}, {0.68f, 0.79f}, {0.96f, 0.89f});
            br.AddBox({ 2.87f, 0.72f, 0.26f}, {0.045f, 0.98f, 0.26f}, {0.68f, 0.79f}, {0.96f, 0.89f});
            FinalizePart(model.parts[static_cast<size_t>(PartMeshId::Rudder)], tailPivot + Vec3{0.0f, 0.0f, 0.56f});
        }
    }

    // 5. LANDING GEAR + TWO INDEPENDENT WING PROPELLERS!
    BuildLandingGear(model, s);
    BuildPropellerGroup(model, 0, s.enginePos[0] + Vec3{0.0f, 0.0f, -0.14f}, 1.78f, 0.58f, 0.36f, AircraftType::Manta);
    BuildPropellerGroup(model, 1, s.enginePos[1] + Vec3{0.0f, 0.0f, -0.14f}, 1.78f, 0.58f, 0.36f, AircraftType::Manta);
}

// Build clean, recognizable simplified LOD1 mesh for distant rendering (> 700 m)
void BuildAircraftLOD1(AircraftModelSet& model, AircraftType type) {
    MeshBuilder b(model.lod1Mesh);
    const AircraftSpec& s = GetAircraftSpec(type);
    float L = s.length;
    float halfS = s.wingspan * 0.5f;

    // Fuselage silhouette
    std::vector<MeshBuilder::FuseStation> st = {
        {-L * 0.44f, 0.36f, 0.38f, 0.36f, 0.0f, 0.04f},
        {-L * 0.16f, (type == AircraftType::Manta) ? 0.90f : 0.58f, (type == AircraftType::Manta) ? 1.15f : 0.88f, 0.58f, 0.0f, 0.35f},
        { L * 0.48f, 0.12f, 0.24f, 0.16f, 0.08f, 0.95f}
    };
    b.AddLoftedFuselage(st, 8, 0.0f, 0.49f);

    // Wings
    b.AddBox({0.0f, 0.0f, -0.45f}, {halfS, 0.12f, s.meanChord * 0.46f}, {0.05f, 0.51f}, {0.95f, 0.63f});
    // Horizontal & vertical tail(s)
    b.AddBox({0.0f, 0.20f, L * 0.42f}, {halfS * 0.34f, 0.08f, 0.55f}, {0.10f, 0.79f}, {0.90f, 0.88f});
    if (type == AircraftType::Manta) {
        b.AddBox({-2.85f, 0.85f, L * 0.43f}, {0.09f, 1.05f, 0.68f}, {0.10f, 0.79f}, {0.90f, 0.88f});
        b.AddBox({ 2.85f, 0.85f, L * 0.43f}, {0.09f, 1.05f, 0.68f}, {0.10f, 0.79f}, {0.90f, 0.88f});
        b.AddBox({-3.15f, -0.10f, -1.6f}, {0.58f, 0.60f, 1.5f}, {0.05f, 0.91f}, {0.28f, 0.98f});
        b.AddBox({ 3.15f, -0.10f, -1.6f}, {0.58f, 0.60f, 1.5f}, {0.05f, 0.91f}, {0.28f, 0.98f});
    } else {
        b.AddBox({0.0f, 0.95f, L * 0.43f}, {0.09f, 0.92f, 0.62f}, {0.10f, 0.79f}, {0.90f, 0.88f});
    }
    model.lod1Mesh.ComputeBounds();
    model.lod1Mesh.ComputeTangents();
}

} // namespace

AircraftModelSet GenerateAircraftModel(AircraftType type) {
    AircraftModelSet model;
    if (type == AircraftType::Manta) {
        BuildMantaModel(model);
    } else {
        BuildKestrelOrViperModel(model, type);
    }
    BuildAircraftLOD1(model, type);
    return model;
}

// ============================================================================
// Continuous Terrain Chunk Meshes (High detail on Home/Harbor/EastHead/NorthIsland + Outer Islands)
// ============================================================================
std::vector<TerrainChunkMesh> GenerateTerrainChunks(const World& world) {
    std::vector<TerrainChunkMesh> chunks;

    auto BuildPatch = [&](float eastMin, float eastMax, float northMin, float northMax, int resX, int resZ) {
        TerrainChunkMesh chunk;
        MeshData& m = chunk.mesh;
        int stride = resX + 1;
        m.vertices.reserve(static_cast<size_t>((resX + 1) * (resZ + 1)));
        bool anyAboveDeep = false;

        for (int iz = 0; iz <= resZ; ++iz) {
            float tz = static_cast<float>(iz) / static_cast<float>(resZ);
            float north = Lerp(northMin, northMax, tz);
            float wz = -north;
            for (int ix = 0; ix <= resX; ++ix) {
                float tx = static_cast<float>(ix) / static_cast<float>(resX);
                float east = Lerp(eastMin, eastMax, tx);
                float wx = east;
                float wy = world.GetTerrainHeight(wx, wz);
                if (wy > -12.0f) anyAboveDeep = true;
                Vec3 norm = world.GetTerrainNormal(wx, wz);
                float road = world.GetRoadMask(wx, wz);

                // Encode biome hints cleanly in vertex color (shader also evaluates continuous altitude/slope/noise):
                // R = roadMask, G = apron/airfield grass smoothness, B = coastal moisture, A = height/420
                float grassSmooth = (std::fabs(east) < 350.0f && std::fabs(north) < 950.0f) ? 1.0f : 0.0f;
                float wetCoast = 1.0f - SmoothStep(-2.0f, 5.5f, wy);
                Vertex v;
                v.pos = {wx, wy, wz};
                v.normal = norm;
                v.tangent = {1.0f, 0.0f, 0.0f, 1.0f};
                v.uv = {wx * 0.025f, wz * 0.025f};
                v.color = {road, grassSmooth, wetCoast, Clamp(wy / 420.0f, -0.2f, 2.0f)};
                m.vertices.push_back(v);
            }
        }
        if (!anyAboveDeep) return; // Cull deep ocean-only terrain chunks completely!

        m.indices.reserve(static_cast<size_t>(resX * resZ * 6));
        for (int iz = 0; iz < resZ; ++iz) {
            for (int ix = 0; ix < resX; ++ix) {
                uint32_t a = static_cast<uint32_t>(iz * stride + ix);       // (x,   z)
                uint32_t b = a + 1;                                         // (x+dx,z)
                uint32_t c = a + static_cast<uint32_t>(stride);             // (x,   z-dz) (since north increases -> wz decreases!)
                uint32_t d = c + 1;
                // (b-a) = (+dx, 0, 0), (c-a) = (0, 0, -dz) => Cross(+X, -Z) = +Y UP (OUTWARD)!
                m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(c);
                m.indices.push_back(b); m.indices.push_back(d); m.indices.push_back(c);
            }
        }
        m.ComputeBounds();
        chunk.boundsMin = m.boundsMin;
        chunk.boundsMax = m.boundsMax;
        chunks.push_back(std::move(chunk));
    };

    // High-resolution chunks covering Home Island, Airfield, East Head, Harbor, and North Island:
    // East [-3000..+3000] x North [-2000..+8500] tiled in 1500x1500 m patches (48x48 verts -> ~31 m spacing!)
    for (float n0 = -2000.0f; n0 < 8500.0f; n0 += 1500.0f) {
        for (float e0 = -3000.0f; e0 < 3000.0f; e0 += 1500.0f) {
            // Extra-fine density on Home Airfield & East Head!
            bool heroZone = (e0 >= -1500.0f && e0 <= 1500.0f && n0 >= -2000.0f && n0 <= 2500.0f);
            int res = heroZone ? 64 : 44;
            BuildPatch(e0, e0 + 1500.0f, n0, n0 + 1500.0f, res, res);
        }
    }

    // Outer archipelago & distant mountain silhouettes ring: East [-18000..+18000] x North [-14000..+22000]
    // Skip inner core [-3000..3000] x [-2000..8500] already covered at high resolution!
    for (float n0 = -14000.0f; n0 < 22000.0f; n0 += 6000.0f) {
        for (float e0 = -18000.0f; e0 < 18000.0f; e0 += 6000.0f) {
            if (e0 >= -3000.0f && e0 + 6000.0f <= 3000.0f && n0 >= -2000.0f && n0 + 6000.0f <= 8500.0f) continue;
            // Overlap gently below sea level where inner meets outer
            if (e0 == -3000.0f || e0 == 3000.0f || n0 == -2000.0f || n0 == 4000.0f) {
                // Keep outer patches outside exact inner bounding box
            }
            float patchE0 = e0, patchE1 = e0 + 6000.0f;
            float patchN0 = n0, patchN1 = n0 + 6000.0f;
            // Skip patches wholly overlapping inner box
            bool overlapsInner = !(patchE1 <= -3000.0f || patchE0 >= 3000.0f || patchN1 <= -2000.0f || patchN0 >= 8500.0f);
            if (overlapsInner) continue;
            BuildPatch(patchE0, patchE1, patchN0, patchN1, 40, 40);
        }
    }

    // Also cover the transition bands right around North Island / Harbor margins (-9000..-3000, +3000..+9000, +8500..+14500)
    BuildPatch(-9000.0f, -3000.0f, -2000.0f,  8500.0f, 36, 48);
    BuildPatch( 3000.0f,  9000.0f, -2000.0f,  8500.0f, 36, 48);
    BuildPatch(-3000.0f,  3000.0f,  8500.0f, 14500.0f, 36, 36);
    BuildPatch(-3000.0f,  3000.0f, -8000.0f, -2000.0f, 36, 36);

    return chunks;
}

MeshData GenerateRunwayMesh(const World& world) {
    (void)world;
    MeshData m;
    // Subdivided flat strip at y = 18.025 m (cleanly above flat 18.0 m airfield plateau, zero Z-fighting!)
    constexpr int segX = 8;
    constexpr int segZ = 64;
    float y = kRunwayElevation + 0.025f;

    for (int iz = 0; iz <= segZ; ++iz) {
        float v = static_cast<float>(iz) / static_cast<float>(segZ);
        float north = Lerp(-kRunwayHalfLen, kRunwayHalfLen, v);
        for (int ix = 0; ix <= segX; ++ix) {
            float u = static_cast<float>(ix) / static_cast<float>(segX);
            float east = Lerp(-kRunwayHalfWidth, kRunwayHalfWidth, u);
            Vertex vert;
            vert.pos = {east, y, -north};
            vert.normal = {0.0f, 1.0f, 0.0f};
            vert.tangent = {1.0f, 0.0f, 0.0f, 1.0f};
            vert.uv = {u, v};
            vert.color = {1.0f, 1.0f, 1.0f, 1.0f};
            m.vertices.push_back(vert);
        }
    }
    int stride = segX + 1;
    for (int iz = 0; iz < segZ; ++iz) {
        for (int ix = 0; ix < segX; ++ix) {
            uint32_t a = static_cast<uint32_t>(iz * stride + ix);
            uint32_t b = a + 1;
            uint32_t c = a + static_cast<uint32_t>(stride);
            uint32_t d = c + 1;
            m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(c);
            m.indices.push_back(b); m.indices.push_back(d); m.indices.push_back(c);
        }
    }
    m.ComputeBounds();
    return m;
}

MeshData GenerateApronAndTaxiwaysMesh(const World& world) {
    (void)world;
    MeshData m;
    MeshBuilder b(m);
    float y = kRunwayElevation + 0.020f;
    Vec4 concrete{0.58f, 0.57f, 0.54f, 1.0f};

    auto AddSlab = [&](float e0, float e1, float n0, float n1) {
        Vec3 p0{e0, y, -n0}, p1{e1, y, -n0}, p2{e1, y, -n1}, p3{e0, y, -n1};
        float su = (e1 - e0) * 0.04f, sv = (n1 - n0) * 0.04f;
        b.AddQuadAuto(p0, p1, p2, p3, {0, 0}, {su, 0}, {su, sv}, {0, sv}, {0, 1, 0}, concrete);
    };

    // Main concrete apron in front of the 3 hangars & control tower
    AddSlab(-198.0f, -55.0f, -430.0f, 310.0f);
    // Three connecting taxiways joining apron cleanly to west runway edge
    AddSlab(-58.0f, -21.5f, -374.0f, -346.0f);
    AddSlab(-58.0f, -21.5f,  -14.0f,   14.0f);
    AddSlab(-58.0f, -21.5f,  246.0f,  274.0f);

    m.ComputeBounds();
    m.ComputeTangents();
    return m;
}

MeshData GenerateOceanGridMesh() {
    // Radial concentric rings out to 62 km horizon: dense near viewer (for wave displacement & crisp reflections),
    // exponentially spaced out to horizon so ocean never terminates abruptly!
    MeshData m;
    constexpr int rings = 96;
    constexpr int sectors = 96;
    constexpr float maxRadius = 62000.0f;

    // Center vertex
    m.vertices.push_back({{0, 0, 0}, {0, 1, 0}, {1, 0, 0, 1}, {0, 0}, {1, 1, 1, 1}});
    for (int r = 1; r <= rings; ++r) {
        float t = static_cast<float>(r) / static_cast<float>(rings);
        // Smooth exponential spacing: ~8 m inner ring, smoothly reaching 62,000 m at outer ring
        float rad = maxRadius * std::pow(t, 3.2f) + 6.0f * t;
        for (int s = 0; s <= sectors; ++s) {
            float ang = static_cast<float>(s) / static_cast<float>(sectors) * kTwoPi;
            float x = std::cos(ang) * rad;
            float z = std::sin(ang) * rad;
            m.vertices.push_back({{x, 0.0f, z}, {0, 1, 0}, {1, 0, 0, 1}, {t, ang / kTwoPi}, {1, 1, 1, 1}});
        }
    }

    int stride = sectors + 1;
    // Inner fan
    for (int s = 0; s < sectors; ++s) {
        uint32_t a = 0;
        uint32_t b = 1 + static_cast<uint32_t>(s);
        uint32_t c = 1 + static_cast<uint32_t>(s + 1);
        // ang=0 -> +X, ang=+pi/2 -> +Z => Cross(+Z, +X) = +Y UP -> (0, c, b)!
        m.indices.push_back(a); m.indices.push_back(c); m.indices.push_back(b);
    }
    for (int r = 1; r < rings; ++r) {
        uint32_t row0 = 1 + static_cast<uint32_t>((r - 1) * stride);
        uint32_t row1 = row0 + static_cast<uint32_t>(stride);
        for (int s = 0; s < sectors; ++s) {
            uint32_t a = row0 + static_cast<uint32_t>(s);
            uint32_t b = a + 1;
            uint32_t c = row1 + static_cast<uint32_t>(s);
            uint32_t d = c + 1;
            m.indices.push_back(a); m.indices.push_back(b); m.indices.push_back(c);
            m.indices.push_back(b); m.indices.push_back(d); m.indices.push_back(c);
        }
    }
    m.ComputeBounds();
    return m;
}

MeshData GeneratePropMesh(PropKind kind) {
    MeshData m;
    MeshBuilder b(m);

    switch (kind) {
        case PropKind::Hangar: {
            // Iconic curved-roof Quonset / arch hangar (normalized to unit scale, scaled by prop.scale={32,11.5,38})
            Vec4 wallCol{0.62f, 0.64f, 0.62f, 1.0f};
            Vec4 roofCol{0.44f, 0.48f, 0.50f, 1.0f};
            Vec4 doorCol{0.20f, 0.22f, 0.24f, 1.0f};
            // Side vertical walls + curved barrel arch roof
            constexpr int archSegs = 12;
            float wallH = 0.42f;
            float archR = 0.50f;
            // Side walls
            b.AddBox({-0.48f, wallH * 0.5f, 0.0f}, {0.02f, wallH * 0.5f, 0.50f}, {0, 0}, {2, 1}, wallCol);
            b.AddBox({ 0.48f, wallH * 0.5f, 0.0f}, {0.02f, wallH * 0.5f, 0.50f}, {0, 0}, {2, 1}, wallCol);
            // Barrel roof extruded along Z in [-0.5, +0.5]
            for (int i = 0; i < archSegs; ++i) {
                float a0 = static_cast<float>(i) / archSegs * kPi;
                float a1 = static_cast<float>(i + 1) / archSegs * kPi;
                Vec3 p0{std::cos(a0) * archR, wallH + std::sin(a0) * (1.0f - wallH), -0.50f};
                Vec3 p1{std::cos(a1) * archR, wallH + std::sin(a1) * (1.0f - wallH), -0.50f};
                Vec3 p2{p1.x, p1.y, 0.50f};
                Vec3 p3{p0.x, p0.y, 0.50f};
                Vec3 n = Normalize({std::cos(0.5f * (a0 + a1)), std::sin(0.5f * (a0 + a1)), 0.0f});
                b.AddQuadAuto(p0, p1, p2, p3, {0, 0}, {1, 0}, {1, 3}, {0, 3}, n, roofCol);
            }
            // Front & rear gable walls + dark recessed hangar sliding doors
            b.AddBox({0.0f, 0.44f, -0.49f}, {0.48f, 0.44f, 0.02f}, {0, 0}, {2, 2}, wallCol);
            b.AddBox({0.0f, 0.44f,  0.49f}, {0.48f, 0.44f, 0.02f}, {0, 0}, {2, 2}, wallCol);
            b.AddBox({0.0f, 0.28f, -0.51f}, {0.36f, 0.28f, 0.015f}, {0, 0}, {2, 1}, doorCol);
            b.AddBox({0.0f, 0.28f,  0.51f}, {0.36f, 0.28f, 0.015f}, {0, 0}, {2, 1}, doorCol);
            break;
        }
        case PropKind::ControlTower: {
            // Tapered white concrete tower + observation catwalk + angled dark-tinted glass cab + red/white roof & mast!
            Vec4 conc{0.82f, 0.80f, 0.75f, 1.0f};
            Vec4 cabGlass{0.16f, 0.26f, 0.34f, 1.0f};
            Vec4 roofRed{0.68f, 0.20f, 0.16f, 1.0f};
            b.AddBox({0, 0.34f, 0}, {0.38f, 0.34f, 0.38f}, {0, 0}, {2, 2}, conc);
            // Catwalk balcony
            b.AddBox({0, 0.70f, 0}, {0.52f, 0.04f, 0.52f}, {0, 0}, {2, 1}, {0.45f, 0.45f, 0.46f, 1.0f});
            // Glass observation cab + corner mullions
            b.AddBox({0, 0.82f, 0}, {0.36f, 0.10f, 0.36f}, {0, 0}, {1, 1}, cabGlass);
            // Overhanging roof + antenna mast
            b.AddBox({0, 0.94f, 0}, {0.48f, 0.03f, 0.48f}, {0, 0}, {2, 2}, roofRed);
            b.AddFrustumY({0, 0.96f, 0}, 0.025f, 0.012f, 0.32f, 6, {0, 0}, {1, 1}, {0.85f, 0.85f, 0.85f, 1.0f});
            break;
        }
        case PropKind::Lighthouse: {
            // Iconic East Head white coastal lighthouse with TWO vivid red horizontal bands + lantern gallery + glowing beacon!
            // Proud 36 m silhouette clearly visible from Runway 36 (2.4 km away) and across the coastal channel!
            Vec4 white{0.96f, 0.95f, 0.92f, 1.0f};
            Vec4 red{0.86f, 0.12f, 0.10f, 1.0f};
            Vec4 darkIron{0.16f, 0.17f, 0.19f, 1.0f};
            Vec4 beaconGlow{1.0f, 0.92f, 0.58f, 1.0f};

            // Stone plinth foundation
            b.AddFrustumY({0, -2.5f, 0}, 6.2f, 5.2f, 5.0f, 16, {0, 0}, {4, 1}, {0.52f, 0.50f, 0.48f, 1.0f});
            // Stacked tower bands: White -> Red Band 1 -> White -> Red Band 2 -> White
            b.AddFrustumY({0,  2.5f, 0}, 4.9f, 4.40f, 6.2f, 20, {0, 0}, {4, 2}, white);
            b.AddFrustumY({0,  8.7f, 0}, 4.40f, 3.95f, 5.6f, 20, {0, 0}, {4, 2}, red);   // Red Band 1
            b.AddFrustumY({0, 14.3f, 0}, 3.95f, 3.50f, 6.0f, 20, {0, 0}, {4, 2}, white);
            b.AddFrustumY({0, 20.3f, 0}, 3.50f, 3.10f, 5.4f, 20, {0, 0}, {4, 2}, red);   // Red Band 2
            b.AddFrustumY({0, 25.7f, 0}, 3.10f, 2.80f, 4.0f, 20, {0, 0}, {4, 1}, white);
            // Gallery deck & iron railing
            b.AddFrustumY({0, 29.7f, 0}, 3.95f, 4.05f, 0.85f, 20, {0, 0}, {4, 1}, darkIron);
            // Warm glowing lantern room + red cupola dome + finial
            b.AddFrustumY({0, 30.55f, 0}, 2.45f, 2.45f, 3.30f, 16, {0, 0}, {2, 1}, beaconGlow);
            b.AddFrustumY({0, 33.85f, 0}, 2.80f, 0.40f, 2.75f, 16, {0, 0}, {2, 1}, red);
            b.AddFrustumY({0, 36.60f, 0}, 0.16f, 0.06f, 2.00f, 8, {0, 0}, {1, 1}, darkIron);
            break;
        }
        case PropKind::KeepersHouse: {
            Vec4 wall{0.92f, 0.90f, 0.85f, 1.0f};
            Vec4 roof{0.58f, 0.24f, 0.18f, 1.0f};
            b.AddBox({0, 2.4f, 0}, {6.2f, 2.6f, 4.2f}, {0, 0}, {3, 1}, wall);
            // Pitched roof
            Quat qL = Quat::FromAxisAngle({1, 0, 0},  28.0f * kDegToRad);
            Quat qR = Quat::FromAxisAngle({1, 0, 0}, -28.0f * kDegToRad);
            b.AddBox({0, 5.7f, -2.1f}, {6.6f, 0.18f, 2.65f}, {0, 0}, {3, 2}, roof, qL);
            b.AddBox({0, 5.7f,  2.1f}, {6.6f, 0.18f, 2.65f}, {0, 0}, {3, 2}, roof, qR);
            b.AddBox({3.6f, 6.6f, 0.6f}, {0.65f, 1.4f, 0.65f}, {0, 0}, {1, 1}, {0.48f, 0.45f, 0.42f, 1.0f});
            break;
        }
        case PropKind::WindsockPole: {
            // Red-and-white striped pole (8.5 m tall); animated windsock cloth rendered separately!
            b.AddFrustumY({0, 0.0f, 0}, 0.14f, 0.11f, 4.2f, 8, {0, 0}, {1, 2}, {0.88f, 0.88f, 0.86f, 1.0f});
            b.AddFrustumY({0, 4.2f, 0}, 0.11f, 0.08f, 4.3f, 8, {0, 0}, {1, 2}, {0.82f, 0.22f, 0.16f, 1.0f});
            break;
        }
        case PropKind::FuelDrumCluster: {
            Vec4 redDrum{0.68f, 0.22f, 0.18f, 1.0f};
            Vec4 oliveDrum{0.30f, 0.36f, 0.26f, 1.0f};
            b.AddFrustumY({-0.65f, 0, -0.40f}, 0.34f, 0.34f, 1.05f, 10, {0, 0}, {1, 1}, redDrum);
            b.AddFrustumY({ 0.15f, 0, -0.35f}, 0.34f, 0.34f, 1.05f, 10, {0, 0}, {1, 1}, oliveDrum);
            b.AddFrustumY({ 0.90f, 0,  0.10f}, 0.34f, 0.34f, 1.05f, 10, {0, 0}, {1, 1}, redDrum);
            b.AddFrustumY({-0.25f, 0,  0.48f}, 0.34f, 0.34f, 1.05f, 10, {0, 0}, {1, 1}, oliveDrum);
            break;
        }
        case PropKind::ServiceTruck: {
            Vec4 body{0.44f, 0.48f, 0.38f, 1.0f};
            Vec4 tank{0.62f, 0.62f, 0.58f, 1.0f};
            Vec4 tire{0.10f, 0.10f, 0.11f, 1.0f};
            // Chassis + cab + cylindrical fuel bowser tank + 4 wheels
            b.AddBox({0, 0.72f, 0.0f},  {1.15f, 0.24f, 3.10f}, {0, 0}, {2, 1}, body);
            b.AddBox({0, 1.55f, -1.85f},{1.05f, 0.72f, 0.95f}, {0, 0}, {1, 1}, body);
            Quat qT = Quat::FromAxisAngle({1, 0, 0}, kHalfPi);
            b.AddFrustumY({0, 1.68f, 2.65f}, 0.85f, 0.85f, 3.60f, 12, {0, 0}, {2, 2}, tank, true, true, qT);
            Quat qW = Quat::FromAxisAngle({0, 0, 1}, kHalfPi);
            for (float sx : {-1.12f, 1.12f}) {
                for (float sz : {-2.0f, 1.6f}) {
                    b.AddFrustumY({sx + (sx > 0 ? 0.18f : -0.18f), 0.46f, sz}, 0.46f, 0.46f, 0.36f, 10, {0, 0}, {1, 1}, tire, true, true, qW);
                }
            }
            break;
        }
        case PropKind::FenceSegment: {
            Vec4 post{0.42f, 0.40f, 0.36f, 1.0f};
            for (float z : {-0.48f, -0.16f, 0.16f, 0.48f}) {
                b.AddBox({0, 1.0f, z}, {0.10f, 1.1f, 0.008f}, {0, 0}, {1, 1}, post);
            }
            b.AddBox({0, 1.55f, 0}, {0.06f, 0.08f, 0.50f}, {0, 0}, {1, 4}, post);
            b.AddBox({0, 0.85f, 0}, {0.06f, 0.08f, 0.50f}, {0, 0}, {1, 4}, post);
            break;
        }
        case PropKind::BreakwaterWall: {
            // Sloped heavy stone breakwater jetty
            b.AddBox({0, 0.45f, 0}, {0.50f, 0.55f, 0.50f}, {0, 0}, {6, 2}, {0.54f, 0.52f, 0.48f, 1.0f});
            b.AddBox({0, 1.02f, 0}, {0.34f, 0.12f, 0.49f}, {0, 0}, {6, 1}, {0.62f, 0.60f, 0.56f, 1.0f});
            break;
        }
        case PropKind::Pier: {
            b.AddBox({0, 0.85f, 0}, {0.50f, 0.16f, 0.50f}, {0, 0}, {4, 10}, {0.55f, 0.52f, 0.47f, 1.0f});
            for (int i = -4; i <= 4; ++i) {
                float z = static_cast<float>(i) * 0.11f;
                b.AddBox({-0.42f, 0.38f, z}, {0.06f, 0.46f, 0.025f}, {0, 0}, {1, 1}, {0.32f, 0.28f, 0.24f, 1.0f});
                b.AddBox({ 0.42f, 0.38f, z}, {0.06f, 0.46f, 0.025f}, {0, 0}, {1, 1}, {0.32f, 0.28f, 0.24f, 1.0f});
            }
            break;
        }
        case PropKind::Warehouse: {
            Vec4 wall{0.62f, 0.58f, 0.54f, 1.0f};
            Vec4 roof{0.34f, 0.36f, 0.38f, 1.0f};
            b.AddBox({0, 0.42f, 0}, {0.50f, 0.46f, 0.50f}, {0, 0}, {3, 2}, wall);
            Quat qL = Quat::FromAxisAngle({0, 0, 1},  20.0f * kDegToRad);
            Quat qR = Quat::FromAxisAngle({0, 0, 1}, -20.0f * kDegToRad);
            b.AddBox({-0.26f, 0.96f, 0}, {0.30f, 0.03f, 0.52f}, {0, 0}, {2, 3}, roof, qL);
            b.AddBox({ 0.26f, 0.96f, 0}, {0.30f, 0.03f, 0.52f}, {0, 0}, {2, 3}, roof, qR);
            break;
        }
        case PropKind::HarborCrane: {
            Vec4 steel{0.64f, 0.36f, 0.24f, 1.0f};
            Vec4 cab{0.28f, 0.30f, 0.32f, 1.0f};
            // Portal legs
            b.AddBox({-3.5f, 4.5f, -3.5f}, {0.45f, 4.8f, 0.45f}, {0, 0}, {1, 3}, steel);
            b.AddBox({ 3.5f, 4.5f, -3.5f}, {0.45f, 4.8f, 0.45f}, {0, 0}, {1, 3}, steel);
            b.AddBox({-3.5f, 4.5f,  3.5f}, {0.45f, 4.8f, 0.45f}, {0, 0}, {1, 3}, steel);
            b.AddBox({ 3.5f, 4.5f,  3.5f}, {0.45f, 4.8f, 0.45f}, {0, 0}, {1, 3}, steel);
            // Turntable platform & machinery house
            b.AddBox({0, 9.6f, 0}, {4.2f, 0.7f, 4.2f}, {0, 0}, {2, 1}, steel);
            b.AddBox({0, 12.2f, 0.6f}, {2.4f, 2.0f, 3.0f}, {0, 0}, {1, 1}, cab);
            // Long angled jib boom
            Quat qBoom = Quat::FromAxisAngle({1, 0, 0}, -40.0f * kDegToRad);
            b.AddBox({0, 18.8f, -8.5f}, {0.65f, 0.65f, 11.5f}, {0, 0}, {1, 6}, steel, qBoom);
            break;
        }
        case PropKind::CargoShip: {
            // Large 112 m moored coastal freighter: dark steel hull, red waterline, hatches, white bridge, funnel & derricks!
            Vec4 hullDark{0.18f, 0.20f, 0.23f, 1.0f};
            Vec4 hullRed{0.58f, 0.16f, 0.13f, 1.0f};
            Vec4 deckGray{0.34f, 0.36f, 0.38f, 1.0f};
            Vec4 superWhite{0.88f, 0.87f, 0.83f, 1.0f};
            Vec4 funnelCol{0.76f, 0.52f, 0.14f, 1.0f};

            // Red anti-fouling lower hull
            b.AddBox({0, 0.4f, 0}, {8.8f, 2.2f, 48.0f}, {0, 0}, {4, 1}, hullRed);
            // Main freeboard hull
            b.AddBox({0, 4.6f, 0}, {9.2f, 3.2f, 50.0f}, {0, 0}, {6, 2}, hullDark);
            // Tapered bow prow (-Z) & stern (+Z)
            b.AddBox({0, 5.2f, -52.5f}, {4.6f, 3.4f, 5.5f}, {0, 0}, {2, 2}, hullDark);
            b.AddBox({0, 4.6f,  52.0f}, {6.4f, 3.0f, 4.5f}, {0, 0}, {2, 2}, hullDark);
            // Forecastle deck & cargo hatch coamings
            b.AddBox({0, 8.2f, -44.0f}, {8.2f, 1.1f, 11.0f}, {0, 0}, {3, 2}, deckGray);
            b.AddBox({0, 8.6f, -26.0f}, {5.2f, 0.9f, 7.5f}, {0, 0}, {2, 2}, {0.42f, 0.34f, 0.26f, 1.0f});
            b.AddBox({0, 8.6f,  24.0f}, {5.2f, 0.9f, 7.5f}, {0, 0}, {2, 2}, {0.42f, 0.34f, 0.26f, 1.0f});
            // Midship white bridge superstructure (3 tiers)
            b.AddBox({0, 10.6f,  0.0f}, {8.2f, 2.8f, 13.5f}, {0, 0}, {4, 2}, superWhite);
            b.AddBox({0, 14.8f, -2.5f}, {6.8f, 1.8f,  7.5f}, {0, 0}, {3, 1}, superWhite);
            b.AddBox({0, 17.5f, -3.5f}, {7.8f, 1.2f,  3.2f}, {0, 0}, {3, 1}, superWhite);
            // Smoke funnel with dark top band
            b.AddFrustumY({0, 16.0f, 4.2f}, 2.1f, 1.8f, 7.2f, 14, {0, 0}, {2, 2}, funnelCol);
            b.AddFrustumY({0, 23.2f, 4.2f}, 1.8f, 1.75f, 1.8f, 14, {0, 0}, {2, 1}, hullDark);
            // Cargo masts & angled derrick booms
            b.AddFrustumY({0, 8.0f, -18.0f}, 0.45f, 0.28f, 18.5f, 8, {0, 0}, {1, 4}, superWhite);
            b.AddFrustumY({0, 8.0f,  17.0f}, 0.45f, 0.28f, 18.5f, 8, {0, 0}, {1, 4}, superWhite);
            Quat qD = Quat::FromAxisAngle({1, 0, 0}, 35.0f * kDegToRad);
            b.AddFrustumY({-1.5f, 10.5f, -18.0f}, 0.20f, 0.14f, 13.0f, 6, {0, 0}, {1, 3}, {0.48f, 0.44f, 0.36f, 1.0f}, true, true, qD);
            b.AddFrustumY({ 1.5f, 10.5f,  17.0f}, 0.20f, 0.14f, 13.0f, 6, {0, 0}, {1, 3}, {0.48f, 0.44f, 0.36f, 1.0f}, true, true, qD);
            break;
        }
        case PropKind::FishingBoat: {
            b.AddBox({0, 0.65f, 0}, {2.4f, 1.15f, 7.2f}, {0, 0}, {2, 1}, {0.82f, 0.80f, 0.76f, 1.0f});
            b.AddBox({0, 2.35f, 1.4f}, {1.6f, 1.35f, 2.2f}, {0, 0}, {1, 1}, {0.90f, 0.88f, 0.84f, 1.0f});
            b.AddFrustumY({0, 1.8f, -2.6f}, 0.14f, 0.08f, 6.2f, 6, {0, 0}, {1, 2}, {0.44f, 0.34f, 0.24f, 1.0f});
            break;
        }
        case PropKind::VillageHouse: {
            Vec4 wall{0.86f, 0.83f, 0.76f, 1.0f};
            Vec4 roof{0.52f, 0.26f, 0.20f, 1.0f};
            b.AddBox({0, 2.4f, 0}, {4.6f, 2.6f, 3.8f}, {0, 0}, {2, 1}, wall);
            Quat qL = Quat::FromAxisAngle({1, 0, 0},  32.0f * kDegToRad);
            Quat qR = Quat::FromAxisAngle({1, 0, 0}, -32.0f * kDegToRad);
            b.AddBox({0, 5.7f, -1.9f}, {5.0f, 0.16f, 2.4f}, {0, 0}, {2, 2}, roof, qL);
            b.AddBox({0, 5.7f,  1.9f}, {5.0f, 0.16f, 2.4f}, {0, 0}, {2, 2}, roof, qR);
            break;
        }
        case PropKind::ChurchSteeple: {
            Vec4 stone{0.80f, 0.78f, 0.72f, 1.0f};
            Vec4 slate{0.28f, 0.31f, 0.35f, 1.0f};
            b.AddBox({0, 4.2f, 2.5f}, {5.8f, 4.5f, 9.0f}, {0, 0}, {3, 2}, stone);
            b.AddBox({0, 9.0f, -6.5f}, {3.0f, 9.2f, 3.0f}, {0, 0}, {2, 4}, stone);
            b.AddFrustumY({0, 18.2f, -6.5f}, 2.9f, 0.12f, 9.5f, 4, {0, 0}, {2, 3}, slate);
            break;
        }
        case PropKind::StoneWall: {
            b.AddBox({0, 0.55f, 0}, {0.50f, 0.75f, 0.50f}, {0, 0}, {1, 8}, {0.56f, 0.54f, 0.50f, 1.0f});
            break;
        }
        case PropKind::TreePine: {
            Vec4 trunk{0.30f, 0.22f, 0.16f, 1.0f};
            Vec4 foliage1{0.16f, 0.27f, 0.14f, 1.0f};
            Vec4 foliage2{0.19f, 0.32f, 0.16f, 1.0f};
            b.AddFrustumY({0, -0.5f, 0}, 0.52f, 0.30f, 4.5f, 6, {0, 0}, {1, 2}, trunk);
            b.AddFrustumY({0, 3.0f, 0}, 3.6f, 0.6f, 5.2f, 7, {0, 0}, {2, 2}, foliage1);
            b.AddFrustumY({0, 6.2f, 0}, 2.8f, 0.4f, 4.8f, 7, {0, 0}, {2, 2}, foliage2);
            b.AddFrustumY({0, 9.2f, 0}, 1.9f, 0.1f, 3.8f, 7, {0, 0}, {2, 2}, foliage1);
            break;
        }
        case PropKind::TreeBroadleaf: {
            // Layered organic irregular coastal-oak crown clusters (no round lollipop spheres!)
            Vec4 trunk{0.28f, 0.21f, 0.15f, 1.0f};
            Vec4 crownDeep{0.14f, 0.23f, 0.10f, 1.0f};
            Vec4 crownMid {0.19f, 0.29f, 0.12f, 1.0f};
            Vec4 crownTop {0.24f, 0.34f, 0.14f, 1.0f};
            b.AddFrustumY({0, -0.5f, 0}, 0.52f, 0.34f, 4.8f, 6, {0, 0}, {1, 2}, trunk);
            b.AddFrustumY({ 0.0f, 4.0f,  0.0f}, 3.4f, 2.5f, 3.0f, 7, {0, 0}, {2, 2}, crownDeep);
            b.AddFrustumY({ 1.5f, 5.2f,  0.9f}, 2.5f, 1.4f, 2.6f, 6, {0, 0}, {2, 2}, crownMid);
            b.AddFrustumY({-1.4f, 5.4f, -0.8f}, 2.6f, 1.5f, 2.8f, 6, {0, 0}, {2, 2}, crownMid);
            b.AddFrustumY({-0.3f, 6.8f,  0.6f}, 2.2f, 0.7f, 2.4f, 6, {0, 0}, {2, 2}, crownTop);
            break;
        }
        case PropKind::RockBoulder: {
            b.AddSphere({0, 0.25f, 0}, {0.55f, 0.50f, 0.50f}, 7, 5, {0, 0}, {2, 2}, {0.50f, 0.48f, 0.45f, 1.0f});
            break;
        }
    }

    m.ComputeBounds();
    m.ComputeTangents();
    return m;
}

MeshData GenerateWindsockClothMesh() {
    MeshData m;
    MeshBuilder b(m);
    // Tapered alternating orange-red & white fabric cone stretching along +Z (south wind!) from pivot (0, 0, 0)
    Quat qZ = Quat::FromAxisAngle({1, 0, 0}, kHalfPi);
    Vec4 orange{0.94f, 0.34f, 0.10f, 1.0f};
    Vec4 white{0.94f, 0.93f, 0.88f, 1.0f};
    b.AddFrustumY({0, 0, 0.7f}, 0.42f, 0.35f, 0.7f, 10, {0, 0}, {1, 1}, orange, false, false, qZ);
    b.AddFrustumY({0, 0, 1.4f}, 0.35f, 0.29f, 0.7f, 10, {0, 0}, {1, 1}, white,  false, false, qZ);
    b.AddFrustumY({0, 0, 2.1f}, 0.29f, 0.24f, 0.7f, 10, {0, 0}, {1, 1}, orange, false, false, qZ);
    b.AddFrustumY({0, 0, 2.8f}, 0.24f, 0.19f, 0.7f, 10, {0, 0}, {1, 1}, white,  false, false, qZ);
    b.AddFrustumY({0, 0, 3.5f}, 0.19f, 0.15f, 0.7f, 10, {0, 0}, {1, 1}, orange, false, false, qZ);
    m.ComputeBounds();
    m.ComputeTangents();
    return m;
}

MeshData GenerateDebrisMesh(DebrisShape shape) {
    MeshData m;
    MeshBuilder b(m);
    switch (shape) {
        case DebrisShape::EngineBlock: {
            Quat q = Quat::FromAxisAngle({1, 0, 0}, kHalfPi);
            b.AddFrustumY({0, 0, 0.6f}, 0.50f, 0.48f, 1.2f, 10, {0.38f, 0.91f}, {0.62f, 0.98f}, {0.22f, 0.21f, 0.20f, 1.0f}, true, true, q);
            b.AddBox({0, 0.32f, 0}, {0.58f, 0.18f, 0.48f}, {0.38f, 0.91f}, {0.62f, 0.98f}, {0.16f, 0.14f, 0.13f, 1.0f});
            break;
        }
        case DebrisShape::CowlingPanel: {
            b.AddBox({0, 0, 0}, {0.55f, 0.06f, 0.72f}, {0.06f, 0.15f}, {0.24f, 0.35f}, {0.72f, 0.74f, 0.76f, 1.0f});
            break;
        }
        case DebrisShape::PropPart: {
            b.AddFrustumY({0, 0, 0}, 0.18f, 0.14f, 0.28f, 8, {0.06f, 0.91f}, {0.26f, 0.98f}, {0.72f, 0.62f, 0.20f, 1.0f});
            b.AddBox({0, 0.55f, 0}, {0.10f, 0.55f, 0.02f}, {0.40f, 0.92f}, {0.58f, 0.98f}, {0.12f, 0.12f, 0.12f, 1.0f});
            b.AddBox({0.45f, -0.25f, 0}, {0.45f, 0.09f, 0.02f}, {0.40f, 0.92f}, {0.58f, 0.98f}, {0.12f, 0.12f, 0.12f, 1.0f});
            break;
        }
        case DebrisShape::SpentCasing: {
            b.AddBox({0, 0, 0}, {0.5f, 0.5f, 0.5f}, {0.06f, 0.92f}, {0.26f, 0.98f}, {0.92f, 0.74f, 0.28f, 1.0f});
            break;
        }
        default: { // MetalShard
            b.AddBox({0, 0, 0}, {0.5f, 0.5f, 0.5f}, {0.25f, 0.25f}, {0.45f, 0.45f}, {0.42f, 0.44f, 0.46f, 1.0f});
            break;
        }
    }
    m.ComputeBounds();
    m.ComputeTangents();
    return m;
}

} // namespace bw
