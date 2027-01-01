#include "PluginEditor.h"
#include "correction/ToneTraceCurveReport.h"
#include "platform/ToneTraceAnnouncements.h"
#include "tonetrace/tonetrace_describe.h"
#include "PluginProcessor.h"
#include "ui/ToneTraceDesignSystem.h"
#include "ui/ToneTraceBandPageLayout.h"

#include <filesystem>
#include <locale>
#include <sstream>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>


namespace
{
// The value is a pointer shortcut for the slider's Enter action, so the
// slider remains the single focus stop and accessible value interface.
class SliderValueLabel final : public juce::Label
{
public:
    explicit SliderValueLabel(std::function<void()> open) : openEditor(std::move(open))
    {
        setAccessible(false);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setTooltip("Click to enter an exact value, or press Enter on the slider.");
        setFont(tonetrace::ui::type::section());
        setColour(textColourId, tonetrace::ui::colour::text);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (event.mods.isLeftButtonDown() && event.mouseWasClicked() && getLocalBounds().contains(event.getPosition()))
            openEditor();
    }

private:
    const std::function<void()> openEditor;
};

constexpr auto soloWarning = "Solo affects playback and rendering.";
constexpr auto soloDescription = "Listen to the focused band or the selected band page.";

// The correction sliders are registered with the host in this catalog order.
constexpr std::size_t correctionOrder[] {
    tonetrace::product::kMaximumCorrectionIndex, tonetrace::product::kCorrectionStrengthIndex,
    tonetrace::product::kCorrectionResolutionIndex, tonetrace::product::kCorrectionRangeLowIndex,
    tonetrace::product::kCorrectionRangeHighIndex, tonetrace::product::kCorrectionSharpnessIndex,
    tonetrace::product::kCorrectionGainIndex, tonetrace::product::kEmergencyClipGuardIndex
};

bool openEditorDialog(juce::DialogWindow::LaunchOptions& options)
{
    juce::Component::SafePointer<juce::Component> previous(juce::Component::getCurrentlyFocusedComponent());
    auto* window = options.launchAsync();
    if (!window) return false;
    juce::ModalComponentManager::getInstance()->attachCallback(window, juce::ModalCallbackFunction::create([previous](int)
    {
        // Wait until the native dialog has actually relinquished focus.
        juce::MessageManager::callAsync([previous]
        {
            if (previous && previous->isShowing() && previous->isEnabled()
                && !previous->isCurrentlyBlockedByAnotherModalComponent()
                && juce::Process::isForegroundProcess())
                previous->grabKeyboardFocus();
        });
    }));
    return true;
}

class KeyboardHelp final : public juce::Component
{
public:
    KeyboardHelp()
    {
        setSize(466, 550);
        setTitle("Tone Trace keyboard help");
        const juce::String guide =
            "H    Open keyboard help. Escape closes it.\n"
            "Use the arrow keys to read this guide.\n\n"
            "PAGES AND CONTROLS\n"
            "Shift+M    Open Match and Analysis. Cancel Capture is under Match.\n"
            "Enter or Right    Open a submenu. Enter selects a command.\n"
            "Tab / Shift+Tab    Next / previous control.\n"
            "Ctrl+Tab / Ctrl+Shift+Tab    Next / previous page.\n"
            "On a page tab, Left / Right changes pages.\n"
            "Home / End    First / last page on the page selector.\n"
            "Down    Open the page menu on the page selector.\n"
            "Space, Shift+Space or Enter    Toggle a checkbox.\n\n"
            "FIND A FREQUENCY\n"
            "F    Type a frequency, such as 750 or 1.5 kHz.\n"
            "Enter jumps to the nearest band. Escape cancels.\n"
            "Tab twice to Inspect to read the graph without jumping.\n"
            "P    Jump to the greatest boost.\n"
            "C    Jump to the greatest cut.\n\n"
            "FIND SUSTAINED PEAKS\n"
            "A    Start a search. Press A again to finish early.\n"
            "Escape    Cancel and keep the previous result.\n"
            "Shift+A    Repeat the current result.\n"
            "W    Next weaker peak.\n"
            "Shift+W    Next stronger peak.\n"
            "U    Next higher frequency.\n"
            "Shift+U    Next lower frequency.\n"
            "With one peak, W or U returns to its band.\n"
            "Both orders wrap. You can browse after playback stops.\n"
            "The nearest band may differ from the peak frequency.\n\n"
            "LISTENING\n"
            "S    Toggle Solo. Focus a fader to hear one band.\n"
            "On a band page tab, S solos the page with Trace off.\n"
            "L    Lock or unlock the solo range while Solo is on.\n"
            "Unlock to hear the band or peak you moved to.\n"
            "Solo affects renders even after you close the editor.\n"
            "B    Toggle bypass.\n\n"
            "BANDS AND TRACE CURVE\n"
            "R    Focus Correction Resolution.\n"
            "T or F2    Toggle Trace Curve.\n"
            "Focus a fader or the checked Trace Curve box.\n"
            "Left / Right    Previous / next band.\n"
            "Up / Down    Raise / lower by 1 dB.\n"
            "Page Up / Page Down    Raise / lower by 6 dB.\n"
            "Home / End    Maximum boost / maximum cut.\n"
            "0 or N    Set the band to 0 dB.\n\n"
            "OTHER SLIDERS AND EXACT VALUES\n"
            "Arrows    Small steps. Page Up / Down    Larger steps.\n"
            "Home / End    Minimum / maximum on other sliders.\n"
            "Enter on a slider or fader    Type an exact value.\n"
            "Enter applies it. Escape cancels.\n"
            "Tab / Shift+Tab    Apply and move forward / back.\n\n"
            "MATCHING, FILES AND OPTIONS\n"
            "M    Import a model.\n"
            "E    Export a model, including manual EQ.\n"
            "I    Export an impulse response.\n"
            "O    Options for tones, peak thresholds and reset.\n\n"
            "READING TEXT\n"
            "Page Up / Page Down    Read by page.\n"
            "Hold Shift while moving to select text.\n"
           #if JUCE_MAC
            "Option+Left / Right    Move by word.\n"
            "Command+Up / Down    Start / end of text.\n"
            "Command+A    Select all. Command+C    Copy.";
           #else
            "Ctrl+Left / Right    Move by word.\n"
            "Ctrl+Home / End    Start / end of text.\n"
            "Ctrl+A    Select all. Ctrl+C    Copy.";
           #endif
        keys.setContent(guide, false);
        keys.applyFontToAllText(tonetrace::ui::type::section());
        keys.setExplicitFocusOrder(1);
        close.setExplicitFocusOrder(2);
        close.setTitle("Close keyboard help");
        close.onCommand = [this] { if (auto* w = findParentComponentOfClass<juce::DialogWindow>()) w->exitModalState(0); };
        addAndMakeVisible(keys);
        addAndMakeVisible(close);
        resized();
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced(14);
        close.setBounds(area.removeFromBottom(30).removeFromRight(110));
        area.removeFromBottom(10);
        keys.setBounds(area);
    }
    ToneTraceReadOnlyField keys { "Keyboard shortcuts", "Use arrow keys to read. Escape closes help.", true };
    ToneTraceCommandButton close { "Close", "Close keyboard help and return to the editor." };
};

struct ToneTraceOptionsValues
{
    bool notificationsEdited = false;
    bool toneNotifications = true;
    double confidenceToneVolumeDb = -12.0;
    bool volumeEdited = false;
    tonetrace::analysis::Thresholds thresholds;
    bool thresholdsEdited = false;
};

std::filesystem::path toneTraceFilesystemPath(const juce::File& file)
{
    #if JUCE_WINDOWS
    return std::filesystem::path(file.getFullPathName().toWideCharPointer());
   #else
    return std::filesystem::path(file.getFullPathName().toStdString());
   #endif
}


class ToneTraceOptionsComponent final : public juce::Component
{
    static constexpr auto toneLevelHelp = "Enter -60 to -6 dB, or Off.";

public:
    ToneTraceOptionsComponent(ToneTraceOptionsValues initial,
                              std::function<void(const ToneTraceOptionsValues&)> apply,
                              std::function<void()> reset)
        : onApply_(std::move(apply)), onReset_(std::move(reset))
    {
        using namespace tonetrace::product;
        using namespace tonetrace::ui;

        setAccessible(true);
        setTitle("Tone Trace EQ Options");
        setDescription("Tone notifications, confidence tone volume, peak search settings, and protected reset.");
        setSize(470, 358);
        toneNotifications_.setButtonText("Tone Notifications");
        toneNotifications_.setToggleState(initial.toneNotifications, juce::dontSendNotification);
        toneNotifications_.setDescription("Enable confidence, warning, page, and trace notification tones.");

        const auto field = [this](juce::Label& label, juce::TextEditor& editor,
                                  const juce::String& title, const juce::String& help, const juce::String& value,
                                  const juce::String& range = {})
        {
            label.setText(title + range, juce::dontSendNotification);
            label.setAccessible(false);
            label.setInterceptsMouseClicks(false, false);
            editor.setName(title);
            editor.setTitle(title);
            editor.setDescription(help);
            editor.setTooltip(help);
            editor.setText(value, false);
            editor.setSelectAllWhenFocused(true);
            editor.setTabKeyUsedAsCharacter(false);
            addAndMakeVisible(label);
            addAndMakeVisible(editor);
        };
        field(toneLabel_, toneEditor_, "Confidence Tone Volume", toneLevelHelp,
              juce::String::fromUTF8(formatContinuous(kImplementedContinuousControls[kConfidenceToneVolumeIndex],
                                                       initial.confidenceToneVolumeDb).c_str()));
        const auto minimum = initial.thresholds.minimumDbfs;
        field(minimumLabel_, minimumEditor_, "Peak minimum (dBFS)", "Auto or -120 to 0 dBFS.",
              minimum ? juce::String(*minimum) : juce::String("Auto"), "    Auto or -120 to 0");
        field(prominenceLabel_, prominenceEditor_, "Peak prominence (dB)", "1 to 30 dB above nearby frequencies.",
              juce::String(initial.thresholds.prominenceDb), "    1 to 30");

        original_ = initial;
        originalText_ = toneEditor_.getText();

        resetButton_.setButtonText("Reset Tone Trace...");
        resetButton_.setDescription("Reset clears the learned Reference/Target match, manual band edits, Correction Gain, and current capture state after confirmation.");
        resetExplanation_.setText("Reset clears the learned Reference/Target match, manual band edits, Correction Gain, and current capture state.", juce::dontSendNotification);
        resetExplanation_.setAccessible(false);
        resetExplanation_.setInterceptsMouseClicks(false, false);

        error_.setColour(juce::Label::textColourId, colour::warning);
        error_.setAccessible(true);
        error_.setVisible(false);
        error_.setInterceptsMouseClicks(false, false);

        okButton_.setButtonText("OK");
        cancelButton_.setButtonText("Cancel");

        for (auto* c : { static_cast<juce::Component*>(&toneNotifications_),
                         static_cast<juce::Component*>(&resetButton_),
                         static_cast<juce::Component*>(&resetExplanation_), static_cast<juce::Component*>(&error_),
                         static_cast<juce::Component*>(&okButton_), static_cast<juce::Component*>(&cancelButton_) })
            addAndMakeVisible(*c);

        int order = 1;
        toneNotifications_.setExplicitFocusOrder(order++);
        toneEditor_.setExplicitFocusOrder(order++);
        minimumEditor_.setExplicitFocusOrder(order++);
        prominenceEditor_.setExplicitFocusOrder(order++);
        resetButton_.setExplicitFocusOrder(order++);
        okButton_.setExplicitFocusOrder(order++);
        cancelButton_.setExplicitFocusOrder(order++);

        okButton_.onClick = [this] { applyAndClose(); };
        cancelButton_.onClick = [this] { closeDialog(); };
        resetButton_.onClick = [this] { confirmReset(); };
    }

    void focusInitialControl()
    {
        // A JUCE DialogWindow receives native focus as it enters modal state,
        // but it does not automatically move keyboard/accessibility focus to
        // the first child control. The released Win32 dialog manager did.
        // Restore that behavior explicitly so keyboard and screen-reader users
        // land on a real option without first clicking the dialog.
        toneNotifications_.grabKeyboardFocus();
    }

    void syncUntouched(bool enabled, double volume)
    {
        if (toneNotifications_.getToggleState() == original_.toneNotifications)
        {
            original_.toneNotifications = enabled;
            toneNotifications_.setToggleState(enabled, juce::dontSendNotification);
        }
        if (toneEditor_.getText() == originalText_ && volume != original_.confidenceToneVolumeDb)
        {
            original_.confidenceToneVolumeDb = volume;
            originalText_ = juce::String::fromUTF8(tonetrace::product::formatContinuous(
                tonetrace::product::kImplementedContinuousControls[tonetrace::product::kConfidenceToneVolumeIndex],
                volume).c_str());
            toneEditor_.setText(originalText_, false);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(18);
        toneNotifications_.setBounds(area.removeFromTop(32));
        area.removeFromTop(8);

        const auto place = [&area](juce::Label& label, juce::TextEditor& editor)
        {
            auto row = area.removeFromTop(36);
            label.setBounds(row.removeFromLeft(282));
            row.removeFromLeft(8);
            editor.setBounds(row);
            area.removeFromTop(8);
        };
        place(toneLabel_, toneEditor_);
        area.removeFromTop(8);
        place(minimumLabel_, minimumEditor_);
        place(prominenceLabel_, prominenceEditor_);

        auto resetRow = area.removeFromTop(66);
        resetButton_.setBounds(resetRow.removeFromLeft(165));
        resetRow.removeFromLeft(10);
        resetExplanation_.setBounds(resetRow);
        area.removeFromTop(6);
        error_.setBounds(area.removeFromTop(32));

        auto buttons = area.removeFromBottom(34);
        cancelButton_.setBounds(buttons.removeFromRight(100));
        buttons.removeFromRight(8);
        okButton_.setBounds(buttons.removeFromRight(100));
    }

private:
    void closeDialog()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(0);
    }

    static std::optional<double> parseLevel(juce::String text, const juce::String& unit)
    {
        if (text.endsWithIgnoreCase(unit))
            text = text.dropLastCharacters(unit.length()).trimEnd();
        // Floating-point from_chars is unavailable on older macOS targets.
        if (text.startsWithChar('+')) return {};
        std::istringstream input(text.toStdString());
        input.imbue(std::locale::classic());
        double value = 0;
        if (!(input >> std::noskipws >> value) || !input.eof() || !std::isfinite(value)) return {};
        return value;
    }

    void showError(juce::TextEditor& field, const juce::String& message)
    {
        error_.setText(message, juce::dontSendNotification);
        error_.setVisible(true);
        field.grabKeyboardFocus();
        field.selectAll();
        tonetrace::platform::announce(*this, message, juce::AccessibilityHandler::AnnouncementPriority::high);
    }

    void applyAndClose()
    {
        using namespace tonetrace::product;
        double toneLevel = 0.0;
        const auto text = toneEditor_.getText().toStdString();
        if (!parseContinuous(kImplementedContinuousControls[kConfidenceToneVolumeIndex], text, toneLevel))
            return showError(toneEditor_, toneLevelHelp);

        ToneTraceOptionsValues values;
        const auto minimum = minimumEditor_.getText().trim();
        if (!minimum.equalsIgnoreCase("Auto"))
        {
            values.thresholds.minimumDbfs = parseLevel(minimum, "dBFS");
            if (!values.thresholds.minimumDbfs || !values.thresholds.valid())
                return showError(minimumEditor_, "Enter Auto or -120 to 0 dBFS.");
        }
        const auto prominence = parseLevel(prominenceEditor_.getText().trim(), "dB");
        values.thresholds.prominenceDb = prominence.value_or(0.0);
        if (!values.thresholds.valid())
            return showError(prominenceEditor_, "Enter 1 to 30 dB.");
        values.thresholdsEdited = values.thresholds != original_.thresholds;
        values.notificationsEdited = toneNotifications_.getToggleState() != original_.toneNotifications;
        values.toneNotifications = toneNotifications_.getToggleState();
        values.confidenceToneVolumeDb = toneLevel;
        values.volumeEdited = toneEditor_.getText() != originalText_;
        if (onApply_) onApply_(values);
        closeDialog();
    }

