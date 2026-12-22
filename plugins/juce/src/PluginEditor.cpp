#include "PluginEditor.h"
#include "correction/ToneTraceCurveReport.h"
#include "platform/ToneTraceAnnouncements.h"
#include "tonetrace/tonetrace_describe.h"
#include "PluginProcessor.h"
#include "ui/ToneTraceDesignSystem.h"
#include "ui/ToneTraceBandPageLayout.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #undef small // Windows RPC headers define small as char.
#endif

#include <filesystem>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>


namespace
{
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
        keys.setContent("SOLO AND PLAYBACK\n"
            "S    Toggle solo\n"
            "L    Lock or unlock the current range\n"
            "B    Toggle bypass\n"
            "T    Toggle Trace Curve\n"
            "F2    Toggle Trace Curve\n"
            "R    Focus Correction Resolution\n"
            "F    Find nearest band. Type 1k or 1000 Hz and press Enter.\n"
            "P    Greatest positive boost\n"
            "C    Greatest negative cut\n\n"
            "FILES AND SETTINGS\n"
            "I    Export impulse response\n"
            "E    Export correction model or manual EQ\n"
            "M    Select mode\nShift+M    Import model\n"
            "O    Options\n"
            "H    Keyboard help\n\n"
            "BAND CONTROLS\n"
            "Left    Previous band\nRight    Next band\n"
            "Up    Raise by 1 dB\nDown    Lower by 1 dB\n"
            "Page Up    Raise by 6 dB\nPage Down    Lower by 6 dB\n"
            "0    Set band to 0 dB\nN    Set band to 0 dB\n"
            "Enter    Type a value. Enter applies, Escape cancels.\n"
            "Tab or Shift+Tab    Apply and move forward or back.\n"
            "Ctrl+Tab    Next page\nCtrl+Shift+Tab    Previous page\n"
            "Space    Toggle focused checkbox\nShift+Space    Toggle focused checkbox\n"
            "Escape    Close help\n\n"
            "Solo remains active when closed and affects renders.", false);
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
        setDescription("Tone notifications, confidence tone volume, and protected reset.");
        setSize(470, 270);
        toneNotifications_.setButtonText("Tone Notifications");
        toneNotifications_.setToggleState(initial.toneNotifications, juce::dontSendNotification);
        toneNotifications_.setDescription("Enable confidence, warning, page, and trace notification tones.");

