#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <type_traits>

namespace tonetrace::monitor
{
struct Range
{
    float low = 0, high = 0;
    bool active() const noexcept { return high > low && low > 0; }
    double tailSeconds() const noexcept
    {
        return active() ? std::clamp(5.0 / (high - low), 0.05, 8.0) : 0.0;
    }
    bool operator==(const Range&) const = default;
};
static_assert(std::atomic<Range>::is_always_lock_free);

struct Selection
{
    Range range{};
    int first = 0, count = 1;
    bool locked = false;
    bool operator==(const Selection&) const = default;
};

// Two unity-peak bandpass stages. Prewarp both edges so narrow treble
// selections stay in the requested band even near Nyquist.
struct Filter
{
    struct Stage
    {
        double x1{}, x2{}, y1{}, y2{};
        double run(double x, double b, double a1, double a2) noexcept
        {
            const double y = b * (x - x2) - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return y;
        }
    };
    Stage state[2][2]{};
    Range range{};
    double b{}, a1{}, a2{};

    void tune(Range r, double rate) noexcept
    {
        *this = {};
        range = r;
        if (!r.active() || rate <= 0 || r.low >= rate * 0.499999) return;
        const auto l = std::tan(3.141592653589793 * r.low / rate);
        const auto h = std::tan(3.141592653589793 * std::min<double>(r.high, rate * 0.499999) / rate);
        const double width = h - l, product = h * l;
        const double scale = 1.0 / (1 + width + product);
        b = width * scale;
        a1 = 2 * (product - 1) * scale;
        a2 = (1 - width + product) * scale;
    }

    double run(double input, size_t channel) noexcept
    {
        if (!range.active()) return input;
        double x = input;
        for (auto& stage : state[channel]) x = stage.run(x, b, a1, a2);
        return x;
    }
};

struct Monitor
{
    Filter current{}, next{};
    int remaining{}, length{};
    bool started = false;
    void process(float** data, size_t channels, int count, Range requested, int rate) noexcept
    {
        // A fresh render must never start with unfiltered audio.
        if (!started)
        {
            current.tune(requested, rate);
            started = true;
        }
        // Finish the previous fade before accepting the newest selection.
        if (!remaining && current.range != requested)
        {
            next.tune(requested, rate);
            remaining = length = std::max(1, rate / 80);
        }
        if (!remaining && !current.range.active()) return;
        for (int i = 0; i < count; ++i)
        {
            for (size_t c = 0; c < channels; ++c)
            {
                const float x = data[c][i];
                double y = current.run(x, c);
                if (remaining)
                    y += (next.run(x, c) - y) * (1.f - float(remaining - 1) / float(length));
                data[c][i] = static_cast<float>(y);
            }
            if (remaining && --remaining == 0) current = next;
        }
    }
};
}
