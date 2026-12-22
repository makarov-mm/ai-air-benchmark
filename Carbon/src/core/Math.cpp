#include "core/Math.h"

namespace bw {

Mat4 Mat4::Translation(const Vec3& t) {
    Mat4 r{};
    r.m[12] = t.x;
    r.m[13] = t.y;
    r.m[14] = t.z;
    return r;
}

Mat4 Mat4::Scale(const Vec3& s) {
    Mat4 r{};
    r.m[0] = s.x;
    r.m[5] = s.y;
    r.m[10] = s.z;
    return r;
}

Mat4 Mat4::RotationAxisAngle(const Vec3& axis, float angleRad) {
    return Quat::FromAxisAngle(axis, angleRad).ToMat4();
}

Mat4 Mat4::LookAtRH(const Vec3& eye, const Vec3& target, const Vec3& up) {
    Vec3 f = (target - eye).Normalized({0.0f, 0.0f, -1.0f});
    Vec3 s = f.Cross(up);
    if (s.LengthSq() < 1e-8f) {
        Vec3 altUp = std::fabs(f.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
        s = f.Cross(altUp);
    }
    s = s.Normalized();
    Vec3 u = s.Cross(f);

    Mat4 r{};
    r.m[0] = s.x;  r.m[4] = s.y;  r.m[8]  = s.z;  r.m[12] = -s.Dot(eye);
    r.m[1] = u.x;  r.m[5] = u.y;  r.m[9]  = u.z;  r.m[13] = -u.Dot(eye);
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z; r.m[14] =  f.Dot(eye);
    r.m[3] = 0.0f; r.m[7] = 0.0f; r.m[11] = 0.0f; r.m[15] = 1.0f;
    return r;
}

Mat4 Mat4::PerspectiveVulkanReversedZ(float fovYRad, float aspect, float zNear, float zFar) {
    float tanHalfFov = std::tan(fovYRad * 0.5f);
    float f = 1.0f / std::max(tanHalfFov, 1e-5f);
    float safeAspect = std::max(aspect, 0.05f);

    // Right-handed view space (-Z forward), Vulkan Y-down (m[5] = -f),
    // Reversed-Z depth [0, 1] where z_view = -zNear -> z_ndc = 1, z_view = -zFar -> z_ndc = 0.
    // z_clip = A * z_view + B, w_clip = -z_view
    // At z_view = -n: (-A*n + B) / n = 1  => -A*n + B = n
    // At z_view = -f: (-A*f + B) / f = 0  => B = A*f
    // => A*(f - n) = n => A = n / (f - n), B = (f * n) / (f - n)
    float denom = std::max(zFar - zNear, 1e-3f);
    float A = zNear / denom;
    float B = (zFar * zNear) / denom;

    Mat4 r{};
    for (int i = 0; i < 16; ++i) r.m[i] = 0.0f;
    r.m[0] = f / safeAspect;
    r.m[5] = -f;
    r.m[10] = A;
    r.m[11] = -1.0f;
    r.m[14] = B;
    return r;
}

Mat4 Mat4::OrthoVulkanZeroToOne(float left, float right, float bottom, float top, float zNear, float zFar) {
    Mat4 r{};
    for (int i = 0; i < 16; ++i) r.m[i] = 0.0f;
    r.m[0] = 2.0f / (right - left);
    r.m[5] = -2.0f / (top - bottom); // Flip Y for Vulkan clip space
    r.m[10] = -1.0f / (zFar - zNear);
    r.m[12] = -(right + left) / (right - left);
    r.m[13] = (top + bottom) / (top - bottom);
    r.m[14] = -zNear / (zFar - zNear);
    r.m[15] = 1.0f;
    return r;
}

Mat4 Mat4::operator*(const Mat4& r) const {
    Mat4 out{};
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            out.m[col * 4 + row] =
                m[0 * 4 + row] * r.m[col * 4 + 0] +
                m[1 * 4 + row] * r.m[col * 4 + 1] +
                m[2 * 4 + row] * r.m[col * 4 + 2] +
                m[3 * 4 + row] * r.m[col * 4 + 3];
        }
    }
    return out;
}

