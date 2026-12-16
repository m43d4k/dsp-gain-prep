#include "GainAnalyzer.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace gainprep
{
namespace
{
double sanitized(double sample) noexcept
{
    return std::isfinite(sample) && std::abs(sample) <= 1e20 ? sample : 0.0;
}
}

void GainAnalyzer::prepare(double sampleRate)
{
    if (!std::isfinite(sampleRate) || sampleRate <= 40.0)
        throw std::invalid_argument("GainAnalyzer requires a finite sample rate above 40 Hz");
    rate = sampleRate;
    constexpr std::array q { 0.5411961001461970, 1.3065629648763766 };
    for (auto& channel : filters)
    {
        for (std::size_t stage = 0; stage < q.size(); ++stage)
        {
            channel[stage].configure(rate, 20.0, q[stage], true);
            channel[stage + 2].configure(rate, std::min(20000.0, 0.45 * rate), q[stage], false);
        }
    }
    cancel();
}

void GainAnalyzer::start(double targetDb, double bpm, int numerator, int denominator) noexcept
{
    if (rate == 0.0 || !std::isfinite(targetDb))
    {
        cancel();
        return;
    }

    long double seconds = 5.0L;
    if (std::isfinite(bpm) && bpm > 0.0 && numerator > 0 && denominator > 0)
    {
        seconds = 240.0L * numerator / (static_cast<long double>(bpm) * denominator);
        // The midpoint between N and 2N bars is 1.5N. Equality selects 2N.
        while (seconds * 1.5L <= 5.0L)
            seconds *= 2.0L;
    }

    auto samples = seconds * rate;
    if (!std::isfinite(samples) || samples > static_cast<long double>(std::numeric_limits<std::int64_t>::max()) / 2.0L)
        samples = 5.0L * rate;

    total = std::max<std::uint64_t>(1, static_cast<std::uint64_t>(std::round(samples)));
    waitRemaining = static_cast<std::uint64_t>(std::round(0.3L * rate));
    target = std::clamp(targetDb, -22.0, -14.0);
    measured = 0;
    powerSum = peak = 0.0;
    gainResult.reset();
    for (auto& channel : filters)
        for (auto& filter : channel)
            filter.reset();
    active = true;
}

void GainAnalyzer::cancel() noexcept
{
    active = false;
    measured = 0;
    gainResult.reset();
}

float GainAnalyzer::progress() const noexcept
{
    return active && total != 0 ? static_cast<float>(static_cast<double>(measured) / static_cast<double>(total)) : 0.0f;
}

int GainAnalyzer::processBlock(const float* left, const float* right, int count) noexcept
{
    if (left == nullptr || count <= 0 || !active)
        return 0;
    const auto mono = right == nullptr;
    const auto warmup = static_cast<int>(std::min<std::uint64_t>(waitRemaining, static_cast<std::uint64_t>(count)));
    for (int index = 0; index < warmup; ++index)
    {
        const auto l = sanitized(left[index]);
        filterPower(l, mono ? l : sanitized(right[index]), mono);
    }
    waitRemaining -= static_cast<std::uint64_t>(warmup);
    const auto measurement = static_cast<int>(std::min<std::uint64_t>(total - measured, static_cast<std::uint64_t>(count - warmup)));
    const auto consumed = warmup + measurement;
    for (int index = warmup; index < consumed; ++index)
    {
        const auto l = sanitized(left[index]);
        const auto r = mono ? l : sanitized(right[index]);
        accumulate(l, r, filterPower(l, r, mono));
    }
    if (measured == total)
    {
        finalize();
        active = false;
    }
    return consumed;
}

double GainAnalyzer::filterPower(double left, double right, bool mono) noexcept
{
    auto filteredLeft = left;
    auto filteredRight = right;
    for (auto& filter : filters[0])
        filteredLeft = filter.process(filteredLeft);
    if (mono)
        filteredRight = filteredLeft;
    else
        for (auto& filter : filters[1])
            filteredRight = filter.process(filteredRight);

    return (filteredLeft * filteredLeft + filteredRight * filteredRight) * 0.5;
}

void GainAnalyzer::accumulate(double left, double right, double power) noexcept
{
    peak = std::max({ peak, std::abs(left), std::abs(right) });
    powerSum += power;
    ++measured;
}

void GainAnalyzer::finalize() noexcept
{
    constexpr auto aes17 = 3.010299956639812;
    const auto peakDb = 20.0 * std::log10(std::max(peak, 1e-12));
    const auto rawRmsDb = 20.0 * std::log10(std::max(std::sqrt(powerSum / static_cast<double>(measured)), 1e-12));
    const auto rmsDb = rawRmsDb + aes17;
    const auto crestDb = peakDb - rawRmsDb;
    if (!std::isfinite(rmsDb) || peakDb < -80.0 || rmsDb < -80.0 || crestDb > 35.0)
        return;

    const auto gain = crestDb > 16.0 ? -6.0 - peakDb : std::min(target - rmsDb, -4.0 - peakDb);
    gainResult = std::clamp(gain, -100.0, 36.0);
}
}
