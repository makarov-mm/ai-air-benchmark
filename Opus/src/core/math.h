// BREAKWATER - vector, matrix and quaternion math.
//
// Conventions used everywhere in the project
//   World space   right-handed, meters: x = east, y = altitude, z = -north (south).
//   Body space    right-handed, meters: x = right wing, y = up, z = aft. The nose points along -z.
//                 The identity orientation is wings level with the nose on heading 000.
//   Rotations     +x pitches the nose up, +y yaws the nose left, +z rolls to the left.
//   Matrices      column-major storage, column vectors, v' = M * v, identical to GLSL.
//   Clip space    Vulkan: x right, y down, z in [0, 1] with reversed depth (1 = near, 0 = infinity).
//   Units         meters, kilograms, seconds, radians.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace bw {

inline constexpr double kPi = std::numbers::pi;
inline constexpr float  kPiF = std::numbers::pi_v<float>;
inline constexpr double kGravity = 9.80665;

template <class T> constexpr T Radians(T degrees) { return degrees * static_cast<T>(kPi / 180.0); }
template <class T> constexpr T Degrees(T radians) { return radians * static_cast<T>(180.0 / kPi); }
template <class T> constexpr T Square(T v) { return v * v; }
template <class T> constexpr T Clamp(T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }
template <class T> constexpr T Saturate(T v) { return Clamp(v, T(0), T(1)); }
template <class T> constexpr T Lerp(T a, T b, T t) { return a + (b - a) * t; }
template <class T> constexpr T Remap(T v, T a, T b, T c, T d) { return c + (d - c) * Saturate((v - a) / (b - a)); }
template <class T> constexpr T Smooth01(T t) { return t * t * (T(3) - T(2) * t); }
template <class T> constexpr T SmoothStep(T a, T b, T v) { return Smooth01(Saturate((v - a) / (b - a))); }

/// Moves a value toward a target by at most the given step.
template <class T> constexpr T Approach(T value, T target, T step) {
    return value < target ? std::min(value + step, target) : std::max(value - step, target);
}
/// Frame-rate independent exponential smoothing factor.
template <class T> T Damp(T rate, T dt) { return T(1) - std::exp(-rate * dt); }

/// Wraps an angle into (-pi, pi].
template <class T> T WrapAngle(T a) {
    const T two = static_cast<T>(2.0 * kPi);
    a = std::fmod(a, two);
    if (a > static_cast<T>(kPi)) a -= two;
    if (a <= -static_cast<T>(kPi)) a += two;
    return a;
}