        toneLabel_.setText("Confidence Tone Volume", juce::dontSendNotification);
        toneLabel_.setAccessible(false);
        toneLabel_.setInterceptsMouseClicks(false, false);
        toneEditor_.setName("Confidence Tone Volume");
        toneEditor_.setTitle("Confidence Tone Volume");
        toneEditor_.setDescription("Enter a level from -60 dB through -12 dB. Enter Off for -60 dB.");
        toneEditor_.setText(juce::String::fromUTF8(formatContinuous(
            kImplementedContinuousControls[kConfidenceToneVolumeIndex],
            initial.confidenceToneVolumeDb).c_str()), false);
        toneEditor_.setSelectAllWhenFocused(true);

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
                         static_cast<juce::Component*>(&toneLabel_), static_cast<juce::Component*>(&toneEditor_),
                         static_cast<juce::Component*>(&resetButton_),
                         static_cast<juce::Component*>(&resetExplanation_), static_cast<juce::Component*>(&error_),
                         static_cast<juce::Component*>(&okButton_), static_cast<juce::Component*>(&cancelButton_) })
            addAndMakeVisible(*c);

        int order = 1;
        toneNotifications_.setExplicitFocusOrder(order++);
        toneEditor_.setExplicitFocusOrder(order++);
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

        auto toneRow = area.removeFromTop(36);
        toneLabel_.setBounds(toneRow.removeFromLeft(205));
        toneRow.removeFromLeft(8);
        toneEditor_.setBounds(toneRow);
        area.removeFromTop(8);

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

    void applyAndClose()
    {
        using namespace tonetrace::product;
        double toneLevel = 0.0;
        const auto text = toneEditor_.getText().toStdString();
        if (!parseContinuous(kImplementedContinuousControls[kConfidenceToneVolumeIndex], text, toneLevel))
        {
            error_.setText("Enter a valid Confidence Tone Volume, for example -12 dB, or Off.", juce::dontSendNotification);
            error_.setVisible(true);
            tonetrace::platform::announce(*this, error_.getText(), juce::AccessibilityHandler::AnnouncementPriority::high);
            toneEditor_.grabKeyboardFocus();
            toneEditor_.selectAll();
            return;
        }

        ToneTraceOptionsValues values;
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
    juce::TextEditor toneEditor_;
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

ToneTraceEditor::ToneTraceEditor(ToneTraceProcessor& processor)
    : AudioProcessorEditor(&processor),
      processor_(processor),
      pageSelector_(*this),
      selectModeButton_("Select mode - Graphic EQ", "Open the capture workflow menu. Shortcut M. Use arrow keys to choose a command and Return to activate it."),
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
    setTitle("Tone Trace 2.0");
    setDescription("Tone Trace EQ. Capture, correction, band editing, curve inspection, import and export.");

    heading_.setText("Tone Trace 2.0", juce::dontSendNotification);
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
        auto selection = processor_.soloSelection();
        selection.locked = lock_.getToggleState();
        processor_.setSoloSelection(selection);
        syncSolo();
        if (!selection.locked && traceButton_.getToggleState()) selectSolo(traceIndex_, 1);
        queueSpeech(selection.locked ? "Solo locked." : "Solo unlocked.", false);
    };
    addAndMakeVisible(lock_);
    find_.setTitle("Find nearest frequency (F)");
    find_.onCommand = [this] { openFind(); };
    frequency_.setTitle("Find nearest frequency in Hz or kHz");
    frequency_.setName(frequency_.getTitle());
    frequency_.setDescription("Enter a frequency such as 1k or 1000 Hz. Return finds the nearest band. Escape cancels.");
    frequency_.setHelpText(frequency_.getDescription());
    frequency_.setTooltip(frequency_.getDescription());
    frequency_.setTabKeyUsedAsCharacter(false);
    go_.setTitle("Go to nearest band");
    cancelFind_.setTitle("Cancel frequency search");
    frequency_.setTextToShowWhenEmpty("Frequency, e.g. 1k or 1000 Hz", colour::mutedText);
    frequency_.setColour(juce::TextEditor::backgroundColourId, colour::panelRaised);
    frequency_.setColour(juce::TextEditor::textColourId, colour::text);
    frequency_.setFont(type::small());
    frequency_.onReturnKey = go_.onCommand = [this] { jumpFrequency(); };
    frequency_.onEscapeKey = cancelFind_.onCommand = [this] { cancelFrequencySearch(); };
    addChildComponent(frequency_);
    addChildComponent(go_);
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

    controlsHeading_.setText("Capture and match controls", juce::dontSendNotification);
    configureDecorativeLabel(controlsHeading_, true);
    addAndMakeVisible(controlsHeading_);
    outputHeading_.setText("Output", juce::dontSendNotification);
    configureDecorativeLabel(outputHeading_, true);
    addAndMakeVisible(outputHeading_);

    selectModeButton_.setColour(juce::TextButton::buttonColourId, colour::panelRaised);
    selectModeButton_.setColour(juce::TextButton::textColourOffId, colour::text);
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
    matchModeControl_->onUserGestureBegin = [this] { processor_.beginMatchModeGesture(); };
    matchModeControl_->onUserIndexChanged = [this](int index)
    {
        processor_.setMatchModeFromUi(index);
        // A capture locks Match Mode. If a custom-editor change is rejected,
        // restore the ComboBox immediately instead of waiting for a host echo.
        if (processor_.captureActive())
            matchModeControl_->setFromHostIndex(processor_.matchModeIndex());
    };
    matchModeControl_->onUserGestureEnd = [this] { processor_.endMatchModeGesture(); };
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

        auto valueLabel = std::make_unique<juce::Label>();
        configureDecorativeLabel(*valueLabel, true);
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
                exactEntryError_.setTitle("Correction range error");
                rangeAtError_ = { processor_.continuousValue(kCorrectionRangeLowIndex), processor_.continuousValue(kCorrectionRangeHighIndex) };
                exactEntryError_.setText(message, juce::dontSendNotification);
                errorPage_ = pageSelector_.selectedPage();
                exactEntryError_.setVisible(true);
                resized();
                tonetrace::platform::announce(*this, message, juce::AccessibilityHandler::AnnouncementPriority::high);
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

    transferHeading_.setText("Import and export", juce::dontSendNotification);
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

    bandHeading_.setText("Editable correction bands", juce::dontSendNotification);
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

    for (auto* parameter : {
             static_cast<juce::AudioProcessorParameter*>(&processor_.statusParameter()),
             static_cast<juce::AudioProcessorParameter*>(&processor_.lastCommandParameter()),
             static_cast<juce::AudioProcessorParameter*>(&processor_.confidenceParameter()),
             static_cast<juce::AudioProcessorParameter*>(&processor_.curveDriftParameter()),
             static_cast<juce::AudioProcessorParameter*>(&processor_.captureTimeParameter()) })
        parameter->addListener(this);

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
    int focusOrder = 1;
    ++focusOrder; // focus order 1 belongs to the selected page selector button (roving focus).
    selectModeButton_.setExplicitFocusOrder(focusOrder++);
    matchModeControl_->setExplicitFocusOrder(focusOrder++);
    solo_.setExplicitFocusOrder(focusOrder++);
    lock_.setExplicitFocusOrder(focusOrder++);
    toggleControls_[kBypassIndex]->setExplicitFocusOrder(focusOrder++);
    optionsButton_.setExplicitFocusOrder(focusOrder++);
    find_.setExplicitFocusOrder(focusOrder++);
    frequency_.setExplicitFocusOrder(focusOrder++);
    go_.setExplicitFocusOrder(focusOrder++);
    cancelFind_.setExplicitFocusOrder(focusOrder++);
    boost_.setExplicitFocusOrder(focusOrder++);
    cut_.setExplicitFocusOrder(focusOrder++);
    help_.setExplicitFocusOrder(focusOrder++);
    curveReadout_.setExplicitFocusOrder(focusOrder++);
    traceButton_.setExplicitFocusOrder(focusOrder++);
    for (const auto index : correctionOrder)
    {
        continuousControls_[index]->setExplicitFocusOrder(focusOrder++);
        if (index == kMaximumCorrectionIndex)
            toggleControls_[kFullCorrectionRangeIndex]->setExplicitFocusOrder(focusOrder++);
        if (index == kCorrectionGainIndex)
            toggleControls_[kGuardEnabledIndex]->setExplicitFocusOrder(focusOrder++);
    }
    statusField_.setExplicitFocusOrder(focusOrder++);
    exportButton_.setExplicitFocusOrder(focusOrder++);
    importButton_.setExplicitFocusOrder(focusOrder++);
    curveDescription_.setExplicitFocusOrder(focusOrder++);
    copyDescriptionButton_.setExplicitFocusOrder(focusOrder++);

    rebuildViewPages(false);
    updateGraph();
    updateVisualValueLabels();
    updateStatusField();

    // IMPORTANT: do not configure resize constraints until every child used by
    // resized() exists. JUCE's setResizeLimits() constrains the editor's current
    // bounds; from the constructor's initial 0x0 size that can synchronously
    // invoke our resized() override. Product Foundation 01 enabled the limits
    // above child construction, so resized() dereferenced matchModeControl_
    // before it existed and could crash the host while opening the editor.
    setSize(defaultWidth, defaultHeight);
    setResizeLimits(minimumWidth, minimumHeight, maximumWidth, maximumHeight);
    setResizable(true, true);
    for (auto* child : getChildren()) child->addKeyListener(this);
    syncSolo();
    processor_.addChangeListener(this);
}

