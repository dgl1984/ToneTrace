#pragma once

#include <JuceHeader.h>
#include "../ToneTraceProductCatalog.h"

// Use JUCE's native checkbox role and click path in the editor and Options.
class ToneTraceCheckbox : public juce::ToggleButton
{
public:
    using juce::ToggleButton::ToggleButton;
    bool keyPressed(const juce::KeyPress& key) override
    {
        const auto mods = key.getModifiers();
        if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown()) return false;
        if (isEnabled() && (key.isKeyCode(juce::KeyPress::spaceKey) || key.isKeyCode(juce::KeyPress::returnKey)))
        {
            setToggleState(!getToggleState(), juce::sendNotificationSync);
            return true;
        }
        return false;
    }
};

class ToneTraceToggleControl final : public ToneTraceCheckbox
{
public:
    explicit ToneTraceToggleControl(const tonetrace::product::ReleasedParameterSpec&);
    std::function<void(bool)> onUserToggle;
    void setFromHost(bool);

private:
    bool syncingFromHost_ = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ToneTraceToggleControl)
};
