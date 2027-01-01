#include "PluginProcessor.h"
#include "controls/ToneTraceFaderScale.h"
#include "ToneTraceHostBands.h"
#include "correction/ToneTraceManualBands.h"
#include "PluginEditor.h"
#include "ui/ToneTraceBandPageLayout.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <locale>
#include <stdexcept>
#include <thread>
#include <sstream>

namespace
{
// At a grid point use the stored trim directly. Converting the frequency
// back through log10 can interpolate a tiny fraction of the adjacent trim.
double faderTotalDb(const tonetrace::CorrectionBreakdown& at, double trim)
{
    return at.inRange ? at.automaticDb + trim : 0.0;
}

// Control-thread readers hold captureControlMutex_ to exclude storage changes.
// The pin additionally defers audio-thread resets; appends beyond a published
// prefix remain allowed, so report generation never drops captured blocks.
class CaptureReadGuard final
{
public:
    CaptureReadGuard(std::atomic<unsigned int>& readers,
                     const std::atomic<unsigned int>& writers) : readers_(readers)
    {
        readers_.fetch_add(1, std::memory_order_seq_cst);
        while (writers.load(std::memory_order_seq_cst) != 0)
            std::this_thread::yield();
    }
    ~CaptureReadGuard() { readers_.fetch_sub(1, std::memory_order_seq_cst); }
    CaptureReadGuard(const CaptureReadGuard&) = delete;
    CaptureReadGuard& operator=(const CaptureReadGuard&) = delete;
private:
    std::atomic<unsigned int>& readers_;
};

// The released project-state reader accepts at most 100000 points per capture
// and at most 120 persisted manual bands. Keep imports inside those bounds so a
// successfully imported curve can always be saved and reopened.
constexpr std::size_t kMaximumPersistedCapturePoints = 100000;
constexpr int kMaximumPersistedBands = 120;

juce::String formatCompact(double value, int decimals, const char* unit)
{
    auto text = juce::String(value, decimals);
    while (text.containsChar('.') && text.endsWithChar('0')) text = text.dropLastCharacters(1);
    if (text.endsWithChar('.')) text = text.dropLastCharacters(1);
    if (unit != nullptr && unit[0] != '\0') text << " " << unit;
    return text;
}

juce::String serializeManualGains(const std::vector<double>& gains)
{
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text.precision(std::numeric_limits<double>::max_digits10);
    for (std::size_t i = 0; i < gains.size(); ++i)
    {
        if (i != 0) text << ";";
        text << gains[i];
    }
    return juce::String(text.str());
}

bool parseManualGains(const juce::String& text, std::vector<double>& gains, double bound = 120.0)
{
    gains.clear();
    if (text.isEmpty()) return true;
    juce::StringArray tokens;
    tokens.addTokens(text, ";", "");
    if (tokens.isEmpty() || tokens.size() > 120) return false;
    for (const auto& token : tokens)
    {
        const auto trimmed = token.trim();
        if (trimmed.isEmpty()) return false;
        std::istringstream input(trimmed.toStdString());
        input.imbue(std::locale::classic());
        double value = 0;
        if (!(input >> value) || !input.eof()
            || !std::isfinite(value) || value < -bound || value > bound)
            return false;
        gains.push_back(value);
    }
    return true;
}
// Schema 4 extension. The released core serializes manual-only EQ as Ready.
// Rate and output gain are owned by prepareToPlay and the live trim stage.
std::string serializeAppliedManual(const std::optional<tonetrace::IrRenderSettings>& manual)
{
    if (!manual) return {};
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(std::numeric_limits<double>::max_digits10);
    out << manual->rangeLowHz << ' ' << manual->rangeHighHz << ' '
        << manual->correctionStrength << ' ' << manual->correctionSharpness << ' '
        << manual->manualGains.size();
    for (const auto gain : manual->manualGains) out << ' ' << gain;
    return out.str();
}

bool parseAppliedManual(const std::string& text, tonetrace::IrRenderSettings& render)
{
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    int count = 0;
    if (!(in >> render.rangeLowHz >> render.rangeHighHz
             >> render.correctionStrength >> render.correctionSharpness >> count)
        || count < 1 || count > kMaximumPersistedBands
        || render.rangeLowHz < 9.99 || render.rangeLowHz > 18000.01
        || render.rangeHighHz < 19.99 || render.rangeHighHz > 30000.01
        || std::abs(render.correctionStrength) > 1.01) return false;
    render.manualGains.resize(static_cast<std::size_t>(count));
    for (auto& gain : render.manualGains)
        if (!(in >> gain)) return false;
    in >> std::ws;
    if (!in.eof() || !tonetrace::hasManualCorrection(render)) return false;
    tonetrace::validateIrRenderSettings(tonetrace::jucebridge::manualBase(count), render);
    return true;
}

bool correctionMatches(const tonetrace::jucebridge::CorrectionSettings& requested,
                       const tonetrace::ProfileSnapshot* learned,
                       const std::optional<tonetrace::IrRenderSettings>& manual)
{
    const auto differs = [](double a, double b) { return std::abs(a - b) > 0.0005; };
    if (learned && (learned->matchSettings.mode != requested.mode
        || learned->matchSettings.resolution != requested.resolution
        || differs(learned->matchSettings.maximumCorrectionDb,
                   requested.fullCorrectionRange ? 60.0 : requested.maximumCorrectionDb)))
        return false;
    const auto* render = learned ? &learned->renderSettings : (manual ? &*manual : nullptr);
    if (render && (differs(render->rangeLowHz, requested.rangeLowHz)
        || differs(render->rangeHighHz, requested.rangeHighHz)
        || differs(render->correctionStrength, requested.correctionStrength)
        || differs(render->correctionSharpness, requested.correctionSharpness))) return false;
    if (!render || render->manualGains.empty())
        return std::none_of(requested.manualGains.begin(), requested.manualGains.end(),
                            [](double gain) { return std::abs(gain) > 1.0e-12; });
    return render->manualGains.size() == static_cast<std::size_t>(requested.resolution)
        && std::equal(render->manualGains.begin(), render->manualGains.end(),
                      requested.manualGains.begin(), requested.manualGains.end(),
                      [](double a, double b) { return std::abs(a - b) <= 1.0e-12; });
}
} // namespace

juce::String ToneTraceBandDisplayState::frequencyText(std::size_t i) const
{
    const auto count = frequenciesHz.size();
    const double frequencyHz = frequenciesHz[i];
    const auto concise = [](double hz) { return hz >= 1000.0
        ? juce::String(hz / 1000.0, hz < 10000.0 ? 2 : 1) + " kHz"
        : juce::String(hz, hz < 100.0 ? 1 : 0) + " Hz"; };
    auto frequencyText = concise(frequencyHz);
    if ((i > 0 && concise(frequenciesHz[i - 1]) == frequencyText)
        || (i + 1 < count && concise(frequenciesHz[i + 1]) == frequencyText))
    {
        for (int precision = 0; precision <= 6; ++precision)
        {
            frequencyText = juce::String(frequencyHz, precision) + " Hz";
            if ((i == 0 || juce::String(frequenciesHz[i - 1], precision) + " Hz" != frequencyText)
                && (i + 1 == count || juce::String(frequenciesHz[i + 1], precision) + " Hz" != frequencyText)) break;
        }
    }
    return frequencyText;
}

// Stable slots avoid rebuilding the host's parameter tree during playback.
// Both formats list active bands. Only the control thread edits the EQ grid.
class ToneTraceProcessor::BandParameter final : public juce::RangedAudioParameter
{
public:
    BandParameter(ToneTraceProcessor& owner, int number)
        : RangedAudioParameter(juce::ParameterID { "bandGain" + juce::String(number), 1 },
                               "Band " + juce::String(number) + " gain",
                               juce::AudioProcessorParameterWithIDAttributes().withLabel("dB")),
          processor(owner), ordinal(number),
          // Storage bounds cover learned correction plus trim. The adapters
          // expose only editLimits(), never these storage bounds.
          range(-240.f, 240.f,
                [this](float, float, float position) {
                    const auto bounds = limits.load();
                    return tonetrace::ui::faderGain(position, bounds.getStart(), bounds.getEnd());
                },
                [this](float, float, float db) {
                    const auto bounds = limits.load();
                    return tonetrace::ui::faderPosition(bounds.clipValue(db), bounds.getStart(), bounds.getEnd());
                },
                [](float, float, float db) { return std::round(db * 1000.f) / 1000.f; }) {}

    juce::Range<float> editLimits() const noexcept { return limits.load(); }
    bool setLimits(juce::Range<double> bounds)
    {
        const juce::Range<float> next(float(bounds.getStart()), float(bounds.getEnd()));
        return limits.exchange(next) != next;
    }

    const juce::NormalisableRange<float>& getNormalisableRange() const override { return range; }
    float getDefaultValue() const override { return 0.5f; }
    bool isAutomatable() const override { return ordinal <= processor.bandCount(); }
    juce::String getName(int length) const override
    {
        const auto& prefix = name;
        if (length < prefix.length()) return ("Band " + juce::String(ordinal)).substring(0, length);
        const juce::SpinLock::ScopedLockType lock(nameLock);
        return frequency.isEmpty() || prefix.length() + 2 + frequency.length() > length
            ? prefix : prefix + ", " + frequency;
    }
    bool setFrequency(const juce::String& text)
    {
        const juce::SpinLock::ScopedLockType lock(nameLock);
        if (frequency == text) return false;
        frequency = text;
        return true;
    }
    float getValue() const override
    {
        const auto request = pending.load();
        return request && int(request >> 20) == processor.bandCount() ? convertTo0to1(decode(request)) : value.load();
    }
    void setValue(float normalized) override
    {
        const int count = processor.bandCount();
        if (ordinal > count || !std::isfinite(normalized) || processor.stateRestoreBusy_.load()) return;
        const auto db = convertFrom0to1(std::clamp(normalized, 0.f, 1.f));
        const auto step = static_cast<unsigned>(std::lround(db * 1000) + 240000);
        pending.store((static_cast<unsigned>(count) << 20) | step);
        processor.bandWritesPending_.store(true);
    }
    juce::String getText(float normalized, int) const override
    {
        return formatCompact(std::round(convertFrom0to1(normalized) * 1000.0) / 1000.0, 3, nullptr);
    }
    float getValueForText(const juce::String& text) const override
    {
        auto number = text.trim();
        if (number.endsWithIgnoreCase("dB")) number = number.dropLastCharacters(2).trimEnd();
        const auto* start = number.toRawUTF8();
        char* end = nullptr;
        const auto parsed = std::strtof(start, &end);
        return end != start && *end == 0 && std::isfinite(parsed) && parsed >= range.start && parsed <= range.end
            ? convertTo0to1(parsed) : getValue();
    }
    std::optional<double> readRequest(int count, BandWriteMode mode)
    {
        const auto request = mode == BandWriteMode::Commit ? pending.exchange(0) : pending.load();
        if (!request || int(request >> 20) != count) return {};
        return decode(request);
    }
    bool publish(double db)
    {
        const float next = convertTo0to1(static_cast<float>(db));
        return value.exchange(next) != next;
    }
    float publishGestureValue(double db)
    {
        const float next = convertTo0to1(static_cast<float>(db));
        value.store(next);
        return next;
    }
    void notifyGesture(float next)
    {
        beginChangeGesture();
        sendValueChangedMessageToListeners(next);
        endChangeGesture();
    }
private:
    static float decode(unsigned request) { return (int(request & 0xfffff) - 240000) / 1000.f; }
    ToneTraceProcessor& processor;
    const int ordinal;
    static_assert(std::atomic<juce::Range<float>>::is_always_lock_free);
    std::atomic<juce::Range<float>> limits { juce::Range<float>(-60.f, 60.f) };
    const juce::NormalisableRange<float> range;
    std::atomic<float> value { 0.5f };
    std::atomic<unsigned> pending { 0 };
    mutable juce::SpinLock nameLock;
    juce::String frequency;
};

ToneTraceHostBands toneTraceHostBands(const juce::AudioProcessor& processor)
{
    return { static_cast<const ToneTraceProcessor&>(processor).bandCount() };
}

juce::Range<float> toneTraceBandLimits(const juce::AudioProcessorParameter& parameter)
{
    return static_cast<const ToneTraceProcessor::BandParameter&>(parameter).editLimits();
}

juce::String toneTraceGroupName(const juce::AudioProcessorParameterGroup& group)
{
    if (!group.getID().startsWith("bands")) return group.getName();
    const auto slots = group.getParameters(false);
    const int count = static_cast<int>(std::count_if(slots.begin(), slots.end(),
        [](auto* slot) { return slot->isAutomatable(); }));
    if (count == 0 || count == slots.size()) return group.getName();
    const int first = group.getID().getTrailingIntValue();
    return "Bands " + juce::String(first) + "-" + juce::String(first + count - 1);
}

// Float division at the high end of a 30 kHz range can advance the value
// by a millihertz every time JUCE snaps it. Round on a double precision grid.
static juce::NormalisableRange<float> frequencyParameterRange(float low, float high)
{
    juce::NormalisableRange<float> range(low, high,
        [](float a, float b, float x) { return float(a + double(x) * (b - a)); },
        [](float a, float b, float x) { return float((double(x) - a) / (b - a)); },
        [](float a, float b, float x) { return float(std::round(1000.0 * std::clamp(x, a, b)) / 1000.0); });
    range.interval = 0.001f;
    return range;
}

ToneTraceProcessor::ToneTraceProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    using namespace tonetrace::product;

    std::array<std::unique_ptr<juce::AudioParameterFloat>, kImplementedContinuousControls.size()> continuous;
    std::array<std::unique_ptr<juce::AudioParameterBool>, kImplementedToggleControls.size()> toggles;
    stateParameters_.reserve(kImplementedContinuousControls.size() + kImplementedToggleControls.size() + 1);

    for (std::size_t index = 0; index < kImplementedContinuousControls.size(); ++index)
    {
        const auto* control = &kImplementedContinuousControls[index];
        const auto* parameterSpec = control->parameter;
        // Expose safe correction edits to host automation and REAPER/OSARA.
        // Kernel changes still use the existing asynchronous rebuild path.
        auto attributes = juce::AudioParameterFloatAttributes()
            .withAutomatable(supportsHostAutomation(*parameterSpec))
            .withLabel(parameterSpec->unit)
            .withStringFromValueFunction([control](float value, int)
            {
                return juce::String::fromUTF8(formatContinuous(*control, value, false).c_str());
            })
            .withValueFromStringFunction([control](const juce::String& text)
            {
                double parsed = control->parameter->defaultValue;
                return parseContinuous(*control, text.toStdString(), parsed)
                    ? static_cast<float>(parsed)
                    : static_cast<float>(control->parameter->defaultValue);
            });

        const auto low = static_cast<float>(parameterSpec->minimum);
        const auto high = static_cast<float>(parameterSpec->maximum);
        const auto range = index == kCorrectionRangeLowIndex || index == kCorrectionRangeHighIndex
            ? frequencyParameterRange(low, high)
            : juce::NormalisableRange<float>(low, high, static_cast<float>(control->publicResolution));
        continuous[index] = std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { parameterSpec->key, 1 },
            parameterSpec->name,
            range,
            static_cast<float>(parameterSpec->defaultValue),
            attributes);

        continuousParameters_[index] = continuous[index].get();
        stateParameters_.push_back({ juce::Identifier(parameterSpec->key), continuous[index].get() });
    }

    juce::StringArray matchModeChoices;
    for (const auto* choice : kImplementedMatchMode.choices)
        matchModeChoices.add(choice);

    matchMode_ = std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { kImplementedMatchMode.parameter->key, 1 },
        kImplementedMatchMode.parameter->name,
        matchModeChoices,
        kImplementedMatchMode.defaultIndex,
        juce::AudioParameterChoiceAttributes {}.withAutomatable(supportsHostAutomation(*kImplementedMatchMode.parameter)));
    stateParameters_.push_back({ juce::Identifier(kImplementedMatchMode.parameter->key), matchMode_.get() });

    const auto addToggle = [this, &toggles](std::size_t index)
    {
        const auto* spec = kImplementedToggleControls[index];
        toggles[index] = std::make_unique<juce::AudioParameterBool>(
            juce::ParameterID { spec->key, 1 },
            spec->name,
            spec->defaultValue >= 0.5,
            juce::AudioParameterBoolAttributes {}.withAutomatable(supportsHostAutomation(*spec)));
        toggleParameters_[index] = toggles[index].get();
        stateParameters_.push_back({ juce::Identifier(spec->key), toggles[index].get() });
    };
    for (std::size_t i = 0; i < toggleParameters_.size(); ++i) addToggle(i);

    using Group = juce::AudioProcessorParameterGroup;
    auto correction = std::make_unique<Group>("correction", "Correction", " / ");
    for (std::size_t i = 0; i < kConfidenceToneVolumeIndex; ++i)
    {
        correction->addChild(std::move(continuous[i]));
        if (i == kMaximumCorrectionIndex)
            correction->addChild(std::move(toggles[kFullCorrectionRangeIndex]));
        if (i == kCorrectionGainIndex)
            correction->addChild(std::move(toggles[kGuardEnabledIndex]));
    }
    correction->addChild(std::move(toggles[kBypassIndex]));
    addParameterGroup(std::move(correction));
    constexpr int size = tonetrace::ui::bandsPerPage;
    for (int first = 0; first < int(bandParameters_.size()); first += size)
    {
        auto page = std::make_unique<Group>("bands" + juce::String(first + 1),
            "Bands " + juce::String(first + 1) + "-" + juce::String(first + size), " / ");
        for (int i = first; i < first + size; ++i)
        {
            auto band = std::make_unique<BandParameter>(*this, i + 1);
            bandParameters_[i] = band.get();
            page->addChild(std::move(band));
        }
        addParameterGroup(std::move(page));
    }
    auto options = std::make_unique<Group>("options", "Options", " / ");
    options->addChild(std::move(toggles[kToneNotificationsIndex]));
    options->addChild(std::move(continuous[kConfidenceToneVolumeIndex]));
    addParameterGroup(std::move(options));
    publishBandValues();
    activeCaptureMode_.store(matchModeIndex(), std::memory_order_release);
    lockedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
    synchronizeObservedControlState();
    analysisThread_ = std::thread([this] { analysisThreadMain(); });
    startTimerHz(kControlTimerHz);
}