ToneTraceEditor::~ToneTraceEditor()
{
    for (auto& band : bandControls_) band->onBlur = nullptr;
    stopTimer();
    processor_.removeChangeListener(this);
    cancelPendingUpdate();
    for (std::size_t index = 0; index < continuousControls_.size(); ++index)
        processor_.continuousParameter(index).removeListener(this);
    for (std::size_t index = 0; index < toggleControls_.size(); ++index)
        processor_.toggleParameter(index).removeListener(this);
    processor_.matchModeParameter().removeListener(this);
    for (auto* parameter : {
             static_cast<juce::AudioProcessorParameter*>(&processor_.statusParameter()),
             static_cast<juce::AudioProcessorParameter*>(&processor_.lastCommandParameter()),
             static_cast<juce::AudioProcessorParameter*>(&processor_.confidenceParameter()),
             static_cast<juce::AudioProcessorParameter*>(&processor_.curveDriftParameter()),
             static_cast<juce::AudioProcessorParameter*>(&processor_.captureTimeParameter()) })
        parameter->removeListener(this);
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
    if (pagesChanged) resized();
    syncSolo();
    if (pageSelector_.selectedPage() >= 2) updateBandControls();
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
    const bool semanticChange = status != lastRenderedStatus_ || command != lastRenderedCommand_
        || notice != lastRenderedNotice_;
    using Phase = tonetrace::capture::WorkflowPhase;
    const auto phase = processor_.workflowPhase();
    const auto mode = phase == Phase::CapturingReference ? "Learning Reference"
                    : phase == Phase::CapturingTarget ? "Learning Target"
                    : phase == Phase::Preview ? (processor_.analysisBusy() ? "Analyzing" : "Preview correction")
                    : processor_.profileActive() ? "Graphic EQ (learned curve)" : "Graphic EQ";
    const auto label = juce::String("Select mode - ") + mode;
    if (selectModeButton_.getButtonText() != label)
    {
        selectModeButton_.setButtonText(label);
        selectModeButton_.setTitle(label);
        selectModeButton_.setName(label);
    }
    const auto state = juce::String(tonetrace::capture::statusText(static_cast<tonetrace::capture::Status>(status)));
    if (!displayedSolo_.range.active())
        subtitle_.setText(state + " | Output gain "
        + juce::String(processor_.continuousValue(tonetrace::product::kCorrectionGainIndex), 1) + " dB"
        + (processor_.toggleValue(tonetrace::product::kBypassIndex) ? " | BYPASSED" : ""), juce::dontSendNotification);


    // While a screen-reader user is reading this field, avoid replacing its
    // value for every 50 ms Capture Time / Curve Drift change. Status and Last
    // Action transitions still update immediately because they carry meaning.
    if (!statusField_.hasKeyboardFocus(true) || semanticChange || soloChanged)
    {
        auto summary = processor_.statusSummary();
        if (pageSelector_.selectedPage() != 0)
            summary = summary.replace("\n", "  ");
        statusField_.setContent(notice + summary, false);
        if (notice != lastRenderedNotice_ && notice.isNotEmpty() && statusField_.getHighlightedRegion().isEmpty())
            statusField_.setCaretPosition(0);
        lastRenderedNotice_ = notice;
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
            processor_.setBandValueDb(band->bandIndex(), parsed);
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

    exactEntryError_.setName(name);
    exactEntryError_.setTitle(name);
    exactEntryError_.setDescription("Exact value entry error message.");
    exactEntryError_.setText(message, juce::dontSendNotification);
    errorPage_ = pageSelector_.selectedPage();
    exactEntryError_.setVisible(true);
    tonetrace::platform::announce(*this, 
        message, juce::AccessibilityHandler::AnnouncementPriority::high);
}

void ToneTraceEditor::showBandExactEntryError(const ToneTraceBandSlider& target)
{
    const auto limit = processor_.bandLimitDb();
    const juce::String message = "Invalid " + target.getName() + ". Enter a value from "
        + juce::String(-limit, 3) + " dB to +" + juce::String(limit, 3)
        + " dB. The previous value was kept.";
    exactEntryError_.setName(target.getName() + " exact value error");
    exactEntryError_.setTitle(exactEntryError_.getName());
    exactEntryError_.setDescription("Exact band value entry error message.");
    exactEntryError_.setText(message, juce::dontSendNotification);
    errorPage_ = pageSelector_.selectedPage();
    exactEntryError_.setVisible(true);
    tonetrace::platform::announce(*this, message, juce::AccessibilityHandler::AnnouncementPriority::high);
}

void ToneTraceEditor::updateGraph()
{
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
    const bool changed = revision != graphRevision_ || maximum != graphMaximumDb_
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
                : juce::String("No correction yet. Capture a Reference or adjust a band.");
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
            && !bandFrequencyLabels_[static_cast<std::size_t>(traceIndex_)]->isVisible())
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
        const auto finalDb = processor_.bandValueDb(index);
        text = "Band " + juce::String(traceIndex_ + 1) + " of " + juce::String(processor_.bandCount())
            + ", " + juce::String(frequencyHz, 3) + " Hz, Final " + juce::String(finalDb, 3) + " dB";
        if (processor_.profileActive())
        {
            const double automatic = processor_.bandAutomaticDb(index);
            text += " (match " + juce::String(automatic, 3) + " dB, trim " + juce::String(finalDb - automatic, 3) + " dB)";
        }
        else text += ", manual graphic EQ, no learned correction";
        if (graphSettings_.rangeHighHz > graphSettings_.rangeLowHz)
            text += " | Output " + juce::String(tonetrace::ui::displayedCorrectionDb(
                graphSnapshot_.get(), graphSettings_, graphMaximumDb_, frequencyHz), 3) + " dB";
    }
    else if (const auto* snapshot = graphSnapshot_.get(); snapshot != nullptr)
    {
        const auto nearest = [frequencyHz](const tonetrace::SpectrumCapture& capture)
        {
            if (capture.points.empty()) return juce::String("unavailable");
            const auto point = std::min_element(capture.points.begin(), capture.points.end(),
                [frequencyHz](const auto& a, const auto& b) { return std::abs(a.frequencyHz - frequencyHz) < std::abs(b.frequencyHz - frequencyHz); });
            double mean = 0.0;
            for (const auto& p : capture.points) mean += p.levelDb;
            mean /= static_cast<double>(capture.points.size());
            return juce::String(point->levelDb - mean, 3) + " dB rel.";
        };
        const double correction = tonetrace::ui::displayedCorrectionDb(snapshot,
            graphSettings_, graphMaximumDb_, frequencyHz);
        text = juce::String(frequencyHz, 0) + " Hz | Reference " + nearest(snapshot->reference)
            + " | Target " + nearest(snapshot->target) + " | Correction + gain " + juce::String(correction, 3) + " dB";
    }
    else text = juce::String(frequencyHz, 0) + " Hz | Correction + gain "
        + juce::String(tonetrace::ui::displayedCorrectionDb(nullptr, graphSettings_, graphMaximumDb_, frequencyHz), 3)
        + " dB | Manual EQ";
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
    for (auto* button : { &find_, &boost_, &cut_, &help_ }) button->setVisible(!open);
    go_.setVisible(open);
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