template <class T> struct Vec2T {
    T x{}, y{};
    constexpr Vec2T() = default;
    constexpr Vec2T(T x_, T y_) : x(x_), y(y_) {}
    template <class U> constexpr explicit Vec2T(const Vec2T<U>& o) : x(static_cast<T>(o.x)), y(static_cast<T>(o.y)) {}
    constexpr Vec2T operator+(Vec2T o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2T operator-(Vec2T o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2T operator*(T s) const { return {x * s, y * s}; }
    constexpr Vec2T operator/(T s) const { return {x / s, y / s}; }
    constexpr Vec2T operator-() const { return {-x, -y}; }
    constexpr Vec2T& operator+=(Vec2T o) { x += o.x; y += o.y; return *this; }
    constexpr Vec2T& operator-=(Vec2T o) { x -= o.x; y -= o.y; return *this; }
    constexpr bool operator==(const Vec2T&) const = default;
};
template <class T> constexpr T Dot(Vec2T<T> a, Vec2T<T> b) { return a.x * b.x + a.y * b.y; }
template <class T> constexpr T Cross(Vec2T<T> a, Vec2T<T> b) { return a.x * b.y - a.y * b.x; }
template <class T> T Length(Vec2T<T> v) { return std::sqrt(Dot(v, v)); }
template <class T> Vec2T<T> Normalize(Vec2T<T> v) { const T l = Length(v); return l > T(1e-12) ? v / l : Vec2T<T>{}; }
template <class T> constexpr Vec2T<T> Lerp(Vec2T<T> a, Vec2T<T> b, T t) { return a + (b - a) * t; }

template <class T> struct Vec3T {
    T x{}, y{}, z{};
    constexpr Vec3T() = default;
    constexpr Vec3T(T x_, T y_, T z_) : x(x_), y(y_), z(z_) {}
    template <class U> constexpr explicit Vec3T(const Vec3T<U>& o)
        : x(static_cast<T>(o.x)), y(static_cast<T>(o.y)), z(static_cast<T>(o.z)) {}
    constexpr Vec3T operator+(const Vec3T& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3T operator-(const Vec3T& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3T operator*(const Vec3T& o) const { return {x * o.x, y * o.y, z * o.z}; }
    constexpr Vec3T operator*(T s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3T operator/(T s) const { return {x / s, y / s, z / s}; }
    constexpr Vec3T operator-() const { return {-x, -y, -z}; }
    constexpr Vec3T& operator+=(const Vec3T& o) { x += o.x; y += o.y; z += o.z; return *this; }
    constexpr Vec3T& operator-=(const Vec3T& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    constexpr Vec3T& operator*=(T s) { x *= s; y *= s; z *= s; return *this; }
    constexpr bool operator==(const Vec3T&) const = default;
};
template <class T> constexpr Vec3T<T> operator*(T s, const Vec3T<T>& v) { return v * s; }
template <class T> constexpr T Dot(const Vec3T<T>& a, const Vec3T<T>& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
template <class T> constexpr Vec3T<T> Cross(const Vec3T<T>& a, const Vec3T<T>& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
template <class T> constexpr T LengthSq(const Vec3T<T>& v) { return Dot(v, v); }
template <class T> T Length(const Vec3T<T>& v) { return std::sqrt(Dot(v, v)); }
template <class T> T Distance(const Vec3T<T>& a, const Vec3T<T>& b) { return Length(a - b); }
template <class T> Vec3T<T> Normalize(const Vec3T<T>& v, const Vec3T<T>& fallback = {}) {
    const T l = Length(v);
    return l > T(1e-12) ? v / l : fallback;
}
template <class T> constexpr Vec3T<T> Lerp(const Vec3T<T>& a, const Vec3T<T>& b, T t) { return a + (b - a) * t; }
template <class T> bool IsFinite(const Vec3T<T>& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
/// Limits the length of a vector.
template <class T> Vec3T<T> ClampLength(const Vec3T<T>& v, T maximum) {
    const T l = Length(v);
    return l > maximum && l > T(0) ? v * (maximum / l) : v;
}
/// Returns any unit vector perpendicular to v.
template <class T> Vec3T<T> AnyPerpendicular(const Vec3T<T>& v) {
    const Vec3T<T> axis = std::abs(v.y) < T(0.9) * Length(v) ? Vec3T<T>{0, 1, 0} : Vec3T<T>{1, 0, 0};
    return Normalize(Cross(axis, v));
}

template <class T> struct Vec4T {
    T x{}, y{}, z{}, w{};
    constexpr Vec4T() = default;
    constexpr Vec4T(T x_, T y_, T z_, T w_) : x(x_), y(y_), z(z_), w(w_) {}
    constexpr Vec4T(const Vec3T<T>& v, T w_) : x(v.x), y(v.y), z(v.z), w(w_) {}
    constexpr Vec4T operator+(const Vec4T& o) const { return {x + o.x, y + o.y, z + o.z, w + o.w}; }
    constexpr Vec4T operator-(const Vec4T& o) const { return {x - o.x, y - o.y, z - o.z, w - o.w}; }
    constexpr Vec4T operator*(T s) const { return {x * s, y * s, z * s, w * s}; }
    constexpr Vec3T<T> Xyz() const { return {x, y, z}; }
    constexpr bool operator==(const Vec4T&) const = default;
};
template <class T> constexpr T Dot(const Vec4T<T>& a, const Vec4T<T>& b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
template <class T> constexpr Vec4T<T> Lerp(const Vec4T<T>& a, const Vec4T<T>& b, T t) { return a + (b - a) * t; }

using Vec2 = Vec2T<float>;
using Vec3 = Vec3T<float>;
using Vec4 = Vec4T<float>;
using Vec2d = Vec2T<double>;
using Vec3d = Vec3T<double>;

/// Unit quaternion that rotates body vectors into world space.
template <class T> struct QuatT {
    T x{}, y{}, z{}, w{T(1)};
    constexpr QuatT() = default;
    constexpr QuatT(T x_, T y_, T z_, T w_) : x(x_), y(y_), z(z_), w(w_) {}
    template <class U> constexpr explicit QuatT(const QuatT<U>& o)
        : x(static_cast<T>(o.x)), y(static_cast<T>(o.y)), z(static_cast<T>(o.z)), w(static_cast<T>(o.w)) {}
    constexpr QuatT operator*(const QuatT& o) const {
        return {w * o.x + x * o.w + y * o.z - z * o.y, w * o.y - x * o.z + y * o.w + z * o.x,
                w * o.z + x * o.y - y * o.x + z * o.w, w * o.w - x * o.x - y * o.y - z * o.z};
    }
    constexpr QuatT Conjugate() const { return {-x, -y, -z, w}; }
    constexpr Vec3T<T> Rotate(const Vec3T<T>& v) const {
        const Vec3T<T> u{x, y, z};
        const Vec3T<T> t = Cross(u, v) * T(2);
        return v + t * w + Cross(u, t);
    }
    constexpr Vec3T<T> InverseRotate(const Vec3T<T>& v) const { return Conjugate().Rotate(v); }
    static QuatT AxisAngle(const Vec3T<T>& unitAxis, T angle) {
        const T s = std::sin(angle * T(0.5));
        return {unitAxis.x * s, unitAxis.y * s, unitAxis.z * s, std::cos(angle * T(0.5))};
    }
    static QuatT FromRotationVector(const Vec3T<T>& v) {
        const T angle = Length(v);
        if (angle < T(1e-9)) return QuatT{v.x * T(0.5), v.y * T(0.5), v.z * T(0.5), T(1)}.Normalized();
        return AxisAngle(v / angle, angle);
    }
    QuatT Normalized() const {
        const T l = std::sqrt(x * x + y * y + z * z + w * w);
        return l > T(1e-12) ? QuatT{x / l, y / l, z / l, w / l} : QuatT{};
    }
    /// Shortest-arc rotation expressed as a rotation vector.
    Vec3T<T> ToRotationVector() const {
        QuatT q = w < T(0) ? QuatT{-x, -y, -z, -w} : *this;
        const Vec3T<T> v{q.x, q.y, q.z};
        const T s = Length(v);
        if (s < T(1e-9)) return v * T(2);
        return v * (T(2) * std::atan2(s, q.w) / s);
    }
    Vec3T<T> Right() const { return Rotate({1, 0, 0}); }
    Vec3T<T> Up() const { return Rotate({0, 1, 0}); }
    Vec3T<T> Forward() const { return Rotate({0, 0, -1}); }
    bool IsFinite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && std::isfinite(w); }
};
using Quat = QuatT<float>;
using Quatd = QuatT<double>;

template <class T> QuatT<T> Slerp(const QuatT<T>& a, QuatT<T> b, T t) {
    T d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (d < T(0)) { b = {-b.x, -b.y, -b.z, -b.w}; d = -d; }
    if (d > T(0.9995)) {
        return QuatT<T>{Lerp(a.x, b.x, t), Lerp(a.y, b.y, t), Lerp(a.z, b.z, t), Lerp(a.w, b.w, t)}.Normalized();
    }
    const T angle = std::acos(Clamp(d, T(-1), T(1)));
    const T s = T(1) / std::sin(angle);
    const T ka = std::sin((T(1) - t) * angle) * s, kb = std::sin(t * angle) * s;
    return QuatT<T>{a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb, a.w * ka + b.w * kb}.Normalized();
}

/// Builds an orientation from an orthonormal right / up / back basis.
template <class T> QuatT<T> QuatFromBasis(const Vec3T<T>& r, const Vec3T<T>& u, const Vec3T<T>& b) {
    const T trace = r.x + u.y + b.z;
    QuatT<T> q;
    if (trace > T(0)) {
        const T s = std::sqrt(trace + T(1)) * T(2);
        q = {(u.z - b.y) / s, (b.x - r.z) / s, (r.y - u.x) / s, s * T(0.25)};
    } else if (r.x > u.y && r.x > b.z) {
        const T s = std::sqrt(T(1) + r.x - u.y - b.z) * T(2);
        q = {s * T(0.25), (u.x + r.y) / s, (b.x + r.z) / s, (u.z - b.y) / s};
    } else if (u.y > b.z) {
        const T s = std::sqrt(T(1) + u.y - r.x - b.z) * T(2);
        q = {(u.x + r.y) / s, s * T(0.25), (b.y + u.z) / s, (b.x - r.z) / s};
    } else {
        const T s = std::sqrt(T(1) + b.z - r.x - u.y) * T(2);
        q = {(b.x + r.z) / s, (b.y + u.z) / s, s * T(0.25), (r.y - u.x) / s};
    }
    return q.Normalized();
}

/// Orientation whose forward axis points along `forward`, keeping `up` as close as possible to the given vector.
template <class T> QuatT<T> LookRotation(const Vec3T<T>& forward, const Vec3T<T>& up = {0, 1, 0}) {
    const Vec3T<T> b = -Normalize(forward, Vec3T<T>{0, 0, -1});
    Vec3T<T> r = Cross(up, b);
    if (LengthSq(r) < T(1e-10)) r = AnyPerpendicular(b);
    r = Normalize(r);
    return QuatFromBasis(r, Cross(b, r), b);
}

/// Orientation from heading (clockwise from north), pitch (nose up) and bank (right wing down).
template <class T> QuatT<T> QuatFromHeadingPitchBank(T heading, T pitch, T bank) {
    return QuatT<T>::AxisAngle({0, 1, 0}, -heading) * QuatT<T>::AxisAngle({1, 0, 0}, pitch) *
           QuatT<T>::AxisAngle({0, 0, 1}, -bank);
}
/// Heading in [0, 2 pi) of a world direction.
template <class T> T HeadingOf(const Vec3T<T>& v) {
    const T h = std::atan2(v.x, -v.z);
    return h < T(0) ? h + static_cast<T>(2.0 * kPi) : h;
}
template <class T> T PitchOf(const QuatT<T>& q) { return std::asin(Clamp(q.Forward().y, T(-1), T(1))); }
template <class T> T BankOf(const QuatT<T>& q) { return std::atan2(-q.Right().y, q.Up().y); }

struct Mat4 {
    Vec4 c[4]{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

    Vec4 operator*(const Vec4& v) const { return c[0] * v.x + c[1] * v.y + c[2] * v.z + c[3] * v.w; }
    Mat4 operator*(const Mat4& o) const {
        Mat4 r;
        for (int i = 0; i < 4; ++i) r.c[i] = *this * o.c[i];
        return r;
    }
    Vec3 TransformPoint(const Vec3& p) const { return (*this * Vec4(p, 1.0f)).Xyz(); }
    Vec3 TransformVector(const Vec3& v) const { return (*this * Vec4(v, 0.0f)).Xyz(); }

    static Mat4 FromRotationTranslation(const Quat& q, const Vec3& t, const Vec3& scale = {1, 1, 1}) {
        Mat4 m;
        m.c[0] = Vec4(q.Rotate({1, 0, 0}) * scale.x, 0);
        m.c[1] = Vec4(q.Rotate({0, 1, 0}) * scale.y, 0);
        m.c[2] = Vec4(q.Rotate({0, 0, 1}) * scale.z, 0);
        m.c[3] = Vec4(t, 1);
        return m;
    }
    static Mat4 Translation(const Vec3& t) { return FromRotationTranslation({}, t); }
    static Mat4 Zero() {
        Mat4 m;
        for (auto& column : m.c) column = {};
        return m;
    }
    /// World-to-view matrix for a camera at the origin of a camera-relative space.
    static Mat4 ViewFromOrientation(const Quat& q) { return FromRotationTranslation(q.Conjugate(), {}); }
    /// Reversed-depth perspective projection with an infinite far plane.
    static Mat4 PerspectiveReversedInfinite(float verticalFov, float aspect, float nearPlane) {
        const float f = 1.0f / std::tan(verticalFov * 0.5f);
        Mat4 m = Zero();
        m.c[0].x = f / aspect;
        m.c[1].y = -f;
        m.c[2].w = -1.0f;
        m.c[3].z = nearPlane;
        return m;
    }
    /// Orthographic projection to reversed depth used by the shadow cascades.
    static Mat4 Orthographic(float halfWidth, float halfHeight, float nearPlane, float farPlane) {
        Mat4 m = Zero();
        m.c[0].x = 1.0f / halfWidth;
        m.c[1].y = -1.0f / halfHeight;
        m.c[2].z = 1.0f / (farPlane - nearPlane);
        m.c[3] = {0, 0, farPlane / (farPlane - nearPlane), 1};
        return m;
    }
};

inline Mat4 Transpose(const Mat4& m) {
    Mat4 r;
    r.c[0] = {m.c[0].x, m.c[1].x, m.c[2].x, m.c[3].x};
    r.c[1] = {m.c[0].y, m.c[1].y, m.c[2].y, m.c[3].y};
    r.c[2] = {m.c[0].z, m.c[1].z, m.c[2].z, m.c[3].z};
    r.c[3] = {m.c[0].w, m.c[1].w, m.c[2].w, m.c[3].w};
    return r;
}

/// General 4x4 inverse by cofactors.
inline Mat4 Inverse(const Mat4& m) {
    const float* a = &m.c[0].x;
    float inv[16];
    const float s0 = a[0] * a[5] - a[4] * a[1], s1 = a[0] * a[6] - a[4] * a[2], s2 = a[0] * a[7] - a[4] * a[3];
    const float s3 = a[1] * a[6] - a[5] * a[2], s4 = a[1] * a[7] - a[5] * a[3], s5 = a[2] * a[7] - a[6] * a[3];
    const float c5 = a[10] * a[15] - a[14] * a[11], c4 = a[9] * a[15] - a[13] * a[11], c3 = a[9] * a[14] - a[13] * a[10];
    const float c2 = a[8] * a[15] - a[12] * a[11], c1 = a[8] * a[14] - a[12] * a[10], c0 = a[8] * a[13] - a[12] * a[9];
    const float det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    const float d = det != 0.0f ? 1.0f / det : 0.0f;
    inv[0] = (a[5] * c5 - a[6] * c4 + a[7] * c3) * d;
    inv[1] = (-a[1] * c5 + a[2] * c4 - a[3] * c3) * d;
    inv[2] = (a[13] * s5 - a[14] * s4 + a[15] * s3) * d;
    inv[3] = (-a[9] * s5 + a[10] * s4 - a[11] * s3) * d;
    inv[4] = (-a[4] * c5 + a[6] * c2 - a[7] * c1) * d;
    inv[5] = (a[0] * c5 - a[2] * c2 + a[3] * c1) * d;
    inv[6] = (-a[12] * s5 + a[14] * s2 - a[15] * s1) * d;
    inv[7] = (a[8] * s5 - a[10] * s2 + a[11] * s1) * d;
    inv[8] = (a[4] * c4 - a[5] * c2 + a[7] * c0) * d;
    inv[9] = (-a[0] * c4 + a[1] * c2 - a[3] * c0) * d;
    inv[10] = (a[12] * s4 - a[13] * s2 + a[15] * s0) * d;
    inv[11] = (-a[8] * s4 + a[9] * s2 - a[11] * s0) * d;
    inv[12] = (-a[4] * c3 + a[5] * c1 - a[6] * c0) * d;
    inv[13] = (a[0] * c3 - a[1] * c1 + a[2] * c0) * d;
    inv[14] = (-a[12] * s3 + a[13] * s1 - a[14] * s0) * d;
    inv[15] = (a[8] * s3 - a[9] * s1 + a[10] * s0) * d;
    Mat4 r;
    for (int i = 0; i < 4; ++i) r.c[i] = {inv[i * 4], inv[i * 4 + 1], inv[i * 4 + 2], inv[i * 4 + 3]};
    return r;
}

/// Rigid pose in world space with double precision translation.
struct Pose {
    Vec3d position;
    Quatd orientation;
    Vec3d ToWorld(const Vec3d& local) const { return position + orientation.Rotate(local); }
    Vec3d ToLocal(const Vec3d& world) const { return orientation.InverseRotate(world - position); }
};
inline Pose Interpolate(const Pose& a, const Pose& b, double t) {
    return {Lerp(a.position, b.position, t), Slerp(a.orientation, b.orientation, t)};
}

/// Converts the (east, north, altitude) coordinates used by the design document to world space.
constexpr Vec3d FromEna(double east, double north, double altitude) { return {east, altitude, -north}; }

constexpr double KmhToMs(double v) { return v / 3.6; }
constexpr double MsToKmh(double v) { return v * 3.6; }

}  // namespace bw
