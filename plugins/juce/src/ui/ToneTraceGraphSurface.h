#pragma once

#include <JuceHeader.h>
#include "tonetrace/tonetrace_realtime.h"
#include <vector>
#include "PeakAnalysis.h"
#include "correction/ToneTraceManualBands.h"

// One contract for the plotted curve and the exact pointer readout.
namespace tonetrace::ui
{
inline double displayedCorrectionDb(const ProfileSnapshot* snapshot,
                                    const IrRenderSettings& settings,
                                    double maximumCorrectionDb, double hz)
{
    return jucebridge::bandCorrection(snapshot, settings, maximumCorrectionDb, hz).outputDb;
}
}

class ToneTraceGraphSurface final : public juce::Component
{
public:
    ToneTraceGraphSurface();
    juce::Rectangle<float> plotBounds() const;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void setSolo(double low, double high) { soloLow_ = low; soloHigh_ = high; repaint(); }
    void setLastPeak(double hz);
    double lastPeak() const noexcept { return peakHz_; }
    void setTraceFrequency(double frequencyHz);
    void setInputSpectrum(const std::vector<tonetrace::analysis::Reading>& points);
    juce::String spectrumReadout(double hz) const;
    double traceFrequency() const noexcept { return traceHz_; }
    std::function<void(double)> onInspectFrequency;
    std::function<void(double)> onSelectFrequency;
    void updateFromState(const tonetrace::ProfileSnapshot*, const tonetrace::IrRenderSettings&, double);

private:
    struct Point { double frequencyHz = 0.0; double valueDb = 0.0; };
    bool compact() const noexcept { return getHeight() < 144; }
    float xFor(double hz) const;
    double frequencyAt(float x) const;
    void rebuildPaths();
    std::vector<tonetrace::analysis::Reading> input_;
    std::vector<Point> reference_, target_, correction_;
    juce::Path referencePath_, targetPath_, correctionPath_, dashedTargetPath_;
    double referenceMean_{}, targetMean_{};
    double rangeDb_ = 12.0;
    double soloLow_{}, soloHigh_{};
    double peakHz_ = 0.0;
    double cursorHz_ = 0.0;
    double traceHz_ = 0.0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ToneTraceGraphSurface)
};