void ToneTraceEditor::jumpFrequency()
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
    selectNearestFrequency(hz);
}

void ToneTraceEditor::selectNearestFrequency(double hz)
{
    const auto state = processor_.bandDisplayState();
    const auto& grid = state.frequenciesHz;
    if (grid.empty()) return;
    // Band centres are logarithmically spaced. Split at their geometric mean.
    std::size_t index = 0;
    while (index + 1 < grid.size() && hz > std::sqrt(grid[index] * grid[index + 1])) ++index;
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
        const auto& bands = safe->bandControls_;
        std::size_t index = 0;
        while (index + 1 < bands.size()
               && hz > std::sqrt(bands[index]->frequencyHz() * bands[index + 1]->frequencyHz()))
            ++index;
        if (!bands[index]->hasKeyboardFocus(true)) safe->moveBandFocus(index, 0);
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
    if (mods.isShiftDown() && (code == 'M' || code == 'm'))
    {
        chooseImport(2);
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
            case 'M':
                pageSelector_.selectPageProgrammatically(0);
                resized();
                selectModeButton_.grabKeyboardFocus();
                showWorkflowMenu();
                return true;
            case 'O': showOptionsDialog(); return true;
            case 'H': showKeyboardHelp(); return true;
        }
    }
    if (code == 'T' || code == 't' || code == juce::KeyPress::F2Key) { toggleTrace(); return true; }
    // Faders handle their own keys. Only the Trace control edits the inspected band.
    if (origin != &traceButton_ || !traceButton_.getToggleState()) return false;
    const auto index = static_cast<std::size_t>(juce::jlimit(0, processor_.bandCount() - 1, traceIndex_));
    const double current = processor_.bandValueDb(index);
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
    else if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
        processor_.setBandValueDb(index, current + (code == juce::KeyPress::upKey ? 1.0 : -1.0));
    else if (code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey)
        processor_.setBandValueDb(index, current + (code == juce::KeyPress::pageUpKey ? 6.0 : -6.0));
    else if (code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey)
        processor_.setBandValueDb(index, code == juce::KeyPress::homeKey ? processor_.bandLimitDb() : -processor_.bandLimitDb());
    else if (code == '0' || code == 'N' || code == 'n') processor_.neutralizeBand(index);
    else return false;
    const double hz = processor_.bandFrequencyHz(static_cast<std::size_t>(traceIndex_));
    updateCurveReadout(hz, true, true);
    graphSurface_.setTraceFrequency(hz);
    repaint(controlsPanelBounds_);
    triggerAsyncUpdate();
    return true;
}

