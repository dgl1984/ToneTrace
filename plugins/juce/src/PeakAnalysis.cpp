#include "PeakAnalysis.h"
#include <chrono>
#include <cmath>

namespace tonetrace::analysis
{
PeakSearch::PeakSearch(int rate, std::vector<double> centres, std::pair<double, double> limits, double seconds, Thresholds settings)
    : input(rate), sampleRate(rate), grid(std::move(centres)), range(limits), thresholds(settings),
      size(juce::nextPowerOfTwo(std::max(1024, rate / (grid.size() > 60 ? 5 : 10)))),
      required(static_cast<int>(std::ceil(seconds * rate / size))),
      fft(juce::roundToInt(std::log2(size))),
      window(static_cast<size_t>(size), juce::dsp::WindowingFunction<float>::hann),
      data(static_cast<size_t>(size * 2)), powers(static_cast<size_t>(size / 2 + 1)),
      tracks(powers.size())
{
    display.reserve(256);
}

double PeakSearch::binDb(int bin) const noexcept
{
    const auto power = powers[static_cast<size_t>(bin)] * 2.0 / (double(size) * size);
    return std::isfinite(power) ? 10.0 * std::log10(std::max(1.0e-15, power)) : -150.0;
}

std::optional<Reading> PeakSearch::inspect(double hz) const noexcept
{
    if (!frames || !std::isfinite(hz) || hz < range.first || hz > range.second || hz >= sampleRate * 0.5)
        return {};
    const auto step = double(sampleRate) / size;
    const auto bin = juce::roundToInt(hz / step);
    if (bin <= 0 || bin >= size / 2) return {};
    return Reading{ bin * step, binDb(bin) };
}

bool PeakSearch::advance()
{
    if (complete() || input.fifo.getNumReady() < size) return false;
    analyze(size);
    return true;
}

bool PeakSearch::advanceForTimer()
{
    // Recover from delayed callbacks without monopolizing the editor. A single
    // FFT cannot be preempted, so check elapsed time between complete windows.
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + std::chrono::milliseconds(4);
    if (!advance()) return false;
    for (int windows = 1; windows < 3 && Clock::now() < deadline; ++windows)
        if (!advance()) break;
    return true;
}

bool PeakSearch::finishEarly()
{
    while (advance()) {}
    if (complete()) return true;
    const int tail = input.fifo.getNumReady();
    // Very short fragments have too little frequency resolution to score.
    if (tail >= (sampleRate + 49) / 50) analyze(tail);
    if (frames == 0) return false;
    required = frames;
    return true;
}

void PeakSearch::analyze(int count)
{
    // Padding exposes sidelobes between the normal FFT bins. Blackman-Harris
    // suppresses those false peaks in the final fragment. Full windows keep Hann.
    if (count != size)
        window.fillWindowingTables(static_cast<size_t>(count), juce::dsp::WindowingFunction<float>::blackmanHarris);
    std::fill(powers.begin(), powers.end(), 0.0f);
    {
        const auto read = input.fifo.read(count);
        for (int channel = 0; channel < 2; ++channel)
        {
            const auto* src = input.samples.getReadPointer(channel);
            std::copy_n(src + read.startIndex1, read.blockSize1, data.begin());
            std::copy_n(src + read.startIndex2, read.blockSize2, data.begin() + read.blockSize1);
            window.multiplyWithWindowingTable(data.data(), static_cast<size_t>(count));
            if (count != size)
            {
                juce::FloatVectorOperations::multiply(data.data(), float(size) / float(count), count);
                std::fill(data.begin() + count, data.begin() + size, 0.0f);
            }
            fft.performFrequencyOnlyForwardTransform(data.data(), true);
            for (size_t i = 0; i < powers.size(); ++i)
                powers[i] += data[i] * data[i];
        }
    }
    ++frames;
    analyzedSamples += count;
    const auto binHz = double(sampleRate) / size;

    double strongest = -150.0;
    // Peak hold within each display column keeps narrow peaks visible.
    display.clear();
    // Include the bins straddling the limits. A short, padded fragment
    // uses a different window and cannot resolve a sub-bin boundary.
    const double overlap = count == size ? 0.5 : 0.0;
    const int last = std::min(size / 2 - 1, int(range.second / binHz + overlap));
    const int first = std::max(1, int(std::ceil(range.first / binHz - overlap)));
    for (int bin = first; bin <= last; ++bin)
    {
        const auto hz = bin * binHz;
        const double level = binDb(bin);
        strongest = std::max(strongest, level);
        if (display.empty() || hz > display.back().hz * 1.035)
            display.push_back({ hz, level });
        else
            display.back().db = std::max(display.back().db, level);
    }

    // In Auto, track each window independently so an earlier transient
    // cannot raise the gate for the rest of a quiet passage.
    const double minimum = thresholds.minimumDbfs.value_or(std::max(-120.0, strongest - 45.0));
    if (strongest < minimum) return;

    // A shorter window has a wider main lobe on the padded grid.
    const int shoulderBins = count == size ? 3 : (4 * size + count - 1) / count;
    for (int bin = first; bin <= last; ++bin)
    {
        const auto i = static_cast<size_t>(bin);
        if (powers[i] <= powers[i - 1] || powers[i] < powers[i + 1]) continue;
        const auto level = binDb(bin);
        if (level < minimum) continue;
        if (count == size && (bin == first || bin == last))
        {
            // Three-bin Hann magnitude interpolation only at the edges.
            // Allow for the small bias from the mirror of a low sine.
            const double a = std::sqrt(powers[i - 1]), b = std::sqrt(powers[i]), c = std::sqrt(powers[i + 1]);
            const double estimate = (bin + 2.0 * (c - a) / (a + 2.0 * b + c)) * binHz;
            const double tolerance = 0.01 * binHz;
            if (estimate < range.first - tolerance || estimate > range.second + tolerance) continue;
        }
        const int offset = std::max(shoulderBins, bin / 10);
        const auto shoulder = [&](int centre)
        {
            centre = std::clamp(centre, 1, size / 2 - 1);
            const auto j = static_cast<size_t>(centre);
            const double mean = (powers[j - 1] + powers[j] + powers[j + 1]) / 3.0;
            return 10.0 * std::log10(std::max(1.0e-15, mean * 2.0 / (double(size) * size)));
        };
        // An isolated competing tone can land directly on one shoulder.
        // Accept that side only if both neighbouring patches are quiet
        // and the other shoulder independently passes the requested limit.
        // A clamped patch at either spectrum edge can include the peak
        // itself. Require the full prominence on the usable side instead.
        const bool lowEdge = bin <= shoulderBins;
        const bool highEdge = size / 2 - bin <= shoulderBins;
        if (lowEdge && highEdge) continue;
        double left = lowEdge ? shoulder(bin + offset) : shoulder(bin - offset);
        double right = highEdge ? left : shoulder(bin + offset);
        if (!std::isfinite(left) || !std::isfinite(right) || !std::isfinite(level)) continue;
        const double ceiling = level - thresholds.prominenceDb;
        if (std::max(left, right) > ceiling)
        {
            if (std::min(left, right) > ceiling || offset < shoulderBins + 3) continue;
            const int centre = left > right ? bin - offset : bin + offset;
            auto& contaminated = left > right ? left : right;
            contaminated = std::max(shoulder(centre - 3), shoulder(centre + 3));
            if (contaminated > ceiling) continue;
        }
        // Low prominence is useful for stationary lines. Letting weak
        // local maxima wander would join unrelated noise across frames.
        recordPeak(bin, count, level - std::max(left, right) >= 6.0);
    }
}

void PeakSearch::recordPeak(int bin, int count, bool allowMotion)
{
    // Bound motion relative to the first observation. A sweep must not
    // accumulate persistence simply by travelling through adjacent bins.
    constexpr int radius = 2;
    int best = bin;
    if (allowMotion)
    {
        int distance = 2 * radius + 1;
        const int end = std::min(bin + radius, static_cast<int>(tracks.size()) - 1);
        for (int anchor = std::max(1, bin - radius); anchor <= end; ++anchor)
        {
            const auto& candidate = tracks[static_cast<size_t>(anchor)];
            if (!candidate.samples || candidate.lastFrame == frames) continue;
            const int delta = std::abs(candidate.lastBin - bin);
            if (delta < distance || (delta == distance && anchor == bin))
            {
                best = anchor;
                distance = delta;
            }
        }
    }
    auto& track = tracks[static_cast<size_t>(best)];
    if (track.lastFrame == frames) return;
    track.lastFrame = frames;
    track.lastBin = bin;
    track.samples += count;
    track.weightedBin += double(bin) * count;
    track.power += double(powers[static_cast<size_t>(bin)]) * count;
}

std::vector<double> PeakSearch::sustainedPeaks() const
{
    if (!complete()) return {};
    std::vector<const Track*> qualified;
    for (const auto& track : tracks)
        if (track.samples * 3 >= analyzedSamples * 2)
            qualified.push_back(&track);

    // Rank by accumulated energy. Snap the time-weighted centre to the
    // measurement grid so a stationary peak keeps its original reading.
    std::stable_sort(qualified.begin(), qualified.end(), [](const Track* a, const Track* b)
    {
        return a->power > b->power;
    });
    std::vector<double> frequencies;
    frequencies.reserve(qualified.size());
    std::vector<bool> reported(tracks.size());
    for (const auto* track : qualified)
    {
        const auto bin = static_cast<size_t>(std::round(track->weightedBin / track->samples));
        if (reported[bin]) continue;
        reported[bin] = true;
        frequencies.push_back(std::clamp(double(bin) * sampleRate / size, range.first, range.second));
    }
    return frequencies;
}
}
