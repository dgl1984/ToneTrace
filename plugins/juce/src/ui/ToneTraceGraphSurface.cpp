#include "ToneTraceGraphSurface.h"
#include "ToneTraceDesignSystem.h"
#include <array>
#include <cmath>

namespace
{
constexpr double lowHz = 10.0, highHz = 30000.0;
const juce::Colour targetColour = juce::Colour::fromRGB(100, 170, 240);
double meanOf(const auto& points)
{
    double sum = 0.0;
    for (const auto& point : points) sum += point.valueDb;
    return points.empty() ? 0.0 : sum / static_cast<double>(points.size());
}
}

ToneTraceGraphSurface::ToneTraceGraphSurface()
{
    setAccessible(false);
    setWantsKeyboardFocus(false);
    setInterceptsMouseClicks(true, false);
}

juce::Rectangle<float> ToneTraceGraphSurface::plotBounds() const
{
    return getLocalBounds().toFloat().withTrimmedLeft(48).withTrimmedRight(26)
        .withTrimmedTop(compact() ? 23.0f : 34.0f).withTrimmedBottom(compact() ? 20.0f : 36.0f);
}

float ToneTraceGraphSurface::xFor(double hz) const
{
    const auto plot = plotBounds();
    return plot.getX() + static_cast<float>(std::log(std::clamp(hz, lowHz, highHz) / lowHz)
        / std::log(highHz / lowHz)) * plot.getWidth();
}

double ToneTraceGraphSurface::frequencyAt(float x) const
{
    const auto plot = plotBounds();
    const auto fraction = std::clamp((x - plot.getX()) / std::max(1.0f, plot.getWidth()), 0.0f, 1.0f);
    return lowHz * std::pow(highHz / lowHz, fraction);
}

void ToneTraceGraphSurface::mouseDown(const juce::MouseEvent& event)
{
    if (traceHz_ > 0 && event.mods.isLeftButtonDown() && plotBounds().contains(event.position) && onSelectFrequency)
        onSelectFrequency(frequencyAt(event.position.x));
}

void ToneTraceGraphSurface::mouseMove(const juce::MouseEvent& event)
{
    if (traceHz_ > 0) return;
    cursorHz_ = frequencyAt(event.position.x);
    if (onInspectFrequency) onInspectFrequency(cursorHz_);
    repaint();
}

