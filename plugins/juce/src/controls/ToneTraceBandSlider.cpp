#include "ToneTraceBandSlider.h"
#include "ToneTraceFaderScale.h"
#include "ui/ToneTraceDesignSystem.h"

#include <algorithm>
#include <cmath>
#include <cerrno>
#include <cstdlib>

ToneTraceBandSlider::ToneTraceBandSlider(std::size_t bandIndex, double frequencyHz)
    : bandIndex_(bandIndex), frequencyHz_(frequencyHz)
{
    setAccessible(true);
    setWantsKeyboardFocus(true);
    setSliderStyle(juce::Slider::LinearVertical);
    setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    setRange(-18.0, 18.0, 0.0);
    textFromValueFunction = [this](double value) { return formatValue(value); };
    valueFromTextFunction = [this](const juce::String& text)
    {
        double value = getValue();
        return parseExactText(text, value) ? value : getValue();
    };
    onValueChange = [this]
    {
        if (!syncing_ && onUserValueChanged)
            onUserValueChanged(bandIndex_, std::clamp(std::round(getValue() * 1000.0) / 1000.0,
                                                      getMinimum(), getMaximum()));
    };
    updateAccessibilityText();
}

double ToneTraceBandSlider::valueToProportionOfLength(double value)
{
    return tonetrace::ui::faderPosition(std::clamp(value, getMinimum(), getMaximum()), getMinimum(), getMaximum());
}

double ToneTraceBandSlider::proportionOfLengthToValue(double proportion)
{
    return tonetrace::ui::faderGain(proportion, getMinimum(), getMaximum());
}

void ToneTraceBandSlider::paint(juce::Graphics& g)
{
    using namespace tonetrace::ui;
    const float x = getWidth() * 0.5f;
    const float top = getPositionOfValue(getMaximum());
    const float bottom = getPositionOfValue(getMinimum());
    const float zero = getPositionOfValue(0);
    const float thumb = getPositionOfValue(getValue());
    g.setColour(colour::grid);
    g.fillRoundedRectangle(x - 2.f, top - 2.f, 4.f, bottom - top + 4.f, 2.f);
    g.setColour(colour::border);
    g.drawHorizontalLine(juce::roundToInt(zero), 0.f, float(getWidth()));
    if (!outsideRange_)
    {
        g.setColour(colour::accent);
        g.fillRect(x - 2.f, std::min(thumb, zero), 4.f, std::abs(thumb - zero));
    }
    const auto drawLimit = [&](double endpoint, float y)
    {
        if (std::abs(endpoint) <= limitDb_ + 0.0005) return;
        g.setColour(colour::warning);
        if (getWidth() < 68)
            g.fillRoundedRectangle(x - 18.f, y - 1.5f, 10.f, 3.f, 1.5f);
        else
        {
            const auto text = formatValue(endpoint).upToLastOccurrenceOf(" dB", false, false);
            g.setFont(juce::FontOptions(12.f));
            g.drawFittedText(text, 1, juce::roundToInt(y) - 7, getWidth() / 2 - 10, 14,
                             juce::Justification::centredRight, 1, 0.7f);
        }
    };
    drawLimit(getMaximum(), top);
    drawLimit(getMinimum(), bottom);
    g.setColour(outsideRange_ ? colour::border : colour::accentStrong);
    g.fillRoundedRectangle(x - 8.f, thumb - 5.f, 16.f, 10.f, 3.f);
    g.setColour(colour::background);
    g.drawHorizontalLine(juce::roundToInt(thumb), x - 5.f, x + 5.f);
    if (hasKeyboardFocus(true))
    {
        g.setColour(tonetrace::ui::colour::focus);
        g.drawRect(getLocalBounds(), 2);
    }
}

void ToneTraceBandSlider::focusGained(juce::Component::FocusChangeType cause)
{
    juce::Slider::focusGained(cause);
    repaint();
    if (onFocus) onFocus(bandIndex_);
}

void ToneTraceBandSlider::focusLost(juce::Component::FocusChangeType cause)
{
    juce::Slider::focusLost(cause);
    if (onBlur) onBlur();
    repaint();
}

void ToneTraceBandSlider::setBandIdentity(std::size_t bandIndex, double frequencyHz, juce::Range<double> range,
                                          double limit)
{
    if (limitDb_ == limit && bandIndex_ == bandIndex && frequencyHz_ == frequencyHz
        && getMinimum() == range.getStart() && getMaximum() == range.getEnd()) return;
    limitDb_ = limit;
    repaint();
    bandIndex_ = bandIndex;
    frequencyHz_ = frequencyHz;
    const juce::ScopedValueSetter<bool> guard(syncing_, true);
    setRange(range.getStart(), range.getEnd(), 0.0);
    updateAccessibilityText();
}

void ToneTraceBandSlider::updateAccessibilityText()
{
    const auto frequency = frequencyText_.isNotEmpty() ? frequencyText_ : frequencyHz_ >= 1000.0
        ? juce::String(frequencyHz_ / 1000.0, frequencyHz_ < 10000.0 ? 2 : 1) + " kHz"
        : juce::String(frequencyHz_, frequencyHz_ < 100.0 ? 1 : 0) + " Hz";
    const auto name = "Band " + juce::String(static_cast<int>(bandIndex_ + 1)) + ", " + frequency
        + (outsideRange_ ? ", outside correction range" : "");
    setName(name);
    setTitle(name);
    auto description = "Editable final correction at " + frequency + ".";
    if (outsideRange_)
        description = "Expand the correction range to edit. N clears the stored trim.";
    else if (getMinimum() < -limitDb_ - 0.0005 || getMaximum() > limitDb_ + 0.0005)
        description += " Range " + formatValue(getMinimum()) + " to " + formatValue(getMaximum()) + ".";
    setDescription(description);
    setHelpText("Left and Right move between bands. Up and Down change by 1 dB. Page Up and Page Down change by 6 dB. Home selects the maximum and End selects the minimum. 0 or N neutralizes the band. Enter opens exact value entry. T or F2 toggles Trace Curve.");
}