    void confirmReset()
    {
        const auto safe = juce::Component::SafePointer<ToneTraceOptionsComponent>(this);
        juce::NativeMessageBox::showOkCancelBox(
            juce::MessageBoxIconType::WarningIcon,
            "Reset Tone Trace EQ?",
            "Reset Tone Trace? This clears the learned Reference/Target match, manual band edits, Correction Gain, and current capture state.\n\nThis cannot be undone. Continue?",
            this,
            juce::ModalCallbackFunction::create([safe](int result)
            {
                if (safe == nullptr || result != 1) return;
                if (safe->onReset_) safe->onReset_();
                safe->closeDialog();
            }));
    }

    ToneTraceOptionsValues original_;
    juce::String originalText_;
    ToneTraceCheckbox toneNotifications_;
    juce::Label toneLabel_;
    juce::Label minimumLabel_, prominenceLabel_;
    juce::TextEditor toneEditor_, minimumEditor_, prominenceEditor_;
    juce::TextButton resetButton_;
    juce::Label resetExplanation_;
    juce::Label error_;
    juce::TextButton okButton_;
    juce::TextButton cancelButton_;
    std::function<void(const ToneTraceOptionsValues&)> onApply_;
    std::function<void()> onReset_;
};
} // namespace

void ToneTraceEditor::configureDecorativeLabel(juce::Label& label, bool strong)
{
    using namespace tonetrace::ui;
    label.setFont(strong ? type::section() : type::control());
    label.setColour(juce::Label::textColourId, strong ? colour::text : colour::mutedText);
    label.setJustificationType(juce::Justification::centredLeft);
    label.setAccessible(false);
    label.setInterceptsMouseClicks(false, false);
}

static std::size_t nearestBandIndex(const std::vector<double>& grid, double hz)
{
    // Band centres are logarithmically spaced. Split at their geometric mean.
    std::size_t index = 0;
    while (index + 1 < grid.size() && hz > std::sqrt(grid[index] * grid[index + 1])) ++index;
    return index;
}

ToneTraceEditor::ToneTraceEditor(ToneTraceProcessor& processor)
    : AudioProcessorEditor(&processor),
      processor_(processor),
      pageSelector_(*this),
      selectModeButton_("Match and Analysis", "Shift+M opens this menu."),
      statusField_(
          "Workflow status and progress",
          "Read-only workflow status, last action, accepted-audio time, confidence, and curve drift.",
          true)
{
    using namespace tonetrace::product;
    using namespace tonetrace::ui;

    // Keep the human-passed JUCE/VST3 boundary: accessible editor root, no
    // nested focus-container experiment, no startup focus grab, no REAPER wrapper
    // manipulation, and direct interactive children.
    setAccessible(true);
    setTitle("Tone Trace 2.1");
    setDescription("Tone Trace EQ. Capture, correction, band editing, curve inspection, import and export.");

    heading_.setText("Tone Trace 2.1", juce::dontSendNotification);
    heading_.setFont(type::title());
    heading_.setColour(juce::Label::textColourId, colour::text);
    heading_.setJustificationType(juce::Justification::centredLeft);
    heading_.setAccessible(false);
    heading_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(heading_);

    subtitle_.setText("Capture a Reference. Learn a Target. Refine the correction.",
                      juce::dontSendNotification);
    subtitle_.setFont(type::subtitle());
    subtitle_.setColour(juce::Label::textColourId, colour::mutedText);
    subtitle_.setJustificationType(juce::Justification::centredLeft);
    subtitle_.setAccessible(false);
    subtitle_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(subtitle_);

    solo_.setTitle("Solo selected band");
    solo_.setDescription(juce::String(soloDescription) + " " + soloWarning + " Switch off for the full mix. Shortcut S.");
    solo_.setColour(juce::ToggleButton::textColourId, colour::accentStrong);
    solo_.setColour(juce::ToggleButton::tickColourId, colour::accentStrong);
    solo_.onClick = [this]
    {
        if (!solo_.getToggleState()) lock_.setToggleState(false, juce::dontSendNotification);
        lock_.setEnabled(solo_.getToggleState());
        if (solo_.getToggleState() && pageSelector_.selectedPage() >= 2)
        {
            const auto index = static_cast<std::size_t>(traceIndex_);
            if (traceButton_.getToggleState() || (index < bandControls_.size() && bandControls_[index]->hasKeyboardFocus(true)))
                auditionBand(traceIndex_);
            else
                requestBandPageSweep(pageSelector_.selectedPage());
        }
        else
            selectSolo(traceIndex_, 1);
        queueSpeech(soloMessage(), false);
    };
    addAndMakeVisible(solo_);
    lock_.setTitle("Lock solo");
    lock_.setDescription("Keep the current frequency range while navigating. Shortcut L.");
    for (auto* toggle : { &solo_, &lock_ })
    {
        toggle->setWantsKeyboardFocus(true);
        toggle->setHelpText(toggle->getDescription());
        toggle->setTooltip(toggle->getDescription());
    }
    lock_.setEnabled(false);
    lock_.onClick = [this]
    {
        const bool locking = lock_.getToggleState();
        const auto target = unlockTarget_;
        unlockTarget_ = UnlockTarget::held;
        if (!locking && target == UnlockTarget::peak && hasPeakResult()
            && !processor_.peakResults_.frequencies.empty())
        {
            const auto& peaks = processor_.peakResults_;
            const auto grid = processor_.bandDisplayState().frequenciesHz;
            focusPeakBand(nearestBandIndex(grid, peaks.frequencies[peaks.selected]));
        }
        else if (!locking && target == UnlockTarget::page && pageSelector_.selectedPage() >= 2)
            requestBandPageSweep(pageSelector_.selectedPage());
        else if (!locking && (target == UnlockTarget::band || traceButton_.getToggleState()))
            selectSolo(traceIndex_, 1);
        else
        {
            auto selection = processor_.soloSelection();
            selection.locked = locking;
            processor_.setSoloSelection(selection);
            syncSolo();
        }
        queueSpeech(locking ? "Solo locked." : "Solo unlocked.", false);
    };
    addAndMakeVisible(lock_);
    find_.setTitle("Find nearest frequency (F)");
    find_.onCommand = [this] { openFind(); };
    frequency_.setTitle("Find nearest frequency in Hz or kHz");
    frequency_.setName(frequency_.getTitle());
    frequency_.setDescription("Enter a frequency such as 1k or 1000 Hz. Return finds the nearest band. Inspect reads the graph without jumping. Escape cancels.");
    frequency_.setHelpText(frequency_.getDescription());
    frequency_.setTooltip(frequency_.getDescription());
    frequency_.setTabKeyUsedAsCharacter(false);
    go_.setTitle("Go to nearest band");
    inspect_.setTitle("Inspect graph at frequency");
    cancelFind_.setTitle("Cancel frequency search");
    frequency_.setTextToShowWhenEmpty("Frequency, e.g. 1k or 1000 Hz", colour::mutedText);
    frequency_.setColour(juce::TextEditor::backgroundColourId, colour::panelRaised);
    frequency_.setColour(juce::TextEditor::textColourId, colour::text);
    frequency_.setFont(type::small());
    frequency_.onReturnKey = go_.onCommand = [this] { submitFrequency(false); };
    inspect_.onCommand = [this] { submitFrequency(true); };
    frequency_.onEscapeKey = cancelFind_.onCommand = [this] { cancelFrequencySearch(); };
    addChildComponent(frequency_);
    addChildComponent(go_);
    addChildComponent(inspect_);
    addChildComponent(cancelFind_);
    boost_.setTitle("Go to greatest positive boost (P)");
    cut_.setTitle("Go to greatest negative cut (C)");
    help_.setTitle("Keyboard help (H)");
    boost_.onCommand = [this] { jumpExtreme(true); };
    cut_.onCommand = [this] { jumpExtreme(false); };
    help_.onCommand = [this] { showKeyboardHelp(); };
    for (auto* b : { &find_, &boost_, &cut_, &help_ }) addAndMakeVisible(*b);
    pageSelector_.onPageChanged = [this](int pageIndex, bool userInitiated)
    {
        handlePageChanged(pageIndex, userInitiated);
    };
    addAndMakeVisible(graphSurface_);
    for (auto* field : { &curveReadout_, &curveDescription_ })
    {
        field->setFont(type::small());
        field->setColour(juce::TextEditor::backgroundColourId, colour::panelRaised);
        field->setColour(juce::TextEditor::textColourId, colour::text);
        addAndMakeVisible(*field);
    }
    curveReadout_.setContent("Curve Readout: move over the graph or use Trace Curve to inspect exact values.", false);
    curveDescriptionLabel_.setText("Curve Description", juce::dontSendNotification);
    configureDecorativeLabel(curveDescriptionLabel_, true);
    addAndMakeVisible(curveDescriptionLabel_);
    traceButton_.setWantsKeyboardFocus(true);
    traceButton_.setHelpText("T or F2 toggles Trace Curve. Left and Right inspect bands; Up and Down adjust the selected band.");
    traceButton_.onClick = [this]
    {
        traceButton_.setToggleState(!traceButton_.getToggleState(), juce::dontSendNotification);
        toggleTrace();
    };
    addAndMakeVisible(traceButton_);
    copyDescriptionButton_.onClick = [this] { juce::SystemClipboard::copyTextToClipboard(curveDescription_.getText()); };
    addAndMakeVisible(copyDescriptionButton_);
    graphSurface_.onSelectFrequency = [this](double hz)
    {
        if (!traceButton_.getToggleState() || exactEditor_) return;
        selectNearestFrequency(hz);
    };
    graphSurface_.onInspectFrequency = [this](double frequency)
    {
        if (!traceButton_.getToggleState()) updateCurveReadout(frequency, false);
    };

    controlsHeading_.setText("Choose a Bands page to adjust the EQ, or open the menu below.", juce::dontSendNotification);
    configureDecorativeLabel(controlsHeading_, true);
    addAndMakeVisible(controlsHeading_);
    outputHeading_.setText("Output", juce::dontSendNotification);
    configureDecorativeLabel(outputHeading_, true);
    addAndMakeVisible(outputHeading_);

    selectModeButton_.setColour(juce::TextButton::buttonColourId, colour::accentStrong);
    selectModeButton_.setColour(juce::TextButton::textColourOffId, colour::background);
    selectModeButton_.onCommand = [this] { showWorkflowMenu(); };
    addAndMakeVisible(selectModeButton_);

    optionsButton_.setAccessible(true);
    optionsButton_.setWantsKeyboardFocus(true);
    optionsButton_.setDescription("Open notification volume, tone and reset options.");
    optionsButton_.setColour(juce::TextButton::buttonColourId, colour::panelRaised);
    optionsButton_.setColour(juce::TextButton::textColourOffId, colour::text);
    optionsButton_.onClick = [this] { showOptionsDialog(); };
    addAndMakeVisible(optionsButton_);

    matchModeLabel_.setText(kImplementedMatchMode.parameter->name, juce::dontSendNotification);
    configureDecorativeLabel(matchModeLabel_);
    addAndMakeVisible(matchModeLabel_);

    matchModeControl_ = std::make_unique<ToneTraceChoiceControl>(kImplementedMatchMode);
    matchModeControl_->setColour(juce::ComboBox::backgroundColourId, colour::panelRaised);
    matchModeControl_->setColour(juce::ComboBox::textColourId, colour::text);
    matchModeControl_->setColour(juce::ComboBox::outlineColourId, colour::border);
    matchModeControl_->setColour(juce::ComboBox::arrowColourId, colour::accentStrong);
    matchModeControl_->onUserIndexChanged = [this](int index)
    {
        processor_.setMatchModeFromUi(index);
        // A capture locks Match Mode. If a custom-editor change is rejected,
        // restore the ComboBox immediately instead of waiting for a host echo.
        if (processor_.captureActive())
            matchModeControl_->setFromHostIndex(processor_.matchModeIndex());
    };
    processor_.matchModeParameter().addListener(this);
    matchModeControl_->setFromHostIndex(processor_.matchModeIndex());
    addAndMakeVisible(*matchModeControl_);

    continuousControls_.reserve(kImplementedContinuousControls.size());
    continuousLabels_.reserve(kImplementedContinuousControls.size());
    continuousValueLabels_.reserve(kImplementedContinuousControls.size());

    for (std::size_t index = 0; index < kImplementedContinuousControls.size(); ++index)
    {
        const auto& spec = kImplementedContinuousControls[index];
        auto label = std::make_unique<juce::Label>();
        label->setText(spec.parameter->name, juce::dontSendNotification);
        configureDecorativeLabel(*label);
        addAndMakeVisible(*label);
        continuousLabels_.push_back(std::move(label));

        auto valueLabel = std::make_unique<SliderValueLabel>(
            [this, index] { beginExactEntry(*continuousControls_[index]); });
        valueLabel->setJustificationType(juce::Justification::centredRight);
        addAndMakeVisible(*valueLabel);
        continuousValueLabels_.push_back(std::move(valueLabel));

        auto control = std::make_unique<ToneTraceParameterSlider>(spec);
        auto* controlPtr = control.get();
        control->setColour(juce::Slider::backgroundColourId, colour::grid);
        control->setColour(juce::Slider::trackColourId, colour::accent);
        control->setColour(juce::Slider::thumbColourId, colour::accentStrong);
        control->onRequestExactEntry = [this](ToneTraceParameterSlider& target) { beginExactEntry(target); };
        control->onUserGestureBegin = [this, index] { processor_.beginContinuousGesture(index); };
        control->onUserValueChanged = [this, index](double value)
        {
            const auto crossesRange = [&]
            {
                if (index != kCorrectionRangeLowIndex && index != kCorrectionRangeHighIndex) return false;
                const auto& param = processor_.continuousParameter(index);
                const auto stored = param.convertFrom0to1(param.convertTo0to1(static_cast<float>(value)));
                const bool isLow = index == kCorrectionRangeLowIndex;
                const auto other = isLow ? kCorrectionRangeHighIndex : kCorrectionRangeLowIndex;
                const auto limit = processor_.continuousValue(other);
                const auto displayed = canonicalise(kImplementedContinuousControls[other], limit);
                return isLow ? value >= displayed || stored >= limit : value <= displayed || stored <= limit;
            };
            if (crossesRange())
            {
                continuousControls_[index]->setFromHost(processor_.continuousValue(index));
                const juce::String message = "Correction Range Low must be below High. Previous value kept.";
                rangeAtError_ = { processor_.continuousValue(kCorrectionRangeLowIndex), processor_.continuousValue(kCorrectionRangeHighIndex) };
                showEditError("Correction range error", message);
                resized();
                return;
            }
            if (exactEntryError_.isVisible())
            {
                clearExactEntryError();
                resized();
            }
            processor_.setContinuousFromUi(index, value);
        };
        control->onUserGestureEnd = [this, index] { processor_.endContinuousGesture(index); };

        processor_.continuousParameter(index).addListener(this);
        control->setFromHost(processor_.continuousValue(index));
        addAndMakeVisible(*controlPtr);
        continuousControls_.push_back(std::move(control));
    }

    toggleControls_.reserve(kImplementedToggleControls.size());
    for (std::size_t index = 0; index < kImplementedToggleControls.size(); ++index)
    {
        auto control = std::make_unique<ToneTraceToggleControl>(*kImplementedToggleControls[index]);
        control->setColour(juce::ToggleButton::textColourId, colour::text);
        control->setColour(juce::ToggleButton::tickColourId, colour::accentStrong);
        control->setColour(juce::ToggleButton::tickDisabledColourId, colour::mutedText);
        control->onUserToggle = [this, index](bool value)
        {
            processor_.beginToggleGesture(index);
            processor_.setToggleFromUi(index, value);
            processor_.endToggleGesture(index);
        };
        processor_.toggleParameter(index).addListener(this);
        control->setFromHost(processor_.toggleValue(index));
        addAndMakeVisible(*control);
        toggleControls_.push_back(std::move(control));
    }

    transferHeading_.setText("Files", juce::dontSendNotification);
    configureDecorativeLabel(transferHeading_, true);
    addAndMakeVisible(transferHeading_);

    exportButton_.setAccessible(true);
    exportButton_.setWantsKeyboardFocus(true);
    exportButton_.setDescription("Open a menu to export an impulse response, Reference capture, Target capture, or Tone Trace model.");
    exportButton_.onClick = [this] { showExportMenu(); };
    addAndMakeVisible(exportButton_);

    importButton_.setAccessible(true);
    importButton_.setWantsKeyboardFocus(true);
    importButton_.setDescription("Open a menu to import a Reference capture, Target capture, or Tone Trace model.");
    importButton_.onClick = [this] { showImportMenu(); };
    addAndMakeVisible(importButton_);

    configureDecorativeLabel(bandHeading_, true);
    addAndMakeVisible(bandHeading_);

    statusLabel_.setText("Workflow status", juce::dontSendNotification);
    configureDecorativeLabel(statusLabel_, true);
    addAndMakeVisible(statusLabel_);

    statusField_.setFont(type::small());
    statusField_.setIndents(5, 3);
    statusField_.setColour(juce::TextEditor::backgroundColourId, colour::panelRaised);
    statusField_.setColour(juce::TextEditor::textColourId, colour::text);
    statusField_.setColour(juce::TextEditor::outlineColourId, colour::border);
    statusField_.setColour(juce::TextEditor::focusedOutlineColourId, colour::focus);
    statusField_.onFocusLost = [this] { triggerAsyncUpdate(); };
    addAndMakeVisible(statusField_);


    exactEntryError_.setFont(type::small());
    exactEntryError_.setColour(juce::Label::textColourId, colour::warning);
    exactEntryError_.setJustificationType(juce::Justification::centredLeft);
    exactEntryError_.setAccessible(true);
    exactEntryError_.setVisible(false);
    exactEntryError_.setInterceptsMouseClicks(false, false);
    addChildComponent(exactEntryError_);

    // The product focus order contains only functional/readable controls.
    // Returning null at either end lets the host own entry/exit instead of
    // trapping focus inside the VST3 editor.
    int focusOrder = 2; // focus order 1 belongs to the selected page selector button (roving focus).
    selectModeButton_.setExplicitFocusOrder(focusOrder++);
    matchModeControl_->setExplicitFocusOrder(focusOrder++);
    for (const auto index : correctionOrder)
    {
        continuousControls_[index]->setExplicitFocusOrder(focusOrder++);
        if (index == kMaximumCorrectionIndex)
            toggleControls_[kFullCorrectionRangeIndex]->setExplicitFocusOrder(focusOrder++);
        if (index == kCorrectionGainIndex)
            toggleControls_[kGuardEnabledIndex]->setExplicitFocusOrder(focusOrder++);
    }
    exportButton_.setExplicitFocusOrder(focusOrder++);
    importButton_.setExplicitFocusOrder(focusOrder++);
    // Bands occupy 200..319. Keep all shared controls after the page task.
    focusOrder = 400;
    statusField_.setExplicitFocusOrder(focusOrder++);
    curveDescription_.setExplicitFocusOrder(focusOrder++);
    copyDescriptionButton_.setExplicitFocusOrder(focusOrder++);
    curveReadout_.setExplicitFocusOrder(focusOrder++);
    traceButton_.setExplicitFocusOrder(focusOrder++);
    find_.setExplicitFocusOrder(focusOrder++);
    frequency_.setExplicitFocusOrder(focusOrder++);
    go_.setExplicitFocusOrder(focusOrder++);
    inspect_.setExplicitFocusOrder(focusOrder++);
    cancelFind_.setExplicitFocusOrder(focusOrder++);
    boost_.setExplicitFocusOrder(focusOrder++);
    cut_.setExplicitFocusOrder(focusOrder++);
    solo_.setExplicitFocusOrder(focusOrder++);
    lock_.setExplicitFocusOrder(focusOrder++);
    toggleControls_[kBypassIndex]->setExplicitFocusOrder(focusOrder++);
    optionsButton_.setExplicitFocusOrder(focusOrder++);
    help_.setExplicitFocusOrder(focusOrder++);

    rebuildViewPages(false);
    updateGraph();
    updateVisualValueLabels();
    updateStatusField();

    // Setting resize limits can call resized() synchronously from the initial
    // zero-sized bounds. Construct every child before setting the limits.
    setSize(defaultWidth, defaultHeight);
    setResizeLimits(minimumWidth, minimumHeight, maximumWidth, maximumHeight);
    setResizable(true, true);
    for (auto* child : getChildren()) child->addKeyListener(this);
    syncSolo();
    if (hasPeakResult()) curveReadout_.setContent(currentPeakText(), false);
    processor_.addChangeListener(this);
}

