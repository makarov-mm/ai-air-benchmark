// BREAKWATER - core math library implementation.
#include "core/math.h"

namespace bw {

static Quat quatFromBasis(Vec3 x, Vec3 y, Vec3 z) {
    // Rotation matrix with columns x, y, z converted to a unit quaternion.
    float m00 = x.x, m10 = x.y, m20 = x.z;
    float m01 = y.x, m11 = y.y, m21 = y.z;
    float m02 = z.x, m12 = z.y, m22 = z.z;
    float trace = m00 + m11 + m22;
    Quat q;
    if (trace > 0.0f) {
        float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m21 - m12) / s;
        q.y = (m02 - m20) / s;
        q.z = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q.w = (m21 - m12) / s;
        q.x = 0.25f * s;
        q.y = (m01 + m10) / s;
        q.z = (m02 + m20) / s;
    } else if (m11 > m22) {
        float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q.w = (m02 - m20) / s;
        q.x = (m01 + m10) / s;
        q.y = 0.25f * s;
        q.z = (m12 + m21) / s;
    } else {
        float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q.w = (m10 - m01) / s;
        q.x = (m02 + m20) / s;
        q.y = (m12 + m21) / s;
        q.z = 0.25f * s;
    }
    return normalize(q);
}

Quat quatLookRotation(Vec3 forward, Vec3 up) {
    Vec3 f = normalizeOr(forward, {0.0f, 0.0f, -1.0f});
    Vec3 z = -f;
    Vec3 x = cross(up, z);
    if (lengthSq(x) < 1e-10f) x = cross(Vec3{0.0f, 0.0f, 1.0f}, z);
    if (lengthSq(x) < 1e-10f) x = cross(Vec3{1.0f, 0.0f, 0.0f}, z);
    x = normalize(x);
    Vec3 y = cross(z, x);
    return quatFromBasis(x, y, z);
}

Mat4 operator*(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int c = 0; c < 4; ++c) {
        for (int row = 0; row < 4; ++row) {
            r.m[c * 4 + row] = a.m[0 * 4 + row] * b.m[c * 4 + 0] + a.m[1 * 4 + row] * b.m[c * 4 + 1] +
                               a.m[2 * 4 + row] * b.m[c * 4 + 2] + a.m[3 * 4 + row] * b.m[c * 4 + 3];
        }
    }
    return r;
}

Mat4 mat4Translation(Vec3 t) {
    Mat4 r;
    r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z;
    return r;
}

Mat4 mat4Scale(Vec3 s) {
    Mat4 r;
    r.m[0] = s.x; r.m[5] = s.y; r.m[10] = s.z;
    return r;
}

Mat4 mat4FromQuat(Quat q) {
    Mat4 r;
    Vec3 x = rotate(q, {1.0f, 0.0f, 0.0f});
    Vec3 y = rotate(q, {0.0f, 1.0f, 0.0f});
    Vec3 z = rotate(q, {0.0f, 0.0f, 1.0f});
    r.m[0] = x.x; r.m[1] = x.y; r.m[2] = x.z;
    r.m[4] = y.x; r.m[5] = y.y; r.m[6] = y.z;
    r.m[8] = z.x; r.m[9] = z.y; r.m[10] = z.z;
    return r;
}

Mat4 mat4Compose(Vec3 pos, Quat q) {
    Mat4 r = mat4FromQuat(q);
    r.m[12] = pos.x; r.m[13] = pos.y; r.m[14] = pos.z;
    return r;
}

Mat4 mat4Compose(Vec3 pos, Quat q, Vec3 scale) {
    Mat4 r = mat4FromQuat(q);
    for (int i = 0; i < 3; ++i) {
        r.m[0 + i] *= scale.x;
        r.m[4 + i] *= scale.y;
        r.m[8 + i] *= scale.z;
    }
    r.m[12] = pos.x; r.m[13] = pos.y; r.m[14] = pos.z;
    return r;
}

