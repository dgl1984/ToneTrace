#include "../src/SoloMonitor.h"
#include "ui/ToneTraceBandPageLayout.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

namespace
{
void require(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

void expect(int count, std::vector<int> expected)
{
    const auto actual = tonetrace::ui::toneTraceBandPageSizes(count);
    require(actual == expected, "unexpected page layout for " + std::to_string(count) + " bands");
    require(std::accumulate(actual.begin(), actual.end(), 0) == count,
            "page layout lost or duplicated bands");
    for (const int size : actual)
        require(size >= 1 && size <= 10,
                "page exceeded ten bands");
}
}

int main()
{
    for (int resolution = 1; resolution <= 120; ++resolution)
    {
        int firstBand = 0;
        double previousEdge = 20.0;
        for (int count : tonetrace::ui::toneTraceBandPageSizes(resolution))
        {
            require(count == std::min(10, resolution - firstBand), "unstable band boundary");
            const auto edges = tonetrace::ui::toneTraceBandPageSweepEdges(
                resolution, firstBand, count, 20.0, 20000.0);
            require(edges.first == previousEdge && edges.second > edges.first,
                    "gap, overlap or empty page Solo range");
            previousEdge = edges.second;
            firstBand += count;
        }
        require(firstBand == resolution && previousEdge == 20000.0, "incomplete Solo coverage");
    }

    expect(30, {10, 10, 10});
    expect(31, {10, 10, 10, 1});
    expect(35, {10, 10, 10, 5});
    expect(11, {10, 1});
    expect(9, {9});
    require(tonetrace::ui::toneTraceBandPageSizes(0).empty(),
            "zero bands should produce no pages");

    const auto first = tonetrace::ui::toneTraceBandPageSweepEdges(30, 0, 10, 20.0, 20000.0);
    const auto second = tonetrace::ui::toneTraceBandPageSweepEdges(30, 10, 10, 20.0, 20000.0);
    const auto third = tonetrace::ui::toneTraceBandPageSweepEdges(30, 20, 10, 20.0, 20000.0);
    require(std::abs(first.first - 20.0) < 1.0e-9,
            "first page sweep did not start at the model low edge");
    require(std::abs(third.second - 20000.0) < 1.0e-9,
            "last page sweep did not end at the model high edge");
    require(std::abs(first.second - second.first) < 1.0e-9,
            "first/second page sweeps do not meet at one edge");
    require(std::abs(second.second - third.first) < 1.0e-9,
            "second/third page sweeps do not meet at one edge");
    require(first.first < first.second && first.second < second.second
                && second.second < third.second,
            "page sweep edges are not strictly ordered");
    const auto invalid = tonetrace::ui::toneTraceBandPageSweepEdges(30, 29, 2, 20.0, 20000.0);
    require(invalid.first == 0.0 && invalid.second == 0.0,
            "invalid sweep page was not rejected");

    using namespace tonetrace::monitor;
    for (const int rate : {44100, 48000, 96000})
    {
        for (const auto r : {Range{900,1100}, Range{200,2000}, Range{20,20.6f}})
        {
            Filter ir;
            ir.tune(r, rate);
            Monitor live;
            float left[257]{}, right[257]{};
            float* channels[] {left, right};
            for (int n = 0; n < 6; ++n) live.process(channels, 2, 257, r, rate);
            left[0] = 1;
            double re = 0, im = 0, stopRe = 0, stopIm = 0;
            for (int n = 0; n < rate * 8; n += 257)
            {
                live.process(channels, 2, 257, r, rate);
                for (int j = 0; j < 257; ++j)
                {
                    const auto x = ir.run(n+j == 0 ? 1 : 0, 0);
                    require(std::abs(x-left[j]) < 1e-7 && right[j] == 0, "live/IR or stereo mismatch");
                    const double t = 6.283185307179586 * (n+j) / rate;
                    re += x * std::cos(t * std::sqrt(r.low*r.high));
                    im += x * std::sin(t * std::sqrt(r.low*r.high));
                    stopRe += x * std::cos(t * 9000);
                    stopIm += x * std::sin(t * 9000);
                    left[j] = 0;
                }
            }
            require(std::hypot(re, im) > 0.99, "pass band attenuated");
            require(std::hypot(stopRe, stopIm) < 0.05, "out of band leakage");
            for (int n = 0; n < 6; ++n)
            {
                std::fill_n(left, 257, 0.25f);
                live.process(channels, 2, 257, {}, rate);
            }
            require(left[256] == 0.25f, "solo did not return to dry");
        }
    }
    std::cout << "PASS: stereo solo, response and live/IR agreement at three rates\n";
    std::cout << "PASS: released Tone Trace band paging and page-sweep edge contract\n";
    return 0;
}
