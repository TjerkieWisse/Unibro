#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace uni
{
constexpr double pi = 3.14159265358979323846;

inline float toDb (double power) { return (float) (10.0 * std::log10 (std::max (power, 1.0e-20))); }
inline double ratio (double cents) { return std::exp2 (cents / 1200.0); }
inline double wrap (double phase) { return phase - 2.0 * pi * std::floor (phase / (2.0 * pi) + 0.5); }

// Small, and the same on every computer (the standard library's distributions aren't).
struct Random
{
    explicit Random (std::uint32_t seed) : state (seed * 2654435761u + 0x9e3779b9u) { next(); next(); }
    std::uint32_t next()
    {
        state += 0x9e3779b9u;
        std::uint32_t z = state;
        z = (z ^ (z >> 16)) * 0x85ebca6bu;
        z = (z ^ (z >> 13)) * 0xc2b2ae35u;
        return z ^ (z >> 16);
    }
    float unit() { return (float) (next() >> 8) / 16777216.0f; }
    float between (float a, float b) { return a + (b - a) * unit(); }
    std::uint32_t state;
};

// A real FFT for sizes that are a power of two. Real and imaginary parts are kept apart, because then
// compilers turn the loops into vector code by themselves.
class Fft
{
public:
    explicit Fft (int n) : size (n), half (n / 2), cosines ((size_t) half), sines ((size_t) half), wr ((size_t) half), wi ((size_t) half),
                           ar ((size_t) half), ai ((size_t) half), br ((size_t) half), bi ((size_t) half)
    {
        for (int i = 0; i < half; ++i)
        {
            cosines[(size_t) i] = (float) std::cos (2.0 * pi * i / half);
            sines[(size_t) i] = (float) -std::sin (2.0 * pi * i / half);
            wr[(size_t) i] = (float) std::cos (2.0 * pi * i / size);
            wi[(size_t) i] = (float) -std::sin (2.0 * pi * i / size);
        }
    }
    int bins() const { return half + 1; }

    // re and im hold bins() values.
    void forward (const float* x, float* re, float* im)
    {
        for (int i = 0; i < half; ++i) { ar[(size_t) i] = x[2 * i]; ai[(size_t) i] = x[2 * i + 1]; }
        transform();
        for (int k = 0; k <= half; ++k)
        {
            const int a = k == half ? 0 : k, b = k == 0 ? 0 : half - k;
            const float er = 0.5f * (ar[(size_t) a] + ar[(size_t) b]), ei = 0.5f * (ai[(size_t) a] - ai[(size_t) b]);
            const float dr = 0.5f * (ai[(size_t) a] + ai[(size_t) b]), di = -0.5f * (ar[(size_t) a] - ar[(size_t) b]);
            const float c = k == half ? -1.0f : wr[(size_t) k], s = k == half ? 0.0f : wi[(size_t) k];
            re[k] = er + dr * c - di * s;
            im[k] = ei + dr * s + di * c;
        }
    }

    // Undoes forward().
    void inverse (const float* re, const float* im, float* x)
    {
        for (int k = 0; k < half; ++k)
        {
            const int b = half - k;
            const float er = 0.5f * (re[k] + re[b]), ei = 0.5f * (im[k] - im[b]);
            const float dr = 0.5f * (re[k] - re[b]), di = 0.5f * (im[k] + im[b]);
            const float c = wr[(size_t) k], s = -wi[(size_t) k];
            const float or_ = dr * c - di * s, oi = dr * s + di * c;
            ar[(size_t) k] = er - oi;
            ai[(size_t) k] = -(ei + or_); // (conjugated: a forward transform then does the inverse)
        }
        transform();
        const float scale = 1.0f / (float) half;
        for (int i = 0; i < half; ++i) { x[2 * i] = ar[(size_t) i] * scale; x[2 * i + 1] = -ai[(size_t) i] * scale; }
    }

private:
    // Stockham: every pass writes its result in order, so nothing has to be shuffled afterwards.
    void transform()
    {
        int n = half, stride = 1;
        while (n > 1)
        {
            const int m = n / 2;
            for (int p = 0; p < m; ++p)
            {
                const float c = cosines[(size_t) (p * stride)], s = sines[(size_t) (p * stride)];
                const float *r0 = &ar[(size_t) (stride * p)], *i0 = &ai[(size_t) (stride * p)];
                const float *r1 = &ar[(size_t) (stride * (p + m))], *i1 = &ai[(size_t) (stride * (p + m))];
                float *or0 = &br[(size_t) (stride * 2 * p)], *oi0 = &bi[(size_t) (stride * 2 * p)];
                float *or1 = or0 + stride, *oi1 = oi0 + stride;
                for (int q = 0; q < stride; ++q)
                {
                    const float dr = r0[q] - r1[q], di = i0[q] - i1[q];
                    or0[q] = r0[q] + r1[q];
                    oi0[q] = i0[q] + i1[q];
                    or1[q] = dr * c - di * s;
                    oi1[q] = dr * s + di * c;
                }
            }
            ar.swap (br);
            ai.swap (bi);
            n = m;
            stride *= 2;
        }
    }

    int size, half;
    std::vector<float> cosines, sines, wr, wi, ar, ai, br, bi;
};

inline std::vector<float> hann (int n)
{
    std::vector<float> w ((size_t) n);
    for (int i = 0; i < n; ++i) w[(size_t) i] = (float) (0.5 - 0.5 * std::cos (2.0 * pi * i / n));
    return w;
}

// Reads a sound between its samples, with a 32 point windowed sinc.
class Interpolator
{
public:
    static constexpr int taps = 32, phases = 512;
    Interpolator() : table ((size_t) (taps * (phases + 1)))
    {
        const auto bessel = [] (double x) { double sum = 1.0, term = 1.0; for (int k = 1; k < 30; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; } return sum; };
        constexpr double beta = 8.0;
        for (int p = 0; p <= phases; ++p)
        {
            double sum = 0.0;
            for (int t = 0; t < taps; ++t)
            {
                const double d = (double) p / phases - (t - taps / 2 + 1), u = d / (taps / 2);
                const double window = std::abs (u) >= 1.0 ? 0.0 : bessel (beta * std::sqrt (1.0 - u * u)) / bessel (beta);
                const double value = (std::abs (d) < 1.0e-9 ? 1.0 : std::sin (pi * d) / (pi * d)) * window;
                table[(size_t) (p * taps + t)] = (float) value;
                sum += value;
            }
            for (int t = 0; t < taps; ++t) table[(size_t) (p * taps + t)] /= (float) sum;
        }
    }
    // out[i] = x at (start + i * step). x must have taps / 2 samples to spare on both sides.
    void read (const float* x, double start, double step, float* out, int n) const
    {
        for (int i = 0; i < n; ++i)
        {
            const double at = start + i * step, whole = std::floor (at);
            const double phase = (at - whole) * phases;
            const int p = (int) phase;
            const float mix = (float) (phase - p);
            const float *a = &table[(size_t) (p * taps)], *b = a + taps, *in = x + (std::ptrdiff_t) whole - taps / 2 + 1;
            float sum[8] = {};
            for (int t = 0; t < taps; t += 8)
                for (int j = 0; j < 8; ++j) sum[j] += in[t + j] * (a[t + j] + mix * (b[t + j] - a[t + j]));
            out[i] = ((sum[0] + sum[1]) + (sum[2] + sum[3])) + ((sum[4] + sum[5]) + (sum[6] + sum[7]));
        }
    }

private:
    std::vector<float> table;
};
} // namespace uni