ToneTraceEditor::~ToneTraceEditor()
{
    if (workflowRoot_)
    {
        workflowRoot_->removeKeyListener(this);
        workflowRoot_->exitModalState(0);
    }
    for (auto& band : bandControls_) band->onBlur = nullptr;
    stopTimer(speechTimer);
    stopPeakSearch();
    processor_.removeChangeListener(this);
    cancelPendingUpdate();
    for (std::size_t index = 0; index < continuousControls_.size(); ++index)
        processor_.continuousParameter(index).removeListener(this);
    for (std::size_t index = 0; index < toggleControls_.size(); ++index)
        processor_.toggleParameter(index).removeListener(this);
    processor_.matchModeParameter().removeListener(this);
    exactEditor_.reset();
}

void ToneTraceEditor::parameterValueChanged(int, float)
{
    triggerAsyncUpdate();
}

void ToneTraceEditor::parameterGestureChanged(int, bool)
{
}

void ToneTraceEditor::handleAsyncUpdate()
{
    for (std::size_t index = 0; index < continuousControls_.size(); ++index)
        continuousControls_[index]->setFromHost(processor_.continuousValue(index));
    if (exactTarget_) syncExactValue(exactTarget_->formatValue(exactTarget_->getValue(), false));
    for (std::size_t index = 0; index < toggleControls_.size(); ++index)
        toggleControls_[index]->setFromHost(processor_.toggleValue(index));
    matchModeControl_->setFromHostIndex(processor_.matchModeIndex());
    if (auto* dialog = dynamic_cast<ToneTraceOptionsComponent*>(activeOptions_.getComponent()))
        dialog->syncUntouched(processor_.toggleValue(tonetrace::product::kToneNotificationsIndex),
                              processor_.continuousValue(tonetrace::product::kConfidenceToneVolumeIndex));
    if (exactEntryError_.isVisible() && exactEntryError_.getTitle() == "Correction range error"
        && (rangeAtError_.first != processor_.continuousValue(tonetrace::product::kCorrectionRangeLowIndex)
            || rangeAtError_.second != processor_.continuousValue(tonetrace::product::kCorrectionRangeHighIndex)))
    {
        clearExactEntryError();
        resized();
    }
    const bool pagesChanged = rebuildViewPages(true);
    if (pagesChanged || exactEntryError_.isVisible() != errorSpaceReserved_) resized();
    syncSolo();
    if (!pagesChanged && pageSelector_.selectedPage() >= 2) updateBandControls();
    updateGraph();
    updateVisualValueLabels();
    updateStatusField();
}

void ToneTraceEditor::updateVisualValueLabels()
{
    for (std::size_t index = 0; index < continuousControls_.size(); ++index)
        continuousValueLabels_[index]->setText(
            continuousControls_[index]->formatValue(processor_.continuousValue(index), true),
            juce::dontSendNotification);
}

void ToneTraceEditor::updateStatusField(bool soloChanged)
{
    const int status = processor_.statusCode();
    const int command = processor_.lastCommandCode();
    const auto notice = processor_.correctionNotice();
    const bool bypass = processor_.toggleValue(tonetrace::product::kBypassIndex);
    const bool searching = search_ != nullptr;
    updatePeakMarker();
    const bool semanticChange = searching != lastRenderedSearch_ || bypass != lastRenderedBypass_ || status != lastRenderedStatus_ || command != lastRenderedCommand_
        || notice != lastRenderedNotice_;
    using Phase = tonetrace::capture::WorkflowPhase;
    const auto phase = processor_.workflowPhase();
    const auto mode = search_ ? "Finding peak"
                    : phase == Phase::CapturingReference ? "Learning Reference"
                    : phase == Phase::CapturingTarget ? "Learning Target"
                    : phase == Phase::Preview ? (processor_.analysisBusy() ? "Analyzing" : "Preview correction")
                    : processor_.profileActive() ? "Graphic EQ (learned curve)" : "Graphic EQ";
    const auto label = juce::String("Match and Analysis - ") + mode;
    if (selectModeButton_.getButtonText() != label)
    {
        selectModeButton_.setButtonText(label);
        selectModeButton_.setTitle(label);
        selectModeButton_.setName(label);
    }
    const auto state = searching ? juce::String("Finding peaks") : juce::String(tonetrace::capture::statusText(static_cast<tonetrace::capture::Status>(status)));
    const auto solo = displayedSolo_.range;
    if (solo.active())
        subtitle_.setText(juce::String(displayedSolo_.locked ? "Solo locked " : "Solo ")
            + juce::String(solo.low, 1) + " to " + juce::String(solo.high, 1) + " Hz"
            + (bypass ? " | BYPASSED" : " | Affects renders"), juce::dontSendNotification);
    else
        subtitle_.setText(state + " | Output gain "
        + juce::String(processor_.continuousValue(tonetrace::product::kCorrectionGainIndex), 1) + " dB"
        + (processor_.toggleValue(tonetrace::product::kBypassIndex) ? " | BYPASSED" : ""), juce::dontSendNotification);


    // While a screen-reader user is reading this field, avoid replacing its
    // value for every 50 ms Capture Time / Curve Drift change. Status and Last
    // Action transitions still update immediately because they carry meaning.
    if (!statusField_.hasKeyboardFocus(true) || semanticChange || soloChanged)
    {
        auto summary = processor_.statusSummary(searching);
        if (pageSelector_.selectedPage() != 0)
            summary = summary.replace("\n", "  ");
        statusField_.setContent(notice + summary, false);
        if (notice != lastRenderedNotice_ && notice.isNotEmpty() && statusField_.getHighlightedRegion().isEmpty())
            statusField_.setCaretPosition(0);
        lastRenderedSearch_ = searching;
        lastRenderedNotice_ = notice;
        lastRenderedBypass_ = bypass;
        lastRenderedStatus_ = status;
        lastRenderedCommand_ = command;
    }
}

void ToneTraceEditor::beginExactEntry(ToneTraceParameterSlider& target)
{
    if (exactEditor_) return;
    exactTarget_ = &target;
    openExactEditor(target, target.formatValue(target.getValue(), false),
                    "Type an exact value for " + target.getName() + ".");
}

void ToneTraceEditor::beginBandExactEntry(std::size_t bandIndex)
{
    if (exactEditor_ || bandIndex >= bandControls_.size()) return;
    bandExactTarget_ = bandControls_[bandIndex].get();
    auto& target = *bandExactTarget_;
    openExactEditor(target, target.formatValue(target.getValue()),
                    "Type an exact final correction value in dB for " + target.getName() + ".");
}

void ToneTraceEditor::openExactEditor(juce::Slider& target, const juce::String& value,
                                      const juce::String& description)
{
    clearExactEntryError();
    exactEditor_ = std::make_unique<juce::TextEditor>();
    const auto exactName = target.getName() + " exact value";
    exactEditor_->setName(exactName);
    exactEditor_->setTitle(exactName);
    exactEditor_->setDescription(description);
    exactEditor_->setAccessible(true);
    exactEditor_->setMultiLine(false);
    exactEditor_->setReturnKeyStartsNewLine(false);
    exactEditor_->setEscapeAndReturnKeysConsumed(true);
    exactEditor_->addKeyListener(this);
    exactEditor_->setSelectAllWhenFocused(true);
    exactEditor_->setJustification(juce::Justification::centred);
    exactEditor_->setExplicitFocusOrder(target.getExplicitFocusOrder());
    exactInitialText_ = value;
    exactEdited_ = false;
    exactEditor_->setText(value, false);
    exactEditor_->onTextChange = [this] { exactEdited_ = true; };
    exactEditor_->setColour(juce::TextEditor::backgroundColourId, juce::Colours::white);
    exactEditor_->setColour(juce::TextEditor::textColourId, juce::Colours::black);
    exactEditor_->setColour(juce::TextEditor::outlineColourId, tonetrace::ui::colour::focus);

    const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
    exactEditor_->onReturnKey = [safe]
    {
        if (safe != nullptr) safe->queueExactFinish(true, true);
    };
    exactEditor_->onEscapeKey = [safe]
    {
        if (safe != nullptr) safe->queueExactFinish(false, true);
    };
    exactEditor_->onFocusLost = [safe]
    {
        if (safe != nullptr) safe->queueExactFinish(false, false);
    };

    addAndMakeVisible(*exactEditor_);
    target.setVisible(false);
    resized();
    if (!exactEditor_) return; // Layout may have invalidated the band.
    exactEditor_->selectAll();
    exactEditor_->grabKeyboardFocus();
}

void ToneTraceEditor::syncExactValue(const juce::String& value)
{
    // JUCE posts onTextChange asynchronously. Check the live text as well.
    if (exactEdited_ || value == exactInitialText_ || exactEditor_->getText() != exactInitialText_) return;
    const bool selected = exactEditor_->getHighlightedRegion().getLength() == exactInitialText_.length();
    exactInitialText_ = value;
    exactEditor_->setText(value, false);
    if (selected) exactEditor_->selectAll();
}

void ToneTraceEditor::queueExactFinish(bool apply, bool returnFocus, int direction)
{
    if (exactEditor_ == nullptr || (exactTarget_ == nullptr && bandExactTarget_ == nullptr) || exactFinishQueued_) return;
    exactFinishQueued_ = true;
    const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
    const juce::Component::SafePointer<juce::TextEditor> draft(exactEditor_.get());
    juce::MessageManager::callAsync([safe, draft, apply, returnFocus, direction]
    {
        if (safe && draft && safe->exactEditor_.get() == draft.getComponent())
            safe->finishExactEntry(apply, returnFocus, direction);
    });
}

void ToneTraceEditor::closeExactEditor()
{
    exactEditor_->onFocusLost = nullptr;
    removeChildComponent(exactEditor_.get());
    exactEditor_.reset();
    exactTarget_ = nullptr;
    bandExactTarget_ = nullptr;
    exactFinishQueued_ = false;
}

void ToneTraceEditor::finishExactEntry(bool apply, bool returnFocus, int direction)
{
    if (!exactEditor_) return;

    const auto enteredText = exactEditor_->getText();
    auto* band = bandExactTarget_;
    auto* slider = exactTarget_;
    juce::Component::SafePointer<juce::Component> target(
        band ? static_cast<juce::Component*>(band) : static_cast<juce::Component*>(slider));
    apply = apply && (exactEdited_ || enteredText != exactInitialText_);
    closeExactEditor();

    double parsed = 0.0;
    if (apply && band)
    {
        if (band->parseExactText(enteredText, parsed))
            editBand(band->bandIndex(), parsed);
        else
            showBandExactEntryError(*band);
    }
    else if (apply && slider)
    {
        if (slider->parseExactText(enteredText, parsed))
            slider->setFromExactEntry(parsed);
        else
            showExactEntryError(*slider);
    }

    updatePageVisibility();
    if (band)
    {
        updateBandControls();
        refreshTrace();
    }
    updateVisualValueLabels();
    resized();
    if (returnFocus && target && target->isShowing())
    {
        target->grabKeyboardFocus();
        if (direction != 0 && !exactEntryError_.isVisible())
            target->moveKeyboardFocusToSibling(direction > 0);
    }
}

