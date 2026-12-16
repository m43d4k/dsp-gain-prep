#pragma once

#include <cmath>
#include <numbers>

namespace gainprep
{
class Biquad
{
public:
    void configure(double sampleRate, double frequency, double q, bool highpass) noexcept
    {
        const auto k = std::tan(std::numbers::pi * frequency / sampleRate);
        const auto square = k * k;
        const auto norm = 1.0 / (1.0 + k / q + square);
        b0 = (highpass ? 1.0 : square) * norm;
        b1 = (highpass ? -2.0 : 2.0) * b0;
        a1 = 2.0 * (square - 1.0) * norm;
        a2 = (1.0 - k / q + square) * norm;
        reset();
    }

    void reset() noexcept { x1 = x2 = y1 = y2 = 0.0; }

    double process(double input) noexcept
    {
        const auto output = b0 * input + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = input;
        y2 = y1;
        y1 = output;
        return output;
    }

private:
    double b0 = 1.0, b1 = 0.0, a1 = 0.0, a2 = 0.0;
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
};
}