bool ToneTraceEditor::rebuildViewPages(bool preserveFocus)
{
    const int resolution = processor_.bandCount();
    const int usableWidth = std::max(560, getWidth() - 2 * tonetrace::ui::spacing::outer
        - 2 * tonetrace::ui::spacing::panelInset);
    const int widthCapacity = std::clamp(usableWidth / 72, 1, 10);
    const auto pages = tonetrace::ui::toneTraceBandPageSizes(resolution, widthCapacity);
    if (resolution == lastResolution_ && pages == bandPageSizes_) return false;

    const bool cancelDraft = bandExactTarget_ && exactEditor_;
    std::size_t focusedBand = cancelDraft ? bandExactTarget_->bandIndex() : 0;
    const int oldResolution = lastResolution_;
    bool hadBandFocus = cancelDraft && exactEditor_->hasKeyboardFocus(true);
    if (cancelDraft) closeExactEditor();
    if (preserveFocus && !cancelDraft)
        for (const auto& band : bandControls_)
            if (band->hasKeyboardFocus(true)) { focusedBand = band->bandIndex(); hadBandFocus = true; break; }

    bandControls_.clear();
    bandFrequencyLabels_.clear();
    bandValueLabels_.clear();
    bandPageSizes_ = pages;
    bandPageCount_ = static_cast<int>(pages.size());
    lastResolution_ = resolution;
    traceIndex_ = oldResolution <= 1 ? resolution / 2
        : juce::jlimit(0, resolution - 1, juce::roundToInt(
            double(traceIndex_) * (resolution - 1) / (oldResolution - 1)));

    for (int i = 0; i < resolution; ++i)
    {
        auto slider = std::make_unique<ToneTraceBandSlider>(static_cast<std::size_t>(i), processor_.bandFrequencyHz(static_cast<std::size_t>(i)));
        slider->setColour(juce::Slider::backgroundColourId, tonetrace::ui::colour::grid);
        slider->setColour(juce::Slider::trackColourId, tonetrace::ui::colour::accent);
        slider->setColour(juce::Slider::thumbColourId, tonetrace::ui::colour::accentStrong);
        slider->onUserValueChanged = [this](std::size_t band, double value) { processor_.setBandValueDb(band, value); triggerAsyncUpdate(); };
        slider->onNeutralize = [this](std::size_t band) { processor_.neutralizeBand(band); triggerAsyncUpdate(); };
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
        frequencyLabel->setJustificationType(juce::Justification::centred);
        addAndMakeVisible(*frequencyLabel);
        bandFrequencyLabels_.push_back(std::move(frequencyLabel));

        auto valueLabel = std::make_unique<juce::Label>();
        configureDecorativeLabel(*valueLabel, true);
        valueLabel->setJustificationType(juce::Justification::centred);
        addAndMakeVisible(*valueLabel);
        bandValueLabels_.push_back(std::move(valueLabel));
    }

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
    updateBandControls();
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
    const auto count = std::min({ bandControls_.size(), bands.frequenciesHz.size(), bands.finalDb.size() });
    for (std::size_t i = 0; i < count; ++i)
    {
        auto& slider = *bandControls_[i];
        const double frequencyHz = bands.frequenciesHz[i];
        slider.setBandIdentity(i, frequencyHz, bands.limitDb);
        slider.setFromProcessor(bands.finalDb[i]);
        if (&slider == bandExactTarget_) syncExactValue(slider.formatValue(bands.finalDb[i]));
        auto frequencyText = frequencyHz >= 1000.0
            ? juce::String(frequencyHz / 1000.0, frequencyHz < 10000.0 ? 2 : 1) + " kHz"
            : juce::String(frequencyHz, frequencyHz < 100.0 ? 1 : 0) + " Hz";
        const auto concise = [](double hz) { return hz >= 1000.0
            ? juce::String(hz / 1000.0, hz < 10000.0 ? 2 : 1) + " kHz"
            : juce::String(hz, hz < 100.0 ? 1 : 0) + " Hz"; };
        if ((i > 0 && concise(bands.frequenciesHz[i - 1]) == frequencyText)
            || (i + 1 < count && concise(bands.frequenciesHz[i + 1]) == frequencyText))
        {
            for (int precision = 0; precision <= 6; ++precision)
            {
                frequencyText = juce::String(frequencyHz, precision) + " Hz";
                if ((i == 0 || juce::String(bands.frequenciesHz[i - 1], precision) + " Hz" != frequencyText)
                    && (i + 1 == count || juce::String(bands.frequenciesHz[i + 1], precision) + " Hz" != frequencyText)) break;
            }
        }
        slider.setFrequencyText(frequencyText);
        bandFrequencyLabels_[i]->setText(frequencyText, juce::dontSendNotification);
        bandValueLabels_[i]->setText(slider.formatValue(bands.finalDb[i]), juce::dontSendNotification);
    }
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
    if (lock_.getToggleState()) return;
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
    return "Solo on, " + juce::String(r.low, 1) + " to " + juce::String(r.high, 1) + " Hz. " + soloWarning;
}

