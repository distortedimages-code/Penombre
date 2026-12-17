// Penombre — Piano: a tiny portable 4-lane float vector.
// One piano voice is four waveguide "lanes" (up to three unison strings + one horizontal polarisation) that share
// the same filters: processing them as one 4-vector costs the same as one string. GCC / Clang vector extensions
// compile to SSE (x86), NEON (ARM) and simd128 (WebAssembly, -msimd128); other compilers get a plain struct.
#pragma once

#include <cstring>

namespace pnb {
namespace piano {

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

}  // namespace piano
}  // namespace pnb