void ToneTraceEditor::clearExactEntryError()
{
    exactEntryError_.setVisible(false);
    exactEntryError_.setText({}, juce::dontSendNotification);
}

void ToneTraceEditor::showExactEntryError(const ToneTraceParameterSlider& target)
{
    const auto& control = target.spec();
    const auto& parameter = *control.parameter;
    const auto name = juce::String(parameter.name) + " exact value error";
    const auto minimum = target.formatValue(parameter.minimum, true);
    const auto maximum = target.formatValue(parameter.maximum, true);
    const juce::String message = "Invalid " + juce::String(parameter.name) + ". Enter a value from "
        + minimum + " to " + maximum + ". The previous value was kept.";

    showEditError(name, message);
}

void ToneTraceEditor::showEditError(const juce::String& name, const juce::String& message)
{
    exactEntryError_.setName(name);
    exactEntryError_.setTitle(name);
    exactEntryError_.setDescription(message);
    exactEntryError_.setText(message, juce::dontSendNotification);
    errorPage_ = pageSelector_.selectedPage();
    exactEntryError_.setVisible(true);
    queueSpeech(message, true);
}

bool ToneTraceEditor::editBand(std::size_t index, double db)
{
    const auto result = processor_.setBandValueDb(index, db, lastResolution_);
    if (result.failed())
        showEditError("Band edit error", result.getErrorMessage());
    else if (exactEntryError_.isVisible())
        clearExactEntryError();

    // A synchronous layout here could destroy the fader dispatching this edit.
    triggerAsyncUpdate();
    return result.wasOk();
}

void ToneTraceEditor::showBandExactEntryError(const ToneTraceBandSlider& target)
{
    const juce::String message = "Invalid " + target.getName() + ". Enter a value from "
        + juce::String(target.getMinimum(), 3) + " dB to +" + juce::String(target.getMaximum(), 3)
        + " dB. The previous value was kept.";
    showEditError(target.getName() + " exact value error", message);
}

void ToneTraceEditor::updateGraph()
{
    if (processor_.renderingOffline()) return;
    const auto settings = processor_.graphRenderSettings();
    const auto notice = processor_.correctionNotice();
    if (settings.rangeLowHz >= settings.rangeHighHz)
    {
        curveDescription_.setContent(notice, false);
        updateTransferAvailability();
        refreshTrace();
        return;
    }
    const auto revision = processor_.reportRevision();
    const auto maximum = processor_.graphMaximumCorrectionDb();
    const bool changed = settings.sampleRate != graphSettings_.sampleRate || revision != graphRevision_ || maximum != graphMaximumDb_
        || settings.correctionGainDb != graphSettings_.correctionGainDb
        || settings.correctionStrength != graphSettings_.correctionStrength
        || settings.correctionSharpness != graphSettings_.correctionSharpness
        || settings.rangeLowHz != graphSettings_.rangeLowHz
        || settings.rangeHighHz != graphSettings_.rangeHighHz
        || settings.manualGains != graphSettings_.manualGains;
    if (changed)
    {
        graphRevision_ = revision;
        graphSettings_ = settings;
        graphMaximumDb_ = maximum;
        graphSnapshot_ = processor_.profileSnapshotCopy();
        // Never present the engine's internal model placeholders as measured audio.
        if (graphSnapshot_)
            for (auto* capture : { &graphSnapshot_->reference, &graphSnapshot_->target })
                if (capture->fftSize == 1) capture->points.clear();
        graphSurface_.updateFromState(graphSnapshot_.get(), graphSettings_, maximum);
        refreshTrace();
        const auto detail = [&](const tonetrace::CorrectionModel& model)
        {
            return juce::String::fromUTF8(tonetrace::jucebridge::describeEq(model, graphSettings_, maximum).c_str());
        };
        if (!graphSnapshot_)
        {
            completedDescription_ = tonetrace::hasManualCorrection(graphSettings_)
                ? "Manual EQ\n\n" + detail(tonetrace::jucebridge::manualBase(processor_.bandCount()))
                : juce::String("Flat EQ.");
        }
        else
        {
            auto& profile = *graphSnapshot_;
            profile.renderSettings = graphSettings_;
            profile.matchSettings.maximumCorrectionDb = maximum;
            if (profile.reference.fftSize == 1 || profile.target.fftSize == 1)
            {
                completedDescription_ = "Imported correction model. Original spectra are not stored in the model.";
                for (const auto* capture : { &profile.reference, &profile.target })
                    if (!capture->points.empty())
                        completedDescription_ += juce::String(capture == &profile.target ? "\n\nTarget\n" : "\n\nReference\n")
                            + juce::String::fromUTF8(tonetrace::describeCapture(*capture).c_str());
            }
            else
            {
                const auto report = tonetrace::describeToneTrace(profile);
                completedDescription_ = "Tone Trace summary\n" + juce::String::fromUTF8(report.summary.c_str())
                    + "\n\nReference\n" + juce::String::fromUTF8(report.reference.c_str())
                    + "\n\nTarget\n" + juce::String::fromUTF8(report.target.c_str());
            }
            completedDescription_ += "\n\nCorrection\n" + detail(profile.uncappedModel);
        }
    }
    updateTransferAvailability();
    if (!changed && notice != lastRenderedNotice_) refreshTrace();
    // Stage transitions and capture progress still refresh the contextual report.
    curveDescription_.setContent(notice + completedDescription_, false);
}

void ToneTraceEditor::refreshTrace()
{
    if (!traceButton_.getToggleState()) return;
    traceIndex_ = juce::jlimit(0, processor_.bandCount() - 1, traceIndex_);
    const auto hz = processor_.bandFrequencyHz(static_cast<std::size_t>(traceIndex_));
    if (hz != graphSurface_.traceFrequency() && solo_.getToggleState() && !lock_.getToggleState())
        selectSolo(traceIndex_, 1);
    graphSurface_.setTraceFrequency(hz);
    updateCurveReadout(hz, true, false);
    repaint(controlsPanelBounds_);
}

void ToneTraceEditor::toggleTrace()
{
    const bool enabled = !traceButton_.getToggleState();
    traceButton_.setToggleState(enabled, juce::dontSendNotification);
    if (enabled)
    {
        // Re-entering a band page without focusing a fader must still show a selection.
        if (pageSelector_.selectedPage() >= 2 && !bandFrequencyLabels_.empty()
            && (!juce::isPositiveAndBelow(traceIndex_, static_cast<int>(bandFrequencyLabels_.size()))
                || !bandFrequencyLabels_[static_cast<std::size_t>(traceIndex_)]->isVisible()))
        {
            for (std::size_t i = 0; i < bandFrequencyLabels_.size(); ++i)
                if (bandFrequencyLabels_[i]->isVisible()) { traceIndex_ = static_cast<int>(i); break; }
        }
        refreshTrace();
        tonetrace::platform::announce(*this, "Trace Curve on. " + curveReadout_.getText(),
            juce::AccessibilityHandler::AnnouncementPriority::medium);
        auditionBand(traceIndex_);
    }
    else
    {
        graphSurface_.setTraceFrequency(0.0);
        repaint();
        announceTransferResult("Trace Curve off", false);
    }
}

void ToneTraceEditor::updateCurveReadout(double frequencyHz, bool bandReadout, bool announce)
{
    juce::String text;
    if (bandReadout)
    {
        traceIndex_ = juce::jlimit(0, processor_.bandCount() - 1, traceIndex_);
        const auto index = static_cast<std::size_t>(traceIndex_);
        const auto bands = processor_.bandDisplayState();
        if (index >= bands.finalDb.size()) return;
        const auto finalDb = bands.finalDb[index];
        text = "Band " + juce::String(traceIndex_ + 1) + " of " + juce::String(processor_.bandCount())
            + ", " + juce::String(frequencyHz, 3) + " Hz, Final " + juce::String(finalDb, 3) + " dB";
        if (processor_.profileActive())
        {
            const double automatic = bands.automaticDb[index];
            text += " (match " + juce::String(automatic, 3) + " dB, trim " + juce::String(finalDb - automatic, 3) + " dB)";
        }
        else text += ", manual graphic EQ, no learned correction";
        text += " | Output " + juce::String(finalDb + processor_.continuousValue(
            tonetrace::product::kCorrectionGainIndex), 3) + " dB";
    }
    else if (const auto* snapshot = graphSnapshot_.get(); snapshot != nullptr)
    {
        const double correction = tonetrace::ui::displayedCorrectionDb(snapshot,
            graphSettings_, graphMaximumDb_, frequencyHz);
        text = juce::String(frequencyHz, 0) + " Hz | " + graphSurface_.spectrumReadout(frequencyHz)
            + " | Correction + gain " + juce::String(correction, 3) + " dB";
    }
    else text = juce::String(frequencyHz, 0) + " Hz | Correction + gain "
        + juce::String(tonetrace::ui::displayedCorrectionDb(nullptr, graphSettings_, graphMaximumDb_, frequencyHz), 3)
        + " dB | Manual EQ";
    if (search_)
        if (const auto input = search_->inspect(frequencyHz))
            text += " | Input at " + juce::String(input->hz, 1) + " Hz, " + juce::String(input->db, 1) + " dBFS";
    if (processor_.correctionNotice().isNotEmpty())
        text = (bandReadout || processor_.continuousValue(tonetrace::product::kCorrectionRangeLowIndex)
                            < processor_.continuousValue(tonetrace::product::kCorrectionRangeHighIndex)
                ? "Requested. " : "Last valid graph. ") + text;
    curveReadout_.setContent(text, announce);
}

void ToneTraceEditor::showKeyboardHelp()
{
    auto content = std::make_unique<KeyboardHelp>();
    auto* field = &content->keys;
    juce::DialogWindow::LaunchOptions dialog;
    dialog.dialogTitle = "Tone Trace keyboard help";
    dialog.dialogBackgroundColour = tonetrace::ui::colour::background;
    dialog.content.setOwned(content.release());
    dialog.componentToCentreAround = this;
    dialog.resizable = false;
    dialog.escapeKeyTriggersCloseButton = true;
    if (openEditorDialog(dialog))
    {
        field->grabKeyboardFocus();
        announceTransferResult("Keyboard help. Use the arrow keys to read. Escape to close.", false);
    }
}

void ToneTraceEditor::setFindControlsVisible(bool open)
{
    for (auto* button : { &find_, &boost_, &cut_ }) button->setVisible(!open);
    go_.setVisible(open);
    inspect_.setVisible(open);
    cancelFind_.setVisible(open);
    frequency_.setVisible(open);
}

void ToneTraceEditor::openFind()
{
    if (!frequency_.isVisible())
        beforeFind_ = juce::Component::getCurrentlyFocusedComponent();
    setFindControlsVisible(true);
    frequency_.grabKeyboardFocus();
    frequency_.selectAll();
}

void ToneTraceEditor::cancelFrequencySearch()
{
    setFindControlsVisible(false);
    if (beforeFind_ && isParentOf(beforeFind_) && beforeFind_->isShowing()
        && beforeFind_->isEnabled())
        beforeFind_->grabKeyboardFocus();
    else if (isShowing())
        find_.grabKeyboardFocus();
    beforeFind_ = nullptr;
}

void ToneTraceEditor::submitFrequency(bool inspect)
{
    auto number = frequency_.getText().trim().toLowerCase();
    if (number.endsWith("hz")) number = number.dropLastCharacters(2).trimEnd();
    const bool kilo = number.endsWithChar('k');
    if (kilo) number = number.dropLastCharacters(1).trimEnd();
    const double hz = number.getDoubleValue() * (kilo ? 1000.0 : 1.0);
    if (!number.containsOnly("0123456789.") || number.indexOfChar('.') != number.lastIndexOfChar('.')
        || !std::isfinite(hz) || hz <= 0)
    {
        frequency_.grabKeyboardFocus();
        frequency_.selectAll();
        announceTransferResult("Enter a positive frequency, for example 1000 Hz or 1k.", true);
        return;
    }
    if (!inspect)
        selectNearestFrequency(hz);
    else if (hz < 10.0 || hz > 30000.0)
        announceTransferResult("Enter a graph frequency from 10 Hz to 30 kHz.", true);
    else
        updateCurveReadout(hz, false, true);
}

void ToneTraceEditor::selectNearestFrequency(double hz)
{
    const auto state = processor_.bandDisplayState();
    const auto& grid = state.frequenciesHz;
    if (grid.empty()) return;
    const auto index = nearestBandIndex(grid, hz);
    jumpToBand(index, state.finalDb[index], "Nearest");
}

void ToneTraceEditor::jumpExtreme(bool boost)
{
    const auto values = processor_.bandDisplayState().finalDb;
    if (values.empty()) return;
    const auto extremes = std::minmax_element(values.begin(), values.end());
    const auto best = boost ? extremes.second : extremes.first;
    if (boost ? *best <= 0.0001 : *best >= -0.0001)
    {
        announceTransferResult(boost ? "No boosted bands." : "No cut bands.", false);
        return;
    }
    const auto index = static_cast<std::size_t>(best - values.begin());
    jumpToBand(index, *best, boost ? "Greatest positive boost" : "Greatest negative cut");
}

void ToneTraceEditor::jumpToBand(std::size_t index, double gain, const juce::String& reason)
{
    // Move off the search controls before hiding them. Only Cancel restores focus.
    moveBandFocus(index, 0);
    if (frequency_.isVisible())
    {
        beforeFind_ = nullptr;
        setFindControlsVisible(false);
    }
    announceTransferResult(reason + ", band "
        + juce::String(static_cast<int>(index + 1)) + ", " + juce::String(processor_.bandFrequencyHz(index), 1)
        + " Hz, " + juce::String(gain, 2) + " dB" + (lock_.getToggleState() ? ". Solo locked." : ""), false);
    refreshTrace();
}

void ToneTraceEditor::visibilityChanged()
{
    juce::AudioProcessorEditor::visibilityChanged();
    if (isVisible()) queueBandRestore();
    else if (search_)
    {
        stopPeakSearch();
        updateStatusField();
    }
}

void ToneTraceEditor::parentHierarchyChanged()
{
    juce::AudioProcessorEditor::parentHierarchyChanged();
    if (getPeer() != nullptr) queueBandRestore();
}

void ToneTraceEditor::queueBandRestore()
{
    if (restoreQueued_ || (processor_.lastFocusedBandHz_ <= 0.0 && !displayedSolo_.range.active())) return;
    restoreQueued_ = true;
    // Host wrappers may attach the peer before showing the editor.
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<ToneTraceEditor>(this)]
    {
        if (safe == nullptr) return;
        safe->restoreQueued_ = false;
        const double hz = safe->processor_.lastFocusedBandHz_;
        if (!safe->isShowing() || safe->getPeer() == nullptr || safe->isCurrentlyBlockedByAnotherModalComponent()) return;
        if (safe->displayedSolo_.range.active())
            safe->queueSpeech(safe->soloMessage(), false);
        if (hz <= 0.0 || safe->bandControls_.empty() || safe->frequency_.isVisible()) return;
        const juce::ScopedValueSetter<bool> restoring(safe->restoringBand_, true);
        safe->rebuildViewPages(true);
        const auto grid = safe->processor_.bandDisplayState().frequenciesHz;
        if (grid.empty()) return;
        const auto index = nearestBandIndex(grid, hz);
        if (index < safe->bandControls_.size() && !safe->bandControls_[index]->hasKeyboardFocus(true))
            safe->moveBandFocus(index, 0);
    });
}