Mat4 mat4RotationAxis(Vec3 axis, float angle) { return mat4FromQuat(quatAxisAngle(normalize(axis), angle)); }

Mat4 mat4RotationAbout(Vec3 pivot, Vec3 axis, float angle) {
    return mat4Translation(pivot) * mat4RotationAxis(axis, angle) * mat4Translation(-pivot);
}

Mat4 transpose(const Mat4& a) {
    Mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row) r.m[c * 4 + row] = a.m[row * 4 + c];
    return r;
}

Mat4 inverseRigid(const Mat4& a) {
    Mat4 r;
    // Transposed rotation block.
    r.m[0] = a.m[0]; r.m[1] = a.m[4]; r.m[2] = a.m[8];
    r.m[4] = a.m[1]; r.m[5] = a.m[5]; r.m[6] = a.m[9];
    r.m[8] = a.m[2]; r.m[9] = a.m[6]; r.m[10] = a.m[10];
    Vec3 t = a.translation();
    r.m[12] = -(r.m[0] * t.x + r.m[4] * t.y + r.m[8] * t.z);
    r.m[13] = -(r.m[1] * t.x + r.m[5] * t.y + r.m[9] * t.z);
    r.m[14] = -(r.m[2] * t.x + r.m[6] * t.y + r.m[10] * t.z);
    return r;
}

Mat4 inverse(const Mat4& a) {
    const float* m = a.m;
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
             m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
             m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
             m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
              m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
             m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
             m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
             m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
              m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] +
             m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
             m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
              m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
              m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] -
             m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] +
             m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] -
              m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] +
              m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    Mat4 r;
    if (absf(det) < 1e-30f) return r;
    float invDet = 1.0f / det;
    for (int i = 0; i < 16; ++i) r.m[i] = inv[i] * invDet;
    return r;
}

Mat4 mat4LookDir(Vec3 eye, Vec3 forward, Vec3 up) {
    Vec3 f = normalizeOr(forward, {0.0f, 0.0f, -1.0f});
    Vec3 r = cross(f, up);
    if (lengthSq(r) < 1e-10f) r = cross(f, Vec3{0.0f, 0.0f, 1.0f});
    r = normalize(r);
    Vec3 u = cross(r, f);
    Mat4 v;
    v.m[0] = r.x; v.m[4] = r.y; v.m[8] = r.z; v.m[12] = -dot(r, eye);
    v.m[1] = u.x; v.m[5] = u.y; v.m[9] = u.z; v.m[13] = -dot(u, eye);
    v.m[2] = -f.x; v.m[6] = -f.y; v.m[10] = -f.z; v.m[14] = dot(f, eye);
    v.m[3] = 0.0f; v.m[7] = 0.0f; v.m[11] = 0.0f; v.m[15] = 1.0f;
    return v;
}

Mat4 mat4PerspectiveReversedZ(float fovYRadians, float aspect, float zNear) {
    float f = 1.0f / std::tan(fovYRadians * 0.5f);
    Mat4 p;
    std::memset(p.m, 0, sizeof(p.m));
    p.m[0] = f / aspect;
    p.m[5] = -f;      // Vulkan clip space has +Y pointing down.
    p.m[11] = -1.0f;  // w_clip = -z_view
    p.m[14] = zNear;  // z_clip = zNear  ->  z_ndc = zNear / -z_view
    return p;
}

Mat4 mat4Ortho(float left, float right, float bottom, float top, float zNear, float zFar) {
    Mat4 p;
    p.m[0] = 2.0f / (right - left);
    p.m[12] = -(right + left) / (right - left);
    p.m[5] = -2.0f / (top - bottom);
    p.m[13] = (top + bottom) / (top - bottom);
    p.m[10] = -1.0f / (zFar - zNear);
    p.m[14] = -zNear / (zFar - zNear);
    return p;
}