Vec4 Mat4::operator*(const Vec4& v) const {
    return {
        m[0] * v.x + m[4] * v.y + m[8]  * v.z + m[12] * v.w,
        m[1] * v.x + m[5] * v.y + m[9]  * v.z + m[13] * v.w,
        m[2] * v.x + m[6] * v.y + m[10] * v.z + m[14] * v.w,
        m[3] * v.x + m[7] * v.y + m[11] * v.z + m[15] * v.w
    };
}

Vec3 Mat4::TransformPoint(const Vec3& p) const {
    Vec4 r = (*this) * Vec4(p, 1.0f);
    if (std::fabs(r.w) > 1e-7f) {
        return {r.x / r.w, r.y / r.w, r.z / r.w};
    }
    return r.XYZ();
}

Vec3 Mat4::TransformDir(const Vec3& d) const {
    return ((*this) * Vec4(d, 0.0f)).XYZ();
}

Mat4 Mat4::Inverted() const {
    float inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] +
             m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] -
              m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] +
             m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] -
               m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] -
              m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] +
             m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] -
              m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] +
              m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] +
             m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] -
              m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] +
              m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] -
               m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] -
              m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] +
             m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] -
               m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] +
              m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];

    float det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    if (std::fabs(det) < 1e-12f) return Identity();
    float invDet = 1.0f / det;
    Mat4 out{};
    for (int i = 0; i < 16; ++i) out.m[i] = inv[i] * invDet;
    return out;
}

Quat Quat::FromAxisAngle(const Vec3& axis, float angleRad) {
    Vec3 n = axis.Normalized({0.0f, 1.0f, 0.0f});
    float half = angleRad * 0.5f;
    float s = std::sin(half);
    return Quat{n.x * s, n.y * s, n.z * s, std::cos(half)}.Normalized();
}

Quat Quat::FromHeadingPitchRollDeg(float headingDeg, float pitchDeg, float rollDeg) {
    // Heading increases clockwise around +Y (so rotation around +Y is -heading).
    // Pitch nose-up is positive rotation around local +X.
    // Roll right-bank is positive rotation around local forward (0, 0, -1).
    Quat qYaw = FromAxisAngle({0.0f, 1.0f, 0.0f}, -headingDeg * kDegToRad);
    Quat qPitch = FromAxisAngle({1.0f, 0.0f, 0.0f}, pitchDeg * kDegToRad);
    Quat qRoll = FromAxisAngle({0.0f, 0.0f, -1.0f}, rollDeg * kDegToRad);
    return (qYaw * qPitch * qRoll).Normalized();
}

Quat Quat::LookRotation(const Vec3& forward, const Vec3& upHint) {
    Vec3 f = forward.Normalized({0.0f, 0.0f, -1.0f});
    Vec3 r = f.Cross(upHint);
    if (r.LengthSq() < 1e-8f) {
        Vec3 alt = std::fabs(f.y) < 0.9f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{1.0f, 0.0f, 0.0f};
        r = f.Cross(alt);
    }
    r = r.Normalized();
    Vec3 u = r.Cross(f);

    // Local basis columns: col0 = r (+X), col1 = u (+Y), col2 = -f (+Z)
    Vec3 b = -f;
    float trace = r.x + u.y + b.z;
    Quat q;
    if (trace > 0.0f) {
        float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (u.z - b.y) / s;
        q.y = (b.x - r.z) / s;
        q.z = (r.y - u.x) / s;
    } else if (r.x > u.y && r.x > b.z) {
        float s = std::sqrt(1.0f + r.x - u.y - b.z) * 2.0f;
        q.w = (u.z - b.y) / s;
        q.x = 0.25f * s;
        q.y = (u.x + r.y) / s;
        q.z = (b.x + r.z) / s;
    } else if (u.y > b.z) {
        float s = std::sqrt(1.0f + u.y - r.x - b.z) * 2.0f;
        q.w = (b.x - r.z) / s;
        q.x = (u.x + r.y) / s;
        q.y = 0.25f * s;
        q.z = (b.y + u.z) / s;
    } else {
        float s = std::sqrt(1.0f + b.z - r.x - u.y) * 2.0f;
        q.w = (r.y - u.x) / s;
        q.x = (b.x + r.z) / s;
        q.y = (b.y + u.z) / s;
        q.z = 0.25f * s;
    }
    return q.Normalized();
}