void ToneTraceEditor::syncSolo()
{
    const auto selection = processor_.soloSelection();
    if (selection == displayedSolo_) return;
    const bool restored = selection.range.active() && !solo_.getToggleState();
    displayedSolo_ = selection;
    const auto r = selection.range;
    solo_.setToggleState(r.active(), juce::dontSendNotification);
    lock_.setEnabled(r.active());
    lock_.setToggleState(selection.locked, juce::dontSendNotification);
    graphSurface_.setSolo(r.low, r.high);
    const auto label = r.active()
        ? juce::String(selection.locked ? "Locked" : "Solo")
            + (selection.count == 1 ? " band " : " bands ") + juce::String(selection.first + 1)
            + (selection.count == 1 ? juce::String{} : " to " + juce::String(selection.first + selection.count))
            + "  |  " + juce::String(r.low, 1) + " to " + juce::String(r.high, 1) + " Hz"
        : juce::String{};
    if (r.active()) subtitle_.setText(label + "  |  Affects renders", juce::dontSendNotification);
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
    statusField_.setExplicitFocusOrder(bandPage ? 400 : exportButton_.getExplicitFocusOrder() - 1);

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
    pendingSpeech_ = text;
    speechIsError_ = error;
    startTimer(130);
}

void ToneTraceEditor::timerCallback()
{
    stopTimer();
    tonetrace::platform::announce(*this, pendingSpeech_,
        speechIsError_ ? juce::AccessibilityHandler::AnnouncementPriority::high
              : juce::AccessibilityHandler::AnnouncementPriority::medium);
}


