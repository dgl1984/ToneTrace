#include <JuceHeader.h>

#include "ToneTraceProductCatalog.h"
#include "controls/ToneTraceAccessibleComboBox.h"
#include "controls/ToneTraceBandSlider.h"
#include "controls/ToneTraceParameterSlider.h"
#include "controls/ToneTracePageSelector.h"

#include <cmath>
#include <iostream>

namespace
{
bool near(double a, double b) { return std::abs(a - b) < 1.0e-6; }

int fail(const char* message)
{
    std::cerr << "FAIL: " << message << "\n";
    return 1;
}
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    using namespace tonetrace::product;

    const char* arrows[] = { "1.0 dB", "0.01 x", "1 band", "10.0 Hz", "10.0 Hz", "0.01", "0.1 dB", "0.1 dB", "1.0 dB" };
    const char* pagesHelp[] = { "6.0 dB", "0.1 x", "10 bands", "100.0 Hz", "100.0 Hz", "0.1", "1.0 dB", "1.0 dB", "6.0 dB" };
    for (std::size_t i = 0; i < kImplementedContinuousControls.size(); ++i)
    {
        const auto& control = kImplementedContinuousControls[i];
        ToneTraceParameterSlider item(control);
        const auto help = item.getHelpText();
        if (!help.contains(" by " + juce::String(arrows[i]) + ". Page")
            || !help.contains(" by " + juce::String(pagesHelp[i]) + ". Home")) return fail("wrong step help");
        for (auto mod : { juce::ModifierKeys::ctrlModifier, juce::ModifierKeys::altModifier, juce::ModifierKeys::commandModifier })
            if (item.keyPressed(juce::KeyPress(juce::KeyPress::upKey, mod, 0))) return fail("modified key consumed");
        double value = 0;
        for (double point : { control.parameter->minimum, control.parameter->maximum, control.parameter->defaultValue })
            if (!item.parseExactText(item.formatValue(point, true), value) || !near(point, value))
                return fail("unit value failed exact round trip");
    }
    ToneTraceParameterSlider slider(kImplementedContinuousControls[0]);
    const auto& spec = kImplementedContinuousControls[0];
    slider.setFromHost(spec.parameter->defaultValue);
    if (!slider.keyPressed(juce::KeyPress(juce::KeyPress::homeKey)) || !near(slider.getValue(), spec.parameter->minimum))
        return fail("parameter slider Home did not select minimum");
    if (!slider.keyPressed(juce::KeyPress(juce::KeyPress::endKey)) || !near(slider.getValue(), spec.parameter->maximum))
        return fail("parameter slider End did not select maximum");

