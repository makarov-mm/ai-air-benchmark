// BREAKWATER - core math library (original implementation, no external dependencies).
//
// Conventions used across the whole project:
//  * Right-handed world: +X = east, +Y = up, +Z = south (north is -Z).
//    A design position (east, north, altitude) maps to (x, y, z) = (east, altitude, -north).
//  * Aircraft body frame: +X = right wing, +Y = up, +Z = aft (the nose points along -Z).
//    The identity orientation therefore faces north with wings level.
//  * Matrices are 4x4, column-major storage, column vectors: v' = M * v.
//    m[col * 4 + row]; translation lives in m[12], m[13], m[14].
//  * Clip space is Vulkan style: x right, y down, z in [0, 1]. The projection used
//    by the renderer is reversed-Z with an infinite far plane (near -> 1, infinity -> 0).
//  * Units: meters, kilograms, seconds, radians.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace bw {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kHalfPi = 1.57079632679489661923f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;
constexpr float kGravity = 9.80665f;
constexpr float kMsToKmh = 3.6f;
constexpr float kKmhToMs = 1.0f / 3.6f;

template <typename T> constexpr float f32(T v) { return static_cast<float>(v); }
template <typename T> constexpr int i32(T v) { return static_cast<int>(v); }
template <typename T> constexpr uint32_t u32(T v) { return static_cast<uint32_t>(v); }

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float saturate(float v) { return clampf(v, 0.0f, 1.0f); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float sqr(float v) { return v * v; }
inline float signf(float v) { return v < 0.0f ? -1.0f : (v > 0.0f ? 1.0f : 0.0f); }
inline float minf(float a, float b) { return a < b ? a : b; }
inline float maxf(float a, float b) { return a > b ? a : b; }
inline float absf(float v) { return v < 0.0f ? -v : v; }
inline float smoothstep(float e0, float e1, float x) {
    float t = saturate((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}
inline float smootherstep(float e0, float e1, float x) {
    float t = saturate((x - e0) / (e1 - e0));
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}
inline float remap(float v, float a0, float a1, float b0, float b1) {
    return b0 + (b1 - b0) * saturate((v - a0) / (a1 - a0));
}
// Wraps an angle to [-pi, pi].
inline float wrapPi(float a) {
    a = std::fmod(a + kPi, kTwoPi);
    if (a < 0.0f) a += kTwoPi;
    return a - kPi;
}
// Wraps an angle to [0, 2 pi).
inline float wrapTwoPi(float a) {
    a = std::fmod(a, kTwoPi);
    if (a < 0.0f) a += kTwoPi;
    return a;
}
inline float moveToward(float cur, float target, float maxDelta) {
    float d = target - cur;
    if (d > maxDelta) return cur + maxDelta;
    if (d < -maxDelta) return cur - maxDelta;
    return target;
}
// Fraction to blend toward a target for a first-order lag with the given rate (1/s).
inline float expBlend(float rate, float dt) { return 1.0f - std::exp(-rate * dt); }
// Smooth minimum (k is the blend width in the units of a and b).
inline float smoothMin(float a, float b, float k) {
    float h = saturate(0.5f + 0.5f * (b - a) / k);
    return lerpf(b, a, h) - k * h * (1.0f - h);
}
inline float smoothMax(float a, float b, float k) { return -smoothMin(-a, -b, k); }
inline bool isFinite(float v) { return std::isfinite(v); }

// ---------------------------------------------------------------------------------------------
struct Vec2 {
    float x = 0.0f, y = 0.0f;
    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}
};
inline Vec2 operator+(Vec2 a, Vec2 b) { return {a.x + b.x, a.y + b.y}; }
inline Vec2 operator-(Vec2 a, Vec2 b) { return {a.x - b.x, a.y - b.y}; }
inline Vec2 operator*(Vec2 a, float s) { return {a.x * s, a.y * s}; }
inline Vec2 operator*(float s, Vec2 a) { return {a.x * s, a.y * s}; }
inline Vec2 operator/(Vec2 a, float s) { return {a.x / s, a.y / s}; }
inline Vec2 operator-(Vec2 a) { return {-a.x, -a.y}; }
inline Vec2& operator+=(Vec2& a, Vec2 b) { a.x += b.x; a.y += b.y; return a; }
inline Vec2& operator-=(Vec2& a, Vec2 b) { a.x -= b.x; a.y -= b.y; return a; }
inline float dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
inline float cross(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
inline float length(Vec2 a) { return std::sqrt(dot(a, a)); }
inline float lengthSq(Vec2 a) { return dot(a, a); }
inline Vec2 normalize(Vec2 a) {
    float l = length(a);
    return l > 1e-12f ? a / l : Vec2{0.0f, 0.0f};
}
inline Vec2 lerp(Vec2 a, Vec2 b, float t) { return a + (b - a) * t; }
inline Vec2 perp(Vec2 a) { return {-a.y, a.x}; }

// ---------------------------------------------------------------------------------------------
struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    constexpr explicit Vec3(float s) : x(s), y(s), z(s) {}
    float& operator[](int i) { return i == 0 ? x : (i == 1 ? y : z); }
    float operator[](int i) const { return i == 0 ? x : (i == 1 ? y : z); }
};
inline constexpr Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline constexpr Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline constexpr Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline constexpr Vec3 operator*(float s, Vec3 a) { return {a.x * s, a.y * s, a.z * s}; }
inline constexpr Vec3 operator*(Vec3 a, Vec3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
inline constexpr Vec3 operator/(Vec3 a, float s) { return {a.x / s, a.y / s, a.z / s}; }
inline constexpr Vec3 operator-(Vec3 a) { return {-a.x, -a.y, -a.z}; }
inline Vec3& operator+=(Vec3& a, Vec3 b) { a.x += b.x; a.y += b.y; a.z += b.z; return a; }
inline Vec3& operator-=(Vec3& a, Vec3 b) { a.x -= b.x; a.y -= b.y; a.z -= b.z; return a; }
inline Vec3& operator*=(Vec3& a, float s) { a.x *= s; a.y *= s; a.z *= s; return a; }
inline constexpr float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline constexpr Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline constexpr float lengthSq(Vec3 a) { return dot(a, a); }
inline Vec3 normalize(Vec3 a) {
    float l = length(a);
    return l > 1e-12f ? a / l : Vec3{0.0f, 0.0f, 0.0f};
}
// Normalizes with a fallback direction for degenerate input.
inline Vec3 normalizeOr(Vec3 a, Vec3 fallback) {
    float l = length(a);
    return l > 1e-9f ? a / l : fallback;
}
inline Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
inline Vec3 vmin(Vec3 a, Vec3 b) { return {minf(a.x, b.x), minf(a.y, b.y), minf(a.z, b.z)}; }
inline Vec3 vmax(Vec3 a, Vec3 b) { return {maxf(a.x, b.x), maxf(a.y, b.y), maxf(a.z, b.z)}; }
inline Vec3 vabs(Vec3 a) { return {absf(a.x), absf(a.y), absf(a.z)}; }
inline float distance(Vec3 a, Vec3 b) { return length(a - b); }
inline bool isFinite(Vec3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
inline Vec3 reflect(Vec3 v, Vec3 n) { return v - n * (2.0f * dot(v, n)); }
// Any unit vector perpendicular to n.
inline Vec3 anyPerpendicular(Vec3 n) {
    Vec3 a = absf(n.x) < 0.7f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f};
    return normalize(cross(n, a));
}

// Design-space helper: (east, north, altitude) -> world (x, y, z).
inline constexpr Vec3 enu(float east, float north, float alt) { return {east, alt, -north}; }
// Compass heading in radians [0, 2 pi): 0 = north (-Z), pi/2 = east (+X), clockwise from above.
inline float headingOf(Vec3 dir) { return wrapTwoPi(std::atan2(dir.x, -dir.z)); }
inline Vec3 headingDir(float heading) { return {std::sin(heading), 0.0f, -std::cos(heading)}; }

// ---------------------------------------------------------------------------------------------
struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    constexpr Vec4() = default;
    constexpr Vec4(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
    constexpr Vec4(Vec3 v, float w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    constexpr Vec3 xyz() const { return {x, y, z}; }
};
inline Vec4 operator+(Vec4 a, Vec4 b) { return {a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w}; }
inline Vec4 operator-(Vec4 a, Vec4 b) { return {a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w}; }
inline Vec4 operator*(Vec4 a, float s) { return {a.x * s, a.y * s, a.z * s, a.w * s}; }
inline Vec4 lerp(Vec4 a, Vec4 b, float t) { return a + (b - a) * t; }

// ---------------------------------------------------------------------------------------------
// Unit quaternion (x, y, z, w). Rotates body-frame vectors into the parent frame.
struct Quat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    constexpr Quat() = default;
    constexpr Quat(float x_, float y_, float z_, float w_) : x(x_), y(y_), z(z_), w(w_) {}
};
inline Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}
inline Quat conjugate(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }
inline float dot(Quat a, Quat b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
inline Quat normalize(Quat q) {
    float l = std::sqrt(dot(q, q));
    if (l < 1e-12f) return Quat{};
    float inv = 1.0f / l;
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}
inline Quat quatAxisAngle(Vec3 axis, float angle) {
    float h = angle * 0.5f;
    float s = std::sin(h);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(h)};
}
inline Vec3 rotate(Quat q, Vec3 v) {
    // v' = v + 2 * cross(q.xyz, cross(q.xyz, v) + q.w * v)
    Vec3 u{q.x, q.y, q.z};
    Vec3 t = cross(u, v) * 2.0f;
    return v + t * q.w + cross(u, t);
}
inline Vec3 rotateInv(Quat q, Vec3 v) { return rotate(conjugate(q), v); }
// Normalized linear interpolation along the shortest arc.
inline Quat nlerp(Quat a, Quat b, float t) {
    float d = dot(a, b);
    float s = d < 0.0f ? -1.0f : 1.0f;
    return normalize(Quat{a.x + (b.x * s - a.x) * t, a.y + (b.y * s - a.y) * t,
                          a.z + (b.z * s - a.z) * t, a.w + (b.w * s - a.w) * t});
}
inline Quat slerp(Quat a, Quat b, float t) {
    float d = dot(a, b);
    if (d < 0.0f) { b = Quat{-b.x, -b.y, -b.z, -b.w}; d = -d; }
    if (d > 0.9995f) return nlerp(a, b, t);
    float th = std::acos(clampf(d, -1.0f, 1.0f));
    float sa = std::sin((1.0f - t) * th), sb = std::sin(t * th), inv = 1.0f / std::sin(th);
    return {(a.x * sa + b.x * sb) * inv, (a.y * sa + b.y * sb) * inv,
            (a.z * sa + b.z * sb) * inv, (a.w * sa + b.w * sb) * inv};
}
// Integrates a body-frame angular velocity over dt (first order plus renormalization).
inline Quat integrateBodyRate(Quat q, Vec3 omegaBody, float dt) {
    Quat dq{omegaBody.x * dt * 0.5f, omegaBody.y * dt * 0.5f, omegaBody.z * dt * 0.5f, 0.0f};
    Quat r = q * dq;
    return normalize(Quat{q.x + r.x, q.y + r.y, q.z + r.z, q.w + r.w});
}
// Builds an orientation from compass heading, pitch (nose up positive) and bank (right wing down positive).
inline Quat quatFromHeadingPitchBank(float heading, float pitch, float bank) {
    Quat qy = quatAxisAngle({0.0f, 1.0f, 0.0f}, -heading);
    Quat qx = quatAxisAngle({1.0f, 0.0f, 0.0f}, pitch);
    Quat qz = quatAxisAngle({0.0f, 0.0f, 1.0f}, -bank); // +Z points aft: a negative rotation lowers the right wing
    return qy * qx * qz;
}
// Shortest rotation taking unit vector a to unit vector b.
inline Quat quatFromTo(Vec3 a, Vec3 b) {
    float d = dot(a, b);
    if (d > 0.99999f) return Quat{};
    if (d < -0.99999f) return quatAxisAngle(anyPerpendicular(a), kPi);
    Vec3 c = cross(a, b);
    return normalize(Quat{c.x, c.y, c.z, 1.0f + d});
}
// Orientation whose forward (-Z) axis is 'forward' and whose up axis is as close as possible to 'up'.
Quat quatLookRotation(Vec3 forward, Vec3 up);

// ---------------------------------------------------------------------------------------------
struct Mat3 {
    Vec3 c0{1.0f, 0.0f, 0.0f}, c1{0.0f, 1.0f, 0.0f}, c2{0.0f, 0.0f, 1.0f};
};
inline Vec3 operator*(const Mat3& m, Vec3 v) { return m.c0 * v.x + m.c1 * v.y + m.c2 * v.z; }
inline Mat3 mat3FromQuat(Quat q) {
    Mat3 m;
    m.c0 = rotate(q, {1.0f, 0.0f, 0.0f});
    m.c1 = rotate(q, {0.0f, 1.0f, 0.0f});
    m.c2 = rotate(q, {0.0f, 0.0f, 1.0f});
    return m;
}
inline Mat3 transpose(const Mat3& m) {
    Mat3 r;
    r.c0 = {m.c0.x, m.c1.x, m.c2.x};
    r.c1 = {m.c0.y, m.c1.y, m.c2.y};
    r.c2 = {m.c0.z, m.c1.z, m.c2.z};
    return r;
}

struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float& at(int row, int col) { return m[col * 4 + row]; }
    float at(int row, int col) const { return m[col * 4 + row]; }
    Vec3 translation() const { return {m[12], m[13], m[14]}; }
    Vec3 axisX() const { return {m[0], m[1], m[2]}; }
    Vec3 axisY() const { return {m[4], m[5], m[6]}; }
    Vec3 axisZ() const { return {m[8], m[9], m[10]}; }
};
Mat4 operator*(const Mat4& a, const Mat4& b);
inline Vec4 operator*(const Mat4& a, Vec4 v) {
    return {a.m[0] * v.x + a.m[4] * v.y + a.m[8] * v.z + a.m[12] * v.w,
            a.m[1] * v.x + a.m[5] * v.y + a.m[9] * v.z + a.m[13] * v.w,
            a.m[2] * v.x + a.m[6] * v.y + a.m[10] * v.z + a.m[14] * v.w,
            a.m[3] * v.x + a.m[7] * v.y + a.m[11] * v.z + a.m[15] * v.w};
}
inline Vec3 transformPoint(const Mat4& a, Vec3 p) {
    return {a.m[0] * p.x + a.m[4] * p.y + a.m[8] * p.z + a.m[12],
            a.m[1] * p.x + a.m[5] * p.y + a.m[9] * p.z + a.m[13],
            a.m[2] * p.x + a.m[6] * p.y + a.m[10] * p.z + a.m[14]};
}
inline Vec3 transformDir(const Mat4& a, Vec3 d) {
    return {a.m[0] * d.x + a.m[4] * d.y + a.m[8] * d.z, a.m[1] * d.x + a.m[5] * d.y + a.m[9] * d.z,
            a.m[2] * d.x + a.m[6] * d.y + a.m[10] * d.z};
}
Mat4 mat4Translation(Vec3 t);
Mat4 mat4Scale(Vec3 s);
Mat4 mat4FromQuat(Quat q);
Mat4 mat4Compose(Vec3 pos, Quat q);
Mat4 mat4Compose(Vec3 pos, Quat q, Vec3 scale);
Mat4 mat4RotationAxis(Vec3 axis, float angle);
// Rotation by 'angle' around a line through 'pivot' with direction 'axis'.
Mat4 mat4RotationAbout(Vec3 pivot, Vec3 axis, float angle);
Mat4 transpose(const Mat4& a);
// Inverse of a rigid transform (rotation + translation only).
Mat4 inverseRigid(const Mat4& a);
// General 4x4 inverse (returns identity for singular input).
Mat4 inverse(const Mat4& a);
// Right-handed view matrix looking from 'eye' along 'forward'.
Mat4 mat4LookDir(Vec3 eye, Vec3 forward, Vec3 up);
// Reversed-Z, infinite far plane, Vulkan clip space (y down, depth 1 at the near plane, 0 at infinity).
Mat4 mat4PerspectiveReversedZ(float fovYRadians, float aspect, float zNear);
// Orthographic projection for Vulkan clip space, depth 0 at zNear and 1 at zFar (standard Z).
Mat4 mat4Ortho(float left, float right, float bottom, float top, float zNear, float zFar);

// ---------------------------------------------------------------------------------------------
// Critically damped spring (smooth follow) for a scalar and for a vector. This is the exact
// solution x(t) = target + (c1 + c2 t) exp(-omega t) of the critically damped oscillator.
inline void smoothDamp(float& value, float& velocity, float target, float smoothTime, float dt) {
    float omega = 2.0f / maxf(smoothTime, 1e-4f);
    float decay = std::exp(-omega * dt);
    float change = value - target;
    float temp = (velocity + omega * change) * dt;
    velocity = (velocity - omega * temp) * decay;
    value = target + (change + temp) * decay;
}
inline void smoothDamp(Vec3& value, Vec3& velocity, Vec3 target, float smoothTime, float dt) {
    smoothDamp(value.x, velocity.x, target.x, smoothTime, dt);
    smoothDamp(value.y, velocity.y, target.y, smoothTime, dt);
    smoothDamp(value.z, velocity.z, target.z, smoothTime, dt);
}

// ---------------------------------------------------------------------------------------------
// Geometry helpers used by collision and culling code.
struct Aabb {
    Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
    void expand(Vec3 p) { lo = vmin(lo, p); hi = vmax(hi, p); }
    Vec3 center() const { return (lo + hi) * 0.5f; }
    Vec3 halfSize() const { return (hi - lo) * 0.5f; }
    bool valid() const { return lo.x <= hi.x; }
};

// Segment (p0 -> p1) against an axis-aligned box centered at the origin with half extents 'h'.
// Returns true and the entry fraction t in [0, 1] plus the entry face normal when the segment hits.
bool segmentVsBox(Vec3 p0, Vec3 p1, Vec3 h, float& tHit, Vec3& normal);
// Segment against a sphere. Returns the first intersection fraction.
bool segmentVsSphere(Vec3 p0, Vec3 p1, Vec3 center, float radius, float& tHit);
// Closest distance between a point and a segment.
float pointSegmentDistance(Vec3 p, Vec3 a, Vec3 b, float* tOut = nullptr);

struct Frustum {
    Vec4 planes[5]; // left, right, bottom, top, near (infinite far plane)
};
Frustum frustumFromViewProj(const Mat4& viewProj);
bool frustumIntersectsSphere(const Frustum& f, Vec3 center, float radius);
bool frustumIntersectsAabb(const Frustum& f, Vec3 lo, Vec3 hi);

} // namespace bw