bool ToneTraceBandSlider::keyPressed(const juce::KeyPress& key)
{
    const auto modifiers = key.getModifiers();
    if (modifiers.isCtrlDown() || modifiers.isAltDown() || modifiers.isCommandDown()) return false;
    const auto code = key.getKeyCode();
    if (code == juce::KeyPress::returnKey)
    {
        if (onRequestExactEntry) onRequestExactEntry(bandIndex_);
        return true;
    }
    if (code == 'T' || code == 't' || code == juce::KeyPress::F2Key)
    {
        if (onToggleTrace) onToggleTrace();
        return true;
    }
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        if (onNavigate) onNavigate(bandIndex_, code == juce::KeyPress::leftKey ? -1 : 1);
        return true;
    }
    if (code == juce::KeyPress::downKey) { setFromKeyboard(getValue() - 1.0); return true; }
    if (code == juce::KeyPress::upKey) { setFromKeyboard(getValue() + 1.0); return true; }
    if (code == juce::KeyPress::pageDownKey) { setFromKeyboard(getValue() - 6.0); return true; }
    if (code == juce::KeyPress::pageUpKey) { setFromKeyboard(getValue() + 6.0); return true; }
    if (code == juce::KeyPress::homeKey) { setFromKeyboard(getMaximum()); return true; }
    if (code == juce::KeyPress::endKey) { setFromKeyboard(getMinimum()); return true; }
    if (code == '0' || key.getTextCharacter() == '0' || code == 'N' || code == 'n')
    {
        if (onNeutralize) onNeutralize(bandIndex_);
        return true;
    }
    return juce::Slider::keyPressed(key);
}

void ToneTraceBandSlider::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    const float delta = wheel.deltaY != 0.0f ? wheel.deltaY : wheel.deltaX;
    if (!isEnabled() || delta == 0.0f) return;
    setFromKeyboard(getValue() + (delta > 0.0f ? 1.0 : -1.0) * (event.mods.isShiftDown() ? 6.0 : 1.0));
}

void ToneTraceBandSlider::mouseDoubleClick(const juce::MouseEvent&)
{
    if (isEnabled() && onNeutralize) onNeutralize(bandIndex_);
}

void ToneTraceBandSlider::setFrequencyText(const juce::String& text, bool outsideRange)
{
    if (frequencyText_ == text && outsideRange_ == outsideRange) return;
    outsideRange_ = outsideRange;
    repaint();
    frequencyText_ = text;
    updateAccessibilityText();
}

std::unique_ptr<juce::AccessibilityHandler> ToneTraceBandSlider::createAccessibilityHandler()
{
    class BandValue final : public juce::AccessibilityTextValueInterface
    {
    public:
        explicit BandValue(ToneTraceBandSlider& owner) : owner_(owner) {}
        bool isReadOnly() const override { return false; }
        juce::String getCurrentValueAsString() const override { return owner_.formatValue(owner_.getValue()); }
        void setValueAsString(const juce::String& text) override
        {
            double value = 0.0;
            if (owner_.parseExactText(text, value)) owner_.setValue(value, juce::sendNotificationSync);
        }
    private:
        ToneTraceBandSlider& owner_;
    };
    // Released faders expose a unit-bearing string Value, not a percentage range.
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::slider,
        juce::AccessibilityActions{}, juce::AccessibilityHandler::Interfaces { std::make_unique<BandValue>(*this) });
}

void ToneTraceBandSlider::setFromKeyboard(double valueDb)
{
    setValue(std::clamp(valueDb, getMinimum(), getMaximum()), juce::sendNotificationSync);
}

void ToneTraceBandSlider::setFromProcessor(double valueDb)
{
    syncing_ = true;
    setValue(std::clamp(valueDb, getMinimum(), getMaximum()), juce::sendNotificationSync);
    syncing_ = false;
}

juce::String ToneTraceBandSlider::formatValue(double value) const
{
    if (std::abs(value) < 0.0005) value = 0.0;
    auto text = juce::String(value, 3);
    while (text.endsWithChar('0') && text.indexOfChar('.') < text.length() - 2)
        text = text.dropLastCharacters(1);
    return (value > 0.0 ? "+" : "") + text + " dB";
}

bool ToneTraceBandSlider::parseExactText(const juce::String& text, double& value) const
{
    auto cleaned = text.trim().toLowerCase().replace("db", "").trim();
    if (cleaned.isEmpty()) return false;
    const auto utf8 = cleaned.toRawUTF8();
    char* end = nullptr;
    errno = 0;
    const double parsed = std::strtod(utf8, &end);
    if (end == utf8 || errno == ERANGE || end == nullptr || *end != '\0'
        || !std::isfinite(parsed))
        return false;
    // The entry prompt displays three decimals. Accept its exact spelling
    // even when rounding goes outward, without extending the edit limit.
    value = std::clamp(parsed, getMinimum(), getMaximum());
    if (parsed != value && parsed != juce::String(value, 3).getDoubleValue()) return false;
    return true;
}
