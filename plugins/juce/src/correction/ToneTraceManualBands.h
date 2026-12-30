#pragma once

#include "tonetrace/tonetrace_realtime.h"
#include "ToneTraceModelFile.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace tonetrace::jucebridge
{
inline std::pair<double, double> bandRange(const CorrectionModel& model)
{
    const double low = std::max(model.analysisLowHz, 20.0);
    const double high = std::min(model.analysisHighHz, 20000.0);
    if (!std::isfinite(low) || !std::isfinite(high) || high <= low)
        return { 20.0, 20000.0 };
    return { low, high };
}

inline std::pair<double, double> bandRange(const ProfileSnapshot* snapshot)
{
    return snapshot ? bandRange(snapshot->uncappedModel) : std::pair{ 20.0, 20000.0 };
}

inline double bandFrequencyHz(std::pair<double, double> range, std::size_t index, std::size_t count)
{
    if (index >= count) return 0.0;
    const auto [low, high] = range;
    if (count <= 1) return std::sqrt(low * high);
    // The evaluator includes the exact endpoints. A rounded ratio can overshoot.
    if (index == 0) return low;
    if (index == count - 1) return high;
    const double fraction = static_cast<double>(index) / static_cast<double>(count - 1);
    return low * std::pow(high / low, fraction);
}

inline double bandFrequencyHz(const ProfileSnapshot* snapshot, std::size_t index, std::size_t count)
{
    return bandFrequencyHz(bandRange(snapshot), index, count);
}

inline CorrectionBreakdown bandCorrection(const ProfileSnapshot* snapshot, const IrRenderSettings& settings,
                                          double maximum, double hz)
{
    static const auto flat = manualBase(1);
    return evaluateCorrectionAt(snapshot ? snapshot->uncappedModel : flat, maximum, settings, hz);
}

// Both grids cover the same logarithmic interval. Integer rounding keeps
// halfway points deterministic even when the frequency bounds change.
inline std::size_t nearestBand(std::size_t index, std::size_t from, std::size_t to)
{
    if (from <= 1) return to / 2;
    return (index * (to - 1) + (from - 1) / 2) / (from - 1);
}

inline std::vector<double> projectBands(const std::vector<double>& source, std::size_t count)
{
    if (source.size() == count) return source;
    if (count == 0 || source.empty()) return std::vector<double>(count);
    if (source.size() == 1) return std::vector<double>(count, source.front());

    std::vector<double> result(count);
    if (count > source.size())
    {
        // Fill the extra faders between the relocated anchors. A broad
        // correction must not turn into alternating boosts and flat bands.
        std::size_t left = 0;
        result.front() = source.front();
        for (std::size_t i = 1; i < source.size(); ++i)
        {
            const auto right = nearestBand(i, source.size(), count);
            for (auto j = left + 1; j < right; ++j)
            {
                const auto t = static_cast<double>(j - left) / static_cast<double>(right - left);
                result[j] = source[i - 1] + t * (source[i] - source[i - 1]);
            }
            result[right] = source[i];
            left = right;
        }
        return result;
    }

    for (std::size_t i = 0; i < source.size(); ++i)
    {
        auto& winner = result[nearestBand(i, source.size(), count)];
        const double gain = source[i];
        if (std::abs(gain) > std::abs(winner) || (gain < 0 && gain == -winner))
            winner = gain;
    }
    return result;
}

// Different compilers may fuse the interpolation multiply and add. Use
// the project-state tolerance in dB, far below the 0.001 dB editor step.
inline bool matchesProjection(const std::vector<double>& source, const std::vector<double>& bands)
{
    const auto expected = projectBands(source, bands.size());
    return std::equal(expected.begin(), expected.end(), bands.begin(),
                      [](double a, double b) { return std::abs(a - b) < 2.0e-12; });
}

// Keep one editable source grid. Visiting another resolution never changes
// it. A deliberate edit replaces only the group mapped to that fader.
inline void editBand(std::vector<double>& source, std::size_t count, std::size_t index, double gain)
{
    if (source.size() < count)
        source = projectBands(source, count);
    else if (source.size() > count && std::all_of(source.begin(), source.end(),
                                                  [](double value) { return value == 0; }))
        source.assign(count, 0.0);
    if (source.size() == count)
    {
        source[index] = gain;
        return;
    }
    for (std::size_t i = 0; i < source.size(); ++i)
        if (nearestBand(i, source.size(), count) == index)
            source[i] = 0.0;
    source[nearestBand(index, count, source.size())] = gain;
}
}
