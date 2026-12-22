// Penombre — a tiny portable 4-lane float vector.
// GCC / Clang vector extensions compile to SSE (x86), NEON (ARM) and simd128 (WebAssembly, -msimd128); other
// compilers get a plain struct with the same arithmetic.
#pragma once

#include <cstring>

namespace pnb {
namespace simd {

#if defined(__GNUC__) || defined(__clang__)
typedef float F4 __attribute__((vector_size(16), aligned(16)));
inline F4 splat(float s) { return F4{s, s, s, s}; }
inline F4 load4(const float* p) { F4 v; std::memcpy(&v, p, 16); return v; }
inline void store4(float* p, F4 v) { std::memcpy(p, &v, 16); }
#else
struct F4 {
    float x[4];
    float& operator[](int i) { return x[i]; }
    float operator[](int i) const { return x[i]; }
};
inline F4 splat(float s) { return F4{{s, s, s, s}}; }
inline F4 operator+(F4 a, F4 b) { return F4{{a.x[0] + b.x[0], a.x[1] + b.x[1], a.x[2] + b.x[2], a.x[3] + b.x[3]}}; }
inline F4 operator-(F4 a, F4 b) { return F4{{a.x[0] - b.x[0], a.x[1] - b.x[1], a.x[2] - b.x[2], a.x[3] - b.x[3]}}; }
inline F4 operator*(F4 a, F4 b) { return F4{{a.x[0] * b.x[0], a.x[1] * b.x[1], a.x[2] * b.x[2], a.x[3] * b.x[3]}}; }
inline F4 operator-(F4 a) { return F4{{-a.x[0], -a.x[1], -a.x[2], -a.x[3]}}; }
inline F4& operator+=(F4& a, F4 b) { a = a + b; return a; }
inline F4& operator-=(F4& a, F4 b) { a = a - b; return a; }
inline F4& operator*=(F4& a, F4 b) { a = a * b; return a; }
inline F4 load4(const float* p) { F4 v; std::memcpy(v.x, p, 16); return v; }
inline void store4(float* p, F4 v) { std::memcpy(p, v.x, 16); }
#endif

inline float hsum(F4 v) { return (v[0] + v[1]) + (v[2] + v[3]); }

/// Rows a, b, c, d become columns.
inline void transpose4(F4& a, F4& b, F4& c, F4& d) {
#if defined(__clang__)
    const F4 t0 = __builtin_shufflevector(a, b, 0, 4, 1, 5), t1 = __builtin_shufflevector(a, b, 2, 6, 3, 7);
    const F4 t2 = __builtin_shufflevector(c, d, 0, 4, 1, 5), t3 = __builtin_shufflevector(c, d, 2, 6, 3, 7);
    a = __builtin_shufflevector(t0, t2, 0, 1, 4, 5);
    b = __builtin_shufflevector(t0, t2, 2, 3, 6, 7);
    c = __builtin_shufflevector(t1, t3, 0, 1, 4, 5);
    d = __builtin_shufflevector(t1, t3, 2, 3, 6, 7);
#elif defined(__GNUC__)
    typedef int I4 __attribute__((vector_size(16)));
    const F4 t0 = __builtin_shuffle(a, b, I4{0, 4, 1, 5}), t1 = __builtin_shuffle(a, b, I4{2, 6, 3, 7});
    const F4 t2 = __builtin_shuffle(c, d, I4{0, 4, 1, 5}), t3 = __builtin_shuffle(c, d, I4{2, 6, 3, 7});
    a = __builtin_shuffle(t0, t2, I4{0, 1, 4, 5});
    b = __builtin_shuffle(t0, t2, I4{2, 3, 6, 7});
    c = __builtin_shuffle(t1, t3, I4{0, 1, 4, 5});
    d = __builtin_shuffle(t1, t3, I4{2, 3, 6, 7});
#else
    F4 m[4] = {a, b, c, d};
    for (int i = 0; i < 4; ++i) { a[i] = m[i][0]; b[i] = m[i][1]; c[i] = m[i][2]; d[i] = m[i][3]; }
#endif
}

}  // namespace simd
}  // namespace pnb