    ToneTraceBandSlider band(0, 1000.0);
    band.setBandIdentity(0, 1000, { -18, 18 }, 18);
    if (!band.keyPressed(juce::KeyPress(juce::KeyPress::homeKey)) || !near(band.getValue(), 18.0))
        return fail("band Home did not select maximum");
    if (!band.keyPressed(juce::KeyPress(juce::KeyPress::endKey)) || !near(band.getValue(), -18.0))
        return fail("band End did not select minimum");
    int move = 0;
    bool traceToggled = false;
    bool exactRequested = false;
    band.onNavigate = [&](std::size_t, int delta) { move = delta; };
    band.onToggleTrace = [&] { traceToggled = !traceToggled; };
    band.onRequestExactEntry = [&](std::size_t) { exactRequested = true; };
    band.setFromProcessor(-6.234);
    for (int modifier : { int(juce::ModifierKeys::ctrlModifier), int(juce::ModifierKeys::altModifier), int(juce::ModifierKeys::commandModifier) })
        if (band.keyPressed(juce::KeyPress('N', juce::ModifierKeys(modifier), 'n'))
            || band.keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys(modifier), 0))) return 1;
    band.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    if (move != 1 || !near(band.getValue(), -6.234)) return fail("Right changed gain instead of navigating bands");
    band.keyPressed(juce::KeyPress(juce::KeyPress::leftKey));
    if (move != -1 || !near(band.getValue(), -6.234)) return fail("Left changed gain instead of navigating bands");
    band.keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    if (!near(band.getValue(), -5.234)) return fail("Up lost the fractional band value");
    band.keyPressed(juce::KeyPress(juce::KeyPress::F2Key));
    if (!traceToggled || exactRequested) return fail("F2 did not toggle Trace Curve");
    band.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    if (!exactRequested) return fail("Enter did not open exact band entry");
    if (band.formatValue(-6.2) != "-6.2 dB" || band.formatValue(-6.234) != "-6.234 dB")
        return fail("band text differs from released meaningful precision");
    band.setBounds(0, 0, 80, 200);
    band.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    auto* bandHandler = band.getAccessibilityHandler();
    if (bandHandler == nullptr || bandHandler->getValueInterface() == nullptr)
        return fail("band accessibility value missing");
    auto* bandValue = bandHandler->getValueInterface();
    if (bandValue->getRange().isValid() || bandValue->getCurrentValueAsString() != "-5.234 dB")
        return fail("band accessibility exposed a percentage range instead of dB text");
    bandValue->setValueAsString("-6.234 dB");
    if (!near(band.getValue(), -6.234)) return fail("accessible exact band write failed");
    bandValue->setValueAsString("invalid");
    if (!near(band.getValue(), -6.234)) return fail("invalid accessible band write changed value");
    band.setBandIdentity(0, 1000, { -126.125, 18 }, 18);
    if (!band.getDescription().contains("-126.125 dB to +18.0 dB")) return fail("extended limits missing from description");
    band.setFromProcessor(-126.125);
    if (bandValue->getCurrentValueAsString() != "-126.125 dB") return fail("extended spoken value");
    band.keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    if (!near(band.getValue(), -125.125)) return fail("extended step");
    band.keyPressed(juce::KeyPress(juce::KeyPress::homeKey));
    if (!near(band.getValue(), 18)) return fail("opposite endpoint changed");
    band.keyPressed(juce::KeyPress(juce::KeyPress::endKey));
    if (!near(band.getValue(), -126.125)) return fail("extended End");
    bandValue->setValueAsString("-90.123 dB");
    if (!near(band.getValue(), -90.123)) return fail("extended exact value");
    band.setBandIdentity(0, 1000, { -54.1238, 18.3459 }, 18.3459);
    double endpoint = 0;
    if (!band.parseExactText("-54.124", endpoint) || endpoint != band.getMinimum()
        || !band.parseExactText("+18.346 dB", endpoint) || endpoint != band.getMaximum()
        || band.parseExactText("18.3461", endpoint)) return fail("rounded edit limits");
    band.removeFromDesktop();

    ToneTraceAccessibleComboBox combo;
    combo.addItem("First", 1);
    combo.addItem("Middle", 2);
    combo.addItem("Last", 3);
    combo.setSelectedItemIndex(1, juce::dontSendNotification);
    if (!combo.keyPressed(juce::KeyPress(juce::KeyPress::homeKey)) || combo.getSelectedItemIndex() != 0)
        return fail("combo Home did not select first item");
    if (!combo.keyPressed(juce::KeyPress(juce::KeyPress::endKey)) || combo.getSelectedItemIndex() != 2)
        return fail("combo End did not select last item");

    juce::Component pageParent;
    pageParent.setBounds(0, 0, 600, 40);
    pageParent.setOpaque(true);

    // JUCE creates accessibility handlers only for components attached to a
    // native peer. Give the production page buttons the same prerequisite they
    // have inside a hosted plug-in editor before inspecting their real handlers.
    pageParent.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    if (pageParent.getWindowHandle() == nullptr)
        return fail("accessibility test harness did not create a native JUCE peer");

    ToneTracePageSelector pages(pageParent);
    pages.setBounds(pageParent.getLocalBounds());
    int pageCallbackCount = 0;
    int lastPage = -1;
    bool lastPageWasUser = true;
    pages.onPageChanged = [&](int page, bool userInitiated)
    {
        ++pageCallbackCount;
        lastPage = page;
        lastPageWasUser = userInitiated;
    };
    pages.setPages({ "Capture and transfer", "Correction controls", "Bands 1-10" }, 0);
    if (pages.pageCount() != 3 || pages.selectedPage() != 0)
        return fail("page selector did not build the requested pages");
    if (pageCallbackCount != 1 || lastPage != 0 || lastPageWasUser)
        return fail("page rebuild did not produce one programmatic selection callback");

    if (pageParent.getNumChildComponents() != 3)
        return fail("page selector did not create exactly one direct child per page");

    auto* firstPage = dynamic_cast<juce::TextButton*>(pageParent.getChildComponent(0));
    auto* secondPage = dynamic_cast<juce::TextButton*>(pageParent.getChildComponent(1));
    if (firstPage == nullptr || secondPage == nullptr)
        return fail("page selector buttons were not created as JUCE TextButtons");

    const int pageRadioGroup = firstPage->getRadioGroupId();
    int focusablePageButtons = 0;
    int checkedPageButtons = 0;
    for (int i = 0; i < pageParent.getNumChildComponents(); ++i)
    {
        auto* button = dynamic_cast<juce::TextButton*>(pageParent.getChildComponent(i));
        if (button == nullptr)
            return fail("page selector contains a non-TextButton child");
        if (pageRadioGroup == 0 || button->getRadioGroupId() != pageRadioGroup)
            return fail("page selector buttons do not share one nonzero JUCE radio group");
        if (!button->getClickingTogglesState())
            return fail("page selector buttons do not use ordinary JUCE toggle state");
        if (button->getAccessibilityHandler() == nullptr
            || button->getAccessibilityHandler()->getRole() != juce::AccessibilityRole::radioButton)
            return fail("page selector button is not exposed as a radio button to accessibility clients");
        if (button->getWantsKeyboardFocus())
            ++focusablePageButtons;
        if (button->getAccessibilityHandler()->getCurrentState().isChecked())
            ++checkedPageButtons;
    }
    if (focusablePageButtons != 1 || !firstPage->getWantsKeyboardFocus())
        return fail("page selector does not use one roving keyboard Tab stop");
    if (checkedPageButtons != 1 || !firstPage->getAccessibilityHandler()->getCurrentState().isChecked())
        return fail("selected page button is not exposed as the one checked radio button");

    pageCallbackCount = 0;
    // Exercise the public Component keyboard entry point; virtual dispatch reaches
    // the production page button exactly as host keyboard delivery does.
    juce::Component& firstPageComponent = *firstPage;
    if (!firstPageComponent.keyPressed(juce::KeyPress(juce::KeyPress::rightKey))
        || pages.selectedPage() != 1)
        return fail("page Right key did not select exactly one next page");
    if (pageCallbackCount != 1 || lastPage != 1 || !lastPageWasUser)
        return fail("page Right key did not use the one user-selection callback");
    if (firstPage->getWantsKeyboardFocus() || !secondPage->getWantsKeyboardFocus())
        return fail("roving page Tab stop did not follow selection");
    if (firstPage->getAccessibilityHandler()->getCurrentState().isChecked()
        || !secondPage->getAccessibilityHandler()->getCurrentState().isChecked())
        return fail("JUCE radio checked state did not follow page selection");

    pageCallbackCount = 0;
    juce::Component& secondPageComponent = *secondPage;
    if (!secondPageComponent.keyPressed(juce::KeyPress(juce::KeyPress::leftKey))
        || pages.selectedPage() != 0)
        return fail("page Left key did not select exactly one previous page");
    if (pageCallbackCount != 1 || lastPage != 0 || !lastPageWasUser)
        return fail("page Left key did not use the one user-selection callback");

    pageCallbackCount = 0;
    if (!secondPage->onClick)
        return fail("page selector button click route is missing");
    secondPage->onClick();
    if (pages.selectedPage() != 1 || pageCallbackCount != 1 || !lastPageWasUser)
        return fail("page button click did not synchronize the authoritative page state");
    pageCallbackCount = 0;
    if (!pages.selectRelativeFromUser(1) || pages.selectedPage() != 2
        || pageCallbackCount != 1 || !lastPageWasUser)
        return fail("relative page navigation did not continue from the clicked visible page");

    pageCallbackCount = 0;
    pages.selectPageProgrammatically(1);
    if (pages.selectedPage() != 1 || pageCallbackCount != 1 || lastPageWasUser)
        return fail("programmatic page selection was reported as user navigation");

    pageCallbackCount = 0;
    pages.selectPageProgrammatically(2);
    if (pages.selectedPage() != 2 || pageCallbackCount != 1 || lastPageWasUser)
        return fail("programmatic page selection did not reach the requested visible page");

    pageCallbackCount = 0;
    if (!pages.selectRelativeFromUser(1) || pages.selectedPage() != 0
        || pageCallbackCount != 1 || !lastPageWasUser)
        return fail("relative page navigation did not wrap exactly one page");

    std::vector<juce::String> manyPages { "Capture and transfer", "Correction controls" };
    for (int i = 0; i < 15; ++i) manyPages.push_back("Bands " + juce::String(i * 8 + 1) + "–" + juce::String(i * 8 + 8));
    pages.setPages(manyPages, 0);
    pages.setBounds({0, 0, 692, 32});
    for (int i = 0; i < 17; ++i)
    {
        pages.selectPageProgrammatically(i);
        bool selectedVisible = false;
        for (auto* child : pageParent.getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*>(child); button != nullptr
                && button->getToggleState())
                selectedVisible = button->isVisible() && button->getWidth() >= 110;
        if (!selectedVisible) return fail("Overflow page selection is hidden or unreadably narrow");
    }

    std::cout << "PASS: slider/combo extremes and JUCE radio-group page-selector navigation contract\n";
    return 0;
}