Quat Quat::Slerp(const Quat& a, const Quat& b, float t) {
    t = Saturate(t);
    Quat b2 = b;
    float cosTheta = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (cosTheta < 0.0f) {
        b2 = {-b.x, -b.y, -b.z, -b.w};
        cosTheta = -cosTheta;
    }
    if (cosTheta > 0.9995f) {
        return Quat{
            Lerp(a.x, b2.x, t),
            Lerp(a.y, b2.y, t),
            Lerp(a.z, b2.z, t),
            Lerp(a.w, b2.w, t)
        }.Normalized();
    }
    float angle = std::acos(Clamp(cosTheta, -1.0f, 1.0f));
    float sinAngle = std::sin(angle);
    float wa = std::sin((1.0f - t) * angle) / sinAngle;
    float wb = std::sin(t * angle) / sinAngle;
    return Quat{
        a.x * wa + b2.x * wb,
        a.y * wa + b2.y * wb,
        a.z * wa + b2.z * wb,
        a.w * wa + b2.w * wb
    }.Normalized();
}

Quat Quat::Normalized() const {
    float len = Length();
    if (len < 1e-8f || !std::isfinite(len)) return Identity();
    return {x / len, y / len, z / len, w / len};
}

Quat Quat::operator*(const Quat& r) const {
    return {
        w * r.x + x * r.w + y * r.z - z * r.y,
        w * r.y - x * r.z + y * r.w + z * r.x,
        w * r.z + x * r.y - y * r.x + z * r.w,
        w * r.w - x * r.x - y * r.y - z * r.z
    };
}

Vec3 Quat::Rotate(const Vec3& v) const {
    Vec3 qv{x, y, z};
    Vec3 t = 2.0f * qv.Cross(v);
    return v + w * t + qv.Cross(t);
}

Mat3 Quat::ToMat3() const {
    float xx = x * x, yy = y * y, zz = z * z;
    float xy = x * y, xz = x * z, yz = y * z;
    float wx = w * x, wy = w * y, wz = w * z;

    Mat3 r{};
    r.m[0] = 1.0f - 2.0f * (yy + zz);
    r.m[1] = 2.0f * (xy + wz);
    r.m[2] = 2.0f * (xz - wy);

    r.m[3] = 2.0f * (xy - wz);
    r.m[4] = 1.0f - 2.0f * (xx + zz);
    r.m[5] = 2.0f * (yz + wx);

    r.m[6] = 2.0f * (xz + wy);
    r.m[7] = 2.0f * (yz - wx);
    r.m[8] = 1.0f - 2.0f * (xx + yy);
    return r;
}

Mat4 Quat::ToMat4() const {
    Mat3 m3 = ToMat3();
    Mat4 r{};
    r.m[0] = m3.m[0]; r.m[1] = m3.m[1]; r.m[2] = m3.m[2]; r.m[3] = 0.0f;
    r.m[4] = m3.m[3]; r.m[5] = m3.m[4]; r.m[6] = m3.m[5]; r.m[7] = 0.0f;
    r.m[8] = m3.m[6]; r.m[9] = m3.m[7]; r.m[10] = m3.m[8]; r.m[11] = 0.0f;
    r.m[12] = 0.0f;   r.m[13] = 0.0f;   r.m[14] = 0.0f;    r.m[15] = 1.0f;
    return r;
}

Quat Quat::IntegrateBodyAngularVelocity(const Vec3& omegaBody, float dt) const {
    float mag = omegaBody.Length();
    if (mag < 1e-8f) return Normalized();
    float angle = mag * dt;
    Quat dq = FromAxisAngle(omegaBody / mag, angle);
    return ((*this) * dq).Normalized();
}

