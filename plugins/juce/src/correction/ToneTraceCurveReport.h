#pragma once

#include "ToneTraceModelFile.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace tonetrace::jucebridge
{
// The engine interpolates in log frequency. Between consecutive band centres,
// learned nodes and sharpness taps the resulting curve is a straight line.
inline std::string describeEq(const CorrectionModel& model, const IrRenderSettings& render, double ceiling)
{
    const auto lo = std::max({20.0, model.analysisLowHz, render.rangeLowHz});
    const auto hi = std::min({20000.0, model.analysisHighHz, render.rangeHighHz, render.sampleRate * 0.4995});
    std::vector<double> grid {lo, hi};
    const auto add = [&](double hz) { if (hz > lo && hz < hi) grid.push_back(hz); };
    const auto n = render.manualGains.size();
    const double a = std::max(20.0, model.analysisLowHz), b = std::min(20000.0, model.analysisHighHz);
    for (size_t i = 0; n > 1 && i < n; ++i)
        add(a * std::pow(b / a, double(i) / double(n - 1)));
    const int taps = render.correctionSharpness == 1.0 ? 0 : 2;
    for (const auto& node : model.nodes)
        for (int j = -taps; j <= taps; ++j) add(node.frequencyHz * std::exp2(0.1 * j));
    std::sort(grid.begin(), grid.end());
    grid.erase(std::unique(grid.begin(), grid.end()), grid.end());

    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed;
    double learnedPeak = 0;
    for (const auto& node : model.nodes) learnedPeak = std::max(learnedPeak, std::abs(double(node.gainDb)));
    if (learnedPeak > ceiling + 0.005)
        out << std::setprecision(2) << "Maximum Correction limited the learned peak from "
            << learnedPeak << " to " << ceiling << " dB before strength, sharpness and manual edits.\n";
    if (std::abs(render.correctionGainDb) >= 0.005)
        out << "Overall gain " << std::setprecision(2) << render.correctionGainDb << " dB.\n";

    // Split at true zeroes, including crossings between nodes. Preserve local
    // peaks separated by a dip of at least 1 dB within a single boost or cut.
    struct Point { double hz, db; };
    std::vector<Point> run;
    auto hz = [&](double f) { out << std::setprecision(f < 100 ? 1 : 0) << f << " Hz"; };
    const auto finish = [&]()
    {
        if (run.empty()) return;
        const auto peak = std::max_element(run.begin(), run.end(),
            [](Point x, Point y) { return std::abs(x.db) < std::abs(y.db); });
        if (std::abs(peak->db) >= 0.005)
        {
            out << (peak->db < 0 ? "Cut" : "Boost") << " from ";
            hz(run.front().hz);
            out << " to ";
            hz(run.back().hz);
            const auto level = [&](Point p)
            {
                out << std::setprecision(2) << std::abs(p.db) << " dB at ";
                hz(p.hz);
            };
            out << ", reaching ";
            level(*peak);
            // Look outward from the highest peak so a plateau is counted once.
            for (int step : {-1, 1})
            {
                double valley = std::abs(peak->db);
                for (auto i = peak - run.begin() + step; i >= 0 && i < static_cast<decltype(i)>(run.size()); i += step)
                {
                    const auto point = run[static_cast<size_t>(i)];
                    const double magnitude = std::abs(point.db);
                    valley = std::min(valley, magnitude);
                    const auto next = i + step;
                    if (magnitude >= valley + 1 && (next < 0 || static_cast<size_t>(next) == run.size()
                        || std::abs(run[static_cast<size_t>(next)].db) < magnitude))
                    {
                        out << ", also ";
                        level(point);
                        valley = magnitude;
                    }
                }
            }
            out << ".\n";
        }
        run.clear();
    };
    Point previous {lo, 0};
    if (hi > lo) for (double f : grid)
    {
        double db = evaluateCorrectionAt(model, ceiling, render, f).tonalDb;
        if (std::abs(db) < 1e-6) db = 0;
        if (previous.db * db < 0)
        {
            const double crossing = previous.hz * std::pow(f / previous.hz, previous.db / (previous.db - db));
            run.push_back({crossing, 0});
            finish();
            previous = {crossing, 0};
        }
        if (db != 0 && run.empty() && previous.hz < f) run.push_back(previous);
        if (db != 0 || !run.empty()) run.push_back({f, db});
        if (db == 0) finish();
        previous = {f, db};
    }
    finish();
    return out.tellp() == 0 ? "Flat throughout the active range." : out.str();
}
}
