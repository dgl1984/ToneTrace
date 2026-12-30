#pragma once

#include <utility>
#include <vector>

namespace tonetrace::ui
{
inline constexpr int bandsPerPage = 10;
[[nodiscard]] std::vector<int> toneTraceBandPageSizes(int bandCount);

// Returns the released page-sweep frequency edges for a contiguous band page.
// Band centers are logarithmically spaced across [rangeLowHz, rangeHighHz].
// Interior edges are geometric midpoints between neighboring centers so
// adjacent pages meet at exactly the same frequency without gaps or overlap.
[[nodiscard]] std::pair<double, double> toneTraceBandPageSweepEdges(
    int totalBandCount,
    int firstBand,
    int pageBandCount,
    double rangeLowHz,
    double rangeHighHz);
}