ToneTraceProcessor::~ToneTraceProcessor()
{
    stopTimer();
    stopAnalysisThread();
}

void ToneTraceProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    hostProcessingActive_.store(false, std::memory_order_release);
    offlineStarted_ = false;

    peakTap_.interrupt();
    bandDisplayDirty_.store(true);
    const auto requestedRate = static_cast<int>(std::lround(sampleRate));
    const auto currentPhase = phase_.load(std::memory_order_acquire);
    const bool retained = retainedReference_.load();
    const bool liveCapture = tonetrace::capture::isLiveCapturePhase(currentPhase);
    bool mustResetLiveCapture = false;

    {
        // prepareToPlay may arrive on a host control thread while the JUCE
        // message timer also performs inactive buffer growth. Serialize those
        // two control-plane operations without ever putting a lock on audio.
        const std::lock_guard<std::mutex> lock(captureControlMutex_);
        const int previousRate = captureSampleRate_.load(std::memory_order_acquire);
        const bool preserveLiveCapture = tonetrace::capture::shouldPreserveCaptureAcrossReprepare(
            retained ? tonetrace::capture::WorkflowPhase::CapturingReference : currentPhase,
            previousRate, requestedRate,
            referenceCapture_.capacityFrames > 0 && targetCapture_.capacityFrames > 0);

        captureSampleRate_.store(requestedRate, std::memory_order_release);
        if (preserveLiveCapture)
        {
            const auto mode = static_cast<tonetrace::capture::MatchMode>(
                activeCaptureMode_.load(std::memory_order_acquire));
            const auto seconds = tonetrace::capture::maximumCaptureSeconds(mode);
            referenceCapture_.ensureCapacity(requestedRate, seconds);
            targetCapture_.ensureCapacity(requestedRate, seconds);
        }
        else
        {
            referencePublishedPrefix_.store(0, std::memory_order_release);
            referenceCapture_.release();
            targetCapture_.release();
            mustResetLiveCapture = liveCapture;
            if (retainedReference_.exchange(false)) referenceReady_.store(false);
        }

        captureCapacityFrames_.store(
            std::min(referenceCapture_.capacityFrames, targetCapture_.capacityFrames),
            std::memory_order_release);
    }

    if (mustResetLiveCapture)
    {
        // A real sample-rate change cannot safely retain raw capture samples.
        invalidateAnalysisWork();
        resetWorkflowToReadyForStateLoad();
    }

    const auto corePrepare = correctionController_.prepare(requestedRate, 2);
    if (!corePrepare.accepted)
        setStatus(tonetrace::capture::Status::AnalysisFailed);

    // Host state commonly arrives before prepareToPlay. The textual core state
    // is fully validated in setStateInformation(), then installed here once the
    // sample-rate-specific realtime renderer exists.
    std::string pendingCore;
    bool pendingFrozen = false;
    std::optional<tonetrace::IrRenderSettings> pendingManual;
    double pendingConfidence = 0.0;
    {
        const std::lock_guard<std::mutex> lock(pendingStateMutex_);
        pendingCore = pendingCoreState_;
        pendingFrozen = pendingProfile_ != nullptr;
        pendingManual = pendingManual_;
        pendingConfidence = pendingCoreConfidence_;
    }
    if (!pendingCore.empty() && corePrepare.accepted)
    {
        const auto restored = correctionController_.restoreProjectState(pendingCore, pendingManual);
        if (restored.accepted)
        {
            {
                const std::lock_guard<std::mutex> lock(pendingStateMutex_);
                if (pendingCoreState_ == pendingCore)
                {
                    pendingCoreState_.clear();
                    pendingProfile_.reset();
                    pendingManual_.reset();
                    pendingCoreConfidence_ = 0.0;
                }
            }
            if (pendingFrozen)
                applyRestoredFrozenWorkflow(pendingConfidence);
            else
                resetWorkflowToReadyForStateLoad();
        }
        else
        {
            setStatus(restored.issue == tonetrace::ProfileIssue::RendererBusy
                ? tonetrace::capture::Status::RendererBusy
                : tonetrace::capture::Status::AnalysisFailed);
        }
    }

    if (corePrepare.accepted)
    {
        reconcileAppliedCorrection();
        // A project saved before its last edit finished can contain a newer
        // source grid than its applied filter. Finish that rebuild here so
        // the first realtime block starts with the same EQ as a bounce.
        if (rebuildState_.load() == RebuildState::pending) waitForCorrectionWorker();
    }

    dryBuffer_.setSize(2, std::max(1, samplesPerBlock), false, false, true);
    resetOutputForStart(sampleRate);
    generatedTone_.stop();
    activeToneIsNavigation_ = false;
    pendingWarningTone_.store(false, std::memory_order_release);
    pendingNavigationTone_.store(false, std::memory_order_release);
}

void ToneTraceProcessor::resetOutputForStart(double sampleRate)
{
    soloMonitor_ = {};
    gainSmoother_.reset(sampleRate, kGainSmoothingSeconds);
    const auto currentGain = juce::Decibels::decibelsToGain(
        static_cast<float>(continuousValue(tonetrace::product::kCorrectionGainIndex)));
    gainSmoother_.setCurrentAndTargetValue(currentGain);

    // Global bypass covers the complete JUCE-owned output path (released
    // correction + separate Correction Gain + generated tones). The released
    // realtime core used a 10 ms dry/wet transition; keep that exact timing here
    // because Correction Gain intentionally remains outside the frozen core.
    outputBypass_.prepare(static_cast<int>(std::lround(sampleRate)),
                          toggleParameters_[tonetrace::product::kBypassIndex]->get());
}

void ToneTraceProcessor::setNonRealtime(bool offline) noexcept
{
    juce::AudioProcessor::setNonRealtime(offline);
    // VST3 can repeat this call on every process block.
    if (offlineRendering_.exchange(offline, std::memory_order_acq_rel) == offline) return;
    resetSoloFilter_.store(true, std::memory_order_release);
    offlineStarted_.store(false);
    if (!offline) bumpReportRevision();
    else cancelActiveTones();
}

void ToneTraceProcessor::releaseResources()
{
    peakTap_.interrupt();
    reset();
    stoppedTransportTone_.cancel();
    // Intentionally keep referenceCapture_ / targetCapture_. REAPER and other
    // hosts may deactivate an effect when transport stops; released 1.0.5
    // preserves a live Reference/Target capture across that same-rate lifecycle.
}

void ToneTraceProcessor::reset()
{
    // Keep the released responsibilities separate: CLAP pluginReset resets the
    // correction core's audio history, while ordinary stopTones() workflow
    // transitions do not. Drop queued sounds now and perform both audio-owned
    // resets safely at the next process block.
    // A new band-tone request made after reset remains eligible on resume.
    pendingWarningTone_.store(false, std::memory_order_release);
    pendingNavigationTone_.store(false, std::memory_order_release);
    pendingGeneratedToneStop_.store(true, std::memory_order_release);
    pendingCoreAudioReset_.store(true, std::memory_order_release);
    hostProcessingActive_.store(false, std::memory_order_release);
    if (offlineStarted_.exchange(false)) bumpReportRevision();
}

bool ToneTraceProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet() == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void ToneTraceProcessor::processBlock(juce::AudioBuffer<float>& buffer,
                                      juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    juce::ignoreUnused(midi);
    const auto numSamples = buffer.getNumSamples();
    if (numSamples <= 0) return;
    hostProcessingActive_.store(true, std::memory_order_release);

    if (pendingCoreAudioReset_.exchange(false, std::memory_order_acq_rel))
    {
        correctionController_.resetAudio();
        soloMonitor_ = {};
    }
    if (resetSoloFilter_.exchange(false)) soloMonitor_ = {};
    if (pendingGeneratedToneStop_.exchange(false, std::memory_order_acq_rel))
    {
        generatedTone_.stop();
        activeToneIsNavigation_ = false;
    }

    // Rendering must not advance a live capture or consume its pending reset.
    const bool live = !offlineRendering_.load(std::memory_order_acquire);
    if (!live)
        settleOfflineCorrection();
    else
    {
        peakTap_.push(buffer);
        // Readers use an immutable prefix. Only resets must wait for readers.
        captureWriterCount_.fetch_add(1, std::memory_order_seq_cst);
        if (captureReaderCount_.load(std::memory_order_seq_cst) == 0)
            executePendingAudioCommand();
        if (pendingAudioCommand_.load(std::memory_order_acquire) == 0)
            captureInputSlice(buffer);
        captureWriterCount_.fetch_sub(1, std::memory_order_seq_cst);
    }

    const auto channels = static_cast<std::size_t>(std::min(2, buffer.getNumChannels()));
    if (channels == 0) return;

    // JUCE explicitly permits processBlock() sizes that differ from the
    // samplesPerBlock estimate passed to prepareToPlay(). Keep the dry scratch
    // buffer control-thread allocated, then process an arbitrarily large host
    // block in bounded chunks rather than resizing/allocating on the audio thread.
    const int scratchSamples = dryBuffer_.getNumSamples();
    jassert(scratchSamples > 0 && dryBuffer_.getNumChannels() >= static_cast<int>(channels));
    if (scratchSamples <= 0 || dryBuffer_.getNumChannels() < static_cast<int>(channels)) return;

    const auto targetGain = juce::Decibels::decibelsToGain(
        static_cast<float>(continuousValue(tonetrace::product::kCorrectionGainIndex)));
    gainSmoother_.setTargetValue(targetGain);

    // A settled wet path needs neither a dry copy nor a second mixing pass.
    const bool bypassed = toggleParameters_[tonetrace::product::kBypassIndex]->get();
    for (int offset = 0; offset < numSamples;)
    {
        const int count = std::min(scratchSamples, numSamples - offset);
        const float* inputs[2] { nullptr, nullptr };
        float* outputs[2] { nullptr, nullptr };
        const float* dry[2] { nullptr, nullptr };
        const bool mixDry = bypassed || outputBypass_.wetMix() < 1.0;

        for (std::size_t channel = 0; channel < channels; ++channel)
        {
            if (mixDry)
                dryBuffer_.copyFrom(static_cast<int>(channel), 0, buffer,
                                    static_cast<int>(channel), offset, count);
            inputs[channel] = buffer.getReadPointer(static_cast<int>(channel), offset);
            outputs[channel] = buffer.getWritePointer(static_cast<int>(channel), offset);
            dry[channel] = dryBuffer_.getReadPointer(static_cast<int>(channel));
        }

        // Released 1.0.5 HeadlessPluginCore: identity until a validated profile
        // exists, then zero-latency click-free realtime convolution in place.
        correctionController_.process(inputs, outputs, channels,
                                      static_cast<std::size_t>(count), !live);

        // Apply the 20 ms output trim after correction. Advance once per frame
        // to keep channels aligned regardless of processing block size.
        if (gainSmoother_.isSmoothing())
        {
            for (int sample = 0; sample < count; ++sample)
            {
                const float gain = gainSmoother_.getNextValue();
                for (std::size_t channel = 0; channel < channels; ++channel)
                    outputs[channel][sample] *= gain;
            }
        }
        else if (targetGain != 1.0f)
        {
            for (std::size_t channel = 0; channel < channels; ++channel)
                juce::FloatVectorOperations::multiply(outputs[channel], targetGain, count);
        }

        soloMonitor_.process(outputs, channels, count, soloRange_.load(), captureSampleRate_.load());

        if (live) renderGeneratedTone(outputs, channels, static_cast<std::size_t>(count));

        // The wet signal remains audible during the bypass fade. Limit it
        // before mixing, leaving the original dry signal untouched.
        if (toggleValue(tonetrace::product::kGuardEnabledIndex))
        {
            const float guard = juce::Decibels::decibelsToGain(
                continuousParameters_[tonetrace::product::kEmergencyClipGuardIndex]->get());
            for (std::size_t channel = 0; channel < channels; ++channel)
                for (int sample = 0; sample < count; ++sample)
                    outputs[channel][sample] = juce::jlimit(-guard, guard, outputs[channel][sample]);
        }

        if (mixDry)
            outputBypass_.process(outputs, dry, channels, static_cast<std::size_t>(count), bypassed);
        offset += count;
    }
}

bool ToneTraceProcessor::statusTonesAllowed() const noexcept
{
    return navigationTonesAllowed()
        && phase_.load(std::memory_order_acquire) != tonetrace::capture::WorkflowPhase::Frozen;
}

bool ToneTraceProcessor::navigationTonesAllowed() const noexcept
{
    return !offlineRendering_.load(std::memory_order_acquire)
        && toggleParameters_[tonetrace::product::kToneNotificationsIndex]->get()
        && continuousParameters_[tonetrace::product::kConfidenceToneVolumeIndex]->get() > -59.5F
        && !toggleParameters_[tonetrace::product::kBypassIndex]->get();
}

void ToneTraceProcessor::requestNavigationTone(double frequencyHz) noexcept
{
    if (!std::isfinite(frequencyHz) || frequencyHz <= 0.0 || !navigationTonesAllowed()) return;

    // Released 1.0.5 always queued the audio-thread band tone, then used the
    // asynchronous Windows Beep worker as a fallback only when CLAP was not
    // processing. Preserve that asymmetry exactly.
    pendingNavigationFromHz_.store(frequencyHz, std::memory_order_relaxed);
    pendingNavigationToHz_.store(frequencyHz, std::memory_order_relaxed);
    pendingNavigationDurationMs_.store(125.0, std::memory_order_relaxed);
    pendingNavigationTone_.store(true, std::memory_order_release);

    if (!hostProcessingActive_.load(std::memory_order_acquire) && navigationTonesAllowed())
        stoppedTransportTone_.requestTone(frequencyHz);
}

void ToneTraceProcessor::requestNavigationSweep(double fromHz, double toHz, int bandCount,
                                                double durationMs) noexcept
{
    if (!std::isfinite(fromHz) || !std::isfinite(toHz) || !std::isfinite(durationMs)
        || fromHz <= 0.0 || toHz <= 0.0 || bandCount <= 0 || durationMs <= 0.0
        || !navigationTonesAllowed())
        return;

    // Released 1.0.5 sent stopped-transport page sweeps only to the Beep
    // worker so a stale sweep could not start later when processing resumed.
    if (!hostProcessingActive_.load(std::memory_order_acquire) && navigationTonesAllowed())
    {
        stoppedTransportTone_.requestSweep(fromHz, toHz, bandCount);
        return;
    }

    pendingNavigationFromHz_.store(fromHz, std::memory_order_relaxed);
    pendingNavigationToHz_.store(toHz, std::memory_order_relaxed);
    pendingNavigationDurationMs_.store(durationMs, std::memory_order_relaxed);
    pendingNavigationTone_.store(true, std::memory_order_release);
}

void ToneTraceProcessor::requestWarningTone() noexcept
{
    if (statusTonesAllowed()) pendingWarningTone_.store(true, std::memory_order_release);
}

void ToneTraceProcessor::cancelActiveTones() noexcept
{
    // Match released 1.0.5's stopTones() semantics without stopping the
    // audio-thread-owned oscillator from the message/worker thread. Any tone
    // already rendering is stopped at the next process block; queued
    // navigation/warning tones and the stopped-transport worker are cancelled
    // immediately so an old cue cannot start after a workflow/import change.
    pendingWarningTone_.store(false, std::memory_order_release);
    pendingNavigationTone_.store(false, std::memory_order_release);
    pendingGeneratedToneStop_.store(true, std::memory_order_release);
    stoppedTransportTone_.cancel();
}

void ToneTraceProcessor::startConfidenceTone(int oldLevel, int newLevel) noexcept
{
    if (!statusTonesAllowed() || generatedTone_.active()) return;
    if (const auto sweep = tonetrace::tone::confidenceTransition(oldLevel, newLevel); sweep.has_value())
    {
        activeToneIsNavigation_ = false;
        generatedTone_.start(*sweep, captureSampleRate_.load(std::memory_order_acquire));
    }
}

