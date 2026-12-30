#pragma once

#include <JuceHeader.h>
#include <atomic>
#include <optional>
#include <vector>
#include <thread>

namespace tonetrace::analysis
{
// The editor owns the FIFO only for the duration of an explicit request.
// One audio writer and one message-thread reader. Never wait for the reader.
struct Input
{
    explicit Input(int capacity) : fifo(capacity + 1), samples(2, capacity + 1) {}
    juce::AbstractFifo fifo;
    juce::AudioBuffer<float> samples;
    std::atomic<bool> overrun { false };

    void push(const juce::AudioBuffer<float>& block) noexcept
    {
        const auto size = block.getNumSamples();
        if (block.getNumChannels() == 0 || size == 0) return;
        if (fifo.getFreeSpace() < size)
        {
            overrun.store(true);
            return;
        }
        const auto write = fifo.write(size);
        for (int ch = 0; ch < 2; ++ch)
        {
            const auto* src = block.getReadPointer(std::min(ch, block.getNumChannels() - 1));
            samples.copyFrom(ch, write.startIndex1, src, write.blockSize1);
            if (write.blockSize2 > 0)
                samples.copyFrom(ch, write.startIndex2, src + write.blockSize1, write.blockSize2);
        }
    }
};

class Tap
{
public:
    // The editor attaches only after detaching the previous search.
    // A unique token also distinguishes reused Input addresses.
    void attach(Input& input) noexcept
    {
        destination = &input;
        if (++generation == 0) ++generation;
        activeGeneration.store(generation);
    }
    void interrupt() noexcept { activeGeneration.store(0); }
    bool active() const noexcept { return activeGeneration.load() != 0; }

    bool detach() noexcept
    {
        const bool wasActive = activeGeneration.exchange(0) != 0;
        // Only the owner waits, and only for a copy already in progress.
        while (writing.load()) std::this_thread::yield();
        return wasActive;
    }

    void push(const juce::AudioBuffer<float>& block) noexcept
    {
        pushIfCurrent(block, activeGeneration.load());
    }

private:
    friend struct TapTestAccess;
    void pushIfCurrent(const juce::AudioBuffer<float>& block, std::uint64_t token) noexcept
    {
        if (token == 0) return;
        writing.store(true);
        if (activeGeneration.load() == token) destination->push(block);
        writing.store(false);
    }

    Input* destination = nullptr;
    std::uint64_t generation = 0;
    std::atomic<std::uint64_t> activeGeneration { 0 };
    std::atomic<bool> writing { false };
};

struct Thresholds
{
    std::optional<double> minimumDbfs;
    double prominenceDb = 6.0;
    bool operator==(const Thresholds&) const = default;

    bool valid() const noexcept
    {
        return (!minimumDbfs || (*minimumDbfs >= -120 && *minimumDbfs <= 0))
            && prominenceDb >= 1 && prominenceDb <= 30;
    }
};

// Message-thread state. Only completed frequencies survive closing the editor.
struct PeakResults
{
    std::vector<double> frequencies;
    size_t selected = 0;
    std::uint64_t epoch = 0;
};

struct Reading
{
    double hz = 0.0;
    double db = -100.0;
};

class PeakSearch
{
public:
    PeakSearch(int rate, std::vector<double> centres, std::pair<double, double> limits, double seconds, Thresholds = {});
    // Called only on the editor thread. One transform per channel per window.
    bool advance();
    bool advanceForTimer();
    // Detach the audio writer before consuming the remaining samples.
    bool finishEarly();
    std::vector<double> sustainedPeaks() const;
    std::optional<Reading> inspect(double hz) const noexcept;
    bool complete() const noexcept { return frames >= required; }
    const std::vector<Reading>& spectrum() const noexcept { return display; }

    Input input;
    const int sampleRate;
    const std::vector<double> grid;

private:
    void analyze(int count);
    double binDb(int bin) const noexcept;
    // One track per starting bin. Anchoring the allowed motion prevents
    // a continuous sweep from following the detector across the spectrum.
    struct Track
    {
        int lastFrame = 0;
        int lastBin = 0;
        int64_t samples = 0;
        double power = 0.0;
        double weightedBin = 0.0;
    };
    void recordPeak(int bin, int count, bool allowMotion);
    const std::pair<double, double> range;
    const Thresholds thresholds;
    const int size;
    int required;
    juce::dsp::FFT fft;
    juce::dsp::WindowingFunction<float> window;
    std::vector<float> data, powers;
    std::vector<Reading> display;
    std::vector<Track> tracks;
    int frames = 0;
    int64_t analyzedSamples = 0;
};
}
