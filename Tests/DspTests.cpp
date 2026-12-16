#include "dsp/GainAnalyzer.h"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace
{
void require(bool condition, const std::string& message)
{
    if (!condition)
        throw std::runtime_error(message);
}
void close(double actual, double expected, double tolerance, const std::string& message)
{
    require(std::abs(actual - expected) < tolerance, message);
}
std::uint64_t finish(gainprep::GainAnalyzer& analyzer, double rate, double db = -30.0,
                     double frequency = 1000.0, int rightMode = 1, bool pulse = false)
{
    const auto amplitude = std::pow(10.0, db / 20.0);
    for (std::uint64_t i = 0; i < static_cast<std::uint64_t>(rate * 30); ++i)
    {
        const auto input = amplitude * (pulse ? (i % 480 == 0 ? 1.0 : 0.0)
                                             : std::sin(2.0 * std::numbers::pi * frequency * static_cast<double>(i) / rate));
        const float left = static_cast<float>(input);
        const float right = rightMode * left;
        analyzer.processBlock(&left, &right, 1);
        if (!analyzer.isActive())
        {
            require(!analyzer.isActive() && analyzer.progress() == 0.0f, "completion state");
            require(analyzer.processBlock(&left, &right, 1) == 0, "completion event emitted twice");
            return i + 1;
        }
    }
    throw std::runtime_error("measurement timeout");
}
}
int main()
{
    try
    {
        gainprep::GainAnalyzer analyzer;
        bool rejected = false;
        try { analyzer.prepare(0); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected, "invalid rate must be rejected");
        constexpr double rate = 48000;
        analyzer.prepare(rate);
        for (const auto [bpm, numerator, denominator, seconds] : {
                 std::tuple {88.0, 4, 4, 480.0 / 88.0}, {116.0, 4, 4, 480.0 / 116.0},
                 {128.0, 4, 4, 3.75}, {143.99, 4, 4, 480.0 / 143.99},
                 {144.0, 4, 4, 960.0 / 144.0}, {144.01, 4, 4, 960.0 / 144.01},
                 {160.0, 4, 4, 6.0}, {180.0, 4, 4, 960.0 / 180.0},
                 {120.0, 3, 4, 6.0}, {120.0, 6, 8, 6.0},
                 {0.0, 4, 4, 5.0}, {120.0, 0, 4, 5.0}, {120.0, 4, 0, 5.0}})
        {
            analyzer.start(-18, bpm, numerator, denominator);
            require(finish(analyzer, rate) == 14400 + static_cast<std::uint64_t>(std::round(rate * seconds)), "duration and tie selection");
            close(analyzer.result().value(), 12.0, 0.002, "AES17 sine gain");
        }
        double reference = 0;
        for (const int right : {1, -1, 0})
        {
            analyzer.start(-18, 120, 4, 4);
            finish(analyzer, rate, -30, 1000, right);
            if (right == 1) reference = analyzer.result().value();
            close(analyzer.result().value(), reference + (right == 0 ? 3.010299956639812 : 0), 1e-6, "stereo power and polarity");
        }
        for (const double sampleRate : {44100., 48000., 88200., 96000., 176400., 192000.})
        {
            analyzer.prepare(sampleRate);
            analyzer.start(-18, 96, 4, 4);
            finish(analyzer, sampleRate, -18);
            close(analyzer.result().value(), 0, 0.002, "sample rate and filter stability");
        }
        analyzer.prepare(rate);
        for (const auto [db, expected] : {std::pair {-48., 30.}, {-60., 36.}, {-18., 0.}})
        {
            analyzer.start(-18, 120, 4, 4);
            finish(analyzer, rate, db);
            close(analyzer.result().value(), expected, 0.002, "gain limit");
        }
        analyzer.start(-18, 120, 4, 4);
        finish(analyzer, rate, -12, 1000, 1, true);
        close(analyzer.result().value(), 6, 1e-5, "peak mode uses raw peak");
        analyzer.start(-14, 120, 4, 4);
        finish(analyzer, rate, -12, 15);
        close(analyzer.result().value(), 8, 0.001, "RMS peak ceiling");
        // A low-frequency waveform is attenuated in RMS but retained by peak detection.
        analyzer.start(-18, 120, 4, 4);
        finish(analyzer, rate, -100);
        require(!analyzer.result(), "low level rejected");
        analyzer.start(-18, 120, 4, 4);
        finish(analyzer, rate, -30, 0);
        require(!analyzer.result(), "silence rejected");
        std::vector<float> silence(96000);
        for (int elapsed : {1, 20000})
        {
            analyzer.start(-18, 120, 4, 4);
            analyzer.processBlock(silence.data(), nullptr, elapsed);
            analyzer.cancel();
            require(!analyzer.isActive() && analyzer.progress() == 0 && !analyzer.result(), "cancel clears state");
        }
        analyzer.start(-18, 120, 4, 4);
        analyzer.processBlock(silence.data(), nullptr, 14400);
        close(analyzer.progress(), 0, 1e-8, "warmup excluded");
        analyzer.processBlock(silence.data(), nullptr, 96000);
        close(analyzer.progress(), 0.5, 1e-8, "sample progress");
        analyzer.cancel();
        analyzer.start(-18, 120, 4, 4);
        finish(analyzer, rate, -12, 1);
        require(!analyzer.result(), "extreme crest rejected");
        for (const int blockSize : {1, 17, 512, 1023})
        {
            for (const bool mono : {true, false})
            {
                analyzer.start(-18, 120, 4, 4);
                std::uint64_t count = 0;
                std::vector<float> block(static_cast<std::size_t>(blockSize));
                while (analyzer.isActive())
                {
                    for (int i = 0; i < blockSize; ++i)
                        block[static_cast<std::size_t>(i)] = static_cast<float>(0.1 * std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(count + i) / rate));
                    count += static_cast<std::uint64_t>(analyzer.processBlock(block.data(), mono ? nullptr : block.data(), blockSize));
                }
                require(count == 206400, "block stops at exact sample");
                close(analyzer.result().value(), 2, 0.002, "mono/stereo block power");
            }
        }
        std::cout << "GainAnalyzer tests passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