void ToneTraceProcessor::renderGeneratedTone(float* const* output,
                                             std::size_t channels,
                                             std::size_t count) noexcept
{
    const int sampleRate = captureSampleRate_.load(std::memory_order_acquire);
    if (sampleRate <= 0)
    {
        generatedTone_.stop();
        activeToneIsNavigation_ = false;
        pendingWarningTone_.store(false, std::memory_order_release);
        pendingNavigationTone_.store(false, std::memory_order_release);
        return;
    }

    const bool navigationAllowed = navigationTonesAllowed();
    const bool statusAllowed = statusTonesAllowed();
    if (!navigationAllowed)
    {
        generatedTone_.stop();
        activeToneIsNavigation_ = false;
        pendingWarningTone_.store(false, std::memory_order_release);
        pendingNavigationTone_.store(false, std::memory_order_release);
        return;
    }

    if (pendingNavigationTone_.exchange(false, std::memory_order_acq_rel))
    {
        const double fromHz = pendingNavigationFromHz_.load(std::memory_order_relaxed);
        const double toHz = pendingNavigationToHz_.load(std::memory_order_relaxed);
        const double durationMs = pendingNavigationDurationMs_.load(std::memory_order_relaxed);
        generatedTone_.start({ fromHz, toHz, durationMs }, sampleRate);
        activeToneIsNavigation_ = generatedTone_.active();
    }

    if (pendingWarningTone_.exchange(false, std::memory_order_acq_rel) && statusAllowed)
    {
        generatedTone_.start(tonetrace::tone::warningSweep(), sampleRate);
        activeToneIsNavigation_ = false;
    }

    if (generatedTone_.active() && !activeToneIsNavigation_ && !statusAllowed)
    {
        generatedTone_.stop();
        return;
    }

    if (!generatedTone_.active() || output == nullptr || channels == 0 || count == 0) return;
    const auto linearGain = juce::Decibels::decibelsToGain(
        continuousParameters_[tonetrace::product::kConfidenceToneVolumeIndex]->get());
    generatedTone_.render(output, channels, count, sampleRate, linearGain);
    if (!generatedTone_.active()) activeToneIsNavigation_ = false;
}

void ToneTraceProcessor::executePendingAudioCommand() noexcept
{
    const int command = pendingAudioCommand_.exchange(0, std::memory_order_acq_rel);
    if (command == 1)
    {
        referencePublishedPrefix_.store(0, std::memory_order_release);
        referenceCapture_.reset();
        targetCapture_.reset();
    }
    else if (command == 2)
    {
        targetCapture_.reset();
    }
}

void ToneTraceProcessor::captureInputSlice(juce::AudioBuffer<float>& buffer) noexcept
{
    const auto currentPhase = phase_.load(std::memory_order_acquire);
    tonetrace::capture::CaptureBuffer* destination = nullptr;
    if (currentPhase == tonetrace::capture::WorkflowPhase::CapturingReference)
        destination = &referenceCapture_;
    else if (currentPhase == tonetrace::capture::WorkflowPhase::CapturingTarget)
        destination = &targetCapture_;
    const int sampleRate = captureSampleRate_.load(std::memory_order_acquire);
    if (destination == nullptr || sampleRate <= 0) return;

    const auto channels = static_cast<std::size_t>(std::min(2, buffer.getNumChannels()));
    if (channels == 0) return;
    const float* input[2] { nullptr, nullptr };
    for (std::size_t channel = 0; channel < channels; ++channel)
        input[channel] = buffer.getReadPointer(static_cast<int>(channel));

    const auto mode = static_cast<tonetrace::capture::MatchMode>(
        activeCaptureMode_.load(std::memory_order_acquire));
    const bool wasFull = destination->overflowed;
    const int oldConfidenceLevel = destination->confidenceLevel;
    destination->append(input, channels, static_cast<std::size_t>(buffer.getNumSamples()),
                        sampleRate, mode);
    if (destination->failed())
    {
        if (destination == &referenceCapture_)
        {
            referenceReady_.store(false, std::memory_order_release);
            referencePublishedPrefix_.store(0, std::memory_order_release);
        }
        else
            targetCorrectable_.store(false, std::memory_order_release);
        setStatus(destination->failureStatus());
        return;
    }
    if (destination == &referenceCapture_)
        referencePublishedPrefix_.store((static_cast<std::uint64_t>(destination->frames) << 2)
            | destination->channelCount, std::memory_order_release);

    const auto seconds = destination->validSeconds(sampleRate);
    const auto confidenceLevel = destination->confidenceLevel;
    if (!wasFull && destination->overflowed && statusTonesAllowed())
    {
        activeToneIsNavigation_ = false;
        generatedTone_.startCaptureFull(sampleRate);
    }
    else if (confidenceLevel != oldConfidenceLevel)
        startConfidenceTone(oldConfidenceLevel, confidenceLevel);
    captureSeconds_.store(seconds, std::memory_order_release);
    confidence_.store(static_cast<double>(confidenceLevel) / 3.0, std::memory_order_release);
    curveDriftDb_.store(std::clamp(destination->stability * 60.0, 0.0, 60.0),
                        std::memory_order_release);

    if (currentPhase == tonetrace::capture::WorkflowPhase::CapturingReference)
    {
        const bool ready = destination->readyForSave(sampleRate);
        referenceReady_.store(ready, std::memory_order_release);
        if (ready) captureBlocked_.store(false, std::memory_order_release);
    }
    else
    {
        const bool correctable = confidenceLevel >= 1 || destination->overflowed;
        targetCorrectable_.store(correctable, std::memory_order_release);
        if (correctable) captureBlocked_.store(false, std::memory_order_release);
    }

    if (destination->overflowed)
    {
        setStatus(tonetrace::capture::Status::CaptureFull);
        return;
    }

    if (setupLockedNotice_.load(std::memory_order_acquire))
    {
        setStatus(tonetrace::capture::Status::SetupLocked);
        return;
    }

    if (captureBlocked_.load(std::memory_order_acquire))
    {
        setStatus(currentPhase == tonetrace::capture::WorkflowPhase::CapturingReference
            ? tonetrace::capture::Status::CannotSaveYet
            : tonetrace::capture::Status::InvalidCapture);
        return;
    }

    setStatus(tonetrace::capture::captureStatus(
        currentPhase, confidenceLevel, *destination, sampleRate));
}

juce::AudioParameterFloat& ToneTraceProcessor::continuousParameter(std::size_t index) noexcept
{
    jassert(index < continuousParameters_.size());
    return *continuousParameters_[index];
}

const juce::AudioParameterFloat& ToneTraceProcessor::continuousParameter(std::size_t index) const noexcept
{
    jassert(index < continuousParameters_.size());
    return *continuousParameters_[index];
}

double ToneTraceProcessor::continuousValue(std::size_t index) const noexcept
{
    jassert(index < continuousParameters_.size());
    const auto value = continuousParameters_[index]->get();
    // Normalising 0 dB through JUCE can introduce a few millionths of a dB.
    return index == tonetrace::product::kCorrectionGainIndex && std::abs(value) < 1e-5f ? 0.0 : value;
}

void ToneTraceProcessor::beginContinuousGesture(std::size_t index)
{
    jassert(index < continuousParameters_.size());
    continuousParameters_[index]->beginChangeGesture();
}

void ToneTraceProcessor::setContinuousFromUi(std::size_t index, double value)
{
    jassert(index < continuousParameters_.size());
    const auto& spec = tonetrace::product::kImplementedContinuousControls[index];
    const auto canonical = static_cast<float>(tonetrace::product::canonicalise(spec, value));
    auto* parameter = continuousParameters_[index];
    parameter->setValueNotifyingHost(parameter->convertTo0to1(canonical));
}

void ToneTraceProcessor::endContinuousGesture(std::size_t index)
{
    jassert(index < continuousParameters_.size());
    continuousParameters_[index]->endChangeGesture();
    // Resolution changes the host parameter list. Publish the final grid
    // after the host closes the edit, without waiting for the control timer.
    if (index == tonetrace::product::kCorrectionResolutionIndex
        && !stateRestoreBusy_.load())
        publishBandValues();
}

int ToneTraceProcessor::matchModeIndex() const noexcept
{
    return matchMode_->getIndex();
}

void ToneTraceProcessor::setMatchModeFromUi(int index)
{
    if (captureActive())
    {
        setupLockedNotice_.store(true, std::memory_order_release);
        setStatus(tonetrace::capture::Status::SetupLocked);
        return;
    }

    const auto bounded = std::clamp(index, 0,
        static_cast<int>(tonetrace::product::kImplementedMatchMode.choices.size()) - 1);
    if (bounded == matchModeIndex()) return;
    matchMode_->setValueNotifyingHost(matchMode_->convertTo0to1(static_cast<float>(bounded)));
    lockedMatchModeIndex_.store(bounded, std::memory_order_release);
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
}

void ToneTraceProcessor::setWorkflowFromUi(int step)
{
    if (step < 1 || step > 7) return;
    // Learn commands deliberately restart a capture, even on the same step.
    if (step == workflowStep() && step != 1 && step != 2) return;
    setWorkflowStepFromEngine(step);
    handleWorkflowCommand(step);
}

int ToneTraceProcessor::workflowStep() const noexcept
{
    return lastWorkflowStep_.load(std::memory_order_acquire);
}

int ToneTraceProcessor::statusCode() const noexcept
{
    return status_.load(std::memory_order_acquire);
}

int ToneTraceProcessor::lastCommandCode() const noexcept
{
    return lastCommand_.load(std::memory_order_acquire);
}

double ToneTraceProcessor::captureSeconds() const noexcept
{
    return captureSeconds_.load(std::memory_order_acquire);
}

double ToneTraceProcessor::captureConfidence() const noexcept
{
    return confidence_.load(std::memory_order_acquire);
}

double ToneTraceProcessor::curveDriftDb() const noexcept
{
    return curveDriftDb_.load(std::memory_order_acquire);
}

bool ToneTraceProcessor::captureActive() const noexcept
{
    const auto current = phase_.load(std::memory_order_acquire);
    return current == tonetrace::capture::WorkflowPhase::CapturingReference
        || current == tonetrace::capture::WorkflowPhase::CapturingTarget;
}

bool ToneTraceProcessor::cancelCapture()
{
    using Phase = tonetrace::capture::WorkflowPhase;
    using Status = tonetrace::capture::Status;
    if (!captureActive() || analysisBusy() || stateRestoreBusy_.load() || renderingOffline()) return false;
    const auto previous = phaseBeforeCapture_.load();
    const bool keepReference = phase_.exchange(previous) == Phase::CapturingTarget;
    // Stop new writes before draining the last block. Never wait on the audio thread.
    {
        CaptureReadGuard guard(captureReaderCount_, captureWriterCount_);
        pendingAudioCommand_.store(0);
        retainedReference_.store(keepReference && referencePublishedPrefix_.load() != 0);
        if (!keepReference) referencePublishedPrefix_.store(0);
        referenceReady_.store(keepReference);
        targetCorrectable_.store(false);
        setupLockedNotice_.store(false);
        captureBlocked_.store(false);
        lastCommand_.store(0);
        resetPublishedCaptureStateForCommand(previous, previous == Phase::Frozen ? Status::Frozen
            : previous == Phase::Preview ? Status::Preview : Status::Ready);
    }
    cancelActiveTones();
    setWorkflowStepFromEngine(previous == Phase::Frozen ? 4 : previous == Phase::Preview ? 3 : 0);
    bumpReportRevision();
    return true;
}

juce::String ToneTraceProcessor::correctionNotice() const
{
    const auto current = currentObservedCorrectionSettings();
    if (current[3] >= current[4])
        return "Not applied. Correction Range Low must be below High.\n";
    const auto state = rebuildState_.load();
    bool pending = analysisBusy() || deferredRebuild_.load() || state == RebuildState::pending
        || (profileActive() && matchModeIndex() != lastObservedMatchModeIndex_.load());
    for (std::size_t i = 0; i < current.size(); ++i)
        pending |= std::abs(current[i] - lastObservedCorrectionSettings_[i].load()) > 0.0005;
    if (pending) return "Correction pending. Requested settings are not yet applied.\n";
    if (state == RebuildState::failed) return "Rebuild failed. Requested settings were not applied.\n";
    return {};
}

juce::String ToneTraceProcessor::statusSummary(bool searching) const
{
    const auto currentStatus = static_cast<tonetrace::capture::Status>(statusCode());
    const auto seconds = captureSeconds();
    const auto level = std::clamp(static_cast<int>(std::lround(captureConfidence() * 3.0)), 0, 3);

    juce::String summary;
    if (searching)
        summary = "Finding peaks. A finishes. Escape cancels.";
    else if (currentStatus == tonetrace::capture::Status::Ready && !profileActive() && !captureActive())
        summary = "Graphic EQ ready.";
    else
    {
        summary << "Status: " << tonetrace::capture::statusText(currentStatus) << ".";
        if (lastCommandCode() != 0)
            summary << "\nLast action: " << tonetrace::capture::workflowText(lastCommandCode()) << ".";
        if (captureActive() || seconds > 0.0)
            summary << "\nCapture time: " << formatCompact(seconds, 3, "seconds accepted audio") << ".";
        if (seconds > 0.0 || level > 0)
            summary << "\nConfidence: " << tonetrace::capture::confidenceText(level, seconds > 0.0) << ".";
        if (seconds > 0.0)
            summary << "\nCurve drift: " << formatCompact(curveDriftDb(), 3, "dB") << ".";
    }
    const auto solo = soloSelection();
    if (solo.range.active())
    {
        const bool bypass = toggleValue(tonetrace::product::kBypassIndex);
        summary << "\nSolo " << (solo.locked ? "locked" : "active")
                << (bypass ? ". Bypassed. Restoring the effect will solo " : ". Playback and rendering use ")
                << juce::String(solo.range.low, 1) << " to " << juce::String(solo.range.high, 1) << " Hz.";
    }
    return summary;
}


std::unique_ptr<tonetrace::ProfileSnapshot> ToneTraceProcessor::profileSnapshotCopy() const
{
    // Hosts can read or automate a band between state load and prepareToPlay.
    // Keep using the decoded match until the renderer takes over.
    {
        const std::lock_guard<std::mutex> lock(pendingStateMutex_);
        if (pendingProfile_) return std::make_unique<tonetrace::ProfileSnapshot>(*pendingProfile_);
    }
    return correctionController_.snapshotCopy();
}

tonetrace::IrRenderSettings ToneTraceProcessor::graphRenderSettings() const
{
    tonetrace::IrRenderSettings render;
    // Before activation there is no host Nyquist limit yet. An artificial
    // 8 kHz rate would mask and discard valid writes above 3996 Hz.
    const int rate = correctionController_.sampleRate();
    render.sampleRate = rate > 0 ? rate : 48000;
    render.correctionStrength = continuousValue(tonetrace::product::kCorrectionStrengthIndex);
    render.correctionSharpness = continuousValue(tonetrace::product::kCorrectionSharpnessIndex);
    render.correctionGainDb = continuousValue(tonetrace::product::kCorrectionGainIndex);
    render.rangeLowHz = continuousValue(tonetrace::product::kCorrectionRangeLowIndex);
    render.rangeHighHz = continuousValue(tonetrace::product::kCorrectionRangeHighIndex);
    render.manualGains = manualGainsCopy();
    return render;
}

double ToneTraceProcessor::graphMaximumCorrectionDb() const noexcept
{
    return toggleValue(tonetrace::product::kFullCorrectionRangeIndex)
        ? 60.0
        : continuousValue(tonetrace::product::kMaximumCorrectionIndex);
}

std::vector<double> ToneTraceProcessor::manualGainsCopy() const
{
    const std::lock_guard<std::mutex> lock(manualStateMutex_);
    return tonetrace::jucebridge::projectBands(sourceBands_, static_cast<std::size_t>(bandCount()));
}

int ToneTraceProcessor::bandCount() const noexcept
{
    return std::clamp(static_cast<int>(std::lround(
        continuousValue(tonetrace::product::kCorrectionResolutionIndex))), 1, 120);
}

std::pair<double, double> ToneTraceProcessor::bandFrequencyRangeHz() const
{
    const auto snapshot = profileSnapshotCopy();
    return tonetrace::jucebridge::bandRange(snapshot.get());
}

double ToneTraceProcessor::bandFrequencyHz(std::size_t index) const
{
    const int count = bandCount();
    const auto snapshot = profileSnapshotCopy();
    return tonetrace::jucebridge::bandFrequencyHz(snapshot.get(), index, static_cast<std::size_t>(count));
}

double ToneTraceProcessor::bandValueDb(std::size_t index) const
{
    const auto snapshot = profileSnapshotCopy();
    const auto settings = graphRenderSettings();
    if (index >= settings.manualGains.size()) return 0.0;
    const auto hz = tonetrace::jucebridge::bandFrequencyHz(snapshot.get(), index, settings.manualGains.size());
    const auto at = tonetrace::jucebridge::bandCorrection(snapshot.get(), settings, graphMaximumCorrectionDb(), hz);
    return faderTotalDb(at, settings.manualGains[index]);
}

void ToneTraceProcessor::FaderExtensions::retain(const ToneTraceBandDisplayState& bands, std::size_t index)
{
    const auto range = bands.editRange(index);
    if (range.getStart() >= -bands.limitDb && range.getEnd() <= bands.limitDb) return;
    if (low.size() != bands.finalDb.size() || limit != bands.limitDb)
    {
        limit = bands.limitDb;
        low.assign(bands.finalDb.size(), 0);
        high.assign(bands.finalDb.size(), 0);
    }
    low[index] = std::min(low[index], range.getStart());
    high[index] = std::max(high[index], range.getEnd());
}

