#pragma once

#include <cmath>
#include <cstring>

#if ! defined (__GNUC__) && (defined (_M_X64) || defined (_M_AMD64))
 #include <emmintrin.h>
#endif

// Eight numbers that are worked on at once: one for every voice card. That's what makes it possible to work
// out a whole rack together, sample by sample, while it plays.
namespace uni
{
struct Four
{
   #if defined (__GNUC__)
    typedef float Raw __attribute__ ((vector_size (16)));
    Raw v;
    static Four all (float x) { return { Raw { x, x, x, x } }; }
    static Four load (const float* x) { Four f; std::memcpy (&f.v, x, sizeof (Raw)); return f; }
    void store (float* x) const { std::memcpy (x, &v, sizeof (Raw)); }
    friend Four operator+ (Four a, Four b) { return { a.v + b.v }; }
    friend Four operator- (Four a, Four b) { return { a.v - b.v }; }
    friend Four operator* (Four a, Four b) { return { a.v * b.v }; }
    friend Four operator/ (Four a, Four b) { return { a.v / b.v }; }
   #elif defined (_M_X64) || defined (_M_AMD64)
    __m128 v;
    static Four all (float x) { return { _mm_set1_ps (x) }; }
    static Four load (const float* x) { return { _mm_loadu_ps (x) }; }
    void store (float* x) const { _mm_storeu_ps (x, v); }
    friend Four operator+ (Four a, Four b) { return { _mm_add_ps (a.v, b.v) }; }
    friend Four operator- (Four a, Four b) { return { _mm_sub_ps (a.v, b.v) }; }
    friend Four operator* (Four a, Four b) { return { _mm_mul_ps (a.v, b.v) }; }
    friend Four operator/ (Four a, Four b) { return { _mm_div_ps (a.v, b.v) }; }
   #else
    float v[4];
    static Four all (float x) { return { { x, x, x, x } }; }
    static Four load (const float* x) { return { { x[0], x[1], x[2], x[3] } }; }
    void store (float* x) const { for (int i = 0; i < 4; ++i) x[i] = v[i]; }
    template <typename Do> static Four each (Do d) { return { { d (0), d (1), d (2), d (3) } }; }
    friend Four operator+ (Four a, Four b) { return each ([&] (int i) { return a.v[i] + b.v[i]; }); }
    friend Four operator- (Four a, Four b) { return each ([&] (int i) { return a.v[i] - b.v[i]; }); }
    friend Four operator* (Four a, Four b) { return each ([&] (int i) { return a.v[i] * b.v[i]; }); }
    friend Four operator/ (Four a, Four b) { return each ([&] (int i) { return a.v[i] / b.v[i]; }); }
   #endif
};

// The same four, one place up or down; what's missing comes from the four next to them.
#if ! defined (__GNUC__) && (defined (_M_X64) || defined (_M_AMD64))
inline Four oneUp (Four x, Four below) { const __m128 m = _mm_shuffle_ps (below.v, x.v, _MM_SHUFFLE (0, 0, 3, 3)); return { _mm_shuffle_ps (m, x.v, _MM_SHUFFLE (2, 1, 2, 0)) }; }
inline Four oneDown (Four x, Four above) { const __m128 m = _mm_shuffle_ps (x.v, above.v, _MM_SHUFFLE (0, 0, 3, 3)); return { _mm_shuffle_ps (x.v, m, _MM_SHUFFLE (2, 0, 2, 1)) }; }
#elif defined (__GNUC__)
inline Four oneUp (Four x, Four below) { return { Four::Raw { below.v[3], x.v[0], x.v[1], x.v[2] } }; }
inline Four oneDown (Four x, Four above) { return { Four::Raw { x.v[1], x.v[2], x.v[3], above.v[0] } }; }
#else
inline Four oneUp (Four x, Four below) { return { { below.v[3], x.v[0], x.v[1], x.v[2] } }; }
inline Four oneDown (Four x, Four above) { return { { x.v[1], x.v[2], x.v[3], above.v[0] } }; }
#endif

struct Eight
{
    Four a, b;
    static Eight all (float x) { return { Four::all (x), Four::all (x) }; }
    static Eight load (const float* x) { return { Four::load (x), Four::load (x + 4) }; }
    void store (float* x) const { a.store (x); b.store (x + 4); }
    float sum() const { float x[4]; (a + b).store (x); return (x[0] + x[1]) + (x[2] + x[3]); }
    // What the cards on both sides of each one do.
    Eight neighbours() const { const Four none = Four::all (0.0f); return { oneUp (a, none) + oneDown (a, b), oneUp (b, a) + oneDown (b, none) }; }
    friend Eight operator+ (Eight p, Eight q) { return { p.a + q.a, p.b + q.b }; }
    friend Eight operator- (Eight p, Eight q) { return { p.a - q.a, p.b - q.b }; }
    friend Eight operator* (Eight p, Eight q) { return { p.a * q.a, p.b * q.b }; }
    friend Eight operator/ (Eight p, Eight q) { return { p.a / q.a, p.b / q.b }; }
};

// What a pair of transistors does to a voltage: tanh (y) = y * top / bottom, to within a thousandth for
// anything these circuits see.
struct Slope
{
    explicit Slope (Eight y)
    {
        const Eight u = y * y;
        top = Eight::all (10395.0f) + u * (Eight::all (1260.0f) + u * Eight::all (21.0f));
        bottom = Eight::all (10395.0f) + u * (Eight::all (4725.0f) + u * (Eight::all (210.0f) + u));
    }
    Eight top, bottom;
};
inline Eight bent (Eight y) { const Slope s (y); return y * s.top / s.bottom; }
} // namespace uni