static SegmentHit IntersectLocalSegmentAABB(
    const Vec3& p0,
    const Vec3& p1,
    const Vec3& bmin,
    const Vec3& bmax) {
    SegmentHit res{};
    Vec3 d = p1 - p0;
    float tmin = 0.0f;
    float tmax = 1.0f;
    Vec3 hitNormal{0.0f, 1.0f, 0.0f};
    bool startedInside = true;

    const float p0Arr[3] = {p0.x, p0.y, p0.z};
    const float dArr[3] = {d.x, d.y, d.z};
    const float minArr[3] = {bmin.x, bmin.y, bmin.z};
    const float maxArr[3] = {bmax.x, bmax.y, bmax.z};

    for (int i = 0; i < 3; ++i) {
        if (p0Arr[i] < minArr[i] || p0Arr[i] > maxArr[i]) startedInside = false;
        if (std::fabs(dArr[i]) < 1e-8f) {
            if (p0Arr[i] < minArr[i] || p0Arr[i] > maxArr[i]) return res;
        } else {
            float invD = 1.0f / dArr[i];
            float t1 = (minArr[i] - p0Arr[i]) * invD;
            float t2 = (maxArr[i] - p0Arr[i]) * invD;
            float sign = -1.0f;
            if (t1 > t2) {
                std::swap(t1, t2);
                sign = 1.0f;
            }
            if (t1 > tmin) {
                tmin = t1;
                hitNormal = {
                    i == 0 ? sign : 0.0f,
                    i == 1 ? sign : 0.0f,
                    i == 2 ? sign : 0.0f
                };
            }
            if (t2 < tmax) {
                tmax = t2;
            }
            if (tmin > tmax) return res;
        }
    }

    res.hit = true;
    res.t = startedInside ? 0.0f : Clamp(tmin, 0.0f, 1.0f);
    res.localPoint = p0 + d * res.t;
    if (startedInside) {
        res.localNormal = (-d).Normalized({0.0f, 1.0f, 0.0f});
    } else {
        res.localNormal = hitNormal;
    }
    return res;
}

SegmentHit IntersectSegmentLocalBox(
    const Vec3& worldP0,
    const Vec3& worldP1,
    const Vec3& bodyPos,
    const Quat& bodyRot,
    const Vec3& localBoxCenter,
    const Vec3& localHalfExtents,
    float inflateRadius) {
    Vec3 lp0 = bodyRot.InverseRotate(worldP0 - bodyPos);
    Vec3 lp1 = bodyRot.InverseRotate(worldP1 - bodyPos);
    Vec3 ext = localHalfExtents + Vec3{inflateRadius, inflateRadius, inflateRadius};
    SegmentHit h = IntersectLocalSegmentAABB(lp0, lp1, localBoxCenter - ext, localBoxCenter + ext);
    if (h.hit) {
        h.worldPoint = bodyPos + bodyRot.Rotate(h.localPoint);
        h.worldNormal = bodyRot.Rotate(h.localNormal).Normalized();
    }
    return h;
}

SegmentHit IntersectSegmentAABB(
    const Vec3& worldP0,
    const Vec3& worldP1,
    const AABB& box,
    float inflateRadius) {
    Vec3 ext{inflateRadius, inflateRadius, inflateRadius};
    SegmentHit h = IntersectLocalSegmentAABB(worldP0, worldP1, box.min - ext, box.max + ext);
    if (h.hit) {
        h.worldPoint = h.localPoint;
        h.worldNormal = h.localNormal;
    }
    return h;
}