ToneTraceBandDisplayState ToneTraceProcessor::bandDisplayState() const
{
    return bandDisplayFor(profileSnapshotCopy().get());
}

ToneTraceBandDisplayState ToneTraceProcessor::bandDisplayFor(const tonetrace::ProfileSnapshot* snapshot) const
{
    ToneTraceBandDisplayState state;
    const auto settings = graphRenderSettings();
    const auto count = settings.manualGains.size();
    static const auto flat = tonetrace::jucebridge::manualBase(1);
    const auto& model = snapshot ? snapshot->uncappedModel : flat;
    state.limitDb = snapshot ? graphMaximumCorrectionDb() : 60.0;
    state.lowHz = std::max(settings.rangeLowHz, model.analysisLowHz);
    state.highHz = std::min({ settings.rangeHighHz, model.analysisHighHz, settings.sampleRate * 0.4995 });
    state.frequenciesHz.reserve(count);
    state.automaticDb.reserve(count);
    state.finalDb.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const double hz = tonetrace::jucebridge::bandFrequencyHz(snapshot, i, count);
        const auto at = tonetrace::jucebridge::bandCorrection(snapshot, settings, state.limitDb, hz);
        state.frequenciesHz.push_back(hz);
        state.automaticDb.push_back(at.automaticDb);
        state.finalDb.push_back(faderTotalDb(at, settings.manualGains[i]));
    }
    state.limits.reserve(count);
    const std::lock_guard<std::mutex> lock(manualStateMutex_);
    const bool retained = extensions_.limit == state.limitDb && extensions_.low.size() == count;
    for (std::size_t i = 0; i < count; ++i)
    {
        const double low = retained ? std::min(-state.limitDb, extensions_.low[i]) : -state.limitDb;
        const double high = retained ? std::max(state.limitDb, extensions_.high[i]) : state.limitDb;
        // Respect the maximum stored trim even if Strength has since changed.
        state.limits.emplace_back(std::min(state.finalDb[i], std::max(low, state.automaticDb[i] - 120.0)),
                                  std::max(state.finalDb[i], std::min(high, state.automaticDb[i] + 120.0)));
    }
    return state;
}

juce::Result ToneTraceProcessor::setBandValueDb(std::size_t index, double finalDb, int expectedResolution)
{
    std::unique_lock<std::mutex> transaction(bandCommitMutex_);
    if (analysisBusy())
        return juce::Result::fail("Analysis in progress. Try the band edit again when it finishes.");
    const int count = bandCount();
    if (expectedResolution != 0 && expectedResolution != count)
        return juce::Result::fail("Band resolution changed. Edit cancelled. Previous value kept.");
    if (index >= static_cast<std::size_t>(count) || !std::isfinite(finalDb))
        return juce::Result::fail("Invalid band or gain. Previous value kept.");

    const auto bands = bandDisplayState();
    if (bands.finalDb.size() != static_cast<std::size_t>(count))
        return juce::Result::fail("Band resolution changed. Edit cancelled. Previous value kept.");
    // Neutralizing a masked fader explicitly clears its stored trim.
    const bool masked = bands.outsideRange(bands.frequenciesHz[index]);
    if (masked && finalDb != 0.0)
        return juce::Result::fail("Band outside the correction range. Previous value kept.");
    const auto desired = bands.editRange(index).clipValue(finalDb);
    const double trim = std::clamp(desired - bands.automaticDb[index], -120.0, 120.0);
    auto& band = *bandParameters_[index];
    // Only a valid gesture supersedes the preceding host request. A write
    // arriving after this exchange belongs to the next control tick.
    const auto previous = band.readRequest(count, BandWriteMode::Commit);
    bool changed = false;
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        const bool needsEdit = masked
            ? !sourceBands_.empty() && (sourceBands_.size() != bands.finalDb.size() || sourceBands_[index] != 0.0)
            : std::abs(desired - bands.finalDb[index]) >= 2.0e-12;
        if (needsEdit)
        {
            auto edited = sourceBands_;
            tonetrace::jucebridge::editBand(edited, bands.finalDb.size(), index, trim);
            if (edited != sourceBands_)
            {
                extensions_.retain(bands, index);
                sourceBands_ = std::move(edited);
                changed = true;
            }
        }
    }
    if (!changed && (!previous || std::abs(*previous - desired) < 0.0005))
        return juce::Result::ok();

    band.setLimits(bands.editRange(index));
    const float next = band.publishGestureValue(desired);
    if (changed) queueAnalysisJob(AnalysisJobKind::RebuildProfile);
    // A host may synchronously save or send another value during a gesture.
    transaction.unlock();
    band.notifyGesture(next);
    return juce::Result::ok();
}

juce::Result ToneTraceProcessor::neutralizeBand(std::size_t index)
{
    return setBandValueDb(index, 0.0);
}

// Menu state only. Do not copy spectra or analyse live audio just to open a menu.
std::pair<bool, bool> ToneTraceProcessor::availableCaptures(const tonetrace::ProfileSnapshot* profile) const
{
    const auto phase = phase_.load();
    const bool live = referenceReady() && (retainedReference_.load() || phase == tonetrace::capture::WorkflowPhase::CapturingReference
                                         || phase == tonetrace::capture::WorkflowPhase::CapturingTarget);
    const std::lock_guard<std::mutex> guard(manualStateMutex_);
    return { importedReference_ ? importedReference_->fftSize != 1
                                : live || (profile && profile->reference.fftSize != 1),
             importedTarget_ ? importedTarget_->fftSize != 1
                             : profile && profile->target.fftSize != 1 };
}

std::optional<tonetrace::SpectrumCapture> ToneTraceProcessor::exportableReference() const
{
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        if (importedReference_.has_value())
        {
            if (importedReference_->fftSize == 1) return std::nullopt;
            return importedReference_;
        }
    }
    const auto phase = phase_.load(std::memory_order_acquire);
    const bool liveReference = referenceReady_.load(std::memory_order_acquire)
        && (retainedReference_.load() || phase == tonetrace::capture::WorkflowPhase::CapturingReference
            || phase == tonetrace::capture::WorkflowPhase::CapturingTarget);
    if (liveReference)
    {
        try
        {
            // Pin storage against reset/reallocation, then copy only the prefix
            // published by the audio thread. New input appends beyond this prefix.
            tonetrace::AudioBuffer audio;
            {
                const std::lock_guard<std::mutex> lock(captureControlMutex_);
                CaptureReadGuard readGuard(captureReaderCount_, captureWriterCount_);
                const auto prefix = referencePublishedPrefix_.load(std::memory_order_acquire);
                const auto frames = static_cast<std::size_t>(prefix >> 2);
                const auto channels = static_cast<std::size_t>(prefix & 3);
                if (frames == 0 || channels == 0 || channels > 2)
                    return std::nullopt;
                audio.sampleRate = captureSampleRate_.load(std::memory_order_acquire);
                audio.channels.resize(channels);
                for (std::size_t channel = 0; channel < channels; ++channel)
                    audio.channels[channel].assign(referenceCapture_.channels[channel].begin(),
                        referenceCapture_.channels[channel].begin() + static_cast<std::ptrdiff_t>(frames));
            }

            tonetrace::MatchEngine engine;
            auto settings = currentCorrectionSettings();
            tonetrace::MatchSettings match;
            match.mode = settings.mode;
            match.rangeLowHz = 10.0;
            match.rangeHighHz = 30000.0;
            match.resolution = settings.resolution;
            match.maximumCorrectionDb = 60.0;
            return engine.capture(audio, match);
        }
        catch (...) { return std::nullopt; }
    }
    if (const auto snapshot = correctionController_.snapshotCopy(); snapshot != nullptr && snapshot->reference.fftSize != 1)
        return snapshot->reference;
    return std::nullopt;
}

std::optional<tonetrace::SpectrumCapture> ToneTraceProcessor::exportableTarget() const
{
    // A just-imported Target is the user's current spectrum even while its
    // background analysis is still running (or if that analysis is rejected).
    // Match the Reference export precedence instead of preferring the previous
    // committed snapshot.
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        if (importedTarget_.has_value())
        {
            if (importedTarget_->fftSize == 1) return std::nullopt;
            return importedTarget_;
        }
    }
    if (const auto snapshot = correctionController_.snapshotCopy(); snapshot != nullptr && snapshot->target.fftSize != 1)
        return snapshot->target;
    return std::nullopt;
}

juce::String ToneTraceProcessor::captureExportCorrection(ExportCorrection& out) const
{
    const auto rate = correctionController_.sampleRate();
    if (rate <= 0) return "Audio engine is not prepared.";
    const auto requested = currentCorrectionSettings();
    if (requested.rangeLowHz >= requested.rangeHighHz)
        return "Set Correction Range High above Correction Range Low before exporting.";

    std::optional<tonetrace::IrRenderSettings> manual;
    out.learned = correctionController_.snapshotCopy(&manual);
    const auto state = rebuildState_.load();
    if (state == RebuildState::failed)
        return "Rebuild failed. Resolve the correction settings before exporting.";
    if (stateRestoreBusy_.load() || analysisBusy() || deferredRebuild_.load() || state == RebuildState::pending
        || !correctionMatches(requested, out.learned.get(), manual))
        return "Correction pending. Wait for it to finish before exporting.";

    // Render only accepted settings. The independent output trim and the
    // inactive cap under Full Correction Range are not stored in the kernel.
    if (out.learned) out.render = out.learned->renderSettings;
    else if (manual) out.render = std::move(*manual);
    else
    {
        // Identity plus a live gain change is a valid gain-only export.
        out.render.sampleRate = rate;
        out.render.correctionStrength = requested.correctionStrength;
        out.render.correctionSharpness = requested.correctionSharpness;
        out.render.rangeLowHz = requested.rangeLowHz;
        out.render.rangeHighHz = requested.rangeHighHz;
    }
    out.render.correctionGainDb = continuousValue(tonetrace::product::kCorrectionGainIndex);
    if (!out.learned && !tonetrace::hasManualCorrection(out.render))
        return "No matching curve is available to export yet.";
    if (out.render.manualGains.empty())
        out.render.manualGains.assign(static_cast<std::size_t>(requested.resolution), 0.0);
    out.fullCorrectionRange = requested.fullCorrectionRange;
    out.maximumCorrectionDb = out.learned && !out.fullCorrectionRange
        ? out.learned->matchSettings.maximumCorrectionDb : requested.maximumCorrectionDb;
    return {};
}

juce::String ToneTraceProcessor::correctionExportError() const
{
    ExportCorrection correction;
    return captureExportCorrection(correction);
}

std::optional<tonetrace::AudioBuffer> ToneTraceProcessor::exportableImpulseResponse(
    juce::String* error, tonetrace::monitor::Range range) const
{
    ExportCorrection correction;
    auto reason = captureExportCorrection(correction);
    if (reason.isEmpty() && range.active() && range != soloSelection().range)
        reason = "Solo changed. Choose the impulse response range again.";
    if (error != nullptr) *error = reason;
    if (reason.isNotEmpty()) return std::nullopt;

    tonetrace::AudioBuffer audio;
    audio.sampleRate = correction.render.sampleRate;
    if (correction.learned)
    {
        correction.learned->renderSettings = std::move(correction.render);
        audio.channels = { tonetrace::renderProfileKernel(*correction.learned) };
    }
    else
        audio.channels = { tonetrace::renderManualCorrectionIr(correction.render) };
    if (range.active())
    {
        tonetrace::monitor::Filter filter;
        filter.tune(range, audio.sampleRate);
        auto& channel = audio.channels.front();
        channel.resize(channel.size() + static_cast<std::size_t>(std::ceil(audio.sampleRate * range.tailSeconds())));
        for (auto& sample : channel) sample = filter.run(sample, 0);
    }
    return audio;
}

std::optional<tonetrace::jucebridge::ModelFile> ToneTraceProcessor::exportableModel(bool withEdits) const
{
    using namespace tonetrace::jucebridge;
    if (!withEdits)
        if (auto learned = correctionController_.snapshotCopy())
            return ModelFile { std::move(learned->uncappedModel), std::nullopt };

    ExportCorrection correction;
    if (captureExportCorrection(correction).isNotEmpty()) return std::nullopt;
    auto& render = correction.render;
    CorrectionEdits edits;
    edits.manualOnly = !correction.learned;
    edits.maximumCorrectionDb = correction.maximumCorrectionDb;
    edits.fullCorrectionRange = correction.fullCorrectionRange;
    edits.correctionStrength = render.correctionStrength;
    edits.correctionSharpness = render.correctionSharpness;
    edits.correctionGainDb = render.correctionGainDb;
    edits.rangeLowHz = render.rangeLowHz;
    edits.rangeHighHz = render.rangeHighHz;
    edits.manualGains = std::move(render.manualGains);
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        if (!sourceBands_.empty() && sourceBands_.size() != edits.manualGains.size())
        {
            if (!matchesProjection(sourceBands_, edits.manualGains))
                return std::nullopt;
            edits.sourceBands = sourceBands_;
        }
    }
    auto model = correction.learned ? std::move(correction.learned->uncappedModel)
                                    : manualBase(static_cast<int>(edits.manualGains.size()));
    return ModelFile { std::move(model), std::move(edits) };
}

bool ToneTraceProcessor::correctionHasEdits() const
{
    const auto file = exportableModel(true);
    return file.has_value() && !file->edits->manualOnly
        && tonetrace::jucebridge::changesLearnedCorrection(file->model, *file->edits);
}

ToneTraceTransferResult ToneTraceProcessor::importReference(const tonetrace::SpectrumCapture& capture)
{
    try { tonetrace::validateSpectrumCapture(capture); }
    catch (const std::exception& e) { return { false, juce::String::fromUTF8(e.what()) }; }
    if (capture.points.size() > kMaximumPersistedCapturePoints)
        return { false, "Reference curve has too many points to save and reload (maximum 100000)." };
    const int rate = correctionController_.sampleRate();
    if (rate <= 0) return { false, "Audio engine is not prepared." };
    const auto [rangeLowHz, rangeHighHz] = currentTransferRangeHz(20.0, 20000.0);
    const auto check = tonetrace::assessCaptureImport(capture, rangeLowHz, rangeHighHz, rate);
    if (!check.usable) return { false, juce::String::fromUTF8(check.reason.c_str()) };

    cancelActiveTones();
    invalidateAnalysisWork();
    // Reference import also starts live Target capture, so it is a capture
    // request even though it does not pass through the workflow buttons.
    ensureCaptureCapacityForMode(currentMatchMode());
    if (!captureBuffersReadyForMode(currentMatchMode()))
        return { false, "Capture storage is not ready." };
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        importedReference_ = capture;
        importedTarget_.reset();
    }
    bumpReportRevision();
    referenceReady_.store(true, std::memory_order_release);
    targetCorrectable_.store(false, std::memory_order_release);
    activeCaptureMode_.store(static_cast<int>(currentMatchMode()), std::memory_order_release);
    lockedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
    captureBlocked_.store(false, std::memory_order_release);
    setupLockedNotice_.store(false, std::memory_order_release);
    pendingAudioCommand_.store(2, std::memory_order_release);
    if (!captureActive()) phaseBeforeCapture_.store(phase_.load());
    retainedReference_.store(false);
    phase_.store(tonetrace::capture::WorkflowPhase::CapturingTarget, std::memory_order_release);
    captureSeconds_.store(0.0, std::memory_order_release);
    confidence_.store(0.0, std::memory_order_release);
    curveDriftDb_.store(60.0, std::memory_order_release);
    setStatus(tonetrace::capture::Status::ImportedReference);
    setWorkflowStepFromEngine(2);
    return { true, check.truncatedByNyquist
        ? "Reference imported; content above this project's Nyquist will not be applied."
        : juce::String{} };
}

