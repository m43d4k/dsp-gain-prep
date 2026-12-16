#pragma once

#include "Biquad.h"
#include <array>
#include <cstdint>
#include <optional>

namespace gainprep
{
class GainAnalyzer
{
public:
    void prepare(double sampleRate);
    void start(double targetDb, double bpm, int numerator, int denominator) noexcept;
    void cancel() noexcept;
    bool isActive() const noexcept { return active; }
    float progress() const noexcept;
    // A null right channel selects mono. Stops at completion and returns consumed samples.
    int processBlock(const float* left, const float* right, int count) noexcept;
    std::optional<double> result() const noexcept { return gainResult; }

private:
    void finalize() noexcept;
    double filterPower(double left, double right, bool mono) noexcept;
    void accumulate(double left, double right, double power) noexcept;
    std::array<std::array<Biquad, 4>, 2> filters;
    double rate = 0.0;
    double target = -18.0;
    double powerSum = 0.0;
    double peak = 0.0;
    std::uint64_t waitRemaining = 0;
    std::uint64_t measured = 0;
    std::uint64_t total = 0;
    bool active = false;
    std::optional<double> gainResult;
};
}
