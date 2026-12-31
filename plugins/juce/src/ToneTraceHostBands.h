#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "ui/ToneTraceBandPageLayout.h"

// Both wrappers keep stable IDs internally. Only the public enumeration
// skips the unused portion of the band bank, before the two Options.
struct ToneTraceHostBands
{
    static constexpr int first = 11;
    static constexpr int capacity = 120;
    int count = 0;

    int omittedPages() const noexcept
    {
        // A partial final page still has its own unit.
        return omitted() / tonetrace::ui::bandsPerPage;
    }
    int omitted() const noexcept { return capacity - count; }
    int internalIndex(int index) const noexcept
    {
        return index < first + count ? index : index + omitted();
    }
};

ToneTraceHostBands toneTraceHostBands(const juce::AudioProcessor&);
juce::Range<float> toneTraceBandLimits(const juce::AudioProcessorParameter&);
juce::String toneTraceGroupName(const juce::AudioProcessorParameterGroup&);
