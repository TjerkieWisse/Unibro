#pragma once

#include "Dsp.h"

namespace uni
{
// How loud something is to an ear, more or less: the K curve of ITU-R BS.1770. Adds up squares.
struct Ear
{
    explicit Ear (double rate)
    {
        const auto w = [&] (double hz) { return std::tan (pi * std::min (hz, 0.45 * rate) / rate); };
        {
            const double k = w (1681.97), q = 0.70718, high = std::pow (10.0, 4.0 / 20.0), band = std::pow (high, 0.4996667), n = 1.0 + k / q + k * k;
            shelf = { (high + band * k / q + k * k) / n, 2.0 * (k * k - high) / n, (high - band * k / q + k * k) / n, 2.0 * (k * k - 1.0) / n, (1.0 - k / q + k * k) / n };
        }
        const double k = w (38.135), q = 0.50033, n = 1.0 + k / q + k * k;
        rumble = { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / n, (1.0 - k / q + k * k) / n };
    }
    void operator() (float x)
    {
        const double y = rumble (shelf (x));
        sum += y * y;
    }
    double sum = 0.0;

private:
    struct Filter
    {
        double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0, z1 = 0.0, z2 = 0.0;
        double operator() (double x)
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    Filter shelf, rumble;
};
} // namespace uni
