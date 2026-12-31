#pragma once
// 8-lane AVX2 versions of the distance primitives in math3d.h (same formulas, 8 rays at a time).

#include "math3d.h"
#include <immintrin.h>

namespace shu {

struct F8 {
    __m256 v;
    F8() : v(_mm256_setzero_ps()) {}
    F8(__m256 a) : v(a) {}
    F8(float a) : v(_mm256_set1_ps(a)) {}
    static F8 load(const float* p) { return _mm256_loadu_ps(p); }
    void store(float* p) const { _mm256_storeu_ps(p, v); }
};
inline F8 operator+(F8 a, F8 b) { return _mm256_add_ps(a.v, b.v); }
inline F8 operator-(F8 a, F8 b) { return _mm256_sub_ps(a.v, b.v); }
inline F8 operator*(F8 a, F8 b) { return _mm256_mul_ps(a.v, b.v); }
inline F8 operator/(F8 a, F8 b) { return _mm256_div_ps(a.v, b.v); }
inline F8 min8(F8 a, F8 b) { return _mm256_min_ps(a.v, b.v); }
inline F8 max8(F8 a, F8 b) { return _mm256_max_ps(a.v, b.v); }
inline F8 sqrt8(F8 a) { return _mm256_sqrt_ps(a.v); }
inline F8 abs8(F8 a) { return _mm256_andnot_ps(_mm256_set1_ps(-0.0f), a.v); }
inline F8 neg8(F8 a) { return _mm256_xor_ps(_mm256_set1_ps(-0.0f), a.v); }
inline F8 lt8(F8 a, F8 b) { return _mm256_cmp_ps(a.v, b.v, _CMP_LT_OQ); }
inline F8 gt8(F8 a, F8 b) { return _mm256_cmp_ps(a.v, b.v, _CMP_GT_OQ); }
inline F8 and8(F8 a, F8 b) { return _mm256_and_ps(a.v, b.v); }
// mask ? a : b
inline F8 sel8(F8 mask, F8 a, F8 b) { return _mm256_blendv_ps(b.v, a.v, mask.v); }
inline int bits8(F8 mask) { return _mm256_movemask_ps(mask.v); }
inline F8 maskFromBits8(int bits) {
    const __m256i sel = _mm256_setr_epi32(1, 2, 4, 8, 16, 32, 64, 128);
    return _mm256_castsi256_ps(_mm256_cmpeq_epi32(_mm256_and_si256(_mm256_set1_epi32(bits), sel), sel));
}
inline F8 clamp01(F8 a) { return min8(max8(a, F8(0.0f)), F8(1.0f)); }
inline F8 lerp8(F8 a, F8 b, F8 t) { return a + (b - a) * t; }
inline F8 smoothstep8(float e0, float e1, F8 x) {
    F8 t = clamp01((x - F8(e0)) * F8(1.0f / (e1 - e0)));
    return t * t * (F8(3.0f) - F8(2.0f) * t);
}
inline F8 smin8(F8 a, F8 b, float k) {
    F8 h = clamp01(F8(0.5f) + (b - a) * F8(0.5f / k));
    return lerp8(b, a, h) - F8(k) * h * (F8(1.0f) - h);
}
inline F8 smax8(F8 a, F8 b, float k) { return neg8(smin8(neg8(a), neg8(b), k)); }

struct V8 { F8 x, y, z; };
inline V8 operator-(const V8& a, const Vec3& b) { return {a.x - F8(b.x), a.y - F8(b.y), a.z - F8(b.z)}; }
inline F8 len3(F8 x, F8 y, F8 z) { return sqrt8(x * x + y * y + z * z); }
inline V8 mulT8(const Mat3& m, const V8& v) {
    return {v.x * F8(m.c0.x) + v.y * F8(m.c0.y) + v.z * F8(m.c0.z),
            v.x * F8(m.c1.x) + v.y * F8(m.c1.y) + v.z * F8(m.c1.z),
            v.x * F8(m.c2.x) + v.y * F8(m.c2.y) + v.z * F8(m.c2.z)};
}

inline F8 sdEllipsoid8(const V8& p, const Vec3& r) {
    F8 ax = p.x * F8(1.0f / r.x), ay = p.y * F8(1.0f / r.y), az = p.z * F8(1.0f / r.z);
    F8 k0 = len3(ax, ay, az);
    F8 k1 = len3(ax * F8(1.0f / r.x), ay * F8(1.0f / r.y), az * F8(1.0f / r.z));
    F8 d = k0 * (k0 - F8(1.0f)) / max8(k1, F8(1e-12f));
    return sel8(lt8(k0, F8(1e-6f)), F8(-std::min({r.x, r.y, r.z})), d);
}

// Tapered capsule with its per-frame constants precomputed once
struct Capsule8 {
    Vec3 a, ba;
    float inv = 0.0f, ra = 0.0f, dr = 0.0f;
    Capsule8() = default;
    Capsule8(const Vec3& a_, const Vec3& b, float ra_, float rb)
        : a(a_), ba(b - a_), inv(1.0f / std::max(dot(b - a_, b - a_), 1e-6f)), ra(ra_), dr(rb - ra_) {}
    F8 dist(const V8& p) const {
        V8 pa = p - a;
        F8 h = clamp01((pa.x * F8(ba.x) + pa.y * F8(ba.y) + pa.z * F8(ba.z)) * F8(inv));
        return len3(pa.x - F8(ba.x) * h, pa.y - F8(ba.y) * h, pa.z - F8(ba.z) * h) - (F8(ra) + F8(dr) * h);
    }
};

// Dorsal triangle fin (sdDorsalTriangle) with its per-frame constants precomputed once
struct Dorsal8 {
    Vec2 P[3], E[3];
    float inv[3] = {}, sgn = 1.0f, baseY = 0.0f, invH = 0.0f, baseHalf = 0.0f, dHalf = 0.0f, bevel = 0.0f;
    Dorsal8() = default;
    Dorsal8(const Vec2& a, const Vec2& b, const Vec2& c, float baseHalf_, float apexHalf, float bevelR) {
        P[0] = a; P[1] = b; P[2] = c;
        E[0] = b - a; E[1] = c - b; E[2] = a - c;
        for (int i = 0; i < 3; ++i) inv[i] = 1.0f / std::max(dot(E[i], E[i]), 1e-6f);
        sgn = (E[0].x * E[2].y - E[0].y * E[2].x) >= 0.0f ? 1.0f : -1.0f;
        baseY = std::min(a.y, b.y);
        invH = 1.0f / std::max(c.y - baseY, 1e-4f);
        baseHalf = baseHalf_; dHalf = apexHalf - baseHalf_; bevel = bevelR;
    }
    F8 dist(const V8& p) const {
        F8 dx(1e12f), dy(1e12f);
        for (int i = 0; i < 3; ++i) {
            F8 vx = p.z - F8(P[i].x), vy = p.y - F8(P[i].y);
            F8 h = clamp01((vx * F8(E[i].x) + vy * F8(E[i].y)) * F8(inv[i]));
            F8 qx = vx - F8(E[i].x) * h, qy = vy - F8(E[i].y) * h;
            dx = min8(dx, qx * qx + qy * qy);
            dy = min8(dy, F8(sgn) * (vx * F8(E[i].y) - vy * F8(E[i].x)));
        }
        F8 r = sqrt8(dx);
        F8 d2 = sel8(lt8(dy, F8(0.0f)), r, neg8(r));
        F8 h = clamp01((p.y - F8(baseY)) * F8(invH));
        F8 wx = abs8(p.x) - (F8(baseHalf) + F8(dHalf) * h);
        F8 qx = max8(d2, F8(0.0f)), qy = max8(wx, F8(0.0f));
        return sqrt8(qx * qx + qy * qy) + min8(max8(d2, wx), F8(0.0f)) - F8(bevel);
    }
};

// atan2 only has to pick the nearest bead, so a ~1e-4 rad polynomial is ample.
inline F8 atan2Approx8(F8 y, F8 x) {
    F8 ax = abs8(x), ay = abs8(y);
    F8 a = min8(ax, ay) / max8(max8(ax, ay), F8(1e-12f));
    F8 s = a * a;
    F8 r = ((F8(-0.0464964749f) * s + F8(0.15931422f)) * s - F8(0.327622764f)) * s * a + a;
    r = sel8(gt8(ay, ax), F8(PI * 0.5f) - r, r);
    r = sel8(lt8(x, F8(0.0f)), F8(PI) - r, r);
    return sel8(lt8(y, F8(0.0f)), neg8(r), r);
}

inline F8 sdBeadRing13x8(const V8& p, float ringR, float beadR) {
    struct Tab { float c[15], s[15]; };
    static const Tab tab = [] {
        Tab t{};
        for (int i = 0; i < 15; ++i) {
            float a = static_cast<float>(i - 7) * (TAU / 13.0f);
            t.c[i] = std::cos(a);
            t.s[i] = std::sin(a);
        }
        return t;
    }();
    F8 ang = atan2Approx8(p.z, p.x) * F8(13.0f / TAU);
    __m256i idx = _mm256_add_epi32(_mm256_cvtps_epi32(ang.v), _mm256_set1_epi32(7));
    idx = _mm256_min_epi32(_mm256_max_epi32(idx, _mm256_setzero_si256()), _mm256_set1_epi32(14));
    F8 c(_mm256_i32gather_ps(tab.c, idx, 4)), s(_mm256_i32gather_ps(tab.s, idx, 4));
    return len3(p.x - F8(ringR) * c, p.y, p.z - F8(ringR) * s) - F8(beadR);
}

inline F8 sdTorusY8(const V8& p, float R, float r) {
    F8 qx = sqrt8(p.x * p.x + p.z * p.z) - F8(R);
    return sqrt8(qx * qx + p.y * p.y) - F8(r);
}

inline F8 sdRoundBox8(const V8& p, const Vec3& b, float r) {
    F8 qx = abs8(p.x) - F8(b.x), qy = abs8(p.y) - F8(b.y), qz = abs8(p.z) - F8(b.z), z(0.0f);
    return len3(max8(qx, z), max8(qy, z), max8(qz, z)) + min8(max8(qx, max8(qy, qz)), z) - F8(r);
}

} // namespace shu