void ToneTraceGraphSurface::mouseExit(const juce::MouseEvent&) { cursorHz_ = 0.0; repaint(); }
void ToneTraceGraphSurface::setTraceFrequency(double hz)
{
    traceHz_ = hz;
    cursorHz_ = 0;
    setMouseCursor(hz > 0 ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
    repaint();
}
void ToneTraceGraphSurface::resized() { rebuildPaths(); }

void ToneTraceGraphSurface::updateFromState(const tonetrace::ProfileSnapshot* snapshot,
    const tonetrace::IrRenderSettings& settings, double maximumCorrectionDb)
{
    reference_.clear(); target_.clear(); correction_.clear();
    if (snapshot != nullptr)
    {
        for (const auto& p : snapshot->reference.points)
            if (std::isfinite(p.frequencyHz) && std::isfinite(p.levelDb)) reference_.push_back({p.frequencyHz, p.levelDb});
        for (const auto& p : snapshot->target.points)
            if (std::isfinite(p.frequencyHz) && std::isfinite(p.levelDb)) target_.push_back({p.frequencyHz, p.levelDb});
    }
    const auto prepare = [](auto& points)
    {
        const auto earlier = [](const Point& a, const Point& b) { return a.frequencyHz < b.frequencyHz; };
        if (!std::is_sorted(points.begin(), points.end(), earlier))
            std::stable_sort(points.begin(), points.end(), earlier);
        return meanOf(points);
    };
    referenceMean_ = prepare(reference_);
    targetMean_ = prepare(target_);
    if (snapshot != nullptr || tonetrace::hasManualCorrection(settings) || settings.correctionGainDb != 0.0)
    {
        // A uniform plot can miss a narrow fader altogether. Include the
        // exact band centres so the Trace marker also lands on the curve.
        constexpr int samples = 640;
        const auto count = settings.manualGains.size();
        correction_.reserve(samples + count);
        const auto add = [&](double hz)
        {
            correction_.push_back({ hz, tonetrace::ui::displayedCorrectionDb(snapshot, settings, maximumCorrectionDb, hz) });
        };
        for (int i = 0; i < samples; ++i)
            add(lowHz * std::pow(highHz / lowHz, static_cast<double>(i) / (samples - 1)));
        for (std::size_t i = 0; i < count; ++i)
            add(tonetrace::jucebridge::bandFrequencyHz(snapshot, i, count));
        std::sort(correction_.begin(), correction_.end(),
                  [](const Point& a, const Point& b) { return a.frequencyHz < b.frequencyHz; });
    }
    rangeDb_ = 12.0;
    for (const auto* curve : { &reference_, &target_ })
    {
        const double mean = curve == &reference_ ? referenceMean_ : targetMean_;
        for (const auto& p : *curve) rangeDb_ = std::max(rangeDb_, std::abs(p.valueDb - mean));
    }
    for (const auto& p : correction_) rangeDb_ = std::max(rangeDb_, std::abs(p.valueDb));
    rangeDb_ = std::ceil(rangeDb_ / 6.0) * 6.0;
    rebuildPaths();
    repaint();
}

void ToneTraceGraphSurface::setLastPeak(double hz)
{
    if (peakHz_ == hz) return;
    peakHz_ = hz;
    repaint();
}

void ToneTraceGraphSurface::setInputSpectrum(const std::vector<tonetrace::analysis::Reading>& points)
{
    input_ = points;
    repaint();
}

juce::String ToneTraceGraphSurface::spectrumReadout(double hz) const
{
    const auto nearest = [hz](const std::vector<Point>& points, double mean)
    {
        if (points.empty()) return juce::String("unavailable");
        auto point = std::lower_bound(points.begin(), points.end(), hz,
            [](const Point& p, double frequency) { return p.frequencyHz < frequency; });
        if (point == points.end() || (point != points.begin()
            && hz - (point - 1)->frequencyHz <= point->frequencyHz - hz))
            --point;
        return juce::String(point->valueDb - mean, 3) + " dB rel.";
    };
    return "Reference " + nearest(reference_, referenceMean_) + " | Target " + nearest(target_, targetMean_);
}

void ToneTraceGraphSurface::rebuildPaths()
{
    const auto plot = plotBounds();
    const auto build = [&](const auto& points, juce::Path& path, double offset)
    {
        path.clear();
        bool started = false;
        for (const auto& p : points)
        {
            if (p.frequencyHz < lowHz || p.frequencyHz > highHz) continue;
            const auto x = xFor(p.frequencyHz);
            const auto y = plot.getCentreY() - static_cast<float>((p.valueDb - offset) / (2.0 * rangeDb_)) * plot.getHeight();
            if (!started) { path.startNewSubPath(x, y); started = true; }
            else path.lineTo(x, y);
        }
    };
    build(reference_, referencePath_, referenceMean_);
    build(target_, targetPath_, targetMean_);
    const float dashes[] {4, 3};
    juce::PathStrokeType(1.4f).createDashedStroke(dashedTargetPath_, targetPath_, dashes, 2);
    build(correction_, correctionPath_, 0.0);
}

void ToneTraceGraphSurface::paint(juce::Graphics& g)
{
    using namespace tonetrace::ui;
    const auto bounds = getLocalBounds().toFloat();
    g.setColour(colour::panel);
    g.fillRoundedRectangle(bounds, spacing::cornerRadius);
    g.setColour(colour::border);
    g.drawRoundedRectangle(bounds.reduced(0.5f), spacing::cornerRadius, 1.0f);
    const auto plot = plotBounds();
    if (plot.getWidth() < 80 || plot.getHeight() < 30) return;

    // Label the three traces individually; width and dash pattern also distinguish them.
    auto legend = bounds.reduced(14, compact() ? 1.0f : 5.0f).removeFromTop(compact() ? 17.0f : 24.0f);
    const auto item = [&](const juce::String& label, juce::Colour c, bool dashed, float width)
    {
        auto cell = legend.removeFromLeft(width);
        const auto y = cell.getCentreY();
        g.setColour(c);
        if (dashed) { const float dashes[] { 4, 3 }; g.drawDashedLine({cell.getX(), y, cell.getX()+20, y}, dashes, 2); }
        else g.drawLine(cell.getX(), y, cell.getX()+20, y, 2);
        g.setFont(type::small());
        g.drawText(label, cell.withTrimmedLeft(26), juce::Justification::centredLeft);
    };
    if (!reference_.empty()) item("Reference", colour::warning, false, 115);
    if (!target_.empty()) item("Target", targetColour, true, 95);
    item(correction_.empty() ? "Flat EQ" : "Correction + gain", colour::accentStrong, false, 165);
    const auto inputColour = juce::Colour::fromRGB(199, 164, 255);
    if (!input_.empty()) item("Input -130 to 0 dBFS", inputColour, false, 158);
    if (peakHz_ > 0.0)
    {
        g.setColour(inputColour);
        g.drawText("Last peak " + juce::String(juce::roundToInt(peakHz_)) + " Hz",
                   legend.removeFromLeft(145), juce::Justification::centredLeft);
    }
    g.setColour(colour::mutedText);
    g.drawText(!input_.empty() ? "EQ axis (dB)" : compact() ? "Hz / dB (auto)" : "Auto scale (dB)", legend, juce::Justification::centredRight);

    constexpr std::array<double, 9> frequencies {10, 30, 100, 300, 1000, 3000, 10000, 20000, 30000};
    for (double hz : frequencies)
    {
        const float x = xFor(hz);
        g.setColour(colour::grid);
        g.drawVerticalLine(static_cast<int>(std::lround(x)), plot.getY(), plot.getBottom());
        // Avoid colliding 20k/30k labels in compact layouts.
        if (hz == 20000 && plot.getWidth() < 900) continue;
        const auto label = hz >= 1000 ? juce::String(hz / 1000, 0) + "k" : juce::String(hz, 0);
        g.setColour(colour::mutedText);
        g.drawText(label, juce::Rectangle<float>(x-19, plot.getBottom()+1, 38, 16), juce::Justification::centred);
    }
    const int divisions = plot.getHeight() < 110 ? 2 : 4;
    for (int i = 0; i <= divisions; ++i)
    {
        const float y = plot.getY() + plot.getHeight() * static_cast<float>(i) / divisions;
        const double db = rangeDb_ * (1.0 - 2.0 * i / divisions);
        g.setColour(i == divisions/2 ? colour::border : colour::grid);
        g.drawHorizontalLine(static_cast<int>(std::lround(y)), plot.getX(), plot.getRight());
        g.setColour(colour::mutedText);
        g.drawText((db > 0 ? "+" : "") + juce::String(db, 0),
            juce::Rectangle<float>(2, y-8, 40, 16), juce::Justification::centredRight);
    }
    if (!input_.empty())
    {
        juce::Path line;
        for (const auto& point : input_)
        {
            const auto x = xFor(point.hz);
            const auto y = plot.getY() + plot.getHeight() * float(std::clamp(-point.db / 130.0, 0.0, 1.0));
            if (&point == &input_.front()) line.startNewSubPath(x, y);
            else line.lineTo(x, y);
        }
        g.setColour(inputColour);
        g.strokePath(line, juce::PathStrokeType(1.4f));
        line.lineTo(xFor(input_.back().hz), plot.getBottom());
        line.lineTo(xFor(input_.front().hz), plot.getBottom());
        line.closeSubPath();
        g.setColour(inputColour.withAlpha(0.14f));
        g.fillPath(line);
    }
    if (soloHigh_ > soloLow_)
    {
        const float start = xFor(soloLow_), end = xFor(soloHigh_);
        g.setColour(colour::warning.withAlpha(0.15f));
        g.fillRect(start, plot.getY(), end - start, plot.getHeight());
        g.setColour(colour::warning);
        g.fillRect(start, plot.getY(), end - start, 2.0f);
    }
    g.setColour(colour::warning); g.strokePath(referencePath_, juce::PathStrokeType(1.4f));
    g.setColour(targetColour);
    const float dashes[] {4, 3};
    g.fillPath(dashedTargetPath_);
    g.setColour(colour::accentStrong);
    if (correction_.empty())
        g.drawLine(plot.getX(), plot.getCentreY(), plot.getRight(), plot.getCentreY(), 2.0f);
    else
        g.strokePath(correctionPath_, juce::PathStrokeType(2.2f));
    const auto marker = traceHz_ > 0.0 ? traceHz_ : cursorHz_;
    if (marker > 0)
    {
        const float x = xFor(marker);
        if (traceHz_ <= 0)
        {
            g.setColour(colour::focus);
            g.drawDashedLine({x, plot.getY(), x, plot.getBottom()}, dashes, 2);
        }
        else
        {
            // Interpolate on the plotted log scale. This dot includes output gain.
            const auto p = std::lower_bound(correction_.begin(), correction_.end(), marker,
                [](const Point& point, double hz) { return point.frequencyHz < hz; });
            double db = 0.0;
            if (p != correction_.end())
            {
                db = p->valueDb;
                if (p != correction_.begin())
                {
                    const auto& a = *(p - 1);
                    db = std::lerp(a.valueDb, db, std::log(marker / a.frequencyHz)
                        / std::log(p->frequencyHz / a.frequencyHz));
                }
            }
            const auto y = plot.getCentreY() - float(db / (2 * rangeDb_)) * plot.getHeight();
            g.setColour(colour::text);
            g.drawLine(x, plot.getY(), x, plot.getBottom(), 1.2f);
            g.setColour(colour::background);
            g.fillEllipse(x - 6, y - 6, 12, 12);
            g.setColour(colour::accentStrong);
            g.fillEllipse(x - 4, y - 4, 8, 8);
        }
    }
    if (peakHz_ > 0.0)
    {
        const float x = xFor(peakHz_);
        juce::Path pointer;
        pointer.addTriangle(x - 5, plot.getY(), x + 5, plot.getY(), x, plot.getY() + 8);
        g.setColour(inputColour);
        g.fillPath(pointer);
    }
    if (compact()) return;
    g.setColour(colour::mutedText);
    g.drawText(traceHz_ > 0 ? "Hz | Click the graph to select a band. The dot includes output gain."
        : !input_.empty() ? "Hz | Input in dBFS. Vertical ticks show correction gain in dB."
        : correction_.empty() ? "Hz | Adjust a band to shape the EQ. Press A to find sustained peaks."
        : "Hz | Spectra: relative to each mean. Correction: output dB including gain.",
        bounds.reduced(14, 1).removeFromBottom(16), juce::Justification::centredLeft);
}