void ToneTraceEditor::moveBandFocus(std::size_t band, int delta)
{
    const int index = juce::jlimit(0, processor_.bandCount() - 1, static_cast<int>(band) + delta);
    int first = 0;
    for (int page = 0; page < bandPageCount_; ++page)
    {
        first += bandPageSizes_[static_cast<std::size_t>(page)];
        if (index < first)
        {
            pageSelector_.selectPageProgrammatically(page + 2);
            resized();
            bandControls_[static_cast<std::size_t>(index)]->grabKeyboardFocus();
            return;
        }
    }
}

bool ToneTraceEditor::keyPressed(const juce::KeyPress& key, juce::Component* origin)
{
    // The root contains only submenus. JUCE opens them with Right,
    // but Enter and Space normally only activate leaf commands.
    if (origin != nullptr && origin == workflowRoot_.getComponent()
        && (key.isKeyCode(juce::KeyPress::returnKey) || key.isKeyCode(juce::KeyPress::spaceKey)))
        return origin->keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    if (isCurrentlyBlockedByAnotherModalComponent()) return false;
    if (origin == this)
    {
        auto* focus = juce::Component::getCurrentlyFocusedComponent();
        if (focus && isParentOf(focus)) origin = focus;
    }
    if (exactEditor_ && exactEditor_->isVisible())
    {
        if (key.getKeyCode() != juce::KeyPress::tabKey || key.getModifiers().isAltDown()) return false;
        if (!key.getModifiers().isCtrlDown() && !key.getModifiers().isCommandDown())
            queueExactFinish(true, true, key.getModifiers().isShiftDown() ? -1 : 1);
        return true;
    }
    const auto mods = key.getModifiers();
    if (mods.isCtrlDown() || mods.isAltDown() || mods.isCommandDown()) return false;
    if (frequency_.isVisible())
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey) { cancelFrequencySearch(); return true; }
        if (frequency_.hasKeyboardFocus(true) || origin == &frequency_) return false;
    }
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::escapeKey && search_)
    {
        cancelPeakSearch();
        return true;
    }
    if (code == 'W' || code == 'w' || code == 'U' || code == 'u')
    {
        const bool reverse = mods.isShiftDown();
        if (code == 'W' || code == 'w') browsePeak(reverse ? PeakStep::stronger : PeakStep::weaker);
        else browsePeak(reverse ? PeakStep::lower : PeakStep::higher);
        return true;
    }
    if (code == 'A' || code == 'a')
    {
        if (mods.isShiftDown())
            repeatPeak();
        else
            togglePeakSearch();
        return true;
    }
    if (mods.isShiftDown() && (code == 'M' || code == 'm'))
    {
        pageSelector_.selectPageProgrammatically(0);
        resized();
        selectModeButton_.grabKeyboardFocus();
        showWorkflowMenu();
        return true;
    }
    if (!key.getModifiers().isShiftDown())
    {
        switch (juce::CharacterFunctions::toUpperCase(static_cast<juce::juce_wchar>(code)))
        {
            case 'S':
                solo_.setToggleState(!solo_.getToggleState(), juce::sendNotificationSync);
                return true;
            case 'L':
                if (displayedSolo_.range.active()) lock_.setToggleState(!lock_.getToggleState(), juce::sendNotificationSync);
                else announceTransferResult("Turn solo on before locking.", true);
                return true;
            case 'B':
            {
                const auto i = tonetrace::product::kBypassIndex;
                const bool bypass = !processor_.toggleValue(i);
                toggleControls_[i]->onUserToggle(bypass);
                announceTransferResult(bypass ? "Bypass on" : "Bypass off", false);
                refreshTrace();
                return true;
            }
            case 'R':
                if (frequency_.isVisible()) return false;
                if (pageSelector_.selectedPage() == 0)
                {
                    pageSelector_.selectPageProgrammatically(1);
                    resized();
                }
                continuousControls_[tonetrace::product::kCorrectionResolutionIndex]->grabKeyboardFocus();
                return true;
            case 'F': openFind(); return true;
            case 'P': jumpExtreme(true); return true;
            case 'C': jumpExtreme(false); return true;
            case 'I': chooseExport(0); return true;
            case 'E': chooseExport(3); return true;
            case 'M': chooseImport(2); return true;
            case 'O': showOptionsDialog(); return true;
            case 'H': showKeyboardHelp(); return true;
        }
    }
    if (code == 'T' || code == 't' || code == juce::KeyPress::F2Key) { toggleTrace(); return true; }
    // Faders handle their own keys. Only the Trace control edits the inspected band.
    if (origin != &traceButton_ || !traceButton_.getToggleState()) return false;
    const auto index = static_cast<std::size_t>(juce::jlimit(0, processor_.bandCount() - 1, traceIndex_));
    const auto bands = processor_.bandDisplayState();
    if (index >= bands.finalDb.size()) return true;
    const double current = bands.finalDb[index];
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        traceIndex_ = juce::jlimit(0, processor_.bandCount() - 1, traceIndex_ + (code == juce::KeyPress::leftKey ? -1 : 1));
        if (pageSelector_.selectedPage() >= 2)
        {
            moveBandFocus(static_cast<std::size_t>(traceIndex_), 0);
            return true;
        }
        auditionBand(traceIndex_);
    }
    else
    {
        double desired = current;
        if (code == juce::KeyPress::upKey) desired += 1.0;
        else if (code == juce::KeyPress::downKey) desired -= 1.0;
        else if (code == juce::KeyPress::pageUpKey) desired += 6.0;
        else if (code == juce::KeyPress::pageDownKey) desired -= 6.0;
        else if (code == juce::KeyPress::homeKey) desired = bands.editRange(index).getEnd();
        else if (code == juce::KeyPress::endKey) desired = bands.editRange(index).getStart();
        else if (code == '0' || code == 'N' || code == 'n') desired = 0.0;
        else return false;
        if (!editBand(index, desired)) return true;
    }
    const double hz = processor_.bandFrequencyHz(static_cast<std::size_t>(traceIndex_));
    updateCurveReadout(hz, true, true);
    graphSurface_.setTraceFrequency(hz);
    repaint(controlsPanelBounds_);
    triggerAsyncUpdate();
    return true;
}

void ToneTraceEditor::createBandControls(int resolution, int oldResolution)
{
    bandControls_.clear();
    bandFrequencyLabels_.clear();
    bandValueLabels_.clear();
    lastResolution_ = resolution;
    traceIndex_ = oldResolution <= 1 ? resolution / 2
        : juce::jlimit(0, resolution - 1, juce::roundToInt(
            double(traceIndex_) * (resolution - 1) / (oldResolution - 1)));

    const auto grid = processor_.bandDisplayState();
    for (int i = 0; i < resolution; ++i)
    {
        const auto index = static_cast<std::size_t>(i);
        const auto hz = index < grid.frequenciesHz.size() ? grid.frequenciesHz[index] : 0.0;
        auto slider = std::make_unique<ToneTraceBandSlider>(index, hz);
        slider->setColour(juce::Slider::backgroundColourId, tonetrace::ui::colour::grid);
        slider->setColour(juce::Slider::trackColourId, tonetrace::ui::colour::accent);
        slider->setColour(juce::Slider::thumbColourId, tonetrace::ui::colour::accentStrong);
        slider->onUserValueChanged = [this](std::size_t band, double value) { editBand(band, value); };
        slider->onNeutralize = [this](std::size_t band) { editBand(band, 0.0); };
        slider->onRequestExactEntry = [this](std::size_t band) { beginBandExactEntry(band); };
        slider->onFocus = [this](std::size_t band)
        {
            traceIndex_ = static_cast<int>(band);
            refreshTrace();
            processor_.lastFocusedBandHz_ = bandControls_[band]->frequencyHz();
            if (!restoringBand_) auditionBand(traceIndex_);
        };
        slider->onBlur = [this]
        {
            auto* next = juce::Component::getCurrentlyFocusedComponent();
            if (isShowing() && next != nullptr && isParentOf(next)
                && dynamic_cast<ToneTraceBandSlider*>(next) == nullptr)
                processor_.lastFocusedBandHz_ = 0.0;
        };
        slider->onNavigate = [this](std::size_t band, int delta) { moveBandFocus(band, delta); };
        slider->onToggleTrace = [this] { toggleTrace(); };
        slider->addKeyListener(this);
        slider->setExplicitFocusOrder(200 + i);
        addAndMakeVisible(*slider);
        bandControls_.push_back(std::move(slider));

        auto frequencyLabel = std::make_unique<juce::Label>();
        configureDecorativeLabel(*frequencyLabel, false);
        frequencyLabel->setBorderSize({});
        frequencyLabel->setMinimumHorizontalScale(0.65f);
        frequencyLabel->setJustificationType(juce::Justification::centred);
        addAndMakeVisible(*frequencyLabel);
        bandFrequencyLabels_.push_back(std::move(frequencyLabel));

        auto valueLabel = std::make_unique<SliderValueLabel>(
            [this, i] { beginBandExactEntry(static_cast<std::size_t>(i)); });
        valueLabel->setBorderSize({});
        valueLabel->setFont(tonetrace::ui::type::value());
        valueLabel->setMinimumHorizontalScale(0.65f);
        valueLabel->setJustificationType(juce::Justification::centred);
        addAndMakeVisible(*valueLabel);
        bandValueLabels_.push_back(std::move(valueLabel));
    }
}

bool ToneTraceEditor::rebuildViewPages(bool preserveFocus)
{
    const int resolution = processor_.bandCount();
    if (resolution == lastResolution_) return false;
    const bool cancelDraft = bandExactTarget_ && exactEditor_;
    std::size_t focusedBand = cancelDraft ? bandExactTarget_->bandIndex() : 0;
    const int oldResolution = lastResolution_;
    bool hadBandFocus = cancelDraft && exactEditor_->hasKeyboardFocus(true);
    if (cancelDraft) closeExactEditor();
    if (preserveFocus && !cancelDraft)
        for (const auto& band : bandControls_)
            if (band->hasKeyboardFocus(true)) { focusedBand = band->bandIndex(); hadBandFocus = true; break; }

    bandPageSizes_ = tonetrace::ui::toneTraceBandPageSizes(resolution);
    bandPageCount_ = static_cast<int>(bandPageSizes_.size());
    createBandControls(resolution, oldResolution);

    const int oldSelected = juce::jmax(0, pageSelector_.selectedPage());
    int selectedPage = juce::jmin(oldSelected, 1 + bandPageCount_);
    std::size_t remappedBand = focusedBand;
    const bool keepTraceVisible = traceButton_.getToggleState() && oldSelected >= 2;
    if ((hadBandFocus || keepTraceVisible) && !bandControls_.empty())
    {
        if (oldResolution == 1) remappedBand = static_cast<std::size_t>(resolution / 2);
        if (oldResolution > 1 && resolution > 1)
            remappedBand = static_cast<std::size_t>(std::lround(
                static_cast<double>(focusedBand) * static_cast<double>(resolution - 1)
                / static_cast<double>(oldResolution - 1)));
        remappedBand = std::min(remappedBand, bandControls_.size() - 1);
        if (!hadBandFocus) remappedBand = static_cast<std::size_t>(traceIndex_);

        int firstBand = 0;
        for (int page = 0; page < bandPageCount_; ++page)
        {
            const int count = bandPageSizes_[static_cast<std::size_t>(page)];
            if (static_cast<int>(remappedBand) >= firstBand
                && static_cast<int>(remappedBand) < firstBand + count)
            {
                selectedPage = 2 + page;
                break;
            }
            firstBand += count;
        }
    }

    std::vector<juce::String> pageNames { "Capture and transfer", "Correction controls" };
    int first = 1;
    for (int page = 0; page < bandPageCount_; ++page)
    {
        const int count = bandPageSizes_[static_cast<std::size_t>(page)];
        const int last = first + count - 1;
        pageNames.push_back("Bands " + juce::String(first) + "–" + juce::String(last));
        first = last + 1;
    }
    pageSelector_.setPages(pageNames, selectedPage);
    refreshTrace();
    for (auto* child : getChildren()) child->addKeyListener(this);
    // setPages dispatches handlePageChanged, which refreshes the visible bands.
    if (traceButton_.getToggleState() && solo_.getToggleState() && !hadBandFocus)
        selectSolo(traceIndex_, 1);
    else if (solo_.getToggleState() && selectedPage >= 2 && !hadBandFocus)
        requestBandPageSweep(selectedPage);
    if (hadBandFocus && !bandControls_.empty())
        bandControls_[remappedBand]->grabKeyboardFocus();
    if (cancelDraft)
    {
        announceTransferResult("Band layout changed. Exact entry cancelled. Previous value kept.", true);
        refreshTrace();
    }
    return true;
}

void ToneTraceEditor::updateBandControls()
{
    const auto bands = processor_.bandDisplayState();
    const auto limit = juce::String(bands.limitDb, 3).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
    bool extended = false;
    const auto count = std::min({ bandControls_.size(), bands.frequenciesHz.size(), bands.finalDb.size() });
    for (std::size_t i = 0; i < count; ++i)
    {
        auto& slider = *bandControls_[i];
        if (!slider.isVisible() && &slider != bandExactTarget_) continue;
        const double frequencyHz = bands.frequenciesHz[i];
        const auto range = bands.editRange(i);
        extended |= range.getStart() < -bands.limitDb - 0.0005 || range.getEnd() > bands.limitDb + 0.0005;
        slider.setBandIdentity(i, frequencyHz, range, bands.limitDb);
        slider.setFromProcessor(bands.finalDb[i]);
        if (&slider == bandExactTarget_) syncExactValue(slider.formatValue(bands.finalDb[i]));
        const auto frequencyText = bands.frequencyText(i);
        const bool outside = bands.outsideRange(frequencyHz);
        slider.setFrequencyText(frequencyText, outside);
        // Compact the visible unit only. The accessible name keeps the
        // full frequency and unit even on the narrowest ten-band page.
        const auto label = frequencyText.replace(" kHz", "k").replace(" Hz", "");
        bandFrequencyLabels_[i]->setText(label, juce::dontSendNotification);
        bandValueLabels_[i]->setText(outside ? juce::String("Outside") : slider.formatValue(bands.finalDb[i]).upToLastOccurrenceOf(" dB", false, false),
                                     juce::dontSendNotification);
    }
    bandHeading_.setText("Frequency (Hz)    |    Gain (dB)    |    Range " + juce::String::charToString(0x00b1) + limit + " dB"
        + (extended ? "    |    Amber marks an extended limit" : ""), juce::dontSendNotification);
}

void ToneTraceEditor::auditionBand(int index)
{
    if (solo_.getToggleState()) selectSolo(index, 1);
    else
    {
        const auto band = static_cast<std::size_t>(index);
        processor_.requestNavigationTone(processor_.bandFrequencyHz(band));
    }
}

void ToneTraceEditor::selectSolo(int first, int count)
{
    if (lock_.getToggleState())
    {
        unlockTarget_ = count == 1 ? UnlockTarget::band : UnlockTarget::page;
        return;
    }
    const auto total = processor_.bandCount();
    if (total <= 0) return;
    tonetrace::monitor::Selection selection;
    if (solo_.getToggleState())
    {
        selection.first = std::clamp(first, 0, total - 1);
        selection.count = std::clamp(count, 1, total - selection.first);
        const auto [low, high] = processor_.bandFrequencyRangeHz();
        const auto [a, b] = tonetrace::ui::toneTraceBandPageSweepEdges(total, selection.first, selection.count, low, high);
        selection.range = { float(a), float(b) };
    }
    processor_.setSoloSelection(selection);
    syncSolo();
}

juce::String ToneTraceEditor::soloMessage() const
{
    const auto r = displayedSolo_.range;
    if (!r.active()) return "Solo off.";
    return juce::String(displayedSolo_.locked ? "Solo locked, " : "Solo on, ")
        + juce::String(r.low, 1) + " to " + juce::String(r.high, 1) + " Hz. "
        + (processor_.toggleValue(tonetrace::product::kBypassIndex) ? "Currently bypassed." : soloWarning);
}