void ToneTraceEditor::showOptionsDialog()
{
    ToneTraceOptionsValues initial;
    initial.toneNotifications = processor_.toggleValue(tonetrace::product::kToneNotificationsIndex);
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
        announceTransferResult("Tone Trace options. Tone Notifications " + juce::String(initial.toneNotifications ? "on" : "off"), false);
    }
}

void ToneTraceEditor::updateTransferAvailability()
{
    const auto [ref, target] = processor_.availableCaptures(graphSnapshot_.get());
    const auto note = !ref && !target ? "Reference and Target unavailable. Capture or import first."
                    : !ref ? "Reference unavailable. Capture or import a Reference."
                    : !target ? "Target unavailable. Capture or import a Target." : "";
    transferHeading_.setText(juce::String("Import and export   ") + note, juce::dontSendNotification);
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

void ToneTraceEditor::showWorkflowMenu()
{
    using Phase = tonetrace::capture::WorkflowPhase;
    const auto phase = processor_.workflowPhase();
    const bool idle = !processor_.analysisBusy();
    const bool learn = idle && processor_.referenceReady();
    const bool correct = idle && phase == Phase::CapturingTarget && processor_.targetReady();
    const bool freeze = idle && phase == Phase::Preview && processor_.profileActive();
    const juce::StringArray names { "Learn Reference", "Learn Target", "Correct Target", "Freeze Correction" };
    const bool enabled[] { idle, learn, correct, freeze };
    const auto safe = juce::Component::SafePointer<ToneTraceEditor>(this);
    const auto finish = [safe](int command)
    {
        if (safe == nullptr) return;
        if (command >= 1 && command <= 4)
            safe->processor_.setWorkflowFromUi(command);
        if (safe->selectModeButton_.isShowing())
            safe->selectModeButton_.grabKeyboardFocus();
    };
   #if JUCE_WINDOWS
    auto* peer = getPeer();
    if (!peer) return;
    const auto owner = static_cast<HWND>(peer->getNativeHandle());
    const auto point = juce::Desktop::getInstance().getDisplays().logicalToPhysical(
        selectModeButton_.getScreenBounds().getBottomLeft());
    const auto menu = CreatePopupMenu();
    if (!menu) return;
    for (int i = 0; i < names.size(); ++i)
        AppendMenuW(menu, MF_STRING | (enabled[i] ? MF_ENABLED : MF_GRAYED),
                    static_cast<UINT_PTR>(i + 1), names[i].toWideCharPointer());
    const int command = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN,
                                         point.x, point.y, owner, nullptr);
    DestroyMenu(menu);
    finish(command);
   #else
    juce::PopupMenu menu;
    for (int i = 0; i < names.size(); ++i)
        menu.addItem(i + 1, names[i], enabled[i]);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&selectModeButton_)
        .withInitiallySelectedItem(freeze ? 4 : correct ? 3 : learn ? 2 : 1)
        .withDeletionCheck(*this), finish);
   #endif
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
            .withIconType(juce::MessageBoxIconType::QuestionIcon)
            .withTitle("Include your edits in the correction model?")
            .withMessage("Include edits saves bands, strength, sharpness, gain, limits and range in a version 2 model. Tone Trace 1.3 and earlier and the current tonetrace-match command-line tool cannot open it.\n\nLearned only saves a compatible version 1 model without edits.")
            .withButton("Include edits").withButton("Learned only").withButton("Cancel")
            .withAssociatedComponent(this);
    return juce::MessageBoxOptions()
        .withIconType(juce::MessageBoxIconType::WarningIcon)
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