ToneTraceTransferResult ToneTraceProcessor::importTarget(const tonetrace::SpectrumCapture& capture)
{
    if (continuousValue(tonetrace::product::kCorrectionRangeLowIndex)
        >= continuousValue(tonetrace::product::kCorrectionRangeHighIndex))
        return { false, "Correction Range Low must be below High." };
    try { tonetrace::validateSpectrumCapture(capture); }
    catch (const std::exception& e) { return { false, juce::String::fromUTF8(e.what()) }; }
    if (capture.points.size() > kMaximumPersistedCapturePoints)
        return { false, "Target curve has too many points to save and reload (maximum 100000)." };
    const int rate = correctionController_.sampleRate();
    if (rate <= 0) return { false, "Audio engine is not prepared." };
    const auto [rangeLowHz, rangeHighHz] = currentTransferRangeHz(20.0, 20000.0);
    const auto check = tonetrace::assessCaptureImport(capture, rangeLowHz, rangeHighHz, rate);
    if (!check.usable) return { false, juce::String::fromUTF8(check.reason.c_str()) };

    bool hasImportedReference = false;
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        hasImportedReference = importedReference_.has_value();
    }
    const auto phase = phase_.load(std::memory_order_acquire);
    const bool hasLiveReference = referenceReady_.load(std::memory_order_acquire)
        && (retainedReference_.load() || phase == tonetrace::capture::WorkflowPhase::CapturingReference
            || phase == tonetrace::capture::WorkflowPhase::CapturingTarget);
    if (!hasImportedReference && !hasLiveReference)
    {
        setStatus(tonetrace::capture::Status::InvalidCapture);
        requestWarningTone();
        return { false, "Import a Reference curve before importing a Target curve." };
    }

    cancelActiveTones();
    // Match the released CLAP transaction: publish the imported Target first,
    // close capture, then let the normal analysis worker build/commit the new
    // profile. This keeps file-dialog/UI work bounded and leaves the last
    // known-good correction active until the replacement is accepted.
    invalidateAnalysisWork();
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        importedTarget_ = capture;
    }
    bumpReportRevision();
    captureBlocked_.store(false, std::memory_order_release);
    setupLockedNotice_.store(false, std::memory_order_release);
    targetCorrectable_.store(false, std::memory_order_release);
    pendingAudioCommand_.store(0, std::memory_order_release);
    phase_.store(tonetrace::capture::WorkflowPhase::Preview, std::memory_order_release);
    setStatus(tonetrace::capture::Status::ImportedTarget);
    analysisBusy_.store(true, std::memory_order_release);
    setWorkflowStepFromEngine(3);
    queueAnalysisJob(AnalysisJobKind::AnalyzeCaptured);
    return { true, check.truncatedByNyquist
        ? "Target imported; content above this project's Nyquist will not be applied."
        : juce::String{} };
}

void ToneTraceProcessor::applyModelControls(const tonetrace::CorrectionModel& model,
    const tonetrace::jucebridge::CorrectionEdits* edits)
{
    // Both import paths reach this point only after a successful commit.
    // Discard edits queued for the previous model, even at the same resolution.
    clearBandAutomation();
    if (!edits || !edits->manualOnly) setMatchModeFromUi(static_cast<int>(model.mode));
    setContinuousFromUi(tonetrace::product::kCorrectionResolutionIndex, model.resolution);
    setContinuousFromUi(tonetrace::product::kCorrectionRangeLowIndex, edits ? edits->rangeLowHz : model.analysisLowHz);
    setContinuousFromUi(tonetrace::product::kCorrectionRangeHighIndex, edits ? edits->rangeHighHz : model.analysisHighHz);
    if (edits != nullptr)
    {
        setContinuousFromUi(tonetrace::product::kMaximumCorrectionIndex, edits->maximumCorrectionDb);
        setToggleFromUi(tonetrace::product::kFullCorrectionRangeIndex, edits->fullCorrectionRange);
        setContinuousFromUi(tonetrace::product::kCorrectionStrengthIndex, edits->correctionStrength);
        setContinuousFromUi(tonetrace::product::kCorrectionSharpnessIndex, edits->correctionSharpness);
        setContinuousFromUi(tonetrace::product::kCorrectionGainIndex, edits->correctionGainDb);
    }
}

ToneTraceTransferResult ToneTraceProcessor::importModel(const tonetrace::CorrectionModel& model,
    const tonetrace::jucebridge::CorrectionEdits* edits)
{
    try { tonetrace::validateCorrectionModel(model); }
    catch (const std::exception& e) { return { false, juce::String::fromUTF8(e.what()) }; }
    if (model.resolution < 1 || model.resolution > kMaximumPersistedBands)
        return { false, "Correction model resolution must be between 1 and 120 bands." };
    if (edits != nullptr && edits->manualGains.size() != static_cast<std::size_t>(model.resolution))
        return { false, "Correction model has edits for another number of bands." };
    if (edits && !edits->sourceBands.empty()
        && (edits->sourceBands.size() > kMaximumPersistedBands
            || !tonetrace::jucebridge::matchesProjection(edits->sourceBands, edits->manualGains)))
        return { false, "Original edits do not match the saved bands." };
    const int rate = correctionController_.sampleRate();
    if (rate <= 0) return { false, "Audio engine is not prepared." };
    if (edits && edits->manualOnly)
    {
        auto settings = currentCorrectionSettings();
        settings.resolution = model.resolution;
        settings.rangeLowHz = edits->rangeLowHz;
        settings.rangeHighHz = edits->rangeHighHz;
        settings.manualGains = edits->manualGains;
        settings.correctionStrength = edits->correctionStrength;
        settings.correctionSharpness = edits->correctionSharpness;
        settings.maximumCorrectionDb = edits->maximumCorrectionDb;
        settings.fullCorrectionRange = edits->fullCorrectionRange;
        invalidateAnalysisWork();
        const auto result = correctionController_.commitManualCorrection(settings);
        if (!result.accepted) return { false, juce::String::fromUTF8(result.message.c_str()) };
        resetWorkflowToReadyForStateLoad();
        hasProfile_.store(false);
        tailSeconds_.store(result.committedTailSeconds);
        applyModelControls(model, edits);
        {
            const std::lock_guard<std::mutex> guard(manualStateMutex_);
            extensions_ = {};
            sourceBands_ = edits->sourceBands.empty() ? edits->manualGains : edits->sourceBands;
            importedReference_.reset();
            importedTarget_.reset();
        }
        synchronizeObservedControlState();
        bumpReportRevision();
        sendChangeMessage();
        return { true, {} };
    }
    const auto [rangeLowHz, rangeHighHz] = edits != nullptr
        ? std::pair<double, double> { edits->rangeLowHz, edits->rangeHighHz }
        : currentTransferRangeHz(10.0, 30000.0);
    const auto check = tonetrace::assessModelImport(model, rangeLowHz, rangeHighHz, rate);
    if (!check.usable) return { false, juce::String::fromUTF8(check.reason.c_str()) };

    // Build the complete candidate first. Nothing visible or persistent is
    // published until the realtime core accepts this model.
    tonetrace::SpectrumCapture reference, target;
    reference.sampleRate = target.sampleRate = rate;
    reference.fftSize = target.fftSize = 1;
    reference.acceptedFrames = target.acceptedFrames = 3;
    reference.confidence = target.confidence = 1.0;
    reference.points.reserve(model.nodes.size()); target.points.reserve(model.nodes.size());
    for (const auto& node : model.nodes)
    {
        reference.points.push_back({ node.frequencyHz, 0.0, 1.0, 0.0 });
        target.points.push_back({ node.frequencyHz, -node.gainDb, 1.0, 0.0 });
    }

    const auto oldSettings = currentCorrectionSettings();
    tonetrace::ProfileSnapshot candidate;
    candidate.reference = reference;
    candidate.target = target;
    candidate.uncappedModel = model;
    candidate.matchSettings.mode = model.mode;
    candidate.matchSettings.resolution = model.resolution;
    candidate.matchSettings.rangeLowHz = model.analysisLowHz;
    candidate.matchSettings.rangeHighHz = model.analysisHighHz;
    candidate.matchSettings.maximumCorrectionDb = oldSettings.fullCorrectionRange ? 60.0 : oldSettings.maximumCorrectionDb;
    candidate.renderSettings.sampleRate = rate;
    candidate.renderSettings.correctionStrength = oldSettings.correctionStrength;
    candidate.renderSettings.correctionSharpness = oldSettings.correctionSharpness;
    candidate.renderSettings.correctionGainDb = 0.0;
    candidate.renderSettings.rangeLowHz = model.analysisLowHz;
    candidate.renderSettings.rangeHighHz = model.analysisHighHz;
    candidate.renderSettings.manualGains.assign(static_cast<std::size_t>(std::max(1, model.resolution)), 0.0);
    if (edits != nullptr)
    {
        candidate.matchSettings.maximumCorrectionDb = edits->fullCorrectionRange ? 60.0 : edits->maximumCorrectionDb;
        candidate.renderSettings.correctionStrength = edits->correctionStrength;
        candidate.renderSettings.correctionSharpness = edits->correctionSharpness;
        candidate.renderSettings.rangeLowHz = edits->rangeLowHz;
        candidate.renderSettings.rangeHighHz = edits->rangeHighHz;
        candidate.renderSettings.manualGains = edits->manualGains;
    }

    invalidateAnalysisWork();
    const auto result = correctionController_.commitSnapshot(candidate);
    if (!result.accepted)
    {
        setStatus(result.issue == tonetrace::ProfileIssue::RendererBusy
            ? tonetrace::capture::Status::RendererBusy
            : tonetrace::capture::Status::InvalidCapture);
        if (result.issue != tonetrace::ProfileIssue::RendererBusy) requestWarningTone();
        return { false, juce::String::fromUTF8(result.message.c_str()) };
    }

    // Commit succeeded. Now publish the imported model's control/state view as
    // one transaction. These calls may notify the host but cannot invalidate the
    // already accepted correction.
    applyModelControls(model, edits);
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        extensions_ = {};
        sourceBands_ = edits && !edits->sourceBands.empty() ? edits->sourceBands
                                                            : candidate.renderSettings.manualGains;
        // Keep the internal pair for Learn Target. One-point FFT metadata
        // marks the synthetic spectra in both live and restored profiles.
        importedReference_ = reference;
        importedTarget_ = target;
    }
    bumpReportRevision();

    synchronizeObservedControlState();
    hasProfile_.store(true, std::memory_order_release);
    tailSeconds_.store(candidate.renderSettings.durationSeconds, std::memory_order_release);
    referenceReady_.store(true, std::memory_order_release);
    targetCorrectable_.store(false, std::memory_order_release);
    phase_.store(tonetrace::capture::WorkflowPhase::Frozen, std::memory_order_release);
    retainedReference_.store(false);
    // Synthetic spectra reconstruct the EQ but carry no capture telemetry.
    captureSeconds_.store(0.0, std::memory_order_release);
    confidence_.store(0.0, std::memory_order_release);
    curveDriftDb_.store(0.0, std::memory_order_release);
    setStatus(tonetrace::capture::Status::Frozen);
    setWorkflowStepFromEngine(4);
    return { true, check.truncatedByNyquist
        ? "Model imported; correction above this project's Nyquist will not be applied."
        : juce::String{} };
}

void ToneTraceProcessor::timerCallback()
{
    if (stateRestoreBusy_.load(std::memory_order_acquire)) return;
    const bool offline = renderingOffline();
    if (!offline && (!navigationTonesAllowed() || hostProcessingActive_.load(std::memory_order_acquire)))
        stoppedTransportTone_.cancel();
    // Workflow first: a command held during Correct may start a recapture and
    // should win before we schedule any now-obsolete post-profile rebuild.
    consumeDeferredWorkflowCommand();
    consumeMatchModeChange();
    if (!offline) consumeCorrectionSettingChanges();

    if (pendingReferenceStartAfterCapacity_.load(std::memory_order_acquire))
    {
        // Also handles a capture request made before the host prepares audio.
        ensureCaptureCapacityForMode(currentMatchMode());
        if (captureBuffersReadyForMode(currentMatchMode()))
        {
            pendingReferenceStartAfterCapacity_.store(false, std::memory_order_release);
            handleWorkflowCommand(1);
        }
    }

    // This is a non-blocking control-thread cleanup; it returns immediately if
    // the analysis worker currently owns the released core.
    if (!offline) correctionController_.collectRetiredKernels();
    // Keep the host parameter list current even when drawing is suspended.
    if (!offline || bandCount() != publishedBandCount_)
        publishBandValues();
    if (offline) return;
    const std::array<double, 5> status { double(statusCode()), double(lastCommandCode()),
        captureSeconds(), captureConfidence(), curveDriftDb() };
    const bool statusChanged = status != publishedStatus_;
    publishedStatus_ = status;
    const auto revision = reportRevision();
    if (statusChanged || revision != publishedReportRevision_)
    {
        publishedReportRevision_ = revision;
        sendChangeMessage();
    }
}

void ToneTraceProcessor::consumeMatchModeChange()
{
    const int requested = matchModeIndex();
    if (captureActive())
    {
        const int locked = lockedMatchModeIndex_.load(std::memory_order_acquire);
        if (requested != locked)
        {
            setupLockedNotice_.store(true, std::memory_order_release);
            setStatus(tonetrace::capture::Status::SetupLocked);
            matchMode_->setValueNotifyingHost(
                matchMode_->convertTo0to1(static_cast<float>(locked)));
        }
        return;
    }

    lockedMatchModeIndex_.store(requested, std::memory_order_release);
}

void ToneTraceProcessor::consumeDeferredWorkflowCommand()
{
    if (analysisBusy_.load(std::memory_order_acquire)
        || stateRestoreBusy_.load(std::memory_order_acquire))
        return;

    const int command = deferredWorkflowCommand_.exchange(0, std::memory_order_acq_rel);
    if (command != 0) handleWorkflowCommand(command);
}

// During a bounce, never depend on the message loop to
// apply an envelope, finish a rebuild or make room for the next crossfade.
void ToneTraceProcessor::settleOfflineCorrection()
{
    const bool first = !offlineStarted_.load();
    if (first) offlineStarted_.store(true);
    if (peakTap_.active()) peakTap_.interrupt();
    if (first) waitingForRetirement_ = false;
    if (correctionController_.hasRetiredKernel())
    {
        waitingForRetirement_ = false;
        correctionController_.collectRetiredKernels();
    }
    for (;;)
    {
        // Apply every edit to the source grid, including across resolution
        // changes. Only the last shape can enter the next transition.
        const bool queued = consumeCorrectionSettingChanges(waitingForRetirement_);
        if (queued && !first) waitingForRetirement_ = true;
        if (!analysisBusy() && rebuildState_.load() != RebuildState::pending) break;
        if (!waitForCorrectionWorker()) return;
    }
    if (rebuildState_.load() == RebuildState::failed) waitingForRetirement_ = false;
    if (first)
    {
        if (!correctionController_.startOfflineRender().accepted)
        {
            rebuildState_.store(RebuildState::failed);
            setStatus(tonetrace::capture::Status::AnalysisFailed);
        }
        resetOutputForStart(captureSampleRate_.load());
    }
}

// Preparation and offline processing only. The worker never needs the
// message loop or an audio callback to complete these jobs.
bool ToneTraceProcessor::waitForCorrectionWorker()
{
    std::unique_lock<std::mutex> lock(analysisMutex_);
    correctionReady_.wait(lock, [this]
    {
        return analysisThreadExit_ || (!analysisBusy() && rebuildState_.load() != RebuildState::pending);
    });
    return !analysisThreadExit_;
}

bool ToneTraceProcessor::consumeCorrectionSettingChanges(bool deferRebuild)
{
    // A timer tick and a bounce must never enqueue the same change twice.
    const std::lock_guard<std::mutex> transaction(bandCommitMutex_);
    if (analysisBusy()) return false;
    const bool edited = bandWritesPending_.load() && consumeBandAutomation();
    const auto current = currentObservedCorrectionSettings();
    const bool modeChanged = !captureActive() && profileActive()
        && matchModeIndex() != lastObservedMatchModeIndex_.load();
    bool changed = edited || deferredRebuild_.load() || modeChanged;
    for (std::size_t i = 0; i < current.size(); ++i)
        changed = changed || std::abs(current[i] - lastObservedCorrectionSettings_[i]) > 0.0005;
    if (!changed) return false;
    deferredRebuild_.store(deferRebuild);
    if (deferRebuild || correctionController_.sampleRate() <= 0) return false;
    if (modeChanged && current[3] < current[4])
        setStatus(tonetrace::capture::Status::Analyzing);
    queueAnalysisJob(AnalysisJobKind::RebuildProfile);
    return current[3] < current[4];
}