void ToneTraceEditor::syncSolo()
{
    const auto selection = processor_.soloSelection();
    if (selection == displayedSolo_) return;
    const bool restored = selection.range.active() && !solo_.getToggleState();
    if (!selection.locked) unlockTarget_ = UnlockTarget::held;
    displayedSolo_ = selection;
    const auto r = selection.range;
    solo_.setToggleState(r.active(), juce::dontSendNotification);
    lock_.setEnabled(r.active());
    lock_.setToggleState(selection.locked, juce::dontSendNotification);
    graphSurface_.setSolo(r.low, r.high);
    const auto label = juce::String(selection.locked ? "Locked " : "Solo ")
        + juce::String(r.low, 1) + " to " + juce::String(r.high, 1) + " Hz";
    updateStatusField(true);
    subtitle_.setColour(juce::Label::textColourId, r.active() ? tonetrace::ui::colour::warning : tonetrace::ui::colour::mutedText);
    solo_.setDescription((r.active() ? label + "." : juce::String(soloDescription))
                         + " " + soloWarning + " Switch off for the full mix. Shortcut S.");
    solo_.setHelpText(solo_.getDescription());
    solo_.setTooltip(solo_.getDescription());
    if (restored && isShowing() && getPeer() && !restoreQueued_)
        queueSpeech(soloMessage(), false);
}

void ToneTraceEditor::handlePageChanged(int pageIndex, bool userInitiated)
{
    updatePageVisibility();
    if (pageIndex >= 2) updateBandControls();
    if (userInitiated || pageIndex != errorPage_) clearExactEntryError();
    updateStatusField();
    repaint();
    if (userInitiated && pageIndex >= 2)
    {
        if (traceButton_.getToggleState())
        {
            traceIndex_ = 0;
            for (int i = 0; i < pageIndex - 2; ++i)
                traceIndex_ += bandPageSizes_[static_cast<std::size_t>(i)];
            refreshTrace();
            auditionBand(traceIndex_);
        }
        else requestBandPageSweep(pageIndex);
    }
    if (userInitiated) resized();
}

void ToneTraceEditor::requestBandPageSweep(int pageIndex)
{
    const int selected = pageIndex - 2;
    if (selected < 0 || selected >= bandPageCount_) return;

    int firstBand = 0;
    for (int page = 0; page < selected; ++page)
        firstBand += bandPageSizes_[static_cast<std::size_t>(page)];
    const int count = bandPageSizes_[static_cast<std::size_t>(selected)];
    if (count <= 0) return;

    const int lastBand = firstBand + count - 1;
    const int totalBands = processor_.bandCount();
    if (firstBand < 0 || lastBand >= totalBands) return;

    if (solo_.getToggleState()) { selectSolo(firstBand, count); return; }
    const auto [rangeLow, rangeHigh] = processor_.bandFrequencyRangeHz();
    const auto [lowEdge, highEdge] = tonetrace::ui::toneTraceBandPageSweepEdges(
        totalBands, firstBand, count, rangeLow, rangeHigh);
    if (lowEdge <= 0.0 || highEdge <= lowEdge) return;
    processor_.requestNavigationSweep(lowEdge, highEdge, count, 1200.0);
}

void ToneTraceEditor::updatePageVisibility()
{
    const int pageIndex = juce::jmax(0, pageSelector_.selectedPage());
    const bool capturePage = pageIndex == 0;
    const bool correctionPage = pageIndex == 1;
    const bool bandPage = pageIndex >= 2;

    graphSurface_.setVisible(true);
    curveDescription_.setVisible(capturePage);
    curveDescriptionLabel_.setVisible(capturePage);
    copyDescriptionButton_.setVisible(capturePage);
    controlsHeading_.setVisible(capturePage);
    selectModeButton_.setVisible(capturePage);
    matchModeLabel_.setVisible(capturePage); matchModeControl_->setVisible(capturePage);
    outputHeading_.setVisible(correctionPage);
    transferHeading_.setVisible(capturePage);
    exportButton_.setVisible(capturePage);
    importButton_.setVisible(capturePage);

    for (std::size_t i = 0; i < continuousControls_.size(); ++i)
    {
        const bool resolutionOnBandPage = bandPage
            && i == tonetrace::product::kCorrectionResolutionIndex;
        const bool visible = (correctionPage && i != tonetrace::product::kConfidenceToneVolumeIndex)
            || resolutionOnBandPage;
        continuousLabels_[i]->setVisible(visible);
        continuousValueLabels_[i]->setVisible(visible);
        continuousControls_[i]->setVisible(visible && continuousControls_[i].get() != exactTarget_);
    }
    for (std::size_t i = 0; i < toggleControls_.size(); ++i)
        toggleControls_[i]->setVisible(i == tonetrace::product::kBypassIndex
            || (correctionPage && i != tonetrace::product::kToneNotificationsIndex));

    bandHeading_.setVisible(bandPage);
    int pageStart = 0;
    int pageCount = 0;
    if (bandPage)
    {
        const int selected = pageIndex - 2;
        for (int p = 0; p < selected && p < bandPageCount_; ++p) pageStart += bandPageSizes_[static_cast<std::size_t>(p)];
        if (selected >= 0 && selected < bandPageCount_) pageCount = bandPageSizes_[static_cast<std::size_t>(selected)];
    }
    bool exactBandVisible = false;
    for (std::size_t i = 0; i < bandControls_.size(); ++i)
    {
        const bool visible = bandPage && static_cast<int>(i) >= pageStart && static_cast<int>(i) < pageStart + pageCount;
        if (bandControls_[i].get() == bandExactTarget_) exactBandVisible = visible;
        bandControls_[i]->setVisible(visible && bandControls_[i].get() != bandExactTarget_);
        bandFrequencyLabels_[i]->setVisible(visible);
        bandValueLabels_[i]->setVisible(visible);
    }

    if (exactEditor_ != nullptr)
    {
        // The exact-entry editor is an overlay for one control. It must follow
        // that control's page rather than stay visible over an unrelated page.
        bool showExact = false;
        if (exactTarget_ != nullptr)
        {
            for (std::size_t i = 0; i < continuousControls_.size(); ++i)
                if (continuousControls_[i].get() == exactTarget_)
                    showExact = correctionPage
                        || (bandPage
                            && i == tonetrace::product::kCorrectionResolutionIndex);
        }
        else if (bandExactTarget_ != nullptr)
            showExact = exactBandVisible;
        exactEditor_->setVisible(showExact);
    }
}

void ToneTraceEditor::announceTransferResult(const juce::String& text, bool error)
{
    if (text.isEmpty()) return;
    // The released editor put transfer results in its visible readout as well
    // as announcing them to the accessibility API.  Keeping the message only
    // in an announcement made successful menu actions appear to do nothing
    // when a host had no active screen reader.
    curveReadout_.setContent(text, false);
    queueSpeech(text, error);
}

void ToneTraceEditor::queueSpeech(const juce::String& text, bool error)
{
    // Let focus/name events settle before speaking the result. Rapid commands
    // replace stale messages and the timer is owned by this editor.
    if (isTimerRunning(speechTimer) && speechIsError_ && !error) return;
    pendingSpeech_ = text;
    speechIsError_ = error;
    startTimer(speechTimer, 130);
}

void ToneTraceEditor::timerCallback(int id)
{
    if (id == peakTimer)
    {
        advancePeakSearch();
        return;
    }
    stopTimer(speechTimer);
    tonetrace::platform::announce(*this, pendingSpeech_,
        speechIsError_ ? juce::AccessibilityHandler::AnnouncementPriority::high
              : juce::AccessibilityHandler::AnnouncementPriority::medium);
}


void ToneTraceEditor::showOptionsDialog()
{
    ToneTraceOptionsValues initial;
    initial.toneNotifications = processor_.toggleValue(tonetrace::product::kToneNotificationsIndex);
    initial.thresholds = processor_.peakThresholds();
    initial.confidenceToneVolumeDb = processor_.continuousValue(tonetrace::product::kConfidenceToneVolumeIndex);
    const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
    auto content = std::make_unique<ToneTraceOptionsComponent>(
        initial,
        [safe](const ToneTraceOptionsValues& values)
        {
            if (safe == nullptr) return;
            auto& processor = safe->processor_;

            const auto setToggle = [&processor](std::size_t index, bool value)
            {
                if (processor.toggleValue(index) == value) return;
                processor.beginToggleGesture(index);
                processor.setToggleFromUi(index, value);
                processor.endToggleGesture(index);
            };
            if (values.thresholdsEdited) processor.setPeakThresholds(values.thresholds);
            if (values.notificationsEdited)
                setToggle(tonetrace::product::kToneNotificationsIndex, values.toneNotifications);

            const auto toneIndex = tonetrace::product::kConfidenceToneVolumeIndex;
            if (values.volumeEdited && std::abs(processor.continuousValue(toneIndex) - values.confidenceToneVolumeDb) > 0.0005)
            {
                processor.beginContinuousGesture(toneIndex);
                processor.setContinuousFromUi(toneIndex, values.confidenceToneVolumeDb);
                processor.endContinuousGesture(toneIndex);
            }
        },
        [safe]
        {
            if (safe == nullptr) return;
            safe->processor_.setWorkflowFromUi(5);
            safe->processor_.setWorkflowFromUi(6);
        });

    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = "Tone Trace EQ Options";
    options.dialogBackgroundColour = tonetrace::ui::colour::background;
    auto* const optionsContent = content.get();
    options.content.setOwned(content.release());
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    options.useBottomRightCornerResizer = false;
    if (openEditorDialog(options))
    {
        activeOptions_ = optionsContent;
        optionsContent->focusInitialControl();
    }
}

void ToneTraceEditor::updateTransferAvailability()
{
    const auto [ref, target] = processor_.availableCaptures(graphSnapshot_.get());
    const auto note = !ref && !target ? "Reference and Target unavailable. Capture or import first."
                    : !ref ? "Reference unavailable. Capture or import a Reference."
                    : !target ? "Target unavailable. Capture or import a Target." : "";
    exportButton_.setDescription(juce::String("Export impulse response, captures or model. ") + note);
}

void ToneTraceEditor::showExportMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Export Impulse Response (WAV)...");
    const auto [ref, target] = processor_.availableCaptures(graphSnapshot_.get());
    menu.addItem(2, ref ? "Export Reference Curve (TTS)..." : "Reference unavailable - capture or import first", ref);
    menu.addItem(3, target ? "Export Target Curve (TTS)..." : "Target unavailable - capture or import first", target);
    menu.addSeparator();
    menu.addItem(4, "Export Correction Model (TTM)...");

    const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
    const auto options = juce::PopupMenu::Options()
        .withTargetComponent(&exportButton_)
        .withParentComponent(this)
        .withInitiallySelectedItem(1)
        .withMinimumWidth(exportButton_.getWidth())
        .withDeletionCheck(*this);
    menu.showMenuAsync(options,
        [safe](int result)
        {
            if (safe == nullptr) return;
            switch (result)
            {
                case 1: safe->chooseExport(0); break;
                case 2: safe->chooseExport(1); break;
                case 3: safe->chooseExport(2); break;
                case 4: safe->chooseExport(3); break;
                default: break;
            }
        });
}

static constexpr auto searchStarted = "Search started.";

void ToneTraceEditor::togglePeakSearch()
{
    if (search_) return advancePeakSearch(true);
    const int rate = processor_.captureSampleRate_.load();
    if (processor_.renderingOffline() || processor_.captureActive() || processor_.analysisBusy()
        || rate < 8000 || rate > 384000)
    {
        announceTransferResult("Analysis unavailable.", true);
        return;
    }
    searchEpoch_ = processor_.analysisEpoch_.load();
    searchMode_ = processor_.matchModeIndex();
    const double seconds = tonetrace::capture::highConfidenceSeconds(processor_.currentMatchMode());
    search_ = std::make_unique<tonetrace::analysis::PeakSearch>(rate,
        processor_.bandDisplayState().frequenciesHz, processor_.bandFrequencyRangeHz(), seconds, processor_.peakThresholds());
    idleTicks_ = 0;
    processor_.peakTap_.attach(search_->input);
    updateStatusField();
    startTimer(peakTimer, 50);
    announceTransferResult(searchStarted, false);
}

void ToneTraceEditor::stopPeakSearch()
{
    if (!search_) return;
    stopTimer(peakTimer);
    if (pendingSpeech_ == searchStarted) stopTimer(speechTimer);
    processor_.peakTap_.detach();
    search_.reset();
    graphSurface_.setInputSpectrum({});
}

void ToneTraceEditor::cancelPeakSearch()
{
    if (!search_) return;
    stopPeakSearch();
    updateStatusField();
    announceTransferResult("Search cancelled.", false);
}

void ToneTraceEditor::advancePeakSearch(bool finishNow)
{
    if (!search_) return;
    const auto finish = [this](const juce::String& text)
    {
        stopPeakSearch();
        updateStatusField();
        if (text.isNotEmpty()) announceTransferResult(text, false);
    };
    if (!processor_.peakTap_.active() || processor_.renderingOffline()
        || !isShowing() || processor_.captureActive() || processor_.analysisBusy()
        || searchMode_ != processor_.matchModeIndex()
        || processor_.bandCount() != static_cast<int>(search_->grid.size()))
    {
        finish(processor_.renderingOffline() || !isShowing() ? "" : "Search cancelled.");
        return;
    }
    if (search_->input.overrun.load())
    {
        finish("Search interrupted.");
        return;
    }
    if (!finishNow && !search_->advanceForTimer())
    {
        if (++idleTicks_ >= 200) finish("No input.");
        return;
    }
    idleTicks_ = 0;
    if (!finishNow && !search_->complete())
    {
        graphSurface_.setInputSpectrum(search_->spectrum());
        return;
    }
    // Freeze the buffer at the command boundary and let any in-flight copy finish.
    if (!processor_.peakTap_.detach()) return finish({});
    if (search_->input.overrun.load()) return finish("Search interrupted.");
    if (finishNow && !search_->finishEarly()) return finish("Too little audio.");
    if (processor_.renderingOffline() || searchEpoch_ != processor_.analysisEpoch_.load()
        || processor_.bandCount() != static_cast<int>(search_->grid.size()))
        return finish({});
    processor_.peakResults_ = { search_->sustainedPeaks(), 0, searchEpoch_ };
    finish({});
    if (!hasPeakResult()) return;
    if (processor_.peakResults_.frequencies.empty()) return repeatPeak();
    selectPeak(!finishNow);
}

void ToneTraceEditor::updatePeakMarker()
{
    const auto& results = processor_.peakResults_;
    const bool show = !search_ && hasPeakResult() && !results.frequencies.empty();
    graphSurface_.setLastPeak(show ? results.frequencies[results.selected] : 0.0);
}

bool ToneTraceEditor::hasPeakResult() const
{
    return processor_.peakResults_.epoch == processor_.analysisEpoch_.load();
}

juce::String ToneTraceEditor::peakText(const ToneTraceBandDisplayState& state, size_t band) const
{
    const auto& results = processor_.peakResults_;
    return juce::String(juce::roundToInt(results.frequencies[results.selected])) + " Hz, band " + juce::String(static_cast<int>(band + 1))
        + (state.outsideRange(state.frequenciesHz[band]) ? ". Out of range" : "");
}

juce::String ToneTraceEditor::currentPeakText() const
{
    if (search_) return "Searching.";
    if (!hasPeakResult()) return "No peak result.";
    const auto& results = processor_.peakResults_;
    if (results.frequencies.empty()) return "No sustained peak.";
    const auto state = processor_.bandDisplayState();
    return peakText(state, nearestBandIndex(state.frequenciesHz, results.frequencies[results.selected]));
}