void ToneTraceEditor::resized()
{
    using namespace tonetrace::ui;

    // Width is part of the released band-page capacity rule. Recompute here so
    // minimum/default/wide layouts cannot retain pagination calculated at a
    // previous size. The helper returns immediately when nothing changed.
    (void) rebuildViewPages(true);

    auto area = getLocalBounds().reduced(spacing::outer);
    auto headingRow = area.removeFromTop(30);
    optionsButton_.setBounds(headingRow.removeFromRight(98).reduced(1, 2));
    toggleControls_[tonetrace::product::kBypassIndex]->setBounds(headingRow.removeFromRight(98));
    lock_.setBounds(headingRow.removeFromRight(118));
    solo_.setBounds(headingRow.removeFromRight(188));
    heading_.setBounds(headingRow);
    auto tools = area.removeFromTop(24);
    auto search = tools.withWidth(388).withRightX(tools.getRight());
    cancelFind_.setBounds(search.removeFromRight(76));
    search.removeFromRight(5);
    go_.setBounds(search.removeFromRight(50));
    search.removeFromRight(5);
    frequency_.setBounds(search);
    for (auto* button : { &help_, &cut_, &boost_, &find_ })
    {
        button->setBounds(tools.removeFromRight(button == &help_ ? 76 : button == &find_ ? 87 : 105));
        tools.removeFromRight(5);
    }
    subtitle_.setBounds(tools);
    area.removeFromTop(4);
    auto selectorRow = area.removeFromTop(32);
    pageSelector_.setBounds(selectorRow);
    area.removeFromTop(4);
    auto readoutRow = area.removeFromTop(36);
    traceButton_.setBounds(readoutRow.removeFromRight(130));
    curveReadout_.setBounds(readoutRow);
    area.removeFromTop(8);

    const bool compact = getHeight() < 740;
    const int rowHeight = compact ? 28 : 34;
    const int rowGap = 4;
    const int pageIndex = juce::jmax(0, pageSelector_.selectedPage());
    const int panelHeight = std::clamp(area.getHeight() * 2 / 3, 340, 440);
    controlsPanelBounds_ = area.removeFromBottom(panelHeight - (pageIndex == 0 ? rowHeight + rowGap : 0));
    area.removeFromBottom(10);
    graphPanelBounds_ = area;
    graphSurface_.setBounds(graphPanelBounds_);

    auto controls = controlsPanelBounds_.reduced(spacing::panelInset);
    if (exactEntryError_.isVisible())
    {
        exactEntryError_.setBounds(controls.removeFromTop(compact ? 26 : 34));
        controls.removeFromTop(4);
    }

    if (pageIndex != 0)
    {
        // Keep the Solo warning and a pending-correction notice readable together.
        const int lines = controls.getWidth() < 900 ? 4 : 3;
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
        const int height = std::min(rowHeight + 2, (controls.getHeight() - 22) / 10);
        for (const auto index : correctionOrder)
        {
            if (index == kCorrectionGainIndex)
                outputHeading_.setBounds(controls.removeFromTop(22));
            auto row = controls.removeFromTop(height);
            continuousLabels_[index]->setBounds(row.removeFromLeft(240));
            continuousValueLabels_[index]->setBounds(row.removeFromRight(spacing::valueWidth));
            row.reduce(rowGap, 0);
            continuousControls_[index]->setBounds(row);
            if (exactTarget_ == continuousControls_[index].get() && exactEditor_)
                exactEditor_->setBounds(row.reduced(1));
            if (index == kMaximumCorrectionIndex)
                toggleControls_[kFullCorrectionRangeIndex]->setBounds(controls.removeFromTop(height));
            if (index == kCorrectionGainIndex)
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
            const int columnWidth = std::max(48, (controls.getWidth() - (pageCount - 1) * gap) / pageCount);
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