void ToneTraceProcessor::handleWorkflowCommand(int step)
{
    const auto phase = phase_.load(std::memory_order_acquire);
    const auto workflowForPhase = [phase]()
    {
        switch (phase)
        {
            case tonetrace::capture::WorkflowPhase::CapturingReference: return 1;
            case tonetrace::capture::WorkflowPhase::CapturingTarget: return 2;
            case tonetrace::capture::WorkflowPhase::Preview: return 3;
            case tonetrace::capture::WorkflowPhase::Frozen: return 4;
            case tonetrace::capture::WorkflowPhase::Ready:
            default: return 0;
        }
    };

    if (step <= 0 || step > 7)
    {
        setWorkflowStepFromEngine(workflowForPhase());
        return;
    }

    if (stateRestoreBusy_.load(std::memory_order_acquire))
    {
        setWorkflowStepFromEngine(workflowForPhase());
        return;
    }

    if (analysisBusy_.load(std::memory_order_acquire))
    {
        // Released 1.0.5 holds the latest workflow command while Correct is
        // analysing. Keep the host-visible step where the user put it and replay
        // the command through this same path after the analysis transaction ends.
        deferredWorkflowCommand_.store(step, std::memory_order_release);
        lastCommand_.store(step, std::memory_order_release);
        setStatus(tonetrace::capture::Status::Analyzing);
        return;
    }

    // A pending capture reset must reach the audio block boundary before a
    // later structural command can observe that buffer. This prevents rapid
    // Learn -> Correct from making stale Target audio reachable.
    if (pendingAudioCommand_.load(std::memory_order_acquire) != 0)
    {
        // The command is dropped, so it must not be reported as the last action.
        setWorkflowStepFromEngine(workflowForPhase());
        return;
    }

    lastCommand_.store(step, std::memory_order_release);

    if (step == 5)
    {
        phaseBeforeReset_.store(phase, std::memory_order_release);
        phase_.store(tonetrace::capture::WorkflowPhase::Ready, std::memory_order_release);
        resetArmed_.store(true, std::memory_order_release);
        setStatus(tonetrace::capture::Status::ResetArmed);
        return;
    }

    if (step == 6)
    {
        if (resetArmed_.exchange(false, std::memory_order_acq_rel))
        {
            cancelActiveTones();
            performConfirmedReset();
        }
        else
            setWorkflowStepFromEngine(workflowForPhase());
        return;
    }

    if (step == 7)
    {
        if (resetArmed_.exchange(false, std::memory_order_acq_rel))
        {
            const auto previous = phaseBeforeReset_.load(std::memory_order_acquire);
            phase_.store(previous, std::memory_order_release);
            setStatus(previous == tonetrace::capture::WorkflowPhase::Frozen
                ? tonetrace::capture::Status::Frozen
                : (hasProfile_.load(std::memory_order_acquire)
                    ? tonetrace::capture::Status::Preview
                    : tonetrace::capture::Status::Ready));
        }
        else
        {
            setWorkflowStepFromEngine(workflowForPhase());
        }
        return;
    }

    if (step == 3)
    {
        if (continuousValue(tonetrace::product::kCorrectionRangeLowIndex)
            >= continuousValue(tonetrace::product::kCorrectionRangeHighIndex))
        {
            setWorkflowStepFromEngine(workflowForPhase());
            requestWarningTone();
            return;
        }
        if (phase != tonetrace::capture::WorkflowPhase::CapturingTarget
            || !targetCorrectable_.load(std::memory_order_acquire))
        {
            captureBlocked_.store(true, std::memory_order_release);
            setWorkflowStepFromEngine(workflowForPhase());
            setStatus(tonetrace::capture::Status::InvalidCapture);
            requestWarningTone();
            return;
        }

        cancelActiveTones();
        captureBlocked_.store(false, std::memory_order_release);
        setupLockedNotice_.store(false, std::memory_order_release);
        // Changing phase before queueing work prevents any later audio block
        // from writing capture data. The worker additionally waits for any block
        // that already entered captureInputSlice() to leave.
        phase_.store(tonetrace::capture::WorkflowPhase::Preview,
                     std::memory_order_release);
        setStatus(tonetrace::capture::Status::Analyzing);
        analysisBusy_.store(true, std::memory_order_release);
        queueAnalysisJob(AnalysisJobKind::AnalyzeCaptured);
        return;
    }

    if (step == 4)
    {
        if (hasProfile_.load(std::memory_order_acquire))
        {
            cancelActiveTones();
            phase_.store(tonetrace::capture::WorkflowPhase::Frozen,
                         std::memory_order_release);
            setStatus(tonetrace::capture::Status::Frozen);
        }
        else
        {
            setWorkflowStepFromEngine(workflowForPhase());
            setStatus(tonetrace::capture::Status::InvalidCapture);
        }
        return;
    }

    const auto mode = currentMatchMode();
    if (!captureBuffersReadyForMode(mode))
    {
        if (captureActive())
        {
            setStatus(tonetrace::capture::Status::SetupLocked);
            setWorkflowStepFromEngine(workflowForPhase());
            return;
        }
        setStatus(tonetrace::capture::Status::PreparingCapture);
        pendingReferenceStartAfterCapacity_.store(step == 1, std::memory_order_release);
        ensureCaptureCapacityForMode(mode);
        if (captureBuffersReadyForMode(mode))
        {
            pendingReferenceStartAfterCapacity_.store(false, std::memory_order_release);
            handleWorkflowCommand(step);
        }
        return;
    }

    if (!captureActive()) phaseBeforeCapture_.store(phase);
    retainedReference_.store(false);
    if (step == 1)
    {
        cancelActiveTones();
        invalidateAnalysisWork();
        {
            const std::lock_guard<std::mutex> lock(manualStateMutex_);
            importedReference_.reset();
            importedTarget_.reset();
        }
        bumpReportRevision();
        activeCaptureMode_.store(static_cast<int>(mode), std::memory_order_release);
        lockedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
        lastObservedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
        referenceReady_.store(false, std::memory_order_release);
        targetCorrectable_.store(false, std::memory_order_release);
        captureBlocked_.store(false, std::memory_order_release);
        setupLockedNotice_.store(false, std::memory_order_release);
        resetPublishedCaptureStateForCommand(
            tonetrace::capture::WorkflowPhase::CapturingReference,
            tonetrace::capture::Status::CapturingReference);
        pendingAudioCommand_.store(1, std::memory_order_release);
        return;
    }

    if (!referenceReady_.load(std::memory_order_acquire))
    {
        const auto currentPhase = phase_.load(std::memory_order_acquire);
        activeCaptureMode_.store(static_cast<int>(mode), std::memory_order_release);
        lockedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
        lastObservedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
        setupLockedNotice_.store(false, std::memory_order_release);

        if (currentPhase == tonetrace::capture::WorkflowPhase::CapturingReference)
        {
            // Premature Learn while Reference is actively accumulating must not
            // erase useful partial audio.
            captureBlocked_.store(true, std::memory_order_release);
            setWorkflowStepFromEngine(1);
            setStatus(tonetrace::capture::Status::CannotSaveYet);
            requestWarningTone();
            return;
        }

        // Direct Learn from Ready/Frozen state without live raw Reference data
        // falls back to a fresh Reference capture. Project state stores spectra,
        // never raw capture samples.
        invalidateAnalysisWork();
        referenceReady_.store(false, std::memory_order_release);
        targetCorrectable_.store(false, std::memory_order_release);
        captureBlocked_.store(true, std::memory_order_release);
        resetPublishedCaptureStateForCommand(
            tonetrace::capture::WorkflowPhase::CapturingReference,
            tonetrace::capture::Status::CannotSaveYet);
        setWorkflowStepFromEngine(1);
        pendingAudioCommand_.store(1, std::memory_order_release);
        requestWarningTone();
        return;
    }

    cancelActiveTones();
    invalidateAnalysisWork();
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        // Learn Target is a Target recapture operation. Preserve an imported
        // Reference, but never let an older imported Target override the new
        // live Target when Correct is pressed.
        importedTarget_.reset();
    }
    activeCaptureMode_.store(static_cast<int>(mode), std::memory_order_release);
    lockedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
    lastObservedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
    targetCorrectable_.store(false, std::memory_order_release);
    captureBlocked_.store(false, std::memory_order_release);
    setupLockedNotice_.store(false, std::memory_order_release);
    resetPublishedCaptureStateForCommand(
        tonetrace::capture::WorkflowPhase::CapturingTarget,
        tonetrace::capture::Status::CapturingTarget);
    pendingAudioCommand_.store(2, std::memory_order_release);
}

void ToneTraceProcessor::performConfirmedReset()
{
    clearBandAutomation();
    retainedReference_.store(false);
    setSoloSelection({});
    invalidateAnalysisWork();
    deferredWorkflowCommand_.store(0, std::memory_order_release);
    pendingReferenceStartAfterCapacity_.store(false, std::memory_order_release);

    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        extensions_ = {};
        sourceBands_.clear();
        importedReference_.reset();
        importedTarget_.reset();
    }

    auto& gain = *continuousParameters_[tonetrace::product::kCorrectionGainIndex];
    gain.beginChangeGesture();
    gain.setValueNotifyingHost(gain.convertTo0to1(0.0F));
    gain.endChangeGesture();

    {
        const std::lock_guard<std::mutex> lock(pendingStateMutex_);
        pendingCoreState_.clear();
        pendingProfile_.reset();
        pendingManual_.reset();
        pendingCoreConfidence_ = 0.0;
    }

    const auto result = correctionController_.reset();
    if (!result.accepted)
    {
        setStatus(result.issue == tonetrace::ProfileIssue::RendererBusy
            ? tonetrace::capture::Status::RendererBusy
            : tonetrace::capture::Status::AnalysisFailed);
        if (result.issue != tonetrace::ProfileIssue::RendererBusy) requestWarningTone();
        setWorkflowStepFromEngine(0);
        return;
    }

    hasProfile_.store(false, std::memory_order_release);
    tailSeconds_.store(0.0, std::memory_order_release);
    referenceReady_.store(false, std::memory_order_release);
    targetCorrectable_.store(false, std::memory_order_release);
    captureBlocked_.store(false, std::memory_order_release);
    setupLockedNotice_.store(false, std::memory_order_release);
    pendingAudioCommand_.store(1, std::memory_order_release);
    resetPublishedCaptureStateForCommand(
        tonetrace::capture::WorkflowPhase::Ready,
        tonetrace::capture::Status::Ready);
    bumpReportRevision();
    setWorkflowStepFromEngine(0);
}

void ToneTraceProcessor::resetPublishedCaptureStateForCommand(
    tonetrace::capture::WorkflowPhase newPhase,
    tonetrace::capture::Status newStatus) noexcept
{
    phase_.store(newPhase, std::memory_order_release);
    captureSeconds_.store(0.0, std::memory_order_release);
    confidence_.store(0.0, std::memory_order_release);
    curveDriftDb_.store(60.0, std::memory_order_release);
    setStatus(newStatus);
}

void ToneTraceProcessor::resetWorkflowToReadyForStateLoad()
{
    retainedReference_.store(false);
    phase_.store(tonetrace::capture::WorkflowPhase::Ready, std::memory_order_release);
    pendingAudioCommand_.store(0, std::memory_order_release);
    deferredWorkflowCommand_.store(0, std::memory_order_release);
    pendingReferenceStartAfterCapacity_.store(false, std::memory_order_release);
    resetArmed_.store(false, std::memory_order_release);
    referenceReady_.store(false, std::memory_order_release);
    targetCorrectable_.store(false, std::memory_order_release);
    captureBlocked_.store(false, std::memory_order_release);
    setupLockedNotice_.store(false, std::memory_order_release);
    lastCommand_.store(0, std::memory_order_release);
    captureSeconds_.store(0.0, std::memory_order_release);
    confidence_.store(0.0, std::memory_order_release);
    curveDriftDb_.store(60.0, std::memory_order_release);
    setStatus(tonetrace::capture::Status::Ready);
    setWorkflowStepFromEngine(0);
    lockedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
    activeCaptureMode_.store(matchModeIndex(), std::memory_order_release);
    synchronizeObservedControlState();
}

void ToneTraceProcessor::applyRestoredFrozenWorkflow(double restoredConfidence)
{
    retainedReference_.store(false);
    phase_.store(tonetrace::capture::WorkflowPhase::Frozen, std::memory_order_release);
    pendingAudioCommand_.store(0, std::memory_order_release);
    deferredWorkflowCommand_.store(0, std::memory_order_release);
    pendingReferenceStartAfterCapacity_.store(false, std::memory_order_release);
    referenceReady_.store(false, std::memory_order_release);
    targetCorrectable_.store(false, std::memory_order_release);
    captureBlocked_.store(false, std::memory_order_release);
    setupLockedNotice_.store(false, std::memory_order_release);
    lastCommand_.store(0, std::memory_order_release);
    captureSeconds_.store(0.0, std::memory_order_release);
    confidence_.store(std::clamp(restoredConfidence, 0.0, 1.0), std::memory_order_release);
    curveDriftDb_.store(0.0, std::memory_order_release);
    setStatus(tonetrace::capture::Status::Frozen);
    // Released project-state restore starts Workflow Step at No action even
    // though the restored processing phase is Frozen.
    setWorkflowStepFromEngine(0);
    lockedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
    activeCaptureMode_.store(matchModeIndex(), std::memory_order_release);
    synchronizeObservedControlState();
}

void ToneTraceProcessor::setStatus(tonetrace::capture::Status value) noexcept
{
    status_.store(static_cast<int>(value), std::memory_order_release);
}

void ToneTraceProcessor::bumpReportRevision() noexcept
{
    bandDisplayDirty_.store(true);
    reportRevision_.fetch_add(1, std::memory_order_release);
}

void ToneTraceProcessor::clearBandAutomation()
{
    const std::lock_guard<std::mutex> transaction(bandCommitMutex_);
    bandWritesPending_.store(false);
    deferredRebuild_.store(false);
    for (auto* band : bandParameters_) band->readRequest(0, BandWriteMode::Commit);
    bandDisplayDirty_.store(true);
}

bool ToneTraceProcessor::consumeBandAutomation()
{
    // Caller owns bandCommitMutex_.
    if (!bandWritesPending_.exchange(false)) return false;
    const auto bands = bandDisplayState();
    const std::lock_guard<std::mutex> lock(manualStateMutex_);
    const bool changed = applyBandWrites(bands, sourceBands_, extensions_, BandWriteMode::Commit);
    if (changed) bumpReportRevision();
    return changed;
}

bool ToneTraceProcessor::applyBandWrites(const ToneTraceBandDisplayState& bands,
                                         std::vector<double>& source, FaderExtensions& extensions,
                                         BandWriteMode mode)
{
    const int count = static_cast<int>(bands.finalDb.size());
    bool changed = false;
    for (int i = 0; i < int(bandParameters_.size()); ++i)
    {
        const auto requested = bandParameters_[i]->readRequest(count, mode);
        if (!requested) continue;
        const bool masked = bands.outsideRange(bands.frequenciesHz[i]);
        const double db = masked ? bands.finalDb[i] : bands.editRange(i).clipValue(*requested);
        // A controller may have cached the requested value even when
        // clipping or masking leaves the audible setting unchanged.
        // Wrappers compare the next event with getValue(). Keep the
        // accepted value current even without message-thread dispatch.
        if (mode == BandWriteMode::Commit
            && (bandParameters_[i]->publish(db) || std::abs(*requested - db) >= 0.0005))
            hostBandRefresh_.store(true);
        if (masked) continue;
        if (std::abs(db - bands.finalDb[i]) < 0.0005) continue;
        extensions.retain(bands, i);
        tonetrace::jucebridge::editBand(source, bands.finalDb.size(), i,
            std::clamp(db - bands.automaticDb[i], -120.0, 120.0));
        changed = true;
    }
    return changed;
}

void ToneTraceProcessor::publishBandValues()
{
    std::unique_lock<std::mutex> transaction(bandCommitMutex_);
    const auto settings = currentObservedCorrectionSettings();
    const bool refresh = hostBandRefresh_.exchange(false);
    if (!bandDisplayDirty_.exchange(false) && !refresh && settings == publishedSettings_) return;
    publishedSettings_ = settings;
    {
        const std::lock_guard<std::mutex> guard(manualStateMutex_);
        if (!extensions_.low.empty() && (extensions_.low.size() != static_cast<std::size_t>(bandCount())
            || extensions_.limit != (profileActive() ? graphMaximumCorrectionDb() : 60.0)))
            extensions_ = {};
    }
    const auto bands = bandDisplayState();
    const int count = static_cast<int>(bands.finalDb.size());
    bool metadata = count != publishedBandCount_;
    bool values = false;
    for (int i = 0; i < std::max(count, publishedBandCount_); ++i)
    {
        auto& band = *bandParameters_[i];
        metadata |= band.setLimits(i < count ? bands.editRange(i) : juce::Range<double>(-60, 60));
        metadata |= band.setFrequency(i < count ? bands.frequencyText(i) : juce::String());
        values |= band.publish(i < count ? bands.finalDb[i] : 0.0);
    }
    publishedBandCount_ = count;
    transaction.unlock();
    if (metadata || values || refresh)
        updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withParameterInfoChanged(true));
}

void ToneTraceProcessor::setWorkflowStepFromEngine(int step)
{
    const auto bounded = std::clamp(step, 0, 7);
    lastWorkflowStep_.store(bounded, std::memory_order_release);
}

void ToneTraceProcessor::ensureCaptureCapacityForMode(tonetrace::capture::MatchMode mode)
{
    if (captureActive() || analysisBusy_.load(std::memory_order_acquire)) return;
    const int sampleRate = captureSampleRate_.load(std::memory_order_acquire);
    if (sampleRate <= 0) return;

    const std::lock_guard<std::mutex> lock(captureControlMutex_);
    // Recheck after acquiring the control-plane lock. The message thread owns
    // workflow phase transitions, so this is defensive against host lifecycle
    // work rather than an audio-thread lock.
    if (captureActive()) return;
    const auto seconds = tonetrace::capture::maximumCaptureSeconds(mode);
    referenceCapture_.ensureCapacity(sampleRate, seconds);
    targetCapture_.ensureCapacity(sampleRate, seconds);
    captureCapacityFrames_.store(
        std::min(referenceCapture_.capacityFrames, targetCapture_.capacityFrames),
        std::memory_order_release);
}

bool ToneTraceProcessor::captureBuffersReadyForMode(tonetrace::capture::MatchMode mode) const noexcept
{
    const int sampleRate = captureSampleRate_.load(std::memory_order_acquire);
    if (sampleRate <= 0) return false;
    const auto required = static_cast<std::size_t>(std::ceil(
        static_cast<double>(sampleRate) * tonetrace::capture::maximumCaptureSeconds(mode)));
    return captureCapacityFrames_.load(std::memory_order_acquire) >= required;
}

tonetrace::capture::MatchMode ToneTraceProcessor::currentMatchMode() const noexcept
{
    return tonetrace::capture::matchModeFromIndex(matchModeIndex());
}

