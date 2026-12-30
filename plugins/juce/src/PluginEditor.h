#pragma once

#include <JuceHeader.h>

#include "SoloMonitor.h"
#include <memory>
#include <vector>

#include "controls/ToneTraceBandSlider.h"
#include "controls/ToneTraceChoiceControl.h"
#include "controls/ToneTraceCommandButton.h"
#include "controls/ToneTraceCurveDescriptionField.h"
#include "controls/ToneTraceParameterSlider.h"
#include "controls/ToneTracePageSelector.h"
#include "controls/ToneTraceReadOnlyField.h"
#include "controls/ToneTraceToggleControl.h"
#include "ui/ToneTraceGraphSurface.h"

class ToneTraceProcessor;
struct ToneTraceBandDisplayState;

class ToneTraceEditor final : public juce::AudioProcessorEditor,
                              private juce::AudioProcessorParameter::Listener,
                              private juce::AsyncUpdater,
                              private juce::ChangeListener,
                              private juce::MultiTimer,
                              private juce::KeyListener
{
public:
    explicit ToneTraceEditor(ToneTraceProcessor&);
    ~ToneTraceEditor() override;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void visibilityChanged() override;
    void parentHierarchyChanged() override;
    bool keyPressed(const juce::KeyPress&) override;

   #if defined(TONETRACE_VISUAL_SNAPSHOT_BUILD)
    std::unique_ptr<juce::Component> snapshotDialog(int kind);
    bool snapshotLock();
    juce::String queuedSpeech() const { return pendingSpeech_; }
    bool searching() const { return search_ != nullptr; }
    void flushSnapshotEdits() { handleUpdateNowIfNeeded(); }
    void advanceSearchForTest() { advancePeakSearch(); }
    juce::TextEditor& snapshotFrequency() { return frequency_; }
    juce::String snapshotReadout() const { return curveReadout_.getText(); }
    void snapshotSolo(bool on)
    {
        solo_.setToggleState(on, juce::sendNotificationSync);
    }
    bool snapshotBandSolo()
    {
        const auto page = displayedSolo_.range;
        if (!page.active() || bandControls_.size() < 4) return false;
        bandControls_[3]->onFocus(3);
        return displayedSolo_.range.active() && displayedSolo_.range.low > page.low && displayedSolo_.range.high < page.high
            && displayedSolo_.count == 1 && displayedSolo_.first == 3;
    }
    void setSnapshotPage(int pageId);
    void setSnapshotInvalidEntry();
    int getSnapshotPageCount() const noexcept;
    std::unique_ptr<juce::Component> createOptionsSnapshotComponent();
   #endif

private:
    friend class ToneTraceCurveDescriptionField;

    void parameterValueChanged(int parameterIndex, float newValue) override;
    void parameterGestureChanged(int parameterIndex, bool gestureIsStarting) override;
    void handleAsyncUpdate() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override { triggerAsyncUpdate(); }

    void updateVisualValueLabels();
    void updateStatusField(bool soloChanged = false);
    void updateGraph();
    bool keyPressed(const juce::KeyPress&, juce::Component*) override;
    void toggleTrace();
    void refreshTrace();
    void queueBandRestore();
    bool restoreQueued_ = false;
    bool restoringBand_ = false;
    void moveBandFocus(std::size_t band, int delta);
    void updateCurveReadout(double frequencyHz, bool bandReadout, bool announce = false);
    void createBandControls(int resolution, int oldResolution);
    bool rebuildViewPages(bool preserveFocus);
    void handlePageChanged(int pageIndex, bool userInitiated);
    void updatePageVisibility();
    void requestBandPageSweep(int pageIndex);
    void updateBandControls();
    void beginExactEntry(ToneTraceParameterSlider& target);
    void beginBandExactEntry(std::size_t bandIndex);
    void openExactEditor(juce::Slider&, const juce::String& value, const juce::String& description);
    void syncExactValue(const juce::String&);
    void closeExactEditor();
    void queueExactFinish(bool apply, bool returnFocus, int direction = 0);
    void finishExactEntry(bool apply, bool returnFocus, int direction = 0);
    void clearExactEntryError();
    void showExactEntryError(const ToneTraceParameterSlider& target);
    bool editBand(std::size_t index, double db);
    void showEditError(const juce::String& name, const juce::String& message);
    void showBandExactEntryError(const ToneTraceBandSlider& target);
    void showWorkflowMenu();
    juce::Component::SafePointer<juce::Component> workflowRoot_;
    void showExportMenu();
    void showImportMenu();
    void chooseExport(int kind);
    void chooseExportAfterConfirmation(int kind, tonetrace::monitor::Range range = {}, bool withEdits = false, bool learnedOnly = false);
    void chooseImport(int kind);
    void showOptionsDialog();
    juce::Component::SafePointer<juce::Component> activeOptions_;
    enum { speechTimer = 1, peakTimer };
    void timerCallback(int id) override;
    void togglePeakSearch();
    void advancePeakSearch(bool finishNow = false);
    void cancelPeakSearch();
    void stopPeakSearch();
    std::unique_ptr<tonetrace::analysis::PeakSearch> search_;
    enum class PeakStep { weaker, stronger, higher, lower };
    void browsePeak(PeakStep step);
    void selectPeak(bool automatic);
    void focusPeakBand(std::size_t index);
    std::uint64_t searchEpoch_ = 0;
    juce::String currentPeakText() const;
    void updatePeakMarker();
    bool hasPeakResult() const;
    void repeatPeak();
    juce::String peakText(const ToneTraceBandDisplayState&, size_t band) const;
    int searchMode_ = 0;
    int idleTicks_ = 0;
    void queueSpeech(const juce::String& text, bool error);
    juce::String pendingSpeech_;
    bool speechIsError_ = false;
    void announceTransferResult(const juce::String& text, bool error);
    static void configureDecorativeLabel(juce::Label&, bool strong = false);

    ToneTraceProcessor& processor_;

    std::unique_ptr<tonetrace::ProfileSnapshot> graphSnapshot_;
    tonetrace::IrRenderSettings graphSettings_;
    double graphMaximumDb_ = -1.0;
    std::uint64_t graphRevision_ = 0;
    juce::String completedDescription_;

    juce::Label heading_;
    juce::Label subtitle_;
    ToneTracePageSelector pageSelector_;
    ToneTraceCheckbox solo_ { "Solo selected band" };
    ToneTraceCheckbox lock_ { "Lock solo" };
    ToneTraceCommandButton boost_ { "Greatest boost (P)", "Focus the band with the greatest boost. Shortcut P." };
    ToneTraceCommandButton cut_ { "Greatest cut (C)", "Focus the band with the greatest cut. Shortcut C." };
    ToneTraceCommandButton help_ { "Keys (H)", "Open keyboard help. Press Escape to return to the editor." };
    ToneTraceCommandButton find_ { "Find Hz (F)", "Enter a frequency to locate the nearest EQ band." };
    ToneTraceCommandButton go_ { "Go", "Focus the band nearest the entered frequency." };
    ToneTraceCommandButton inspect_ { "Inspect", "Read the graph at this frequency without changing the selected band or Solo." };
    ToneTraceCommandButton cancelFind_ { "Cancel", "Close frequency search without selecting a band." };
    juce::TextEditor frequency_;
    juce::Component::SafePointer<juce::Component> beforeFind_;
    void setFindControlsVisible(bool visible);
    void openFind();
    void cancelFrequencySearch();
    void submitFrequency(bool inspect);
    void selectNearestFrequency(double hz);
    void jumpToBand(std::size_t index, double gain, const juce::String& reason);
    void jumpExtreme(bool boost);
    void showKeyboardHelp();
    juce::MessageBoxOptions exportPrompt(bool model);
    void updateTransferAvailability();
    tonetrace::monitor::Selection displayedSolo_{};
    juce::String soloMessage() const;
    void syncSolo();
    void selectSolo(int first, int count);
    void auditionBand(int index);
    void chooseImpulse(tonetrace::monitor::Range range);
    ToneTraceGraphSurface graphSurface_;
    ToneTraceCurveDescriptionField curveReadout_ { "Curve Readout", "Exact frequency and curve values.", true, false };
    ToneTraceCurveDescriptionField curveDescription_ { "Curve Description", "Reference, Target, and applied correction description.", true, true };
    juce::Label curveDescriptionLabel_;
    ToneTraceCheckbox traceButton_ { "Trace Curve" };
    juce::TextButton copyDescriptionButton_ { "Copy Curve Description" };
    enum class UnlockTarget { held, band, page, peak };
    UnlockTarget unlockTarget_ = UnlockTarget::held;
    int traceIndex_ = 0;
    juce::Label controlsHeading_;
    juce::Label outputHeading_;
    ToneTraceCommandButton selectModeButton_;
    juce::TextButton optionsButton_ { "Options..." };
    juce::Label matchModeLabel_;
    std::unique_ptr<ToneTraceChoiceControl> matchModeControl_;
    std::vector<std::unique_ptr<ToneTraceParameterSlider>> continuousControls_;
    std::vector<std::unique_ptr<juce::Label>> continuousLabels_;
    std::vector<std::unique_ptr<juce::Label>> continuousValueLabels_;
    std::vector<std::unique_ptr<ToneTraceToggleControl>> toggleControls_;

    juce::Label transferHeading_;
    juce::TextButton exportButton_ { "Export..." };
    juce::TextButton importButton_ { "Import..." };
    std::unique_ptr<juce::FileChooser> fileChooser_;

    juce::Label bandHeading_;
    double bandScaleDb_ = 0.0, bandLimitDb_ = 0.0;
    std::vector<std::unique_ptr<ToneTraceBandSlider>> bandControls_;
    std::vector<std::unique_ptr<juce::Label>> bandFrequencyLabels_;
    std::vector<std::unique_ptr<juce::Label>> bandValueLabels_;
    std::vector<int> bandPageSizes_;
    int bandPageCount_ = 0;
    int lastResolution_ = -1;

    juce::Label statusLabel_;
    ToneTraceReadOnlyField statusField_;
    juce::Label exactEntryError_;
    int errorPage_ = -1;
    bool errorSpaceReserved_ = false;
    std::pair<double, double> rangeAtError_ {};

    std::unique_ptr<juce::TextEditor> exactEditor_;
    ToneTraceParameterSlider* exactTarget_ = nullptr;
    ToneTraceBandSlider* bandExactTarget_ = nullptr;
    juce::String exactInitialText_;
    bool exactEdited_ = false;
    bool exactFinishQueued_ = false;
    juce::String lastRenderedNotice_;
    bool lastRenderedSearch_ = false;
    bool lastRenderedBypass_ = false;
    int lastRenderedStatus_ = -1;
    int lastRenderedCommand_ = -1;

    juce::Rectangle<int> graphPanelBounds_;
    juce::Rectangle<int> controlsPanelBounds_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ToneTraceEditor)
};