void ToneTraceEditor::repeatPeak()
{
    announceTransferResult(currentPeakText(), false);
}

void ToneTraceEditor::browsePeak(PeakStep step)
{
    if (processor_.renderingOffline()) return;
    const auto& peaks = processor_.peakResults_.frequencies;
    auto& selected = processor_.peakResults_.selected;
    if (search_ || !hasPeakResult() || peaks.empty()) return repeatPeak();
    if (peaks.size() == 1) return selectPeak(false);
    if (step == PeakStep::weaker || step == PeakStep::stronger)
    {
        const auto delta = step == PeakStep::weaker ? 1 : peaks.size() - 1;
        selected = (selected + delta) % peaks.size();
    }
    else
    {
        const bool up = step == PeakStep::higher;
        const auto current = peaks[selected];
        // Rotate frequency order around the current peak, wrapping at either end.
        const auto key = [up, current](double hz)
        {
            return std::pair{ up ? hz <= current : hz >= current, up ? hz : -hz };
        };
        const auto next = std::min_element(peaks.begin(), peaks.end(),
            [&](double a, double b) { return key(a) < key(b); });
        selected = static_cast<size_t>(next - peaks.begin());
    }
    selectPeak(false);
}

void ToneTraceEditor::selectPeak(bool automatic)
{
    const auto& results = processor_.peakResults_;
    const auto peakHz = results.frequencies[results.selected];
    updatePeakMarker();
    const auto state = processor_.bandDisplayState();
    const auto index = nearestBandIndex(state.frequenciesHz, peakHz);
    const auto result = peakText(state, index);
    const auto solo = processor_.soloSelection();
    const bool blocked = exactEditor_ || isCurrentlyBlockedByAnotherModalComponent()
                      || (automatic && (frequency_.isVisible() || !hasKeyboardFocus(true)));
    if (solo.locked && !blocked) unlockTarget_ = UnlockTarget::peak;
    if (solo.locked || blocked)
    {
        announceTransferResult(solo.locked ? result + ". Band locked." : result, false);
        return;
    }
    if (frequency_.isVisible())
    {
        beforeFind_ = nullptr;
        setFindControlsVisible(false);
    }
    focusPeakBand(index);
    announceTransferResult(result, false);
}

void ToneTraceEditor::focusPeakBand(std::size_t index)
{
    // A selection is not a request for a navigation tone.
    const juce::ScopedValueSetter<bool> quiet(restoringBand_, true);
    traceIndex_ = static_cast<int>(index);
    moveBandFocus(index, 0);
    if (solo_.getToggleState()) selectSolo(traceIndex_, 1);
}

void ToneTraceEditor::showWorkflowMenu()
{
    using Phase = tonetrace::capture::WorkflowPhase;
    const auto phase = processor_.workflowPhase();
    const bool idle = !processor_.analysisBusy() && !search_ && !processor_.renderingOffline();
    const bool learn = idle && processor_.referenceReady();
    const bool correct = idle && phase == Phase::CapturingTarget && processor_.targetReady();
    const bool freeze = idle && phase == Phase::Preview && processor_.profileActive();
    const juce::StringArray names { "Learn Reference", "Learn Target", "Correct Target", "Freeze Correction" };
    const bool enabled[] { idle, learn, correct, freeze };
    const bool canSearch = search_ || (idle && !processor_.captureActive());
    const juce::String action = search_ ? "Finish search" : "Find sustained peak";
    const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
    const bool canRepeat = !search_ && hasPeakResult();
    const auto& peaks = processor_.peakResults_.frequencies;
    const bool browse = canRepeat && !peaks.empty() && !processor_.renderingOffline();
    const bool single = browse && peaks.size() == 1;
    const auto steps = single ? juce::StringArray{ "Go to peak (W)" }
                              : juce::StringArray{ "Weaker peak (W)", "Stronger peak (Shift+W)",
                                                   "Higher frequency (U)", "Lower frequency (Shift+U)" };
    // The asynchronous popup can outlive the editor. Keep its colours
    // with the completion callback, including when the host closes the UI.
    struct WorkflowMenuLook final : juce::LookAndFeel_V4
    {
        void preparePopupMenuWindow(juce::Component& window) override
        {
            // JUCE exposes popups as windows on Windows. Name the root before
            // focus arrives. Submenus share this look and have their own labels.
            if (isRoot) window.setTitle("Match and Analysis menu");
            isRoot = false;
        }
        bool isRoot = true;
    };
    auto colours = std::make_shared<WorkflowMenuLook>();
    colours->setColour(juce::PopupMenu::highlightedBackgroundColourId, tonetrace::ui::colour::accentStrong);
    colours->setColour(juce::PopupMenu::highlightedTextColourId, tonetrace::ui::colour::background);
    const auto finish = [safe, colours, wasSearching = search_ != nullptr](int command)
    {
        juce::ignoreUnused(colours);
        if (safe == nullptr) return;
        if (command >= 1 && command <= 4 && !safe->search_)
        {
            safe->processor_.setWorkflowFromUi(command);
            safe->updateStatusField();
            const auto status = static_cast<tonetrace::capture::Status>(safe->processor_.statusCode());
            const auto current = safe->processor_.workflowPhase();
            if (command == 1 && current == Phase::CapturingReference)
                safe->queueSpeech("Learning Reference.", false);
            else if (command == 2 && current == Phase::CapturingTarget)
                safe->queueSpeech("Learning Target.", false);
            else
                safe->queueSpeech(tonetrace::capture::statusText(status), false);
        }
        else if (command == 5 && wasSearching == (safe->search_ != nullptr))
        {
            safe->togglePeakSearch();
            return; // A completed search may have moved focus to a fader.
        }
        else if (command == 12 && safe->processor_.cancelCapture())
        {
            safe->updateStatusField();
            safe->queueSpeech("Capture cancelled.", false);
        }
        else if (command == 11 && wasSearching)
            safe->cancelPeakSearch();
        else if (command == 6)
            safe->repeatPeak();
        else if (command >= 7 && command <= 10)
        {
            safe->browsePeak(static_cast<PeakStep>(command - 7));
            return;
        }
        if (safe && safe->selectModeButton_.isShowing())
            safe->selectModeButton_.grabKeyboardFocus();
    };
    juce::PopupMenu menu, match, analysis;
    menu.setLookAndFeel(colours.get());
    for (int i = 0; i < names.size(); ++i)
        match.addItem(i + 1, names[i], enabled[i]);
    if (processor_.captureActive()) match.addItem(12, "Cancel Capture", idle);
    analysis.addItem(5, action + " (A)", canSearch);
    if (search_) analysis.addItem(11, "Cancel search (Esc)");
    analysis.addItem(6, "Last result (Shift+A)", canRepeat);
    for (int i = 0; i < steps.size(); ++i)
        analysis.addItem(7 + i, steps[i], browse);
    menu.addSubMenu("Match", match);
    menu.addSubMenu("Analysis", analysis);
    // Keep keyboard dispatch in the same editor peer as Import and Export.
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&selectModeButton_)
        .withParentComponent(this).withDeletionCheck(*this), finish);
    if (auto* root = juce::Component::getCurrentlyModalComponent(); root && isParentOf(root))
    {
        workflowRoot_ = root;
        root->addKeyListener(this);
    }
}

void ToneTraceEditor::showImportMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, "Import Reference Curve (TTS)...");
    menu.addItem(2, "Import Target Curve (TTS)...");
    menu.addSeparator();
    menu.addItem(3, "Import Correction Model (TTM)...");

    const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
    const auto options = juce::PopupMenu::Options()
        .withTargetComponent(&importButton_)
        .withParentComponent(this)
        .withInitiallySelectedItem(1)
        .withMinimumWidth(importButton_.getWidth())
        .withDeletionCheck(*this);
    menu.showMenuAsync(options,
        [safe](int result)
        {
            if (safe == nullptr) return;
            switch (result)
            {
                case 1: safe->chooseImport(0); break;
                case 2: safe->chooseImport(1); break;
                case 3: safe->chooseImport(2); break;
                default: break;
            }
        });
}

juce::MessageBoxOptions ToneTraceEditor::exportPrompt(bool model)
{
    if (model)
        return juce::MessageBoxOptions()
            .withIconType(juce::MessageBoxIconType::NoIcon)
            .withTitle("Include your edits in the correction model?")
            .withMessage("Include edits saves bands, strength, sharpness, gain, limits and range in a version 2 model. Tone Trace 1.3 and earlier and the current tonetrace-match command-line tool cannot open it.\n\nLearned only saves a compatible version 1 model without edits.")
            .withButton("Include edits").withButton("Learned only").withButton("Cancel")
            .withAssociatedComponent(this);
    return juce::MessageBoxOptions()
        .withIconType(juce::MessageBoxIconType::NoIcon)
        .withTitle("Export impulse response while solo is on?")
        .withMessage(subtitle_.getText() + "\n\nSoloed IR includes a bandpass filter. Frequencies outside this range will be attenuated. Full IR exports the entire correction without solo.")
        .withButton("Soloed IR").withButton("Full IR").withButton("Cancel")
        .withAssociatedComponent(this);
}

void ToneTraceEditor::chooseExport(int kind)
{
    if (kind == 0 || kind == 3)
    {
        if (const auto error = processor_.correctionExportError(); error.isNotEmpty())
        {
            announceTransferResult(error, true);
            return;
        }
    }
    if (kind == 3 && processor_.correctionHasEdits())
    {
        const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
        announceTransferResult("Export correction model. Include edits, learned only, or cancel.", false);
        juce::AlertWindow::showAsync(exportPrompt(true), [safe](int result)
            {
                if (safe != nullptr && (result == 1 || result == 2))
                {
                    if (!safe->processor_.profileActive())
                        safe->announceTransferResult("Correction changed. Choose the export again.", true);
                    else
                        safe->chooseExportAfterConfirmation(3, {}, result == 1, result == 2);
                }
                else if (safe != nullptr) safe->announceTransferResult("Model export cancelled.", false);
            });
        return;
    }
    if (kind != 0) { chooseExportAfterConfirmation(kind); return; }
    const auto range = processor_.soloSelection().range;
    if (!range.active()) { chooseImpulse({}); return; }
    const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
    announceTransferResult("Soloed impulse response includes a bandpass filter. " + juce::String(range.low, 1) + " to " + juce::String(range.high, 1) + " Hz. Soloed IR, Full IR, or Cancel.", false);
    juce::AlertWindow::showAsync(exportPrompt(false), [safe, range](int result)
        {
            if (safe != nullptr && (result == 1 || result == 2))
                safe->chooseImpulse(result == 1 ? range : tonetrace::monitor::Range{});
            else if (safe != nullptr) safe->announceTransferResult("Impulse response export cancelled.", false);
        });
}

void ToneTraceEditor::chooseImpulse(tonetrace::monitor::Range range)
{
    if (!processor_.profileActive())
    {
        const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
        juce::NativeMessageBox::showOkCancelBox(
            juce::MessageBoxIconType::WarningIcon,
            "No learned match is available. Export the impulse response of the manually created curve?",
            "No learned match is available. Tone Trace will export an impulse response of the manually created curve that is currently active.\n\nContinue?",
            this,
            juce::ModalCallbackFunction::create([safe, range](int result)
            {
                if (safe != nullptr && result == 1)
                {
                    if (safe->processor_.profileActive())
                        safe->announceTransferResult("Correction changed. Choose the export again.", true);
                    else
                        safe->chooseExportAfterConfirmation(0, range);
                }
                else if (safe != nullptr) safe->announceTransferResult("Impulse response export cancelled.", false);
            }));
        return;
    }

    chooseExportAfterConfirmation(0, range);
}

void ToneTraceEditor::chooseExportAfterConfirmation(int kind, tonetrace::monitor::Range range, bool withEdits, bool learnedOnly)
{
    if (fileChooser_ != nullptr)
    {
        announceTransferResult("A Tone Trace file chooser is already open.", true);
        return;
    }

    const bool learned = processor_.profileActive();
    if ((kind == 0 || kind == 3) && !learnedOnly)
    {
        if (const auto error = processor_.correctionExportError(); error.isNotEmpty())
        {
            announceTransferResult(error, true);
            return;
        }
    }
    juce::String extension = kind == 0 ? "*.wav" : (kind == 3 ? "*.ttm" : "*.tts");
    juce::String defaultName = kind == 0 ? "ToneTrace-IR.wav" : kind == 1 ? "ToneTrace-Reference.tts" : kind == 2 ? "ToneTrace-Target.tts" : "ToneTrace-Model.ttm";
    if (range.active()) defaultName = "ToneTrace-Solo-IR.wav";
    announceTransferResult(kind == 0 ? "Export impulse response. Choose a destination."
                                    : kind == 3 ? "Export correction model. Choose a destination."
                                                : "Export spectrum. Choose a destination.", false);
    fileChooser_ = std::make_unique<juce::FileChooser>("Export from Tone Trace", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(defaultName), extension);
    const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe, kind, range, withEdits, learnedOnly, learned](const juce::FileChooser& chooser)
        {
            if (safe == nullptr) return;
            auto file = chooser.getResult();
            if (file == juce::File{}) { safe->fileChooser_.reset(); safe->announceTransferResult("File selection cancelled.", false); return; }
            if (file.getFileExtension().isEmpty())
                file = file.withFileExtension(kind == 0 ? ".wav" : (kind == 3 ? ".ttm" : ".tts"));
            try
            {
                if ((kind == 0 || kind == 3) && learned != safe->processor_.profileActive())
                    throw std::runtime_error("Correction changed. Choose the export again.");
                if (kind == 0)
                {
                    juce::String error;
                    auto audio = safe->processor_.exportableImpulseResponse(&error, range);
                    if (!audio.has_value())
                    {
                        safe->fileChooser_.reset();
                        safe->announceTransferResult(error.isNotEmpty() ? error : "No correction curve is available to export yet.", true);
                        return;
                    }
                    tonetrace::writeFloatWav(toneTraceFilesystemPath(file), *audio);
                }
                else if (kind == 1)
                {
                    const auto capture = safe->processor_.exportableReference();
                    if (!capture.has_value()) throw std::runtime_error("No original Reference capture is available. A correction model does not contain the original spectra. Capture or import a Reference first.");
                    tonetrace::saveSpectrumCapture(toneTraceFilesystemPath(file), *capture);
                }
                else if (kind == 2)
                {
                    const auto capture = safe->processor_.exportableTarget();
                    if (!capture.has_value()) throw std::runtime_error("No original Target capture is available. A correction model does not contain the original spectra. Capture or import a Target first.");
                    tonetrace::saveSpectrumCapture(toneTraceFilesystemPath(file), *capture);
                }
                else
                {
                    if (!learnedOnly)
                    {
                        if (const auto error = safe->processor_.correctionExportError(); error.isNotEmpty())
                        {
                            safe->fileChooser_.reset();
                            safe->announceTransferResult(error, true);
                            return;
                        }
                        if (learned && !withEdits && safe->processor_.correctionHasEdits())
                            throw std::runtime_error("Edits changed. Choose whether to include them again.");
                    }
                    const auto model = safe->processor_.exportableModel(withEdits);
                    if (!model.has_value()) throw std::runtime_error("No manual EQ or learned correction is available.");
                    if (learned == (model->edits && model->edits->manualOnly))
                        throw std::runtime_error("Correction changed. Choose the export again.");
                    tonetrace::jucebridge::saveModelFile(toneTraceFilesystemPath(file), *model);
                    if (model->edits && model->edits->manualOnly)
                    {
                        safe->announceTransferResult("Manual EQ exported.", false);
                        safe->fileChooser_.reset();
                        return;
                    }
                }
                static constexpr const char* completed[] {
                    "Impulse response exported.",
                    "Reference curve exported.",
                    "Target curve exported.",
                    "Correction model exported."
                };
                safe->announceTransferResult(withEdits ? "Correction model with edits exported." : range.active() ? "Soloed impulse response exported." : completed[juce::jlimit(0, 3, kind)], false);
            }
            catch (const std::exception& e) { safe->announceTransferResult("Export failed: " + juce::String::fromUTF8(e.what()), true); }
            safe->fileChooser_.reset();
        });
}

