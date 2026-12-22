// BREAKWATER - procedural mesh construction primitives.
#include "render/mesh.h"

#include <unordered_map>

namespace bw {

void MeshBuilder::setTransform(const Mat4& m) {
    transform = m;
    // A negative determinant of the linear part means the transform mirrors: reverse the winding.
    Vec3 x = m.axisX(), y = m.axisY(), z = m.axisZ();
    flipWinding = dot(cross(x, y), z) < 0.0f;
}

uint32_t MeshBuilder::addVertex(Vec3 p, Vec3 n, Vec2 texcoord) {
    Vec3 wp = transformPoint(transform, p);
    Vec3 wn = normalizeOr(transformDir(transform, n), Vec3{0.0f, 1.0f, 0.0f});
    if (flipWinding) {
        // For mirroring transforms the direction transform already mirrors the normal correctly.
    }
    Vertex v{wp.x, wp.y, wp.z, wn.x, wn.y, wn.z, texcoord.x, texcoord.y, color, part};
    mesh.vertices.push_back(v);
    return static_cast<uint32_t>(mesh.vertices.size() - 1);
}

void MeshBuilder::addTriangle(uint32_t a, uint32_t b, uint32_t c) {
    mesh.indices.push_back(a);
    if (flipWinding) {
        mesh.indices.push_back(c);
        mesh.indices.push_back(b);
    } else {
        mesh.indices.push_back(b);
        mesh.indices.push_back(c);
    }
}

void MeshBuilder::tri(Vec3 a, Vec3 b, Vec3 c) {
    Vec3 n = normalizeOr(cross(b - a, c - a), Vec3{0.0f, 1.0f, 0.0f});
    uint32_t i0 = addVertex(a, n, uv), i1 = addVertex(b, n, uv), i2 = addVertex(c, n, uv);
    addTriangle(i0, i1, i2);
}

void MeshBuilder::quad(Vec3 a, Vec3 b, Vec3 c, Vec3 d) { quadUv(a, b, c, d, uv, uv, uv, uv); }

void MeshBuilder::quadUv(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec2 ta, Vec2 tb, Vec2 tc, Vec2 td) {
    Vec3 n = normalizeOr(cross(b - a, d - a) + cross(d - c, b - c), Vec3{0.0f, 1.0f, 0.0f});
    uint32_t i0 = addVertex(a, n, ta), i1 = addVertex(b, n, tb), i2 = addVertex(c, n, tc), i3 = addVertex(d, n, td);
    addTriangle(i0, i1, i2);
    addTriangle(i0, i2, i3);
}

void MeshBuilder::box(Vec3 c, Vec3 h) {
    Vec3 p[8];
    for (int i = 0; i < 8; ++i) p[i] = c + Vec3{(i & 1) ? h.x : -h.x, (i & 2) ? h.y : -h.y, (i & 4) ? h.z : -h.z};
    quad(p[4], p[5], p[7], p[6]); // +Z
    quad(p[1], p[0], p[2], p[3]); // -Z
    quad(p[5], p[1], p[3], p[7]); // +X
    quad(p[0], p[4], p[6], p[2]); // -X
    quad(p[6], p[7], p[3], p[2]); // +Y
    quad(p[0], p[1], p[5], p[4]); // -Y
}

void MeshBuilder::boxMapped(Vec3 c, Vec3 h, bool top, bool bottom) {
    Vec3 p[8];
    for (int i = 0; i < 8; ++i) p[i] = c + Vec3{(i & 1) ? h.x : -h.x, (i & 2) ? h.y : -h.y, (i & 4) ? h.z : -h.z};
    float w = 2.0f * h.x, d = 2.0f * h.z, t = 2.0f * h.y;
    quadUv(p[4], p[5], p[7], p[6], {0, 0}, {w, 0}, {w, t}, {0, t});
    quadUv(p[1], p[0], p[2], p[3], {0, 0}, {w, 0}, {w, t}, {0, t});
    quadUv(p[5], p[1], p[3], p[7], {0, 0}, {d, 0}, {d, t}, {0, t});
    quadUv(p[0], p[4], p[6], p[2], {0, 0}, {d, 0}, {d, t}, {0, t});
    if (top) quadUv(p[6], p[7], p[3], p[2], {0, 0}, {w, 0}, {w, d}, {0, d});
    if (bottom) quadUv(p[0], p[1], p[5], p[4], {0, 0}, {w, 0}, {w, d}, {0, d});
}

void MeshBuilder::cylinder(Vec3 a, Vec3 b, float ra, float rb, int segments, bool capA, bool capB) {
    Vec3 axis = normalizeOr(b - a, Vec3{0.0f, 1.0f, 0.0f});
    Vec3 e0 = anyPerpendicular(axis);
    Vec3 e1 = cross(axis, e0);
    float len = length(b - a);
    float slope = (ra - rb) / maxf(len, 1e-5f);
    uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    for (int i = 0; i <= segments; ++i) {
        float ang = kTwoPi * static_cast<float>(i) / static_cast<float>(segments);
        Vec3 r = e0 * std::cos(ang) + e1 * std::sin(ang);
        Vec3 n = normalize(r + axis * slope);
        addVertex(a + r * ra, n, uv);
        addVertex(b + r * rb, n, uv);
    }
    for (int i = 0; i < segments; ++i) {
        uint32_t i0 = base + static_cast<uint32_t>(i) * 2;
        addTriangle(i0, i0 + 2, i0 + 3);
        addTriangle(i0, i0 + 3, i0 + 1);
    }
    for (int cap = 0; cap < 2; ++cap) {
        if (!(cap == 0 ? capA : capB)) continue;
        Vec3 center = cap == 0 ? a : b;
        float radius = cap == 0 ? ra : rb;
        Vec3 n = cap == 0 ? -axis : axis;
        uint32_t ci = addVertex(center, n, uv);
        uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
        for (int i = 0; i <= segments; ++i) {
            float ang = kTwoPi * static_cast<float>(i) / static_cast<float>(segments);
            addVertex(center + (e0 * std::cos(ang) + e1 * std::sin(ang)) * radius, n, uv);
        }
        for (int i = 0; i < segments; ++i) {
            uint32_t p0 = first + static_cast<uint32_t>(i), p1 = p0 + 1;
            if (cap == 0) addTriangle(ci, p1, p0);
            else addTriangle(ci, p0, p1);
        }
    }
}

void MeshBuilder::ellipsoid(Vec3 center, Vec3 radii, int rings, int segments) {
    uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    for (int r = 0; r <= rings; ++r) {
        float phi = kPi * static_cast<float>(r) / static_cast<float>(rings);
        float y = std::cos(phi), s = std::sin(phi);
        for (int i = 0; i <= segments; ++i) {
            float th = kTwoPi * static_cast<float>(i) / static_cast<float>(segments);
            Vec3 d{s * std::cos(th), y, s * std::sin(th)};
            Vec3 n = normalize(Vec3{d.x / radii.x, d.y / radii.y, d.z / radii.z});
            addVertex(center + d * radii, n, uv);
        }
    }
    uint32_t stride = static_cast<uint32_t>(segments + 1);
    for (int r = 0; r < rings; ++r) {
        for (int i = 0; i < segments; ++i) {
            uint32_t i0 = base + static_cast<uint32_t>(r) * stride + static_cast<uint32_t>(i);
            uint32_t i1 = i0 + stride;
            addTriangle(i0, i0 + 1, i1 + 1);
            addTriangle(i0, i1 + 1, i1);
        }
    }
}

void MeshBuilder::lathe(Vec3 origin, Vec3 axis, const Vec2* profile, int count, int segments, bool smoothProfile) {
    Vec3 ax = normalizeOr(axis, Vec3{0.0f, 0.0f, 1.0f});
    Vec3 e0 = anyPerpendicular(ax);
    Vec3 e1 = cross(ax, e0);
    auto emit = [&](int k, Vec2 slopeDir, uint32_t& first) {
        first = static_cast<uint32_t>(mesh.vertices.size());
        for (int i = 0; i <= segments; ++i) {
            float ang = kTwoPi * static_cast<float>(i) / static_cast<float>(segments);
            Vec3 r = e0 * std::cos(ang) + e1 * std::sin(ang);
            // Profile tangent (dz, dr) -> outward normal (dr along -axis, dz along r).
            Vec3 n = normalizeOr(r * slopeDir.x - ax * slopeDir.y, r);
            addVertex(origin + ax * profile[k].x + r * profile[k].y, n, uv);
        }
    };
    for (int k = 0; k + 1 < count; ++k) {
        Vec2 d0 = profile[k + 1] - profile[k];
        Vec2 t0 = d0, t1 = d0;
        if (smoothProfile) {
            if (k > 0) t0 = normalize(profile[k] - profile[k - 1]) + normalize(d0);
            if (k + 2 < count) t1 = normalize(d0) + normalize(profile[k + 2] - profile[k + 1]);
        }
        uint32_t a = 0, b = 0;
        emit(k, t0, a);
        emit(k + 1, t1, b);
        for (int i = 0; i < segments; ++i) {
            uint32_t ui = static_cast<uint32_t>(i);
            addTriangle(a + ui, a + ui + 1, b + ui + 1);
            addTriangle(a + ui, b + ui + 1, b + ui);
        }
    }
}

void MeshBuilder::prism(Vec3 origin, Vec3 right, Vec3 up, Vec3 depthVec, const Vec2* poly, int count, bool caps) {
    auto at = [&](int i, float side) { return origin + right * poly[i].x + up * poly[i].y + depthVec * side; };
    for (int i = 0; i < count; ++i) {
        int j = (i + 1) % count;
        quad(at(i, 1.0f), at(j, 1.0f), at(j, -1.0f), at(i, -1.0f));
    }
    if (caps) {
        for (int i = 1; i + 1 < count; ++i) {
            tri(at(0, 1.0f), at(i + 1, 1.0f), at(i, 1.0f));
            tri(at(0, -1.0f), at(i, -1.0f), at(i + 1, -1.0f));
        }
    }
}

void MeshBuilder::patch(const SurfaceFn& fn, int nu, int nv, Vec4 uvRect, bool flip) {
    uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    const float e = 1.5e-3f;
    for (int j = 0; j <= nv; ++j) {
        float t = static_cast<float>(j) / static_cast<float>(nv);
        for (int i = 0; i <= nu; ++i) {
            float s = static_cast<float>(i) / static_cast<float>(nu);
            Vec3 p = fn(s, t);
            float s0 = maxf(s - e, 0.0f), s1 = minf(s + e, 1.0f), t0 = maxf(t - e, 0.0f), t1 = minf(t + e, 1.0f);
            Vec3 ds = fn(s1, t) - fn(s0, t);
            Vec3 dt = fn(s, t1) - fn(s, t0);
            Vec3 n = cross(ds, dt);
            if (lengthSq(n) < 1e-16f) {
                // Degenerate point (pole or collapsed edge): evaluate slightly inside the patch.
                float si = lerpf(s, 0.5f, 0.02f), ti = lerpf(t, 0.5f, 0.02f);
                n = cross(fn(minf(si + e, 1.0f), ti) - fn(maxf(si - e, 0.0f), ti), fn(si, minf(ti + e, 1.0f)) - fn(si, maxf(ti - e, 0.0f)));
            }
            n = normalizeOr(n, Vec3{0.0f, 1.0f, 0.0f});
            if (flip) n = -n;
            addVertex(p, n, {lerpf(uvRect.x, uvRect.z, s), lerpf(uvRect.y, uvRect.w, t)});
        }
    }
    uint32_t stride = static_cast<uint32_t>(nu + 1);
    for (int j = 0; j < nv; ++j) {
        for (int i = 0; i < nu; ++i) {
            uint32_t i0 = base + static_cast<uint32_t>(j) * stride + static_cast<uint32_t>(i);
            uint32_t i1 = i0 + stride;
            if (!flip) {
                addTriangle(i0, i0 + 1, i1 + 1);
                addTriangle(i0, i1 + 1, i1);
            } else {
                addTriangle(i0, i1 + 1, i0 + 1);
                addTriangle(i0, i1, i1 + 1);
            }
        }
    }
}

void weldNormals(MeshData& mesh, size_t firstVertex, size_t firstIndex, float cosThreshold) {
    struct Key {
        int x, y, z;
        bool operator==(const Key& o) const { return x == o.x && y == o.y && z == o.z; }
    };
    struct KeyHash {
        size_t operator()(const Key& k) const {
            return static_cast<size_t>(static_cast<uint32_t>(k.x) * 0x6A09E667u ^ static_cast<uint32_t>(k.y) * 0xBB67AE85u ^ static_cast<uint32_t>(k.z) * 0x3C6EF373u);
        }
    };
    std::unordered_map<Key, std::vector<uint32_t>, KeyHash> groups;
    for (size_t i = firstVertex; i < mesh.vertices.size(); ++i) {
        const Vertex& v = mesh.vertices[i];
        Key k{static_cast<int>(std::lround(v.px * 2000.0f)), static_cast<int>(std::lround(v.py * 2000.0f)), static_cast<int>(std::lround(v.pz * 2000.0f))};
        groups[k].push_back(static_cast<uint32_t>(i));
    }
    (void)firstIndex;
    std::vector<Vec3> result(mesh.vertices.size() - firstVertex);
    for (auto& kv : groups) {
        const std::vector<uint32_t>& ids = kv.second;
        for (uint32_t a : ids) {
            Vec3 na{mesh.vertices[a].nx, mesh.vertices[a].ny, mesh.vertices[a].nz};
            Vec3 sum = na;
            for (uint32_t b : ids) {
                if (a == b) continue;
                Vec3 nb{mesh.vertices[b].nx, mesh.vertices[b].ny, mesh.vertices[b].nz};
                if (dot(na, nb) >= cosThreshold) sum += nb;
            }
            result[a - firstVertex] = normalizeOr(sum, na);
        }
    }
    for (size_t i = firstVertex; i < mesh.vertices.size(); ++i) {
        Vec3 n = result[i - firstVertex];
        mesh.vertices[i].nx = n.x; mesh.vertices[i].ny = n.y; mesh.vertices[i].nz = n.z;
    }
}

Aabb meshBounds(const MeshData& mesh, size_t firstVertex) {
    Aabb b;
    for (size_t i = firstVertex; i < mesh.vertices.size(); ++i) b.expand({mesh.vertices[i].px, mesh.vertices[i].py, mesh.vertices[i].pz});
    return b;
}

} // namespace bw