tonetrace::jucebridge::CorrectionSettings ToneTraceProcessor::currentCorrectionSettings() const
{
    tonetrace::jucebridge::CorrectionSettings settings;
    settings.mode = releasedMatchMode(currentMatchMode());
    settings.resolution = static_cast<int>(std::lround(
        continuousValue(tonetrace::product::kCorrectionResolutionIndex)));
    settings.maximumCorrectionDb = continuousValue(tonetrace::product::kMaximumCorrectionIndex);
    settings.fullCorrectionRange = toggleValue(tonetrace::product::kFullCorrectionRangeIndex);
    settings.correctionStrength = continuousValue(tonetrace::product::kCorrectionStrengthIndex);
    settings.correctionSharpness = continuousValue(tonetrace::product::kCorrectionSharpnessIndex);
    settings.rangeLowHz = continuousValue(tonetrace::product::kCorrectionRangeLowIndex);
    settings.rangeHighHz = continuousValue(tonetrace::product::kCorrectionRangeHighIndex);
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        settings.manualGains = tonetrace::jucebridge::projectBands(
            sourceBands_, static_cast<std::size_t>(settings.resolution));
    }
    return settings;
}

std::pair<double, double> ToneTraceProcessor::currentTransferRangeHz(
    double fallbackLowHz, double fallbackHighHz) const noexcept
{
    const double low = continuousValue(tonetrace::product::kCorrectionRangeLowIndex);
    const double high = continuousValue(tonetrace::product::kCorrectionRangeHighIndex);
    if (std::isfinite(low) && std::isfinite(high) && low > 0.0 && high > low)
        return { low, high };
    return { fallbackLowHz, fallbackHighHz };
}

std::array<double, 7> ToneTraceProcessor::currentObservedCorrectionSettings() const noexcept
{
    return {{
        continuousValue(tonetrace::product::kMaximumCorrectionIndex),
        continuousValue(tonetrace::product::kCorrectionStrengthIndex),
        continuousValue(tonetrace::product::kCorrectionResolutionIndex),
        continuousValue(tonetrace::product::kCorrectionRangeLowIndex),
        continuousValue(tonetrace::product::kCorrectionRangeHighIndex),
        continuousValue(tonetrace::product::kCorrectionSharpnessIndex),
        toggleValue(tonetrace::product::kFullCorrectionRangeIndex) ? 1.0 : 0.0
    }};
}

void ToneTraceProcessor::synchronizeObservedControlState() noexcept
{
    lastObservedMatchModeIndex_.store(matchModeIndex(), std::memory_order_release);
    const auto current = currentObservedCorrectionSettings();
    for (std::size_t i = 0; i < current.size(); ++i)
        lastObservedCorrectionSettings_[i].store(current[i]);
}

tonetrace::MatchMode ToneTraceProcessor::releasedMatchMode(
    tonetrace::capture::MatchMode mode) noexcept
{
    switch (mode)
    {
        case tonetrace::capture::MatchMode::Voice: return tonetrace::MatchMode::Voice;
        case tonetrace::capture::MatchMode::Drums: return tonetrace::MatchMode::Drums;
        case tonetrace::capture::MatchMode::BassSynth: return tonetrace::MatchMode::BassSynth;
        case tonetrace::capture::MatchMode::CustomMaxCapture: return tonetrace::MatchMode::CustomMaxCapture;
        case tonetrace::capture::MatchMode::FullMix:
        default: return tonetrace::MatchMode::FullMix;
    }
}

tonetrace::CaptureDiagnostics ToneTraceProcessor::releasedDiagnostics(
    const tonetrace::capture::CaptureDiagnostics& diagnostics) noexcept
{
    tonetrace::CaptureDiagnostics result;
    result.sampleCount = diagnostics.sampleCount;
    result.nonFiniteSamples = diagnostics.nonFiniteSamples;
    result.clippedSamples = diagnostics.clippedSamples;
    result.peakAbsolute = diagnostics.peakAbsolute;
    return result;
}

tonetrace::AudioBuffer ToneTraceProcessor::copyCaptureAudio(
    const tonetrace::capture::CaptureBuffer& capture, int sampleRate)
{
    // A final audio block can fail after the user requests Correct.
    if (capture.failed())
        throw std::runtime_error(tonetrace::capture::statusText(capture.failureStatus()));
    if (sampleRate <= 0 || capture.frames == 0 || capture.channelCount == 0
        || capture.channelCount > capture.channels.size())
        throw std::runtime_error("Capture contains no usable audio");

    // Caller holds CaptureReadGuard and captureControlMutex_; resets cannot
    // alter the counters or contents while this completed capture is copied.
    const auto frames = capture.frames;
    const auto channelCount = capture.channelCount;

    tonetrace::AudioBuffer audio;
    audio.sampleRate = sampleRate;
    audio.channels.assign(channelCount,
                          std::vector<double>(frames, 0.0));
    for (std::size_t channel = 0; channel < channelCount; ++channel)
    {
        if (capture.channels[channel].size() < frames)
            throw std::runtime_error("Capture buffer is internally inconsistent");
        for (std::size_t frame = 0; frame < frames; ++frame)
            audio.channels[channel][frame] = capture.channels[channel][frame];
    }
    return audio;
}

// Compare after installing the accepted state, including automation that
// arrived between a pre-prepare restore and prepareToPlay. Legacy Ready
// projects have no applied manual record and start from identity.
void ToneTraceProcessor::reconcileAppliedCorrection()
{
    std::optional<tonetrace::IrRenderSettings> manual;
    const auto learned = correctionController_.snapshotCopy(&manual);
    hasProfile_.store(learned != nullptr, std::memory_order_release);
    const auto rate = correctionController_.sampleRate();
    tailSeconds_.store(learned ? learned->renderSettings.durationSeconds
                       : manual ? std::max(64.0, std::ceil(rate * manual->durationSeconds)) / rate : 0.0);

    if (analysisBusy()) return;
    auto requested = currentCorrectionSettings();
    if (correctionMatches(requested, learned.get(), manual)) return;
    if (learned && requested.rangeLowHz < requested.rangeHighHz)
        setStatus(tonetrace::capture::Status::SetupChanged);
    queueAnalysisJob(AnalysisJobKind::RebuildProfile, std::move(requested));
}

void ToneTraceProcessor::queueAnalysisJob(AnalysisJobKind kind)
{
    queueAnalysisJob(kind, currentCorrectionSettings());
}

void ToneTraceProcessor::queueAnalysisJob(AnalysisJobKind kind, tonetrace::jucebridge::CorrectionSettings settings)
{
    AnalysisJob job;
    job.kind = kind;
    job.epoch = analysisEpoch_.load(std::memory_order_acquire);
    job.settings = std::move(settings);
    {
        const std::lock_guard<std::mutex> lock(analysisMutex_);
        if (analysisThreadExit_ || !jobStillCurrent(job)) return;
        // A pending Analyze job is structural and may not be replaced by a
        // post-profile rebuild. Rebuilds, however, intentionally coalesce to
        // the latest parameter snapshot.
        if (pendingAnalysisJob_.has_value()
            && pendingAnalysisJob_->kind == AnalysisJobKind::AnalyzeCaptured
            && kind == AnalysisJobKind::RebuildProfile)
            return;
        // Record the exact values being queued. Sampling the host a second
        // time here can lose a rapid automation reversal until another edit.
        auto& request = job.settings;
        const std::array<double, 7> observed {
            request.maximumCorrectionDb, request.correctionStrength,
            static_cast<double>(request.resolution), request.rangeLowHz, request.rangeHighHz,
            request.correctionSharpness, request.fullCorrectionRange ? 1.0 : 0.0
        };
        lastObservedMatchModeIndex_.store(static_cast<int>(request.mode));
        for (std::size_t i = 0; i < observed.size(); ++i)
            lastObservedCorrectionSettings_[i].store(observed[i]);
        if (kind == AnalysisJobKind::RebuildProfile && request.rangeLowHz >= request.rangeHighHz)
            return;
        pendingAnalysisJob_ = std::move(job);
        rebuildState_.store(kind == AnalysisJobKind::RebuildProfile ? RebuildState::pending : RebuildState::settled);
    }
    analysisCv_.notify_one();
}

void ToneTraceProcessor::analysisThreadMain()
{
    for (;;)
    {
        AnalysisJob job;
        {
            std::unique_lock<std::mutex> lock(analysisMutex_);
            analysisCv_.wait(lock, [this]
            {
                return analysisThreadExit_ || pendingAnalysisJob_.has_value();
            });
            if (analysisThreadExit_) return;
            job = std::move(*pendingAnalysisJob_);
            pendingAnalysisJob_.reset();
        }

        if (job.kind == AnalysisJobKind::AnalyzeCaptured)
            runAnalyzeJob(job);
        else
            runRebuildJob(job);
        correctionReady_.notify_all();
    }
}

void ToneTraceProcessor::runAnalyzeJob(const AnalysisJob& job)
{
    // Phase has already left capture. Wait only on this background thread for
    // a block that entered capture before that transition to finish.
    while (captureWriterCount_.load(std::memory_order_acquire) != 0)
    {
        if (!jobStillCurrent(job))
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    tonetrace::AudioBuffer referenceAudio;
    tonetrace::AudioBuffer targetAudio;
    tonetrace::CaptureDiagnostics referenceDiagnostics;
    tonetrace::CaptureDiagnostics targetDiagnostics;
    std::optional<tonetrace::SpectrumCapture> importedReference;
    std::optional<tonetrace::SpectrumCapture> importedTarget;
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        importedReference = importedReference_;
        importedTarget = importedTarget_;
    }
    try
    {
        const std::lock_guard<std::mutex> lock(captureControlMutex_);
        if (!jobStillCurrent(job))
            return;
        CaptureReadGuard readGuard(captureReaderCount_, captureWriterCount_);
        if (!jobStillCurrent(job)) return;
        const int sampleRate = captureSampleRate_.load(std::memory_order_acquire);
        if (!importedReference.has_value())
            referenceAudio = copyCaptureAudio(referenceCapture_, sampleRate);
        if (!importedTarget.has_value())
            targetAudio = copyCaptureAudio(targetCapture_, sampleRate);
        if (!importedReference.has_value())
            referenceDiagnostics = releasedDiagnostics(referenceCapture_.profileDiagnostics());
        if (!importedTarget.has_value())
            targetDiagnostics = releasedDiagnostics(targetCapture_.profileDiagnostics());
    }
    catch (const std::exception& error)
    {
        finishAnalyzeJob(job, { false, tonetrace::ProfileIssue::InvalidCapture,
                                error.what(), 0.0 });
        return;
    }

    if (!jobStillCurrent(job))
        return;

    const auto result = correctionController_.analyze(
        referenceAudio, targetAudio, referenceDiagnostics, targetDiagnostics,
        job.settings, importedReference.has_value() ? &*importedReference : nullptr,
        importedTarget.has_value() ? &*importedTarget : nullptr,
        [this, epoch = job.epoch] { return epoch != analysisEpoch_.load(std::memory_order_acquire); },
        job.epoch);
    finishAnalyzeJob(job, result);
}

void ToneTraceProcessor::runRebuildJob(const AnalysisJob& job)
{
    if (!jobStillCurrent(job)) return;
    const bool learnedProfile = correctionController_.hasProfile();
    const auto cancelled = [this, epoch = job.epoch]
    {
        return epoch != analysisEpoch_.load(std::memory_order_acquire);
    };
    const auto result = learnedProfile
        ? correctionController_.rebuild(job.settings, cancelled)
        : correctionController_.commitManualCorrection(job.settings, cancelled);
    finishRebuildJob(job, result);
}

void ToneTraceProcessor::finishAnalyzeJob(
    const AnalysisJob& job,
    const tonetrace::jucebridge::CorrectionResult& result)
{
    const std::lock_guard<std::mutex> lock(analysisMutex_);
    if (!jobStillCurrent(job)) return;

    if (result.accepted)
    {
        {
            const std::lock_guard<std::mutex> guard(manualStateMutex_);
            extensions_ = {};
        }
        hasProfile_.store(true, std::memory_order_release);
        if (const auto snapshot = correctionController_.snapshotCopy(); snapshot != nullptr)
            tailSeconds_.store(snapshot->renderSettings.durationSeconds, std::memory_order_release);
        confidence_.store(std::clamp(result.confidence, 0.0, 1.0), std::memory_order_release);
        curveDriftDb_.store(0.0, std::memory_order_release);
        phase_.store(tonetrace::capture::WorkflowPhase::Preview, std::memory_order_release);
        setStatus(tonetrace::capture::Status::Preview);
        bumpReportRevision();
    }
    else
    {
        hasProfile_.store(correctionController_.hasProfile(), std::memory_order_release);
        setStatus(result.issue == tonetrace::ProfileIssue::RendererBusy
            ? tonetrace::capture::Status::RendererBusy
            : tonetrace::capture::Status::InvalidCapture);
        if (result.issue != tonetrace::ProfileIssue::RendererBusy) requestWarningTone();
    }
    analysisBusy_.store(false, std::memory_order_release);
}

void ToneTraceProcessor::finishRebuildJob(
    const AnalysisJob& job,
    const tonetrace::jucebridge::CorrectionResult& result)
{
    const std::lock_guard<std::mutex> lock(analysisMutex_);
    if (!jobStillCurrent(job)) return;
    if (!pendingAnalysisJob_)
        rebuildState_.store(result.accepted ? RebuildState::settled : RebuildState::failed);
    if (result.accepted)
    {
        const bool learnedProfile = correctionController_.hasProfile();
        hasProfile_.store(learnedProfile, std::memory_order_release);
        tailSeconds_.store(result.committedTailSeconds, std::memory_order_release);
        if (learnedProfile)
        {
            const auto currentPhase = phase_.load(std::memory_order_acquire);
            setStatus(currentPhase == tonetrace::capture::WorkflowPhase::Frozen
                ? tonetrace::capture::Status::Frozen
                : tonetrace::capture::Status::Preview);
        }
        bumpReportRevision();
    }
    else
    {
        setStatus(result.issue == tonetrace::ProfileIssue::RendererBusy
            ? tonetrace::capture::Status::RendererBusy
            : tonetrace::capture::Status::AnalysisFailed);
        bumpReportRevision();
        if (result.issue != tonetrace::ProfileIssue::RendererBusy) requestWarningTone();
    }
}

bool ToneTraceProcessor::jobStillCurrent(const AnalysisJob& job) const noexcept
{
    return job.epoch == analysisEpoch_.load(std::memory_order_acquire);
}

void ToneTraceProcessor::invalidateAnalysisWork() noexcept
{
    peakTap_.interrupt();
    const std::lock_guard<std::mutex> lock(analysisMutex_);
    analysisEpoch_.fetch_add(1, std::memory_order_acq_rel);
    analysisBusy_.store(false, std::memory_order_release);
    pendingAnalysisJob_.reset();
    rebuildState_.store(RebuildState::settled);
    correctionReady_.notify_all();
}

void ToneTraceProcessor::stopAnalysisThread()
{
    analysisEpoch_.fetch_add(1, std::memory_order_acq_rel);
    {
        const std::lock_guard<std::mutex> lock(analysisMutex_);
        analysisThreadExit_ = true;
        pendingAnalysisJob_.reset();
    }
    analysisCv_.notify_all();
    correctionReady_.notify_all();
    if (analysisThread_.joinable()) analysisThread_.join();
}

juce::AudioProcessorEditor* ToneTraceProcessor::createEditor()
{
    return new ToneTraceEditor(*this);
}

tonetrace::monitor::Selection ToneTraceProcessor::soloSelection() const
{
    const std::lock_guard<std::mutex> lock(manualStateMutex_);
    return soloSelection_;
}

void ToneTraceProcessor::setSoloSelection(tonetrace::monitor::Selection selection)
{
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        if (soloSelection_ == selection) return;
        soloSelection_ = selection;
        soloRange_.store(selection.range);
    }
    if (selection.range.active()) cancelActiveTones();
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
    sendChangeMessage();
}

tonetrace::analysis::Thresholds ToneTraceProcessor::peakThresholds() const
{
    const std::lock_guard<std::mutex> lock(manualStateMutex_);
    return peakThresholds_;
}

void ToneTraceProcessor::setPeakThresholds(tonetrace::analysis::Thresholds settings)
{
    if (!settings.valid()) return;
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        if (settings == peakThresholds_) return;
        peakThresholds_ = settings;
    }
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
}