bool IntersectSphereOBB(
    const Vec3& sphereCenter,
    float sphereRadius,
    const OBB& box,
    Vec3* outClosestPoint,
    Vec3* outPushNormal,
    float* outPenetration) {
    Vec3 localCenter = box.orientation.InverseRotate(sphereCenter - box.center);
    Vec3 clamped{
        Clamp(localCenter.x, -box.halfExtents.x, box.halfExtents.x),
        Clamp(localCenter.y, -box.halfExtents.y, box.halfExtents.y),
        Clamp(localCenter.z, -box.halfExtents.z, box.halfExtents.z)
    };
    Vec3 delta = localCenter - clamped;
    float distSq = delta.LengthSq();
    if (distSq > sphereRadius * sphereRadius) return false;

    Vec3 closestWorld = box.center + box.orientation.Rotate(clamped);
    if (outClosestPoint) *outClosestPoint = closestWorld;

    float dist = std::sqrt(distSq);
    Vec3 localN{0.0f, 1.0f, 0.0f};
    float pen = 0.0f;
    if (dist > 1e-5f) {
        localN = delta / dist;
        pen = sphereRadius - dist;
    } else {
        // Sphere center inside OBB: find shallowest axis
        float dx = box.halfExtents.x - std::fabs(localCenter.x);
        float dy = box.halfExtents.y - std::fabs(localCenter.y);
        float dz = box.halfExtents.z - std::fabs(localCenter.z);
        if (dy <= dx && dy <= dz) {
            localN = {0.0f, localCenter.y >= 0.0f ? 1.0f : -1.0f, 0.0f};
            pen = sphereRadius + dy;
        } else if (dx <= dz) {
            localN = {localCenter.x >= 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f};
            pen = sphereRadius + dx;
        } else {
            localN = {0.0f, 0.0f, localCenter.z >= 0.0f ? 1.0f : -1.0f};
            pen = sphereRadius + dz;
        }
    }
    if (outPushNormal) *outPushNormal = box.orientation.Rotate(localN).Normalized();
    if (outPenetration) *outPenetration = pen;
    return true;
}

Frustum Frustum::FromViewProjReversedZ(const Mat4& vp) {
    Frustum f{};
    auto row = [&](int r) -> Vec4 {
        return {vp.m[0 + r], vp.m[4 + r], vp.m[8 + r], vp.m[12 + r]};
    };
    Vec4 r0 = row(0);
    Vec4 r1 = row(1);
    Vec4 r2 = row(2);
    Vec4 r3 = row(3);

    auto normPlane = [](Vec4 p) -> Vec4 {
        float len = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
        return len > 1e-7f ? Vec4{p.x / len, p.y / len, p.z / len, p.w / len} : p;
    };

    f.planes[0] = normPlane({r3.x + r0.x, r3.y + r0.y, r3.z + r0.z, r3.w + r0.w}); // Left
    f.planes[1] = normPlane({r3.x - r0.x, r3.y - r0.y, r3.z - r0.z, r3.w - r0.w}); // Right
    f.planes[2] = normPlane({r3.x + r1.x, r3.y + r1.y, r3.z + r1.z, r3.w + r1.w}); // Top (Vulkan Y)
    f.planes[3] = normPlane({r3.x - r1.x, r3.y - r1.y, r3.z - r1.z, r3.w - r1.w}); // Bottom
    // Vulkan depth z in [0, w]: z >= 0 (Far in Reversed-Z) and z <= w (Near in Reversed-Z)
    f.planes[4] = normPlane(r2);                                                    // Far (z >= 0)
    f.planes[5] = normPlane({r3.x - r2.x, r3.y - r2.y, r3.z - r2.z, r3.w - r2.w}); // Near (w - z >= 0)
    return f;
}

bool Frustum::IntersectsSphere(const Vec3& center, float radius) const {
    for (int i = 0; i < 6; ++i) {
        const Vec4& p = planes[i];
        float d = p.x * center.x + p.y * center.y + p.z * center.z + p.w;
        if (d < -radius) return false;
    }
    return true;
}

void CriticallyDampedSpring(
    float& current,
    float& velocity,
    float target,
    float omega,
    float dt) {
    float x = current - target;
    float expTerm = std::exp(-omega * dt);
    float temp = (velocity + omega * x) * dt;
    velocity = (velocity - omega * temp) * expTerm;
    current = target + (x + temp) * expTerm;
}

void CriticallyDampedSpringVec3(
    Vec3& current,
    Vec3& velocity,
    const Vec3& target,
    float omega,
    float dt) {
    CriticallyDampedSpring(current.x, velocity.x, target.x, omega, dt);
    CriticallyDampedSpring(current.y, velocity.y, target.y, omega, dt);
    CriticallyDampedSpring(current.z, velocity.z, target.z, omega, dt);
}

} // namespace bw
