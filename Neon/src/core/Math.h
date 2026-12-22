#pragma once

// ============================================================================
// BREAKWATER - Core Math, Coordinate System, Noise & Collision Primitives
//
// Coordinate Conventions:
//   Right-handed Y-up world space:
//     +X = East, +Y = Altitude (Up), -Z = North (+Z = South).
//     Mission ENU coordinates (east, north, alt) map to (x=east, y=alt, z=-north).
//     Heading 0 deg = North (0, 0, -1); Heading 90 deg = East (+1, 0, 0).
//   Aircraft Local Frame (right-handed, aligns with world at identity rotation):
//     +X = Right wing (Starboard), +Y = Up (Dorsal), -Z = Forward (Nose).
//     +Pitch = nose up (+X rotation), +Yaw = nose left (+Y rotation),
//     +Roll = right wing up / bank left (+Z rotation); bank right = -Z rotation.
//   Matrices:
//     Column-major 4x4 (m[col][row]), column vectors: v' = M * v.
//   Vulkan Clip Space & Depth:
//     X in [-1, 1], Y in [-1, 1] with Y flipped down via -m[1][1],
//     Reversed-Z depth in [0, 1]: near plane -> 1.0, far plane -> 0.0.
//     Compare op: VK_COMPARE_OP_GREATER_OR_EQUAL, clear depth: 0.0f.
// ============================================================================

#include <cmath>
#include <cstdint>
#include <algorithm>
#include <limits>
#include <array>