void ToneTraceProcessor::getStateInformation(juce::MemoryBlock& destData)
{
    // Hosts can save immediately after a parameter flush, before the next
    // control tick. Commit pending faders before serialising the source grid.
    consumeCorrectionSettingChanges();
    std::unique_lock<std::mutex> transaction(bandCommitMutex_);
    // If state arrived before prepareToPlay, preserve that exact validated core
    // snapshot. Otherwise the controller's cache returns the last validated
    // profile immediately, even if a new analysis is currently in progress.
    const bool preview = bandWritesPending_.load();
    std::unique_ptr<tonetrace::ProfileSnapshot> profile;
    std::string coreState;
    std::optional<tonetrace::IrRenderSettings> appliedManual;
    {
        const std::lock_guard<std::mutex> lock(pendingStateMutex_);
        coreState = pendingCoreState_;
        appliedManual = pendingManual_;
        if (preview && pendingProfile_) profile = std::make_unique<tonetrace::ProfileSnapshot>(*pendingProfile_);
    }
    if (coreState.empty())
        coreState = correctionController_.saveProjectState(&appliedManual, preview ? &profile : nullptr);

    const bool learned = preview ? profile != nullptr : profileActive();
    const auto count = static_cast<std::size_t>(bandCount());
    const double limit = learned ? graphMaximumCorrectionDb() : 60.0;
    std::vector<double> source;
    FaderExtensions extensions;
    juce::ValueTree state("ToneTraceJuce11State");
    state.setProperty("schema", kStateSchemaVersion, nullptr);
    for (const auto& record : stateParameters_)
        state.setProperty(record.key, static_cast<double>(record.parameter->getValue()), nullptr);
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        if (peakThresholds_.minimumDbfs)
            state.setProperty("peakMinimumDbfs", *peakThresholds_.minimumDbfs, nullptr);
        state.setProperty("peakProminenceDb", peakThresholds_.prominenceDb, nullptr);
        if (soloSelection_.range.active())
        {
            std::ostringstream solo;
            solo.imbue(std::locale::classic());
            solo.precision(std::numeric_limits<float>::max_digits10);
            solo << soloSelection_.range.low << ' ' << soloSelection_.range.high << ' '
                 << soloSelection_.first << ' ' << soloSelection_.count << ' ' << soloSelection_.locked;
            state.setProperty("soloSelection", juce::String(solo.str()), nullptr);
        }
        source = sourceBands_;
        extensions = extensions_;
    }
    // During analysis the worker owns the next match. Save against the
    // cached match without draining the requests waiting for its successor.
    if (preview)
        applyBandWrites(bandDisplayFor(profile.get()), source, extensions, BandWriteMode::Preview);
    transaction.unlock();

    if (extensions.low.size() == count && extensions.limit == limit)
    {
        state.setProperty("faderLimit", extensions.limit, nullptr);
        state.setProperty("faderLow", serializeManualGains(extensions.low), nullptr);
        state.setProperty("faderHigh", serializeManualGains(extensions.high), nullptr);
    }
    state.setProperty("manualGains", serializeManualGains(
        tonetrace::jucebridge::projectBands(source, count)), nullptr);
    if (!source.empty() && count != source.size())
        state.setProperty("sourceBands", serializeManualGains(source), nullptr);

    if (appliedManual)
        state.setProperty("appliedManual", juce::String(serializeAppliedManual(appliedManual)), nullptr);
    state.setProperty("coreState",
        juce::String::fromUTF8(coreState.data(), static_cast<int>(coreState.size())), nullptr);

    if (const auto xml = state.createXml()) copyXmlToBinary(*xml, destData);
}

void ToneTraceProcessor::setStateInformation(const void* data, int sizeInBytes)
{
    (void) restoreState(data, sizeInBytes);
}

bool ToneTraceProcessor::restoreState(const void* data, int sizeInBytes)
{
    if (data == nullptr || sizeInBytes <= 0 || sizeInBytes > 32 * 1024 * 1024) return false;
    const std::string_view bytes(static_cast<const char*>(data), static_cast<std::size_t>(sizeInBytes));
    if (bytes.starts_with("ToneTraceClapState "))
    {
        std::istringstream stream { std::string(bytes) };
        std::string token;
        int version = 0;
        std::size_t count = 0;
        stream >> token >> version >> token >> count;
        if (!stream || version < 1 || version > 3 || token != "parameters"
            || count > stateParameters_.size()) return false;
        juce::ValueTree migrated("ToneTraceJuce11State");
        migrated.setProperty("schema", kStateSchemaVersion, nullptr);
        for (const auto& record : stateParameters_)
            migrated.setProperty(record.key, static_cast<double>(record.parameter->getDefaultValue()), nullptr);
        for (std::size_t i = 0; i < count; ++i)
        {
            unsigned int id = 0;
            double value = 0.0;
            stream >> token >> id >> value;
            const auto* spec = tonetrace::product::findReleasedParameterById(id);
            if (!stream || token != "parameter" || spec == nullptr || spec->readOnly
                || spec->kind == tonetrace::product::ParameterKind::Workflow || !std::isfinite(value)) return false;
            const auto found = std::find_if(stateParameters_.begin(), stateParameters_.end(),
                [spec](const auto& record) { return record.key.toString() == spec->key; });
            if (found == stateParameters_.end()) return false;
            const auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(found->parameter);
            if (ranged == nullptr) return false;
            migrated.setProperty(found->key, static_cast<double>(ranged->convertTo0to1(
                static_cast<float>(std::clamp(value, spec->minimum, spec->maximum)))), nullptr);
        }
        if (version >= 2)
        {
            int display = 0;
            stream >> token >> display;
            if (!stream || token != "tracedisplay" || (display != 0 && display != 1)) return false;
        }
        std::vector<double> gains;
        if (version >= 3)
        {
            stream >> token >> count;
            if (!stream || token != "manualgains" || count > 120) return false;
            for (std::size_t i = 0; i < count; ++i)
            {
                double value = 0.0;
                stream >> token >> value;
                if (!stream || token != "manualgain" || !std::isfinite(value) || std::abs(value) > 120.0) return false;
                gains.push_back(value);
            }
        }
        std::size_t coreSize = 0;
        stream >> token >> coreSize;
        if (!stream || token != "core" || coreSize > bytes.size()) return false;
        if (stream.peek() == '\r') stream.get();
        if (stream.peek() == '\n') stream.get();
        std::string core(coreSize, '\0');
        stream.read(core.data(), static_cast<std::streamsize>(coreSize));
        if (static_cast<std::size_t>(stream.gcount()) != coreSize) return false;
        stream >> std::ws;
        if (!stream.eof()) return false;
        try
        {
            auto parsed = tonetrace::deserializeProjectState(core);
            if (parsed.snapshot != nullptr)
            {
                // The port applies Correction Gain once, in the JUCE output stage.
                parsed.snapshot->renderSettings.correctionGainDb = 0.0;
                core = tonetrace::serializeProjectState(parsed.snapshot.get());
            }
        }
        catch (const std::exception&) { return false; }
        migrated.setProperty("manualGains", serializeManualGains(gains), nullptr);
        migrated.setProperty("coreState", juce::String::fromUTF8(core.data(), static_cast<int>(core.size())), nullptr);
        juce::MemoryBlock block;
        copyXmlToBinary(*migrated.createXml(), block);
        return restoreState(block.getData(), static_cast<int>(block.getSize()));
    }
    const auto xml = getXmlFromBinary(data, sizeInBytes);
    if (xml == nullptr || !xml->hasTagName("ToneTraceJuce11State")) return false;

    const auto state = juce::ValueTree::fromXml(*xml);
    const int schema = static_cast<int>(state.getProperty("schema", 0));
    if (!state.isValid() || schema < 3 || schema > kStateSchemaVersion) return false;

    // Schema 3 is the last known-good correction build. Its existing named
    // parameters are restored exactly; newly recovered controls take their
    // released defaults. Earlier schema 4 saves predate the guard switch.
    std::vector<float> restored;
    restored.reserve(stateParameters_.size());
    for (const auto& record : stateParameters_)
    {
        if (!state.hasProperty(record.key))
        {
            if (schema != 3 && record.parameter != toggleParameters_[tonetrace::product::kGuardEnabledIndex]) return false;
            restored.push_back(record.parameter->getDefaultValue());
            continue;
        }
        const auto normalised = static_cast<double>(state.getProperty(record.key));
        if (!std::isfinite(normalised) || normalised < 0.0 || normalised > 1.0) return false;
        auto value = static_cast<float>(normalised);
        // Schemas 3 and 4 stored the tone level on a -60 to -12 dB scale.
        const auto* tone = continuousParameters_[tonetrace::product::kConfidenceToneVolumeIndex];
        if (schema < 5 && record.parameter == tone)
            value = tone->convertTo0to1(juce::jmap(value, -60.0f, -12.0f));
        restored.push_back(value);
    }
    tonetrace::analysis::Thresholds thresholds;
    if (state.hasProperty("peakMinimumDbfs"))
        thresholds.minimumDbfs = static_cast<double>(state.getProperty("peakMinimumDbfs"));
    thresholds.prominenceDb = static_cast<double>(state.getProperty("peakProminenceDb", thresholds.prominenceDb));
    if (!thresholds.valid()) return false;
    tonetrace::monitor::Selection restoredSolo;
    if (state.hasProperty("soloSelection"))
    {
        std::istringstream input(state.getProperty("soloSelection").toString().toStdString());
        input.imbue(std::locale::classic());
        auto& r = restoredSolo.range;
        if (!(input >> r.low >> r.high >> restoredSolo.first >> restoredSolo.count >> restoredSolo.locked)
            || !r.active() || r.low < 20 || r.high > 20000 || restoredSolo.first < 0
            || restoredSolo.first >= kMaximumPersistedBands || restoredSolo.count < 1
            || restoredSolo.count > kMaximumPersistedBands - restoredSolo.first) return false;
        input >> std::ws;
        if (!input.eof()) return false;
    }
    std::vector<double> restoredManualGains;
    if (schema >= 4)
    {
        if (!state.hasProperty("manualGains")
            || !parseManualGains(state.getProperty("manualGains").toString(), restoredManualGains))
            return false;
    }
    if (!state.hasProperty("coreState")) return false;
    const auto coreText = state.getProperty("coreState").toString();
    const auto coreState = coreText.toStdString();
    if (coreState.empty()) return false;

    // Parse/validate the whole released project snapshot before touching the live
    // renderer or JUCE parameters. A malformed state therefore changes nothing.
    std::optional<tonetrace::IrRenderSettings> appliedManual;
    tonetrace::RestoredProjectState parsedCore;
    try
    {
        parsedCore = tonetrace::deserializeProjectState(coreState);
        if (state.hasProperty("appliedManual"))
        {
            if (parsedCore.snapshot || !parseAppliedManual(
                state.getProperty("appliedManual").toString().toStdString(), appliedManual.emplace()))
                return false;
        }
    }
    catch (const std::exception&)
    {
        return false;
    }

    const bool frozen = parsedCore.phase == tonetrace::WorkflowPhase::Frozen
        && parsedCore.snapshot != nullptr;
    if (schema == 3 && frozen)
        restoredManualGains = parsedCore.snapshot->renderSettings.manualGains;

    FaderExtensions restoredExtensions;
    if (state.hasProperty("faderLimit") || state.hasProperty("faderLow") || state.hasProperty("faderHigh"))
    {
        auto& e = restoredExtensions;
        e.limit = static_cast<double>(state.getProperty("faderLimit"));
        if (!std::isfinite(e.limit) || e.limit < 1 || e.limit > 60
            || !parseManualGains(state.getProperty("faderLow").toString(), e.low, 240)
            || !parseManualGains(state.getProperty("faderHigh").toString(), e.high, 240)
            || e.low.empty() || e.low.size() != restoredManualGains.size() || e.high.size() != e.low.size())
            return false;
        for (std::size_t i = 0; i < e.low.size(); ++i)
            if (e.low[i] > 0 || e.high[i] < 0) return false;
    }

    if (state.hasProperty("sourceBands"))
    {
        std::vector<double> source;
        if (!parseManualGains(state.getProperty("sourceBands").toString(), source)
            || source.empty() || restoredManualGains.empty()) return false;
        if (!tonetrace::jucebridge::matchesProjection(source, restoredManualGains)) return false;
        restoredManualGains = std::move(source);
    }

    // REAPER may round-trip our own persisted VST3 state during an ordinary
    // transport stop/restart. That state intentionally contains no raw capture.
    // If it is semantically identical to the state we already own, treating the
    // echo as an explicit restore would erase an in-progress Reference/Target.
    // Released 1.0.5 preserves that capture across the same lifecycle.
    bool parametersEquivalent = restored.size() == stateParameters_.size();
    for (std::size_t index = 0; parametersEquivalent && index < restored.size(); ++index)
    {
        parametersEquivalent = std::abs(
            static_cast<double>(restored[index])
            - static_cast<double>(stateParameters_[index].parameter->getValue())) <= 1.0e-6;
    }

    std::optional<tonetrace::IrRenderSettings> currentManual;
    std::string currentCoreState;
    {
        const std::lock_guard<std::mutex> lock(pendingStateMutex_);
        currentCoreState = pendingCoreState_;
        currentManual = pendingManual_;
    }
    if (currentCoreState.empty()) currentCoreState = correctionController_.saveProjectState(&currentManual);
    if (parametersEquivalent)
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        parametersEquivalent = restoredSolo == soloSelection_
            && serializeAppliedManual(appliedManual) == serializeAppliedManual(currentManual)
            && (sourceBands_.empty()
                    ? std::all_of(restoredManualGains.begin(), restoredManualGains.end(),
                                  [](double gain) { return gain == 0.0; })
                    : restoredManualGains == sourceBands_);
    }

    if (tonetrace::capture::shouldPreserveCaptureForEquivalentStateEcho(
            phase_.load(std::memory_order_acquire), parametersEquivalent,
            coreState == currentCoreState))
    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        peakThresholds_ = thresholds;
        return true;
    }
    const double restoredTail = frozen ? parsedCore.snapshot->renderSettings.durationSeconds
        : appliedManual ? appliedManual->durationSeconds : 0.0;
    const double restoredConfidence = frozen && parsedCore.snapshot->reference.fftSize != 1
        && parsedCore.snapshot->target.fftSize != 1
        ? std::min(parsedCore.snapshot->reference.confidence,
                   parsedCore.snapshot->target.confidence)
        : 0.0;

    stateRestoreBusy_.store(true, std::memory_order_release);
    struct RestoreRelease
    {
        std::atomic<bool>& busy;
        ~RestoreRelease() { busy.store(false, std::memory_order_release); }
    } restoreRelease { stateRestoreBusy_ };
    invalidateAnalysisWork();

    const bool corePrepared = correctionController_.sampleRate() > 0;
    if (corePrepared)
    {
        const auto result = correctionController_.restoreProjectState(coreState, appliedManual);
        if (!result.accepted)
        {
            setStatus(result.issue == tonetrace::ProfileIssue::RendererBusy
                ? tonetrace::capture::Status::RendererBusy
                : tonetrace::capture::Status::AnalysisFailed);
            return false;
        }
        const std::lock_guard<std::mutex> lock(pendingStateMutex_);
        pendingCoreState_.clear();
        pendingProfile_.reset();
        pendingManual_.reset();
        pendingCoreConfidence_ = 0.0;
    }
    else
    {
        const std::lock_guard<std::mutex> lock(pendingStateMutex_);
        pendingCoreState_ = coreState;
        pendingProfile_ = frozen ? std::move(parsedCore.snapshot) : nullptr;
        pendingManual_ = appliedManual;
        pendingCoreConfidence_ = restoredConfidence;
    }

    // Validation is complete. The scope guard also releases workflow commands
    // if allocation or a host parameter listener throws while applying state.
    clearBandAutomation();
    for (std::size_t index = 0; index < stateParameters_.size(); ++index)
        stateParameters_[index].parameter->setValueNotifyingHost(restored[index]);

    {
        const std::lock_guard<std::mutex> lock(manualStateMutex_);
        extensions_ = std::move(restoredExtensions);
        sourceBands_ = std::move(restoredManualGains);
        peakThresholds_ = thresholds;
        soloSelection_ = restoredSolo;
        soloRange_.store(restoredSolo.range);
        resetSoloFilter_.store(true);
        // Project-state restore owns a frozen processing snapshot, not a live
        // transfer session. Released 1.0.5 deliberately clears imported
        // Reference/Target eligibility here; the saved spectra remain available
        // through the frozen snapshot for export, but a later Target import must
        // first establish a Reference in the current workflow.
        importedReference_.reset();
        importedTarget_.reset();
    }

    if (frozen)
        applyRestoredFrozenWorkflow(restoredConfidence);
    else
        resetWorkflowToReadyForStateLoad();

    if (corePrepared)
        reconcileAppliedCorrection();
    else
    {
        hasProfile_.store(frozen, std::memory_order_release);
        tailSeconds_.store(restoredTail);
    }
    bumpReportRevision();
    // The host can query values synchronously inside state restoration.
    const auto restoredBands = bandDisplayState();
    for (std::size_t i = 0; i < bandParameters_.size(); ++i)
    {
        const bool active = i < restoredBands.finalDb.size();
        bandParameters_[i]->setLimits(active ? restoredBands.editRange(i) : juce::Range<double>(-60, 60));
        bandParameters_[i]->setFrequency(active ? restoredBands.frequencyText(i) : juce::String());
        bandParameters_[i]->publish(active ? restoredBands.finalDb[i] : 0.0);
    }
    sendChangeMessage();
    return true;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ToneTraceProcessor();
}

void toneTraceFinishClapFlush(juce::AudioProcessor& processor)
{
    auto& eq = static_cast<ToneTraceProcessor&>(processor);
    eq.consumeCorrectionSettingChanges();
    eq.publishBandValues();
}

bool toneTraceRestoreClapState(juce::AudioProcessor& processor, const void* data, int size)
{
    if (!static_cast<ToneTraceProcessor&>(processor).restoreState(data, size)) return false;
    toneTraceFinishClapFlush(processor);
    return true;
}