bool segmentVsBox(Vec3 p0, Vec3 p1, Vec3 h, float& tHit, Vec3& normal) {
    Vec3 d = p1 - p0;
    float tEnter = 0.0f, tExit = 1.0f;
    Vec3 n{0.0f, 0.0f, 0.0f};
    for (int i = 0; i < 3; ++i) {
        float o = p0[i], dir = d[i], he = h[i];
        if (absf(dir) < 1e-9f) {
            if (o < -he || o > he) return false;
            continue;
        }
        float inv = 1.0f / dir;
        float t0 = (-he - o) * inv;
        float t1 = (he - o) * inv;
        float sgn = -1.0f;
        if (t0 > t1) { std::swap(t0, t1); sgn = 1.0f; }
        if (t0 > tEnter) {
            tEnter = t0;
            n = Vec3{0.0f, 0.0f, 0.0f};
            n[i] = sgn;
        }
        if (t1 < tExit) tExit = t1;
        if (tEnter > tExit) return false;
    }
    tHit = tEnter;
    if (lengthSq(n) < 0.5f) {
        // The segment starts inside the box: report the face closest to the start point.
        float best = 1e30f;
        for (int i = 0; i < 3; ++i) {
            float dist = h[i] - absf(p0[i]);
            if (dist < best) {
                best = dist;
                n = Vec3{0.0f, 0.0f, 0.0f};
                n[i] = p0[i] < 0.0f ? -1.0f : 1.0f;
            }
        }
    }
    normal = n;
    return true;
}

bool segmentVsSphere(Vec3 p0, Vec3 p1, Vec3 center, float radius, float& tHit) {
    Vec3 d = p1 - p0;
    Vec3 m = p0 - center;
    float a = dot(d, d);
    float c = dot(m, m) - radius * radius;
    if (c <= 0.0f) { tHit = 0.0f; return true; }
    if (a < 1e-12f) return false;
    float b = dot(m, d);
    float disc = b * b - a * c;
    if (disc < 0.0f) return false;
    float t = (-b - std::sqrt(disc)) / a;
    if (t < 0.0f || t > 1.0f) return false;
    tHit = t;
    return true;
}

float pointSegmentDistance(Vec3 p, Vec3 a, Vec3 b, float* tOut) {
    Vec3 ab = b - a;
    float l2 = dot(ab, ab);
    float t = l2 > 1e-12f ? saturate(dot(p - a, ab) / l2) : 0.0f;
    if (tOut) *tOut = t;
    return length(p - (a + ab * t));
}

static Vec4 normalizePlane(Vec4 p) {
    float l = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
    return l > 1e-12f ? p * (1.0f / l) : p;
}

Frustum frustumFromViewProj(const Mat4& vp) {
    auto row = [&](int r) { return Vec4{vp.m[0 + r], vp.m[4 + r], vp.m[8 + r], vp.m[12 + r]}; };
    Vec4 r0 = row(0), r1 = row(1), r2 = row(2), r3 = row(3);
    Frustum f;
    f.planes[0] = normalizePlane(r3 + r0);
    f.planes[1] = normalizePlane(r3 - r0);
    f.planes[2] = normalizePlane(r3 + r1);
    f.planes[3] = normalizePlane(r3 - r1);
    f.planes[4] = normalizePlane(r3 - r2); // reversed-Z near plane (z_ndc <= 1)
    return f;
}

bool frustumIntersectsSphere(const Frustum& f, Vec3 c, float radius) {
    for (const Vec4& p : f.planes) {
        if (p.x * c.x + p.y * c.y + p.z * c.z + p.w < -radius) return false;
    }
    return true;
}

bool frustumIntersectsAabb(const Frustum& f, Vec3 lo, Vec3 hi) {
    for (const Vec4& p : f.planes) {
        Vec3 v{p.x >= 0.0f ? hi.x : lo.x, p.y >= 0.0f ? hi.y : lo.y, p.z >= 0.0f ? hi.z : lo.z};
        if (p.x * v.x + p.y * v.y + p.z * v.z + p.w < 0.0f) return false;
    }
    return true;
}

} // namespace bw
