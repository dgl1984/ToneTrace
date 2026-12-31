#pragma once

namespace tonetrace::ui
{
// Centre is always unity. Each half uses all the available travel.
template <typename T>
T faderPosition(T db, T low, T high) noexcept
{
    const auto span = db < 0 ? -low : high;
    return span > 0 ? T(0.5) + db / (2 * span) : T(0.5);
}

template <typename T>
T faderGain(T position, T low, T high) noexcept
{
    return (2 * position - 1) * (position < T(0.5) ? -low : high);
}
}