namespace bw {

constexpr float kPi        = 3.14159265358979323846f;
constexpr float kTwoPi     = 6.28318530717958647692f;
constexpr float kHalfPi    = 1.57079632679489661923f;
constexpr float kDegToRad  = kPi / 180.0f;
constexpr float kRadToDeg  = 180.0f / kPi;
constexpr float kGravity   = 9.80665f;
constexpr uint64_t kDefaultSeed = 19440817ULL;

inline float Clamp(float v, float lo, float hi) noexcept {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline double ClampD(double v, double lo, double hi) noexcept {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline float Saturate(float v) noexcept {
    return Clamp(v, 0.0f, 1.0f);
}

inline float Lerp(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

inline float SmoothStep(float edge0, float edge1, float x) noexcept {
    float t = Saturate((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

inline float SmootherStep(float edge0, float edge1, float x) noexcept {
    float t = Saturate((x - edge0) / (edge1 - edge0));
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

inline float Sign(float v) noexcept {
    return (v > 0.0f) ? 1.0f : ((v < 0.0f) ? -1.0f : 0.0f);
}

inline float WrapAnglePi(float a) noexcept {
    a = std::fmod(a + kPi, kTwoPi);
    if (a < 0.0f) a += kTwoPi;
    return a - kPi;
}

inline float WrapHeadingDeg(float deg) noexcept {
    deg = std::fmod(deg, 360.0f);
    if (deg < 0.0f) deg += 360.0f;
    return deg;
}

inline float DampFactor(float lambda, float dt) noexcept {
    return 1.0f - std::exp(-lambda * dt);
}

inline bool IsFinite(float v) noexcept {
    return std::isfinite(v);
}

// ----------------------------------------------------------------------------
// Vec2, Vec3, Vec4
// ----------------------------------------------------------------------------
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() noexcept = default;
    constexpr Vec2(float x_, float y_) noexcept : x(x_), y(y_) {}
    constexpr explicit Vec2(float s) noexcept : x(s), y(s) {}

    constexpr Vec2 operator+(const Vec2& r) const noexcept { return {x + r.x, y + r.y}; }
    constexpr Vec2 operator-(const Vec2& r) const noexcept { return {x - r.x, y - r.y}; }
    constexpr Vec2 operator-() const noexcept { return {-x, -y}; }
    constexpr Vec2 operator*(float s) const noexcept { return {x * s, y * s}; }
    constexpr Vec2 operator/(float s) const noexcept { return {x / s, y / s}; }
    Vec2& operator+=(const Vec2& r) noexcept { x += r.x; y += r.y; return *this; }
    Vec2& operator-=(const Vec2& r) noexcept { x -= r.x; y -= r.y; return *this; }
    Vec2& operator*=(float s) noexcept { x *= s; y *= s; return *this; }

    float LengthSq() const noexcept { return x * x + y * y; }
    float Length() const noexcept { return std::sqrt(LengthSq()); }
};

inline constexpr Vec2 operator*(float s, const Vec2& v) noexcept { return {v.x * s, v.y * s}; }
inline float Dot(const Vec2& a, const Vec2& b) noexcept { return a.x * b.x + a.y * b.y; }
inline Vec2 Normalize(const Vec2& v) noexcept {
    float len = v.Length();
    return (len > 1e-8f) ? (v / len) : Vec2{0.0f, 0.0f};
}
inline Vec2 Lerp(const Vec2& a, const Vec2& b, float t) noexcept { return a + (b - a) * t; }

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3() noexcept = default;
    constexpr Vec3(float x_, float y_, float z_) noexcept : x(x_), y(y_), z(z_) {}
    constexpr explicit Vec3(float s) noexcept : x(s), y(s), z(s) {}

    constexpr Vec3 operator+(const Vec3& r) const noexcept { return {x + r.x, y + r.y, z + r.z}; }
    constexpr Vec3 operator-(const Vec3& r) const noexcept { return {x - r.x, y - r.y, z - r.z}; }
    constexpr Vec3 operator-() const noexcept { return {-x, -y, -z}; }
    constexpr Vec3 operator*(float s) const noexcept { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator*(const Vec3& r) const noexcept { return {x * r.x, y * r.y, z * r.z}; }
    constexpr Vec3 operator/(float s) const noexcept { return {x / s, y / s, z / s}; }

    Vec3& operator+=(const Vec3& r) noexcept { x += r.x; y += r.y; z += r.z; return *this; }
    Vec3& operator-=(const Vec3& r) noexcept { x -= r.x; y -= r.y; z -= r.z; return *this; }
    Vec3& operator*=(float s) noexcept { x *= s; y *= s; z *= s; return *this; }
    Vec3& operator/=(float s) noexcept { x /= s; y /= s; z /= s; return *this; }

    float& operator[](int i) noexcept { return (&x)[i]; }
    float operator[](int i) const noexcept { return (&x)[i]; }

    float LengthSq() const noexcept { return x * x + y * y + z * z; }
    float Length() const noexcept { return std::sqrt(LengthSq()); }
    bool IsFinite() const noexcept { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
};

inline constexpr Vec3 operator*(float s, const Vec3& v) noexcept { return {v.x * s, v.y * s, v.z * s}; }
inline float Dot(const Vec3& a, const Vec3& b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(const Vec3& a, const Vec3& b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}
inline Vec3 Normalize(const Vec3& v) noexcept {
    float len = v.Length();
    return (len > 1e-8f) ? (v / len) : Vec3{0.0f, 0.0f, 0.0f};
}
inline Vec3 NormalizeOr(const Vec3& v, const Vec3& fallback) noexcept {
    float len = v.Length();
    return (len > 1e-8f) ? (v / len) : fallback;
}
inline Vec3 Lerp(const Vec3& a, const Vec3& b, float t) noexcept { return a + (b - a) * t; }
inline Vec3 Min(const Vec3& a, const Vec3& b) noexcept {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}
inline Vec3 Max(const Vec3& a, const Vec3& b) noexcept {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}
inline Vec3 ClampVec(const Vec3& v, const Vec3& lo, const Vec3& hi) noexcept {
    return Min(Max(v, lo), hi);
}
inline float Distance(const Vec3& a, const Vec3& b) noexcept { return (a - b).Length(); }
inline float DistanceSq(const Vec3& a, const Vec3& b) noexcept { return (a - b).LengthSq(); }

// ENU (east, north, altitude) <-> World (x=east, y=alt, z=-north)
inline constexpr Vec3 FromENU(float east, float north, float altitude) noexcept {
    return {east, altitude, -north};
}
inline constexpr Vec3 ToENU(const Vec3& worldPos) noexcept {
    return {worldPos.x, -worldPos.z, worldPos.y};
}
inline float HeadingRadFromDir(const Vec3& worldDir) noexcept {
    // North = (0, 0, -1) => 0 rad, East = (1, 0, 0) => +pi/2
    float h = std::atan2(worldDir.x, -worldDir.z);
    if (h < 0.0f) h += kTwoPi;
    return h;
}
inline float HeadingDegFromDir(const Vec3& worldDir) noexcept {
    return WrapHeadingDeg(HeadingRadFromDir(worldDir) * kRadToDeg);
}
inline Vec3 DirFromAzElDeg(float azimuthDeg, float elevationDeg) noexcept {
    float az = azimuthDeg * kDegToRad;
    float el = elevationDeg * kDegToRad;
    float cosEl = std::cos(el);
    float east  = std::sin(az) * cosEl;
    float north = std::cos(az) * cosEl;
    float up    = std::sin(el);
    return FromENU(east, north, up);
}

struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;

    constexpr Vec4() noexcept = default;
    constexpr Vec4(float x_, float y_, float z_, float w_) noexcept : x(x_), y(y_), z(z_), w(w_) {}
    constexpr Vec4(const Vec3& v, float w_) noexcept : x(v.x), y(v.y), z(v.z), w(w_) {}

    constexpr Vec3 XYZ() const noexcept { return {x, y, z}; }
    constexpr Vec4 operator+(const Vec4& r) const noexcept { return {x + r.x, y + r.y, z + r.z, w + r.w}; }
    constexpr Vec4 operator-(const Vec4& r) const noexcept { return {x - r.x, y - r.y, z - r.z, w - r.w}; }
    constexpr Vec4 operator*(float s) const noexcept { return {x * s, y * s, z * s, w * s}; }
};

inline float Dot(const Vec4& a, const Vec4& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

// ----------------------------------------------------------------------------
// Quaternion (x, y, z, w) representing rotation from local to world
// ----------------------------------------------------------------------------
struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    constexpr Quat() noexcept = default;
    constexpr Quat(float x_, float y_, float z_, float w_) noexcept : x(x_), y(y_), z(z_), w(w_) {}

    static constexpr Quat Identity() noexcept { return {0.0f, 0.0f, 0.0f, 1.0f}; }

    static Quat FromAxisAngle(const Vec3& axis, float radians) noexcept {
        Vec3 n = Normalize(axis);
        float half = 0.5f * radians;
        float s = std::sin(half);
        return {n.x * s, n.y * s, n.z * s, std::cos(half)};
    }

    // Construct from orthonormal right (+X), up (+Y), forward (-Z) world axes
    static Quat FromBasis(const Vec3& right, const Vec3& up, const Vec3& forward) noexcept {
        // Matrix columns: col0 = right, col1 = up, col2 = -forward (+Z local)
        Vec3 back = -forward;
        float m00 = right.x, m01 = up.x, m02 = back.x;
        float m10 = right.y, m11 = up.y, m12 = back.y;
        float m20 = right.z, m21 = up.z, m22 = back.z;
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
        return q.Normalized();
    }

    // Heading clockwise from North (deg), pitch up (deg), bank right (deg)
    static Quat FromHeadingPitchBank(float headingDeg, float pitchDeg, float bankRightDeg) noexcept {
        Quat qH = FromAxisAngle({0.0f, 1.0f, 0.0f}, -headingDeg * kDegToRad);
        Quat qP = FromAxisAngle({1.0f, 0.0f, 0.0f},  pitchDeg * kDegToRad);
        Quat qR = FromAxisAngle({0.0f, 0.0f, -1.0f}, bankRightDeg * kDegToRad);
        return (qH * qP * qR).Normalized();
    }

    static Quat LookRotation(const Vec3& forward, const Vec3& upHint = {0.0f, 1.0f, 0.0f}) noexcept {
        Vec3 f = NormalizeOr(forward, {0.0f, 0.0f, -1.0f});
        Vec3 r = Cross(f, upHint);
        if (r.LengthSq() < 1e-6f) {
            Vec3 alt = (std::fabs(f.y) > 0.9f) ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f};
            r = Cross(f, alt);
        }
        r = Normalize(r);
        Vec3 u = Normalize(Cross(r, f));
        return FromBasis(r, u, f);
    }

    Quat operator*(const Quat& r) const noexcept {
        return {
            w * r.x + x * r.w + y * r.z - z * r.y,
            w * r.y - x * r.z + y * r.w + z * r.x,
            w * r.z + x * r.y - y * r.x + z * r.w,
            w * r.w - x * r.x - y * r.y - z * r.z
        };
    }

    Quat Conjugate() const noexcept { return {-x, -y, -z, w}; }

    float LengthSq() const noexcept { return x * x + y * y + z * z + w * w; }
    float Length() const noexcept { return std::sqrt(LengthSq()); }

    Quat Normalized() const noexcept {
        float len = Length();
        if (len < 1e-8f || !std::isfinite(len)) return Identity();
        float inv = 1.0f / len;
        return {x * inv, y * inv, z * inv, w * inv};
    }

    Vec3 Rotate(const Vec3& v) const noexcept {
        Vec3 qv{x, y, z};
        Vec3 t = 2.0f * Cross(qv, v);
        return v + w * t + Cross(qv, t);
    }

    Vec3 InvRotate(const Vec3& v) const noexcept {
        return Conjugate().Rotate(v);
    }

    Vec3 Right() const noexcept   { return Rotate({1.0f, 0.0f, 0.0f}); }
    Vec3 Up() const noexcept      { return Rotate({0.0f, 1.0f, 0.0f}); }
    Vec3 Forward() const noexcept { return Rotate({0.0f, 0.0f, -1.0f}); }

    bool IsFinite() const noexcept {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && std::isfinite(w);
    }
};

inline float Dot(const Quat& a, const Quat& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

inline Quat Slerp(const Quat& a, const Quat& b, float t) noexcept {
    Quat q2 = b;
    float d = Dot(a, b);
    if (d < 0.0f) {
        d = -d;
        q2 = {-b.x, -b.y, -b.z, -b.w};
    }
    if (d > 0.9995f) {
        Quat res{
            Lerp(a.x, q2.x, t),
            Lerp(a.y, q2.y, t),
            Lerp(a.z, q2.z, t),
            Lerp(a.w, q2.w, t)
        };
        return res.Normalized();
    }
    float theta0 = std::acos(Clamp(d, -1.0f, 1.0f));
    float theta = theta0 * t;
    float sinTheta = std::sin(theta);
    float sinTheta0 = std::sin(theta0);
    float s0 = std::cos(theta) - d * sinTheta / sinTheta0;
    float s1 = sinTheta / sinTheta0;
    return Quat{
        s0 * a.x + s1 * q2.x,
        s0 * a.y + s1 * q2.y,
        s0 * a.z + s1 * q2.z,
        s0 * a.w + s1 * q2.w
    }.Normalized();
}

// Integrate quaternion by world-space angular velocity omegaWorld over dt
inline Quat IntegrateQuatWorld(const Quat& q, const Vec3& omegaWorld, float dt) noexcept {
    float speed = omegaWorld.Length();
    if (speed < 1e-7f) return q.Normalized();
    Quat dq = Quat::FromAxisAngle(omegaWorld / speed, speed * dt);
    return (dq * q).Normalized();
}

// Integrate quaternion by body-local angular velocity omegaBody over dt
inline Quat IntegrateQuatBody(const Quat& q, const Vec3& omegaBody, float dt) noexcept {
    float speed = omegaBody.Length();
    if (speed < 1e-7f) return q.Normalized();
    Quat dq = Quat::FromAxisAngle(omegaBody / speed, speed * dt);
    return (q * dq).Normalized();
}

// ----------------------------------------------------------------------------
// Mat4 (Column-Major: m[col][row])
// ----------------------------------------------------------------------------
struct Mat4 {
    float m[4][4] = {
        {1, 0, 0, 0},
        {0, 1, 0, 0},
        {0, 0, 1, 0},
        {0, 0, 0, 1}
    };

    static constexpr Mat4 Identity() noexcept { return Mat4{}; }

    static Mat4 Translation(const Vec3& t) noexcept {
        Mat4 r{};
        r.m[3][0] = t.x;
        r.m[3][1] = t.y;
        r.m[3][2] = t.z;
        return r;
    }

    static Mat4 Scale(const Vec3& s) noexcept {
        Mat4 r{};
        r.m[0][0] = s.x;
        r.m[1][1] = s.y;
        r.m[2][2] = s.z;
        return r;
    }

    static Mat4 FromQuat(const Quat& q) noexcept {
        Quat n = q.Normalized();
        float xx = n.x * n.x, yy = n.y * n.y, zz = n.z * n.z;
        float xy = n.x * n.y, xz = n.x * n.z, yz = n.y * n.z;
        float wx = n.w * n.x, wy = n.w * n.y, wz = n.w * n.z;
        Mat4 r{};
        r.m[0][0] = 1.0f - 2.0f * (yy + zz);
        r.m[0][1] = 2.0f * (xy + wz);
        r.m[0][2] = 2.0f * (xz - wy);
        r.m[1][0] = 2.0f * (xy - wz);
        r.m[1][1] = 1.0f - 2.0f * (xx + zz);
        r.m[1][2] = 2.0f * (yz + wx);
        r.m[2][0] = 2.0f * (xz + wy);
        r.m[2][1] = 2.0f * (yz - wx);
        r.m[2][2] = 1.0f - 2.0f * (xx + yy);
        return r;
    }

    static Mat4 TRS(const Vec3& pos, const Quat& rot, const Vec3& scale = {1.0f, 1.0f, 1.0f}) noexcept {
        Mat4 r = FromQuat(rot);
        for (int i = 0; i < 3; ++i) {
            r.m[0][i] *= scale.x;
            r.m[1][i] *= scale.y;
            r.m[2][i] *= scale.z;
        }
        r.m[3][0] = pos.x;
        r.m[3][1] = pos.y;
        r.m[3][2] = pos.z;
        return r;
    }

    static Mat4 LookAt(const Vec3& eye, const Vec3& target, const Vec3& up) noexcept {
        Vec3 f = Normalize(target - eye);
        Vec3 r = Normalize(Cross(f, up));
        Vec3 u = Cross(r, f);
        Mat4 out{};
        out.m[0][0] = r.x;  out.m[1][0] = r.y;  out.m[2][0] = r.z;  out.m[3][0] = -Dot(r, eye);
        out.m[0][1] = u.x;  out.m[1][1] = u.y;  out.m[2][1] = u.z;  out.m[3][1] = -Dot(u, eye);
        out.m[0][2] = -f.x; out.m[1][2] = -f.y; out.m[2][2] = -f.z; out.m[3][2] =  Dot(f, eye);
        out.m[0][3] = 0.0f; out.m[1][3] = 0.0f; out.m[2][3] = 0.0f; out.m[3][3] =  1.0f;
        return out;
    }

    // Vulkan Reversed-Z Perspective Projection (near -> 1.0, far -> 0.0, Y flipped)
    static Mat4 PerspectiveReversedZ(float fovYRad, float aspect, float nearZ, float farZ) noexcept {
        float f = 1.0f / std::tan(0.5f * fovYRad);
        Mat4 out{};
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                out.m[c][r] = 0.0f;
        out.m[0][0] = f / aspect;
        out.m[1][1] = -f; // Vulkan Y-down clip space
        out.m[2][2] = nearZ / (farZ - nearZ);
        out.m[2][3] = -1.0f;
        out.m[3][2] = (farZ * nearZ) / (farZ - nearZ);
        return out;
    }

    // Vulkan Standard-Z Orthographic Projection (for shadow maps, [0, 1], Y flipped)
    static Mat4 OrthoVulkan(float left, float right, float bottom, float top, float nearZ, float farZ) noexcept {
        Mat4 out{};
        out.m[0][0] = 2.0f / (right - left);
        out.m[1][1] = -2.0f / (top - bottom); // Y-flipped to keep CCW front faces consistent
        out.m[2][2] = -1.0f / (farZ - nearZ);
        out.m[3][0] = -(right + left) / (right - left);
        out.m[3][1] =  (top + bottom) / (top - bottom);
        out.m[3][2] = -nearZ / (farZ - nearZ);
        out.m[3][3] = 1.0f;
        return out;
    }

    Mat4 operator*(const Mat4& b) const noexcept {
        Mat4 res{};
        for (int c = 0; c < 4; ++c) {
            for (int r = 0; r < 4; ++r) {
                res.m[c][r] =
                    m[0][r] * b.m[c][0] +
                    m[1][r] * b.m[c][1] +
                    m[2][r] * b.m[c][2] +
                    m[3][r] * b.m[c][3];
            }
        }
        return res;
    }

    Vec4 operator*(const Vec4& v) const noexcept {
        return {
            m[0][0] * v.x + m[1][0] * v.y + m[2][0] * v.z + m[3][0] * v.w,
            m[0][1] * v.x + m[1][1] * v.y + m[2][1] * v.z + m[3][1] * v.w,
            m[0][2] * v.x + m[1][2] * v.y + m[2][2] * v.z + m[3][2] * v.w,
            m[0][3] * v.x + m[1][3] * v.y + m[2][3] * v.z + m[3][3] * v.w
        };
    }

    Vec3 TransformPoint(const Vec3& p) const noexcept {
        Vec4 v = (*this) * Vec4(p, 1.0f);
        return v.XYZ();
    }

    Vec3 TransformDir(const Vec3& d) const noexcept {
        Vec4 v = (*this) * Vec4(d, 0.0f);
        return v.XYZ();
    }

    Mat4 Inverse() const noexcept {
        // General 4x4 Gauss-Jordan inverse
        float a[4][8];
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                a[r][c] = m[c][r];
                a[r][c + 4] = (r == c) ? 1.0f : 0.0f;
            }
        }
        for (int i = 0; i < 4; ++i) {
            int pivot = i;
            float maxVal = std::fabs(a[i][i]);
            for (int r = i + 1; r < 4; ++r) {
                if (std::fabs(a[r][i]) > maxVal) {
                    maxVal = std::fabs(a[r][i]);
                    pivot = r;
                }
            }
            if (maxVal < 1e-12f) return Identity();
            if (pivot != i) {
                for (int c = 0; c < 8; ++c) std::swap(a[i][c], a[pivot][c]);
            }
            float invP = 1.0f / a[i][i];
            for (int c = 0; c < 8; ++c) a[i][c] *= invP;
            for (int r = 0; r < 4; ++r) {
                if (r == i) continue;
                float factor = a[r][i];
                for (int c = 0; c < 8; ++c) a[r][c] -= factor * a[i][c];
            }
        }
        Mat4 inv{};
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                inv.m[c][r] = a[r][c + 4];
        return inv;
    }
};

// ----------------------------------------------------------------------------
// Frustum (extracted from ViewProjection matrix with Reversed-Z Vulkan NDC)
// ----------------------------------------------------------------------------
struct Frustum {
    Vec4 planes[6]; // Ax + By + Cz + D >= 0 inside

    static Frustum FromViewProjReversedZ(const Mat4& vp) noexcept {
        auto Row = [&](int r) -> Vec4 {
            return {vp.m[0][r], vp.m[1][r], vp.m[2][r], vp.m[3][r]};
        };
        Vec4 r0 = Row(0), r1 = Row(1), r2 = Row(2), r3 = Row(3);
        Frustum f;
        f.planes[0] = r3 + r0; // Left:   x >= -w
        f.planes[1] = r3 - r0; // Right:  x <=  w
        f.planes[2] = r3 + r1; // Top:    y >= -w
        f.planes[3] = r3 - r1; // Bottom: y <=  w
        f.planes[4] = r2;      // Far:    z >= 0 (reversed-Z)
        f.planes[5] = r3 - r2; // Near:   z <= w (reversed-Z)
        for (int i = 0; i < 6; ++i) {
            float len = f.planes[i].XYZ().Length();
            if (len > 1e-8f) f.planes[i] = f.planes[i] * (1.0f / len);
        }
        return f;
    }

    bool IntersectsSphere(const Vec3& center, float radius) const noexcept {
        for (int i = 0; i < 6; ++i) {
            float dist = Dot(planes[i].XYZ(), center) + planes[i].w;
            if (dist < -radius) return false;
        }
        return true;
    }

    bool IntersectsAABB(const Vec3& bmin, const Vec3& bmax) const noexcept {
        for (int i = 0; i < 6; ++i) {
            const Vec4& p = planes[i];
            Vec3 posVertex{
                (p.x >= 0.0f) ? bmax.x : bmin.x,
                (p.y >= 0.0f) ? bmax.y : bmin.y,
                (p.z >= 0.0f) ? bmax.z : bmin.z
            };
            if (Dot(p.XYZ(), posVertex) + p.w < 0.0f) return false;
        }
        return true;
    }
};

// ----------------------------------------------------------------------------
// Collision Primitives (Swept Segment vs OBB / AABB / Sphere)
// ----------------------------------------------------------------------------
struct AABB {
    Vec3 minPt{0.0f};
    Vec3 maxPt{0.0f};

    bool Contains(const Vec3& p) const noexcept {
        return p.x >= minPt.x && p.x <= maxPt.x &&
               p.y >= minPt.y && p.y <= maxPt.y &&
               p.z >= minPt.z && p.z <= maxPt.z;
    }
    Vec3 Center() const noexcept { return 0.5f * (minPt + maxPt); }
    Vec3 Extents() const noexcept { return 0.5f * (maxPt - minPt); }
};

struct LocalOBB {
    Vec3 center{0.0f};      // Center in aircraft local space
    Vec3 halfExtents{1.0f}; // Half extents in aircraft local space
};

// Segment p0->p1 vs local AABB (slab test). Returns true and sets outT in [0,1].
inline bool SegmentIntersectsAABB(const Vec3& p0, const Vec3& p1,
                                  const Vec3& boxCenter, const Vec3& halfExtents,
                                  float& outT, Vec3* outNormal = nullptr) noexcept {
    Vec3 d = p1 - p0;
    Vec3 bmin = boxCenter - halfExtents;
    Vec3 bmax = boxCenter + halfExtents;
    float tmin = 0.0f;
    float tmax = 1.0f;
    Vec3 hitNorm{0.0f, 1.0f, 0.0f};

    for (int i = 0; i < 3; ++i) {
        if (std::fabs(d[i]) < 1e-8f) {
            if (p0[i] < bmin[i] || p0[i] > bmax[i]) return false;
        } else {
            float invD = 1.0f / d[i];
            float t1 = (bmin[i] - p0[i]) * invD;
            float t2 = (bmax[i] - p0[i]) * invD;
            float signN = -1.0f;
            if (t1 > t2) {
                std::swap(t1, t2);
                signN = 1.0f;
            }
            if (t1 > tmin) {
                tmin = t1;
                hitNorm = {0.0f, 0.0f, 0.0f};
                hitNorm[i] = signN;
            }
            tmax = std::min(tmax, t2);
            if (tmin > tmax) return false;
        }
    }
    outT = tmin;
    if (outNormal) *outNormal = hitNorm;
    return true;
}

// Segment p0->p1 vs Sphere
inline bool SegmentIntersectsSphere(const Vec3& p0, const Vec3& p1,
                                    const Vec3& center, float radius,
                                    float& outT) noexcept {
    Vec3 d = p1 - p0;
    Vec3 m = p0 - center;
    float a = Dot(d, d);
    float b = Dot(m, d);
    float c = Dot(m, m) - radius * radius;
    if (c <= 0.0f) {
        outT = 0.0f;
        return true;
    }
    if (a < 1e-10f) return false;
    float disc = b * b - a * c;
    if (disc < 0.0f) return false;
    float t = (-b - std::sqrt(disc)) / a;
    if (t >= 0.0f && t <= 1.0f) {
        outT = t;
        return true;
    }
    return false;
}

// ----------------------------------------------------------------------------
// Deterministic PRNG (SplitMix64 / Xoshiro) & Procedural Noise
// ----------------------------------------------------------------------------
struct Rng64 {
    uint64_t state = kDefaultSeed;

    explicit constexpr Rng64(uint64_t seed = kDefaultSeed) noexcept : state(seed) {}

    uint64_t NextU64() noexcept {
        uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    float NextFloat01() noexcept {
        return static_cast<float>((NextU64() >> 40) * (1.0 / 16777216.0));
    }

    float Range(float lo, float hi) noexcept {
        return lo + (hi - lo) * NextFloat01();
    }

    int RangeInt(int lo, int hiInclusive) noexcept {
        if (hiInclusive <= lo) return lo;
        uint64_t span = static_cast<uint64_t>(hiInclusive - lo + 1);
        return lo + static_cast<int>(NextU64() % span);
    }
};

namespace noise {

inline uint32_t HashU32(uint32_t x) noexcept {
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

inline float Hash2D(int x, int y, uint32_t seed = 19440817u) noexcept {
    uint32_t h = HashU32(static_cast<uint32_t>(x) * 374761393u +
                         static_cast<uint32_t>(y) * 668265263u + seed * 1442695041u);
    return static_cast<float>(h & 0x00FFFFFFu) * (1.0f / 16777215.0f);
}

inline float Hash3D(int x, int y, int z, uint32_t seed = 19440817u) noexcept {
    uint32_t h = HashU32(static_cast<uint32_t>(x) * 374761393u +
                         static_cast<uint32_t>(y) * 668265263u +
                         static_cast<uint32_t>(z) * 2147483647u + seed * 1442695041u);
    return static_cast<float>(h & 0x00FFFFFFu) * (1.0f / 16777215.0f);
}

inline float Value2D(float x, float y, uint32_t seed = 19440817u) noexcept {
    int xi = static_cast<int>(std::floor(x));
    int yi = static_cast<int>(std::floor(y));
    float fx = x - static_cast<float>(xi);
    float fy = y - static_cast<float>(yi);
    float u = fx * fx * (3.0f - 2.0f * fx);
    float v = fy * fy * (3.0f - 2.0f * fy);
    float a = Hash2D(xi,     yi,     seed);
    float b = Hash2D(xi + 1, yi,     seed);
    float c = Hash2D(xi,     yi + 1, seed);
    float d = Hash2D(xi + 1, yi + 1, seed);
    return Lerp(Lerp(a, b, u), Lerp(c, d, u), v);
}

inline float Value3D(float x, float y, float z, uint32_t seed = 19440817u) noexcept {
    int xi = static_cast<int>(std::floor(x));
    int yi = static_cast<int>(std::floor(y));
    int zi = static_cast<int>(std::floor(z));
    float fx = x - static_cast<float>(xi);
    float fy = y - static_cast<float>(yi);
    float fz = z - static_cast<float>(zi);
    float u = fx * fx * (3.0f - 2.0f * fx);
    float v = fy * fy * (3.0f - 2.0f * fy);
    float w = fz * fz * (3.0f - 2.0f * fz);
    float n000 = Hash3D(xi,     yi,     zi,     seed);
    float n100 = Hash3D(xi + 1, yi,     zi,     seed);
    float n010 = Hash3D(xi,     yi + 1, zi,     seed);
    float n110 = Hash3D(xi + 1, yi + 1, zi,     seed);
    float n001 = Hash3D(xi,     yi,     zi + 1, seed);
    float n101 = Hash3D(xi + 1, yi,     zi + 1, seed);
    float n011 = Hash3D(xi,     yi + 1, zi + 1, seed);
    float n111 = Hash3D(xi + 1, yi + 1, zi + 1, seed);
    float nx00 = Lerp(n000, n100, u);
    float nx10 = Lerp(n010, n110, u);
    float nx01 = Lerp(n001, n101, u);
    float nx11 = Lerp(n011, n111, u);
    return Lerp(Lerp(nx00, nx10, v), Lerp(nx01, nx11, v), w);
}

inline float Fbm2D(float x, float y, int octaves = 5, uint32_t seed = 19440817u) noexcept {
    float sum = 0.0f;
    float amp = 0.5f;
    float freq = 1.0f;
    float norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * Value2D(x * freq, y * freq, seed + static_cast<uint32_t>(i * 97));
        norm += amp;
        freq *= 2.03f;
        amp *= 0.5f;
    }
    return sum / norm;
}

inline float Ridged2D(float x, float y, int octaves = 4, uint32_t seed = 19440817u) noexcept {
    float sum = 0.0f;
    float amp = 0.5f;
    float freq = 1.0f;
    float norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        float n = Value2D(x * freq, y * freq, seed + static_cast<uint32_t>(i * 131));
        float r = 1.0f - std::fabs(2.0f * n - 1.0f);
        sum += amp * r * r;
        norm += amp;
        freq *= 2.07f;
        amp *= 0.5f;
    }
    return sum / norm;
}

inline float Fbm3D(float x, float y, float z, int octaves = 3, uint32_t seed = 19440817u) noexcept {
    float sum = 0.0f;
    float amp = 0.5f;
    float freq = 1.0f;
    float norm = 0.0f;
    for (int i = 0; i < octaves; ++i) {
        sum += amp * Value3D(x * freq, y * freq, z * freq, seed + static_cast<uint32_t>(i * 193));
        norm += amp;
        freq *= 2.05f;
        amp *= 0.5f;
    }
    return sum / norm;
}

// Tileable 3D Worley cellular distance in [0, 1] for 3D cloud noise texture generation
inline float TileableWorley3D(float x, float y, float z, int cells, uint32_t seed) noexcept {
    float px = x * static_cast<float>(cells);
    float py = y * static_cast<float>(cells);
    float pz = z * static_cast<float>(cells);
    int ix = static_cast<int>(std::floor(px));
    int iy = static_cast<int>(std::floor(py));
    int iz = static_cast<int>(std::floor(pz));
    float minDistSq = 10.0f;

    auto Wrap = [cells](int v) -> int {
        int r = v % cells;
        return (r < 0) ? (r + cells) : r;
    };

    for (int dz = -1; dz <= 1; ++dz) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                int cx = Wrap(ix + dx);
                int cy = Wrap(iy + dy);
                int cz = Wrap(iz + dz);
                float ox = Hash3D(cx, cy, cz, seed);
                float oy = Hash3D(cx, cy, cz, seed + 17u);
                float oz = Hash3D(cx, cy, cz, seed + 53u);
                float fx = static_cast<float>(ix + dx) + ox - px;
                float fy = static_cast<float>(iy + dy) + oy - py;
                float fz = static_cast<float>(iz + dz) + oz - pz;
                float d2 = fx * fx + fy * fy + fz * fz;
                if (d2 < minDistSq) minDistSq = d2;
            }
        }
    }
    return 1.0f - Saturate(std::sqrt(minDistSq));
}

} // namespace noise

} // namespace bw
