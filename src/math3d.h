#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace shu {

constexpr float PI = 3.14159265358979323846f;
constexpr float TAU = 6.28318530717958647692f;
constexpr float DEG2RAD = PI / 180.0f;

struct Vec2 {
    float x = 0.0f, y = 0.0f;
    constexpr Vec2() = default;
    constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}
    constexpr Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    constexpr Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    constexpr Vec2 operator*(float s) const { return {x * s, y * s}; }
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    constexpr Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator-() const { return {-x, -y, -z}; }
    constexpr Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    constexpr Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    constexpr Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }
};

inline constexpr Vec3 operator*(float s, const Vec3& v) { return {v.x * s, v.y * s, v.z * s}; }
inline float dot(const Vec2& a, const Vec2& b) { return a.x * b.x + a.y * b.y; }
inline float length(const Vec2& v) { return std::sqrt(v.x * v.x + v.y * v.y); }
inline float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float lengthSq(const Vec3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }
inline float length(const Vec3& v) { return std::sqrt(lengthSq(v)); }
inline Vec3 normalize(const Vec3& v) {
    float l = length(v);
    return (l > 1e-6f) ? (v / l) : Vec3{0.0f, 1.0f, 0.0f};
}

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline Vec3 lerp3(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }

inline float smoothstep(float edge0, float edge1, float x) {
    float t = clampf((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float wrapAngle(float a) {
    return std::atan2(std::sin(a), std::cos(a));
}

inline float lerpAngle(float a, float b, float t) {
    return a + wrapAngle(b - a) * t;
}

// Polynomial smooth minimum for organic metaball blending
inline float smin(float a, float b, float k) {
    if (k <= 1e-5f) return a < b ? a : b;
    float h = clampf(0.5f + 0.5f * (b - a) / k, 0.0f, 1.0f);
    return lerpf(b, a, h) - k * h * (1.0f - h);
}

inline float smax(float a, float b, float k) {
    return -smin(-a, -b, k);
}

// 3D rotation helpers (right-handed: +X = char left, +Y = up, +Z = char front)
struct Mat3 {
    // Columns: right, up, forward
    Vec3 c0{1, 0, 0}, c1{0, 1, 0}, c2{0, 0, 1};

    Vec3 mul(const Vec3& v) const {
        return c0 * v.x + c1 * v.y + c2 * v.z;
    }
    // Transpose multiply (world -> local for orthonormal rotation)
    Vec3 mulT(const Vec3& v) const {
        return {dot(c0, v), dot(c1, v), dot(c2, v)};
    }
    static Mat3 rotX(float a) {
        float c = std::cos(a), s = std::sin(a);
        return {{1, 0, 0}, {0, c, s}, {0, -s, c}};
    }
    static Mat3 rotY(float a) {
        float c = std::cos(a), s = std::sin(a);
        return {{c, 0, -s}, {0, 1, 0}, {s, 0, c}};
    }
    static Mat3 rotZ(float a) {
        float c = std::cos(a), s = std::sin(a);
        return {{c, s, 0}, {-s, c, 0}, {0, 0, 1}};
    }
    static Mat3 mul(const Mat3& A, const Mat3& B) {
        return {A.mul(B.c0), A.mul(B.c1), A.mul(B.c2)};
    }
    static Mat3 fromEulerYXZ(float yaw, float pitch, float roll) {
        return mul(mul(rotY(yaw), rotX(pitch)), rotZ(roll));
    }
    static Mat3 basisFromAxis(const Vec3& axisUp, const Vec3& hintFwd = {0, 0, 1}) {
        Vec3 u = normalize(axisUp);
        Vec3 h = hintFwd;
        if (std::fabs(dot(u, h)) > 0.96f) h = {1, 0, 0};
        Vec3 r = normalize(cross(u, h));
        Vec3 f = cross(r, u);
        return {r, u, f};
    }
};

// Exact SDF: Sphere
inline float sdSphere(const Vec3& p, float r) {
    return length(p) - r;
}

// Approximate well-behaved SDF: Ellipsoid (Inigo Quilez formula)
inline float sdEllipsoid(const Vec3& p, const Vec3& r) {
    Vec3 q0{p.x / r.x, p.y / r.y, p.z / r.z};
    float k0 = length(q0);
    if (k0 < 1e-6f) return -std::min({r.x, r.y, r.z});
    Vec3 q1{p.x / (r.x * r.x), p.y / (r.y * r.y), p.z / (r.z * r.z)};
    float k1 = length(q1);
    return k0 * (k0 - 1.0f) / k1;
}

// Exact SDF: Tapered round cone / variable-radius capsule from a (ra) to b (rb)
inline float sdRoundCone(const Vec3& p, const Vec3& a, const Vec3& b, float ra, float rb, float* outT = nullptr) {
    Vec3 ba = b - a;
    float l2 = dot(ba, ba);
    float rr = ra - rb;
    float a2 = l2 - rr * rr;
    float il2 = 1.0f / std::max(l2, 1e-6f);

    Vec3 pa = p - a;
    float y = dot(pa, ba);
    float z = y - l2;
    Vec3 px = pa * l2 - ba * y;
    float x2 = dot(px, px);
    float y2 = y * y * l2;
    float z2 = z * z * l2;

    if (outT) *outT = clampf(y * il2, 0.0f, 1.0f);

    float k = (rr >= 0.0f ? 1.0f : -1.0f) * rr * rr * x2;
    if (z >= 0.0f && a2 * z2 > k) return std::sqrt(x2 + z2) * il2 - rb;
    if (y <= 0.0f && a2 * y2 > k) return std::sqrt(x2 + y2) * il2 - ra;
    return (std::sqrt(std::max(0.0f, x2 * a2 * il2)) + y * rr) * il2 - ra;
}

// Simple fast capsule with linear radius blend (smooth and bounded gradient for tapered bodies)
inline float sdTaperedCapsule(const Vec3& p, const Vec3& a, const Vec3& b, float ra, float rb, float* outT = nullptr) {
    Vec3 pa = p - a;
    Vec3 ba = b - a;
    float h = clampf(dot(pa, ba) / std::max(dot(ba, ba), 1e-6f), 0.0f, 1.0f);
    if (outT) *outT = h;
    float r = lerpf(ra, rb, h);
    return length(pa - ba * h) - r;
}

// Exact 2D triangle signed distance (for plump rounded 3D dorsal triangular spikes)
inline float sdTriangle2D(const Vec2& p, const Vec2& p0, const Vec2& p1, const Vec2& p2) {
    Vec2 e0 = p1 - p0, e1 = p2 - p1, e2 = p0 - p2;
    Vec2 v0 = p - p0, v1 = p - p1, v2 = p - p2;
    Vec2 pq0 = v0 - e0 * clampf(dot(v0, e0) / std::max(dot(e0, e0), 1e-6f), 0.0f, 1.0f);
    Vec2 pq1 = v1 - e1 * clampf(dot(v1, e1) / std::max(dot(e1, e1), 1e-6f), 0.0f, 1.0f);
    Vec2 pq2 = v2 - e2 * clampf(dot(v2, e2) / std::max(dot(e2, e2), 1e-6f), 0.0f, 1.0f);
    float s = (e0.x * e2.y - e0.y * e2.x) >= 0.0f ? 1.0f : -1.0f;
    auto cross2 = [](const Vec2& u, const Vec2& v) { return u.x * v.y - u.y * v.x; };
    float d0x = dot(pq0, pq0), d0y = s * cross2(v0, e0);
    float d1x = dot(pq1, pq1), d1y = s * cross2(v1, e1);
    float d2x = dot(pq2, pq2), d2y = s * cross2(v2, e2);
    float dx = std::min({d0x, d1x, d2x});
    float dy = std::min({d0y, d1y, d2y});
    return -std::sqrt(dx) * (dy >= 0.0f ? 1.0f : -1.0f);
}

// Softly beveled triangular fin lying in the Y-Z plane with height-tapered thickness along X
// (plump base tapering cleanly to a soft triangular peak — zero rectangular post look from front/back!)
inline float sdDorsalTriangle(const Vec3& p, const Vec2& aYZ, const Vec2& bYZ, const Vec2& cYZ,
                              float baseHalfThickX, float apexHalfThickX, float bevelR) {
    float d2 = sdTriangle2D({p.z, p.y}, aYZ, bYZ, cYZ);
    float baseY = std::min(aYZ.y, bYZ.y);
    float apexY = cYZ.y;
    float h01 = clampf((p.y - baseY) / std::max(apexY - baseY, 1e-4f), 0.0f, 1.0f);
    float halfThickX = lerpf(baseHalfThickX, apexHalfThickX, h01);
    float wx = std::fabs(p.x) - halfThickX;
    float qx = std::max(d2, 0.0f);
    float qy = std::max(wx, 0.0f);
    float ext = std::sqrt(qx * qx + qy * qy);
    float ins = std::min(std::max(d2, wx), 0.0f);
    return ext + ins - bevelR;
}

// O(1) Analytic 3D ring of N glossy spheres around local Y axis (at radius R, sphere radius rBead)
inline float sdBeadRing(const Vec3& pLocal, float ringR, float beadR, int count) {
    float angStep = TAU / static_cast<float>(count);
    float ang = std::atan2(pLocal.z, pLocal.x);
    float idx = std::round(ang / angStep);
    float snapped = idx * angStep;
    float bx = ringR * std::cos(snapped);
    float bz = ringR * std::sin(snapped);
    Vec3 d{pLocal.x - bx, pLocal.y, pLocal.z - bz};
    return length(d) - beadR;
}

// Exact SDF: Torus lying in X-Z plane around local Y axis (major radius R, tube radius r)
inline float sdTorusY(const Vec3& p, float R, float r) {
    float qx = std::hypot(p.x, p.z) - R;
    return std::hypot(qx, p.y) - r;
}

// Exact SDF: Rounded axis-aligned 3D box (half-extents b, corner rounding radius r)
inline float sdRoundBox(const Vec3& p, const Vec3& b, float r) {
    Vec3 q{std::fabs(p.x) - b.x, std::fabs(p.y) - b.y, std::fabs(p.z) - b.z};
    Vec3 m{std::max(q.x, 0.0f), std::max(q.y, 0.0f), std::max(q.z, 0.0f)};
    return length(m) + std::min(std::max({q.x, q.y, q.z}), 0.0f) - r;
}

// Color utilities (linear-ish RGB in 0..1)
struct Color3 {
    float r = 0, g = 0, b = 0;
    constexpr Color3() = default;
    constexpr Color3(float r_, float g_, float b_) : r(r_), g(g_), b(b_) {}
    static constexpr Color3 fromHex(uint32_t hex) {
        return {
            ((hex >> 16) & 0xFF) / 255.0f,
            ((hex >> 8) & 0xFF) / 255.0f,
            (hex & 0xFF) / 255.0f
        };
    }
    constexpr Color3 operator+(const Color3& o) const { return {r + o.r, g + o.g, b + o.b}; }
    constexpr Color3 operator*(float s) const { return {r * s, g * s, b * s}; }
    constexpr Color3 operator*(const Color3& o) const { return {r * o.r, g * o.g, b * o.b}; }
};

inline Color3 lerpColor(const Color3& a, const Color3& b, float t) {
    t = clampf(t, 0.0f, 1.0f);
    return {lerpf(a.r, b.r, t), lerpf(a.g, b.g, t), lerpf(a.b, b.b, t)};
}

} // namespace shu