void ToneTraceEditor::chooseImport(int kind)
{
    if (fileChooser_ != nullptr)
    {
        announceTransferResult("A Tone Trace file chooser is already open.", true);
        return;
    }

    const juce::String extension = kind == 2 ? "*.ttm" : "*.tts";
    announceTransferResult(kind == 2 ? "Import correction model. Choose a file." : "Import spectrum. Choose a file.", false);
    fileChooser_ = std::make_unique<juce::FileChooser>("Import into Tone Trace", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), extension);
    const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe, kind](const juce::FileChooser& chooser)
        {
            if (safe == nullptr) return;
            const auto file = chooser.getResult();
            if (file == juce::File{}) { safe->fileChooser_.reset(); safe->announceTransferResult("File selection cancelled.", false); return; }
            try
            {
                ToneTraceTransferResult result;
                bool hasEdits = false, manual = false;
                if (kind == 0) result = safe->processor_.importReference(tonetrace::loadSpectrumCapture(toneTraceFilesystemPath(file)));
                else if (kind == 1) result = safe->processor_.importTarget(tonetrace::loadSpectrumCapture(toneTraceFilesystemPath(file)));
                else
                {
                    const auto model = tonetrace::jucebridge::loadModelFile(toneTraceFilesystemPath(file));
                    hasEdits = model.edits.has_value();
                    manual = hasEdits && model.edits->manualOnly;
                    result = safe->processor_.importModel(model.model, hasEdits ? &*model.edits : nullptr);
                }
                if (!result.ok) safe->announceTransferResult("Import failed: " + result.message, true);
                else
                {
                    static constexpr const char* completed[] {
                        "Reference curve imported. Capture or import the target.",
                        "Target curve imported.",
                        "Correction model imported."
                    };
                    auto message = juce::String(manual ? "Manual EQ imported." : hasEdits ? "Correction model imported with its edits."
                                                         : completed[juce::jlimit(0, 2, kind)]);
                    if (kind == 2 && !manual) message << " Original Reference and Target unavailable.";
                    if (!result.message.isEmpty()) message << " " << result.message;
                    safe->announceTransferResult(message, false);
                }
                safe->triggerAsyncUpdate();
            }
            catch (const std::exception& e) { safe->announceTransferResult("Import failed: " + juce::String::fromUTF8(e.what()), true); }
            safe->fileChooser_.reset();
        });
}

#if defined(TONETRACE_VISUAL_SNAPSHOT_BUILD)
std::unique_ptr<juce::Component> ToneTraceEditor::snapshotDialog(int kind)
{
    if (kind == 0) return std::make_unique<KeyboardHelp>();
    const auto options = exportPrompt(kind == 1);
    return std::unique_ptr<juce::Component>(getLookAndFeel().createAlertWindow(
        options.getTitle(), options.getMessage(), options.getButtonText(0), options.getButtonText(1),
        options.getButtonText(2), options.getIconType(), 3, this));
}

bool ToneTraceEditor::snapshotLock()
{
    const auto held = displayedSolo_.range;
    if (!keyPressed(juce::KeyPress('L'))) return false;
    auditionBand(1);
    requestBandPageSweep(3);
    return lock_.getToggleState() && held.active() && held == displayedSolo_.range;
}

void ToneTraceEditor::setSnapshotPage(int pageId)
{
    const int count = getSnapshotPageCount();
    pageSelector_.selectPageProgrammatically(juce::jlimit(1, juce::jmax(1, count), pageId) - 1);
    resized();
}

void ToneTraceEditor::setSnapshotInvalidEntry()
{
    beginExactEntry(*continuousControls_[tonetrace::product::kCorrectionGainIndex]);
    exactEditor_->setText("invalid", false);
    finishExactEntry(true, false);
}

int ToneTraceEditor::getSnapshotPageCount() const noexcept
{
    return juce::jmax(1, pageSelector_.pageCount());
}

std::unique_ptr<juce::Component> ToneTraceEditor::createOptionsSnapshotComponent()
{
    ToneTraceOptionsValues initial;
    initial.toneNotifications = processor_.toggleValue(tonetrace::product::kToneNotificationsIndex);
    initial.thresholds = processor_.peakThresholds();
    initial.confidenceToneVolumeDb = processor_.continuousValue(tonetrace::product::kConfidenceToneVolumeIndex);
    return std::make_unique<ToneTraceOptionsComponent>(initial, [](const ToneTraceOptionsValues&) {}, [] {});
}
#endif

bool ToneTraceEditor::keyPressed(const juce::KeyPress& key)
{
    if (keyPressed(key, this)) return true;
    const auto modifiers = key.getModifiers();
    if (!exactEditor_ && !isCurrentlyBlockedByAnotherModalComponent()
        && key.getKeyCode() == juce::KeyPress::tabKey && modifiers.isCtrlDown()
        && !modifiers.isAltDown())
        return pageSelector_.selectRelativeFromUser(modifiers.isShiftDown() ? -1 : 1);

    return juce::AudioProcessorEditor::keyPressed(key);
}

void ToneTraceEditor::paint(juce::Graphics& g)
{
    using namespace tonetrace::ui;
    g.fillAll(colour::background);

    g.setColour(colour::panel);
    g.fillRoundedRectangle(controlsPanelBounds_.toFloat(), spacing::cornerRadius);
    g.setColour(colour::border);
    g.drawRoundedRectangle(controlsPanelBounds_.toFloat().reduced(0.5f), spacing::cornerRadius, 1.0f);

    if (pageSelector_.selectedPage() == 1)
    {
        const auto title = outputHeading_.getBounds();
        g.setColour(colour::border);
        g.drawHorizontalLine(title.getCentreY(), float(title.getX() + 72), float(title.getRight()));
    }
    const auto index = static_cast<std::size_t>(traceIndex_);
    if (traceButton_.getToggleState() && index < bandFrequencyLabels_.size()
        && bandFrequencyLabels_[index]->isVisible())
    {
        const auto column = bandFrequencyLabels_[index]->getBounds()
            .getUnion(bandValueLabels_[index]->getBounds()).toFloat();
        g.setColour(colour::accent.withAlpha(0.14f));
        g.fillRoundedRectangle(column, 5.0f);
        g.setColour(colour::accentStrong);
        g.drawRoundedRectangle(column.reduced(0.6f), 5.0f, 1.2f);
        g.fillRoundedRectangle(column.withHeight(3).reduced(8, 0), 1.5f);
    }
}

void ToneTraceEditor::paintOverChildren(juce::Graphics& g)
{
    if (!selectModeButton_.isVisible()) return;
    const auto bounds = selectModeButton_.getBounds().toFloat();
    const auto x = bounds.getRight() - 20.0f;
    const auto y = bounds.getCentreY();
    g.setColour(tonetrace::ui::colour::background);
    g.drawLine(x - 5, y - 2, x, y + 3, 2);
    g.drawLine(x, y + 3, x + 5, y - 2, 2);
}

void ToneTraceEditor::resized()
{
    using namespace tonetrace::ui;

    auto area = getLocalBounds().reduced(spacing::outer);
    // The task panel follows its page selector. Inspection and monitoring
    // remain in fixed positions below it, including while Find is open.
    auto title = area.removeFromTop(32);
    heading_.setBounds(title.removeFromLeft(210));
    subtitle_.setBounds(title);
    area.removeFromTop(4);
    pageSelector_.setBounds(area.removeFromTop(32));
    area.removeFromTop(6);

    auto monitor = area.removeFromBottom(30);
    solo_.setBounds(monitor.removeFromLeft(184));
    lock_.setBounds(monitor.removeFromLeft(105));
    toggleControls_[tonetrace::product::kBypassIndex]->setBounds(monitor.removeFromLeft(94));
    help_.setBounds(monitor.removeFromRight(86));
    monitor.removeFromRight(6);
    optionsButton_.setBounds(monitor.removeFromRight(102));
    area.removeFromBottom(6);

    auto tools = area.removeFromBottom(28);
    traceButton_.setBounds(tools.removeFromLeft(132));
    auto search = tools;
    cancelFind_.setBounds(search.removeFromRight(80));
    search.removeFromRight(6);
    inspect_.setBounds(search.removeFromRight(86));
    search.removeFromRight(6);
    go_.setBounds(search.removeFromRight(62));
    search.removeFromRight(6);
    frequency_.setBounds(search);
    const int toolWidth = (tools.getWidth() - 12) / 3;
    find_.setBounds(tools.removeFromLeft(toolWidth));
    tools.removeFromLeft(6);
    boost_.setBounds(tools.removeFromLeft(toolWidth));
    tools.removeFromLeft(6);
    cut_.setBounds(tools);
    area.removeFromBottom(4);
    curveReadout_.setBounds(area.removeFromBottom(36));
    area.removeFromBottom(6);

    const bool compact = getHeight() < 740;
    const int rowHeight = compact ? 28 : 34;
    const int rowGap = 4;
    const int pageIndex = juce::jmax(0, pageSelector_.selectedPage());
    const bool compactCorrection = compact && pageIndex == 1;
    const bool dense = !compact && (pageIndex == 1 || exactEntryError_.isVisible());
    const int panelHeight = std::clamp(area.getHeight() * 2 / 3, dense ? 340 : 308,
                                       pageIndex == 0 ? 394 : 440);
    controlsPanelBounds_ = area.removeFromTop(panelHeight);
    area.removeFromTop(6);
    graphPanelBounds_ = area;
    graphSurface_.setBounds(graphPanelBounds_);

    auto controls = controlsPanelBounds_.reduced(spacing::panelInset, compact && !dense ? 8 : spacing::panelInset);
    errorSpaceReserved_ = exactEntryError_.isVisible();
    if (errorSpaceReserved_)
    {
        exactEntryError_.setBounds(controls.removeFromTop(compact ? 26 : 34));
        controls.removeFromTop(4);
    }

    if (pageIndex != 0)
    {
        // Keep the Solo warning and a pending-correction notice readable together.
        const int lines = !compactCorrection && controls.getWidth() < 900 ? 4 : 3;
        auto status = controls.removeFromBottom(8 + lines * 13);
        statusLabel_.setBounds(status.removeFromLeft(145));
        statusField_.setBounds(status);
        controls.removeFromBottom(rowGap);
    }

    if (pageIndex == 0)
    {
        controlsHeading_.setBounds(controls.removeFromTop(24));
        controls.removeFromTop(rowGap);
        selectModeButton_.setBounds(controls.removeFromTop(rowHeight));
        controls.removeFromTop(rowGap);
        auto row = controls.removeFromTop(rowHeight);
        matchModeLabel_.setBounds(row.removeFromLeft(spacing::labelWidth));
        row.removeFromLeft(rowGap);
        matchModeControl_->setBounds(row);
        controls.removeFromTop(rowGap);
        transferHeading_.setBounds(controls.removeFromTop(22));
        controls.removeFromTop(4);
        row = controls.removeFromTop(rowHeight);
        auto exportArea = row.removeFromLeft((row.getWidth() - rowGap) / 2);
        row.removeFromLeft(rowGap);
        exportButton_.setBounds(exportArea);
        importButton_.setBounds(row);
        controls.removeFromTop(rowGap);
        auto labels = controls.removeFromTop(22);
        statusLabel_.setBounds(labels.removeFromLeft((labels.getWidth() - rowGap) / 2));
        labels.removeFromLeft(rowGap);
        curveDescriptionLabel_.setBounds(labels);
        controls.removeFromTop(4);
        statusField_.setBounds(controls.removeFromLeft((controls.getWidth() - rowGap) / 2));
        controls.removeFromLeft(rowGap);
        copyDescriptionButton_.setBounds(controls.removeFromBottom(28));
        controls.removeFromBottom(4);
        curveDescription_.setBounds(controls);
    }
    else if (pageIndex == 1)
    {
        using namespace tonetrace::product;
        // On short screens keep each switch beside its related slider.
        // The Tab order stays Maximum, Full Range and Guard, Ceiling.
        const int height = std::min(rowHeight + 2, (controls.getHeight() - 22) / (compactCorrection ? 8 : 10));
        for (const auto index : correctionOrder)
        {
            if (index == kCorrectionGainIndex)
                outputHeading_.setBounds(controls.removeFromTop(22));
            auto row = controls.removeFromTop(height);
            if (compactCorrection && index == kEmergencyClipGuardIndex)
                toggleControls_[kGuardEnabledIndex]->setBounds(row.removeFromLeft(222));
            continuousLabels_[index]->setBounds(row.removeFromLeft(compactCorrection ? 180 : 240));
            if (compactCorrection && index == kMaximumCorrectionIndex)
                toggleControls_[kFullCorrectionRangeIndex]->setBounds(row.removeFromRight(205).withTrimmedLeft(10));
            continuousValueLabels_[index]->setBounds(row.removeFromRight(compactCorrection ? 98 : spacing::valueWidth));
            row.reduce(rowGap, 0);
            continuousControls_[index]->setBounds(row);
            if (exactTarget_ == continuousControls_[index].get() && exactEditor_)
                exactEditor_->setBounds(row.reduced(1));
            if (!compactCorrection && index == kMaximumCorrectionIndex)
                toggleControls_[kFullCorrectionRangeIndex]->setBounds(controls.removeFromTop(height));
            if (!compactCorrection && index == kCorrectionGainIndex)
                toggleControls_[kGuardEnabledIndex]->setBounds(controls.removeFromTop(height));
        }
    }
    else
    {
        bandHeading_.setBounds(controls.removeFromTop(24));
        controls.removeFromTop(rowGap);
        {
            const auto i = tonetrace::product::kCorrectionResolutionIndex;
            auto row = controls.removeFromTop(rowHeight);
            auto labelArea = row.removeFromLeft(170);
            continuousLabels_[i]->setBounds(labelArea);
            auto valueArea = row.removeFromRight(100);
            continuousValueLabels_[i]->setBounds(valueArea);
            continuousControls_[i]->setBounds(row.reduced(8, 0));
            if (exactTarget_ == continuousControls_[i].get() && exactEditor_ != nullptr)
                exactEditor_->setBounds(row.reduced(9, 3));
        }
        controls.removeFromTop(spacing::sectionGap);
        const int selected = pageIndex - 2;
        int pageStart = 0;
        for (int p = 0; p < selected && p < bandPageCount_; ++p) pageStart += bandPageSizes_[static_cast<std::size_t>(p)];
        const int pageCount = (selected >= 0 && selected < bandPageCount_)
            ? bandPageSizes_[static_cast<std::size_t>(selected)] : 0;
        if (pageCount > 0)
        {
            const int gap = 5;
            // Keep faders the same width on a partial final page.
            const int columns = tonetrace::ui::bandsPerPage;
            const int columnWidth = (controls.getWidth() - (columns - 1) * gap) / columns;
            for (int offset = 0; offset < pageCount; ++offset)
            {
                const std::size_t index = static_cast<std::size_t>(pageStart + offset);
                auto column = controls.removeFromLeft(columnWidth);
                auto frequencyArea = column.removeFromTop(24);
                auto valueArea = column.removeFromBottom(24);
                bandFrequencyLabels_[index]->setBounds(frequencyArea);
                bandValueLabels_[index]->setBounds(valueArea);
                bandControls_[index]->setBounds(column.reduced(5, 0));
                if (bandExactTarget_ == bandControls_[index].get() && exactEditor_ != nullptr)
                    exactEditor_->setBounds(bandControls_[index]->getBounds().reduced(0, bandControls_[index]->getHeight() / 2 - 18));
                if (offset + 1 < pageCount) controls.removeFromLeft(gap);
            }
        }
    }


}
