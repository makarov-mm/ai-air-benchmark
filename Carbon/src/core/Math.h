#pragma once

#include <cmath>
#include <cstdint>
#include <algorithm>

namespace bw {

inline constexpr uint32_t kFixedWorldSeed = 19440817u;
inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kTwoPi = 6.28318530717958647692f;
inline constexpr float kHalfPi = 1.57079632679489661923f;
inline constexpr float kDegToRad = kPi / 180.0f;
inline constexpr float kRadToDeg = 180.0f / kPi;
inline constexpr float kGravity = 9.80665f;
inline constexpr float kSeaLevelDensity = 1.225f;

inline float Clamp(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float Saturate(float v) {
    return Clamp(v, 0.0f, 1.0f);
}

inline float Lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

inline float SmoothStep(float edge0, float edge1, float x) {
    if (std::fabs(edge1 - edge0) < 1e-7f) return x >= edge1 ? 1.0f : 0.0f;
    float t = Saturate((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

inline float SmootherStep(float edge0, float edge1, float x) {
    if (std::fabs(edge1 - edge0) < 1e-7f) return x >= edge1 ? 1.0f : 0.0f;
    float t = Saturate((x - edge0) / (edge1 - edge0));
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

inline float WrapAngleRad(float a) {
    while (a > kPi) a -= kTwoPi;
    while (a < -kPi) a += kTwoPi;
    return a;
}

inline float WrapHeadingDeg(float deg) {
    float r = std::fmod(deg, 360.0f);
    if (r < 0.0f) r += 360.0f;
    return r;
}

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}

    Vec2 operator+(const Vec2& r) const { return {x + r.x, y + r.y}; }
    Vec2 operator-(const Vec2& r) const { return {x - r.x, y - r.y}; }
    Vec2 operator-() const { return {-x, -y}; }
    Vec2 operator*(float s) const { return {x * s, y * s}; }
    Vec2 operator/(float s) const { return {x / s, y / s}; }
    Vec2& operator+=(const Vec2& r) { x += r.x; y += r.y; return *this; }
    Vec2& operator-=(const Vec2& r) { x -= r.x; y -= r.y; return *this; }
    Vec2& operator*=(float s) { x *= s; y *= s; return *this; }

    float Dot(const Vec2& r) const { return x * r.x + y * r.y; }
    float LengthSq() const { return x * x + y * y; }
    float Length() const { return std::sqrt(LengthSq()); }
    Vec2 Normalized() const {
        float len = Length();
        return len > 1e-7f ? (*this / len) : Vec2{0.0f, 0.0f};
    }
};

inline Vec2 operator*(float s, const Vec2& v) { return {v.x * s, v.y * s}; }

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    Vec3 operator+(const Vec3& r) const { return {x + r.x, y + r.y, z + r.z}; }
    Vec3 operator-(const Vec3& r) const { return {x - r.x, y - r.y, z - r.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3& operator+=(const Vec3& r) { x += r.x; y += r.y; z += r.z; return *this; }
    Vec3& operator-=(const Vec3& r) { x -= r.x; y -= r.y; z -= r.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }

    float Dot(const Vec3& r) const { return x * r.x + y * r.y + z * r.z; }
    Vec3 Cross(const Vec3& r) const {
        return {
            y * r.z - z * r.y,
            z * r.x - x * r.z,
            x * r.y - y * r.x
        };
    }
    float LengthSq() const { return x * x + y * y + z * z; }
    float Length() const { return std::sqrt(LengthSq()); }
    Vec3 Normalized(const Vec3& fallback = {0.0f, 0.0f, -1.0f}) const {
        float len = Length();
        return len > 1e-7f ? (*this / len) : fallback;
    }
    bool IsFinite() const {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
    }
};

inline Vec3 operator*(float s, const Vec3& v) { return {v.x * s, v.y * s, v.z * s}; }
inline Vec3 Lerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }
inline Vec3 ComponentMul(const Vec3& a, const Vec3& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline Vec3 ComponentMin(const Vec3& a, const Vec3& b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}
inline Vec3 ComponentMax(const Vec3& a, const Vec3& b) {
    return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 0.0f;

    constexpr Vec4() = default;
    constexpr Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    constexpr Vec4(const Vec3& v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    Vec3 XYZ() const { return {x, y, z}; }
};

// Geographic coordinates: (east, north, altitude) in meters.
// Right-handed Cartesian mapping: (x, y, z) = (east, altitude, -north).
// North = heading 000 deg (-Z), East = heading 090 deg (+X), Altitude = +Y.
struct GeoPos {
    float east = 0.0f;
    float north = 0.0f;
    float altitude = 0.0f;
};

inline constexpr Vec3 GeoToWorld(float east, float north, float altitude) {
    return {east, altitude, -north};
}

inline constexpr Vec3 GeoToWorld(const GeoPos& g) {
    return {g.east, g.altitude, -g.north};
}

inline constexpr GeoPos WorldToGeo(const Vec3& w) {
    return {w.x, -w.z, w.y};
}

// Clockwise heading in degrees from world horizontal forward vector (0 = North = -Z, 90 = East = +X).
inline float HeadingDegFromForward(const Vec3& fwd) {
    float east = fwd.x;
    float north = -fwd.z;
    if (east * east + north * north < 1e-8f) return 0.0f;
    float rad = std::atan2(east, north);
    return WrapHeadingDeg(rad * kRadToDeg);
}

inline Vec3 DirectionFromAzimuthElevationDeg(float azimuthDeg, float elevationDeg) {
    float az = azimuthDeg * kDegToRad;
    float el = elevationDeg * kDegToRad;
    float cosEl = std::cos(el);
    float east = cosEl * std::sin(az);
    float north = cosEl * std::cos(az);
    float up = std::sin(el);
    return GeoToWorld(east, north, up).Normalized();
}

struct Mat3 {
    // Column-major: m[col * 3 + row]
    float m[9] = {
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f
    };

    static Mat3 Identity() { return Mat3{}; }
    static Mat3 Diagonal(float d0, float d1, float d2) {
        Mat3 r{};
        r.m[0] = d0; r.m[4] = d1; r.m[8] = d2;
        return r;
    }

    Vec3 operator*(const Vec3& v) const {
        return {
            m[0] * v.x + m[3] * v.y + m[6] * v.z,
            m[1] * v.x + m[4] * v.y + m[7] * v.z,
            m[2] * v.x + m[5] * v.y + m[8] * v.z
        };
    }

    Mat3 Transposed() const {
        Mat3 r{};
        r.m[0] = m[0]; r.m[3] = m[1]; r.m[6] = m[2];
        r.m[1] = m[3]; r.m[4] = m[4]; r.m[7] = m[5];
        r.m[2] = m[6]; r.m[5] = m[7]; r.m[8] = m[8];
        return r;
    }
};

// Column-major 4x4 matrix matching GLSL layout (m[col * 4 + row]).
struct Mat4 {
    float m[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };

    static Mat4 Identity() { return Mat4{}; }
    static Mat4 Translation(const Vec3& t);
    static Mat4 Scale(const Vec3& s);
    static Mat4 RotationAxisAngle(const Vec3& axis, float angleRad);
    static Mat4 LookAtRH(const Vec3& eye, const Vec3& target, const Vec3& up);
    // Vulkan clip space: X [-1,1], Y [-1,1] top-down (flipped), Z [0,1] Reversed-Z (zNear -> 1, zFar -> 0).
    static Mat4 PerspectiveVulkanReversedZ(float fovYRad, float aspect, float zNear, float zFar);
    // Vulkan orthographic depth [0,1] (zNear -> 0, zFar -> 1) for shadow cascades and UI.
    static Mat4 OrthoVulkanZeroToOne(float left, float right, float bottom, float top, float zNear, float zFar);

    Mat4 operator*(const Mat4& r) const;
    Vec4 operator*(const Vec4& v) const;
    Vec3 TransformPoint(const Vec3& p) const;
    Vec3 TransformDir(const Vec3& d) const;
    Mat4 Inverted() const;
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    constexpr Quat() = default;
    constexpr Quat(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}

    static Quat Identity() { return {0.0f, 0.0f, 0.0f, 1.0f}; }
    static Quat FromAxisAngle(const Vec3& axis, float angleRad);
    // Heading clockwise from North (-Z), Pitch nose-up (+X), Roll right-bank (-Z).
    static Quat FromHeadingPitchRollDeg(float headingDeg, float pitchDeg, float rollDeg);
    static Quat LookRotation(const Vec3& forward, const Vec3& upHint);
    static Quat Slerp(const Quat& a, const Quat& b, float t);

    Quat Conjugate() const { return {-x, -y, -z, w}; }
    float LengthSq() const { return x * x + y * y + z * z + w * w; }
    float Length() const { return std::sqrt(LengthSq()); }
    Quat Normalized() const;
    bool IsFinite() const {
        return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && std::isfinite(w);
    }

    Quat operator*(const Quat& r) const;
    Vec3 Rotate(const Vec3& v) const;
    Vec3 InverseRotate(const Vec3& v) const { return Conjugate().Rotate(v); }

    Vec3 Forward() const { return Rotate({0.0f, 0.0f, -1.0f}); }
    Vec3 Right() const { return Rotate({1.0f, 0.0f, 0.0f}); }
    Vec3 Up() const { return Rotate({0.0f, 1.0f, 0.0f}); }

    Mat3 ToMat3() const;
    Mat4 ToMat4() const;

    // Integrate body-space angular velocity omegaBody over dt.
    Quat IntegrateBodyAngularVelocity(const Vec3& omegaBody, float dt) const;
};

struct AABB {
    Vec3 min{1e30f, 1e30f, 1e30f};
    Vec3 max{-1e30f, -1e30f, -1e30f};

    void Expand(const Vec3& p) {
        min = ComponentMin(min, p);
        max = ComponentMax(max, p);
    }
    Vec3 Center() const { return (min + max) * 0.5f; }
    Vec3 HalfExtents() const { return (max - min) * 0.5f; }
    bool Contains(const Vec3& p) const {
        return p.x >= min.x && p.x <= max.x &&
               p.y >= min.y && p.y <= max.y &&
               p.z >= min.z && p.z <= max.z;
    }
};

struct OBB {
    Vec3 center{};
    Vec3 halfExtents{};
    Quat orientation = Quat::Identity();
};

struct SegmentHit {
    bool hit = false;
    float t = 1.0f;          // Normalized [0, 1] along segment
    Vec3 worldPoint{};
    Vec3 worldNormal{0.0f, 1.0f, 0.0f};
    Vec3 localPoint{};
    Vec3 localNormal{0.0f, 1.0f, 0.0f};
};

// Exact swept segment [p0, p1] intersection against local AABB [boxCenter - halfExtents, boxCenter + halfExtents]
// transformed into world space by (bodyPos, bodyRot).
SegmentHit IntersectSegmentLocalBox(
    const Vec3& worldP0,
    const Vec3& worldP1,
    const Vec3& bodyPos,
    const Quat& bodyRot,
    const Vec3& localBoxCenter,
    const Vec3& localHalfExtents,
    float inflateRadius = 0.0f);

SegmentHit IntersectSegmentAABB(
    const Vec3& worldP0,
    const Vec3& worldP1,
    const AABB& box,
    float inflateRadius = 0.0f);

bool IntersectSphereOBB(
    const Vec3& sphereCenter,
    float sphereRadius,
    const OBB& box,
    Vec3* outClosestPoint = nullptr,
    Vec3* outPushNormal = nullptr,
    float* outPenetration = nullptr);

struct Frustum {
    Vec4 planes[6]{}; // ax + by + cz + d >= 0 is inside
    static Frustum FromViewProjReversedZ(const Mat4& vp);
    bool IntersectsSphere(const Vec3& center, float radius) const;
};

// Critically damped spring filter for camera and control smoothing.
void CriticallyDampedSpring(
    float& current,
    float& velocity,
    float target,
    float omega,
    float dt);

void CriticallyDampedSpringVec3(
    Vec3& current,
    Vec3& velocity,
    const Vec3& target,
    float omega,
    float dt);

} // namespace bw
