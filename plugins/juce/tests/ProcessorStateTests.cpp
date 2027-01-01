#include <JuceHeader.h>

#include "PluginProcessor.h"
#include "correction/ToneTraceManualBands.h"
#include "PluginEditor.h"
#include "correction/ToneTraceCurveReport.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #undef near // Legacy Windows macro conflicts with the numeric test helper.
#endif

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <tuple>
#include <string>
#include <vector>
#include <chrono>
#include <thread>
#include <sstream>

struct ToneTraceBandTestAccess
{
    static bool hasPendingBandWrites(const ToneTraceProcessor& processor)
    {
        return processor.bandWritesPending_.load();
    }

    static void setAnalysisBusy(ToneTraceProcessor& processor, bool busy)
    {
        processor.analysisBusy_.store(busy);
    }
};

namespace tonetrace::analysis
{
struct TapTestAccess
{
    static void restartDuringPush(Tap& tap, Input& input, const juce::AudioBuffer<float>& block)
    {
        const auto token = tap.activeGeneration.load();
        tap.detach();
        tap.attach(input);
        tap.pushIfCurrent(block, token);
    }
};
}

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

// JUCE shows Windows peers without activation. A synthetic mouseUp
// skips the native activation that precedes an actual click in a host.
void showTestEditor(ToneTraceEditor& editor, int flags = juce::ComponentPeer::windowIsTemporary)
{
    editor.addToDesktop(flags);
    editor.setVisible(true);
   #if JUCE_WINDOWS
    const auto window = static_cast<HWND>(editor.getWindowHandle());
    if (GetForegroundWindow() != window)
        SetForegroundWindow(window);
    require(GetForegroundWindow() == window, "Windows denied the standalone editor foreground focus");
   #else
    juce::Process::makeForegroundProcess();
    editor.toFront(true);
   #if JUCE_MAC
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (!juce::Process::isForegroundProcess() && std::chrono::steady_clock::now() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    require(juce::Process::isForegroundProcess(), "Mac test application could not activate");
   #endif
   #endif
}

bool near(double a, double b, double tolerance = 1.0e-4)
{
    return std::abs(a - b) <= tolerance;
}

bool sameSpectrum(const tonetrace::SpectrumCapture& a, const tonetrace::SpectrumCapture& b)
{
    if (a.sampleRate != b.sampleRate || a.fftSize != b.fftSize
        || a.acceptedFrames != b.acceptedFrames || !near(a.confidence, b.confidence, 1.0e-12)
        || a.points.size() != b.points.size())
        return false;

    for (std::size_t index = 0; index < a.points.size(); ++index)
    {
        const auto& left = a.points[index];
        const auto& right = b.points[index];
        if (!near(left.frequencyHz, right.frequencyHz, 1.0e-12)
            || !near(left.levelDb, right.levelDb, 1.0e-12)
            || !near(left.confidence, right.confidence, 1.0e-12)
            || !near(left.varianceDb2, right.varianceDb2, 1.0e-12))
            return false;
    }
    return true;
}

bool sameModel(const tonetrace::CorrectionModel& a, const tonetrace::CorrectionModel& b)
{
    if (a.version != b.version || a.mode != b.mode
        || !near(a.analysisLowHz, b.analysisLowHz, 1.0e-12)
        || !near(a.analysisHighHz, b.analysisHighHz, 1.0e-12)
        || a.resolution != b.resolution || a.nodes.size() != b.nodes.size())
        return false;

    for (std::size_t index = 0; index < a.nodes.size(); ++index)
    {
        const auto& left = a.nodes[index];
        const auto& right = b.nodes[index];
        if (!near(left.frequencyHz, right.frequencyHz, 1.0e-12)
            || !near(left.gainDb, right.gainDb, 1.0e-12)
            || !near(left.confidence, right.confidence, 1.0e-12))
            return false;
    }
    return true;
}

bool sameDiagnostics(const tonetrace::CaptureDiagnostics& a,
                     const tonetrace::CaptureDiagnostics& b)
{
    return a.sampleCount == b.sampleCount
        && a.nonFiniteSamples == b.nonFiniteSamples
        && a.clippedSamples == b.clippedSamples
        && near(a.peakAbsolute, b.peakAbsolute, 1.0e-12);
}

bool sameFrozenCorrection(const tonetrace::ProfileSnapshot& a,
                          const tonetrace::ProfileSnapshot& b)
{
    if (!sameSpectrum(a.reference, b.reference) || !sameSpectrum(a.target, b.target)
        || !sameModel(a.uncappedModel, b.uncappedModel)
        || a.matchSettings.mode != b.matchSettings.mode
        || !near(a.matchSettings.rangeLowHz, b.matchSettings.rangeLowHz, 1.0e-12)
        || !near(a.matchSettings.rangeHighHz, b.matchSettings.rangeHighHz, 1.0e-12)
        || !near(a.matchSettings.maximumCorrectionDb, b.matchSettings.maximumCorrectionDb, 1.0e-12)
        || a.matchSettings.resolution != b.matchSettings.resolution
        || a.matchSettings.removeBroadLevelDifference != b.matchSettings.removeBroadLevelDifference
        || a.renderSettings.sampleRate != b.renderSettings.sampleRate
        || !near(a.renderSettings.durationSeconds, b.renderSettings.durationSeconds, 1.0e-12)
        || !near(a.renderSettings.correctionStrength, b.renderSettings.correctionStrength, 1.0e-12)
        || !near(a.renderSettings.correctionSharpness, b.renderSettings.correctionSharpness, 1.0e-12)
        || !near(a.renderSettings.correctionGainDb, b.renderSettings.correctionGainDb, 1.0e-12)
        || !near(a.renderSettings.rangeLowHz, b.renderSettings.rangeLowHz, 1.0e-12)
        || !near(a.renderSettings.rangeHighHz, b.renderSettings.rangeHighHz, 1.0e-12)
        || a.renderSettings.manualGains.size() != b.renderSettings.manualGains.size()
        || !sameDiagnostics(a.referenceDiagnostics, b.referenceDiagnostics)
        || !sameDiagnostics(a.targetDiagnostics, b.targetDiagnostics))
        return false;

    for (std::size_t index = 0; index < a.renderSettings.manualGains.size(); ++index)
        if (!near(a.renderSettings.manualGains[index], b.renderSettings.manualGains[index], 1.0e-12))
            return false;
    return true;
}

bool sameAudio(const tonetrace::AudioBuffer& a, const tonetrace::AudioBuffer& b)
{
    if (a.sampleRate != b.sampleRate || a.channels.size() != b.channels.size()) return false;
    for (std::size_t channel = 0; channel < a.channels.size(); ++channel)
    {
        if (a.channels[channel].size() != b.channels[channel].size()) return false;
        for (std::size_t frame = 0; frame < a.channels[channel].size(); ++frame)
            if (!near(a.channels[channel][frame], b.channels[channel][frame], 1.0e-12)) return false;
    }
    return true;
}

struct ExpectedState
{
    std::vector<double> continuous;
    int matchMode = 0;
    std::vector<bool> toggles;
    std::vector<double> manualGains;
};

ExpectedState captureState(const ToneTraceProcessor& processor)
{
    ExpectedState state;
    for (std::size_t index = 0; index < processor.continuousParameterCount(); ++index)
        state.continuous.push_back(processor.continuousValue(index));
    state.matchMode = processor.matchModeIndex();
    for (std::size_t index = 0; index < processor.toggleParameterCount(); ++index)
        state.toggles.push_back(processor.toggleValue(index));
    state.manualGains = processor.manualGainsCopy();
    return state;
}

void expectState(const ToneTraceProcessor& processor, const ExpectedState& expected, const char* stage)
{
    require(processor.continuousParameterCount() == expected.continuous.size(), "continuous parameter count changed");
    for (std::size_t index = 0; index < expected.continuous.size(); ++index)
    {
        if (!near(processor.continuousValue(index), expected.continuous[index]))
        {
            std::cerr << "FAIL: " << stage << " continuous parameter " << index
                      << " expected " << expected.continuous[index]
                      << " got " << processor.continuousValue(index) << '\n';
            std::exit(1);
        }
    }

    if (processor.matchModeIndex() != expected.matchMode)
    {
        std::cerr << "FAIL: " << stage << " Match Mode expected " << expected.matchMode
                  << " got " << processor.matchModeIndex() << '\n';
        std::exit(1);
    }

    require(processor.toggleParameterCount() == expected.toggles.size(), "toggle parameter count changed");
    for (std::size_t index = 0; index < expected.toggles.size(); ++index)
    {
        if (processor.toggleValue(index) != expected.toggles[index])
        {
            std::cerr << "FAIL: " << stage << " toggle " << index << " did not round-trip\n";
            std::exit(1);
        }
    }

    const auto actualManual = processor.manualGainsCopy();
    if (actualManual.size() != expected.manualGains.size())
    {
        std::cerr << "FAIL: " << stage << " manual band count expected " << expected.manualGains.size()
                  << " got " << actualManual.size() << '\n';
        std::exit(1);
    }
    for (std::size_t index = 0; index < expected.manualGains.size(); ++index)
    {
        if (!near(actualManual[index], expected.manualGains[index], 1.0e-6))
        {
            std::cerr << "FAIL: " << stage << " manual band " << index
                      << " expected " << expected.manualGains[index]
                      << " got " << actualManual[index] << '\n';
            std::exit(1);
        }
    }

}

double maximumAbsoluteSample(const juce::AudioBuffer<float>& buffer)
{
    double maximum = 0.0;
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        for (int sample = 0; sample < buffer.getNumSamples(); ++sample)
            maximum = std::max(maximum, std::abs(static_cast<double>(buffer.getSample(channel, sample))));
    return maximum;
}

tonetrace::CorrectionModel flatFrozenModel()
{
    tonetrace::CorrectionModel model;
    model.mode = tonetrace::MatchMode::Voice;
    model.analysisLowHz = 20.0;
    model.analysisHighHz = 20000.0;
    model.resolution = 30;
    model.nodes = {
        { 20.0, 0.0, 1.0 },
        { 1000.0, 0.0, 1.0 },
        { 20000.0, 0.0, 1.0 },
    };
    return model;
}

#include "CorrectionRecallTests.inc"

tonetrace::SpectrumCapture makeSpectrum(double lowHz, double midHz, double highHz,
                                         double lowDb, double midDb, double highDb)
{
    tonetrace::SpectrumCapture capture;
    capture.sampleRate = 48000;
    capture.fftSize = 4096;
    capture.acceptedFrames = 42;
    capture.confidence = 0.9;
    capture.points = {
        { lowHz, lowDb, 0.9, 0.0 },
        { midHz, midDb, 0.9, 0.0 },
        { highHz, highDb, 0.9, 0.0 },
    };
    return capture;
}

tonetrace::CorrectionModel narrowModel(double lowHz, double midHz, double highHz)
{
    tonetrace::CorrectionModel model;
    model.mode = tonetrace::MatchMode::Voice;
    model.analysisLowHz = lowHz;
    model.analysisHighHz = highHz;
    model.resolution = 30;
    model.nodes = {
        { lowHz, 0.0, 1.0 },
        { midHz, 1.0, 1.0 },
        { highHz, 0.0, 1.0 },
    };
    return model;
}

void testMatchDetail()
{
    using namespace tonetrace::product;
    for (const auto depth : { 0.35, 9.0 })
    for (int mode = 0; mode < 5; ++mode)
    {
        ToneTraceProcessor processor;
        processor.prepareToPlay(48000, 256);
        processor.setToggleFromUi(kToneNotificationsIndex, false);
        processor.setMatchModeFromUi(mode);
        waitForCorrection(processor);
        auto target = makeSpectrum(20, 1000, 20000, -20, -20, -20);
        target.points.clear();
        auto reference = target;
        for (int i = 0; i <= 480; ++i)
        {
            const double hz = 20 * std::pow(1000.0, i / 480.0);
            const double x = std::log2(hz / 1700);
            const double db = depth * (std::exp(-16 * x * x) - 0.8 * std::tanh(x / 2));
            target.points.push_back({hz, -20.0, 0.99, 0.0});
            reference.points.push_back({hz, -20.0 + db, 0.99, 0.0});
        }
        require(processor.importReference(reference).ok && processor.importTarget(target).ok,
                "detail fixture failed import");
        for (int i = 0; i < 1000 && processor.analysisBusy(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        const auto profile = processor.profileSnapshotCopy();
        require(profile && !processor.analysisBusy(), "detail match was not committed");
        auto settings = profile->matchSettings;
        settings.maximumCorrectionDb = 60.0;
        const auto expected = tonetrace::MatchEngine{}.match(reference, target, settings);
        const auto& nodes = profile->uncappedModel.nodes;
        require(nodes.size() == expected.nodes.size() && !nodes.empty(), "detail grid changed");
        double peak = 0;
        for (std::size_t i = 0; i < nodes.size(); ++i)
        {
            require(nodes[i].frequencyHz == expected.nodes[i].frequencyHz
                    && nodes[i].gainDb == expected.nodes[i].gainDb, "detail differs from canonical engine");
            peak = std::max(peak, std::abs(nodes[i].gainDb));
        }
        require(peak > depth * 0.2, "fixture yielded a trivial match");
        const auto ir = processor.exportableImpulseResponse();
        require(ir && ir->frames() > 0, "missing matched IR");
        processor.setToggleFromUi(kGuardEnabledIndex, false);
        const auto ungated = processor.exportableImpulseResponse();
        require(ungated && ir->channels == ungated->channels, "guard changed matched IR");
        processor.setToggleFromUi(kGuardEnabledIndex, true);
        juce::MemoryBlock samples;
        auto append = [&samples](const auto& value) { samples.append(&value, sizeof(value)); };
        for (const auto& node : nodes) { append(node.frequencyHz); append(node.gainDb); }
        for (const auto value : ir->channels[0]) append(value);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> block(2, 256);
        float outputPeak = 0.0f;
        for (int b = 0; b < 80; ++b)
        {
            block.clear();
            if (b == 20) block.setSample(0, 0, 0.125f);
            processor.processBlock(block, midi);
            if (b >= 20)
            {
                samples.append(block.getReadPointer(0), 256 * sizeof(float));
                outputPeak = std::max(outputPeak, block.getMagnitude(0, 0, 256));
            }
        }
        require(std::isfinite(outputPeak) && outputPeak > 0.01f, "silent or invalid match output");
        const auto directory = juce::SystemStats::getEnvironmentVariable("TONETRACE_MATCH_RESULTS", {});
        if (directory.isNotEmpty())
            require(juce::File(directory).getChildFile(juce::String(mode) + "-" + juce::String(depth, 2) + ".bin")
                    .replaceWithData(samples.getData(), samples.getSize()), "failed to write match comparison");
        std::cout << "Match mode " << mode << ", depth " << depth << ", peak " << peak << " dB\n";
    }
}

void testImportedReferenceWithLiveTarget()
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 512);
    processor.setToggleFromUi(tonetrace::product::kToneNotificationsIndex, false);
    processor.setMatchModeFromUi(0);
    tonetrace::AudioBuffer referenceAudio;
    referenceAudio.sampleRate = 48000;
    referenceAudio.channels.assign(2, std::vector<double>(144000));
    for (std::size_t i = 0; i < referenceAudio.frames(); ++i)
    {
        const double t = static_cast<double>(i) / 48000.0;
        const double x = 0.18 * std::sin(2.0 * juce::MathConstants<double>::pi * 180.0 * t)
                       + 0.05 * std::sin(2.0 * juce::MathConstants<double>::pi * 4200.0 * t)
                       + 0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 900.0 * t);
        referenceAudio.channels[0][i] = referenceAudio.channels[1][i] = x;
    }
    tonetrace::MatchSettings settings;
    settings.mode = tonetrace::MatchMode::FullMix;
    tonetrace::MatchEngine engine;
    const auto reference = engine.capture(referenceAudio, settings);
    require(processor.importReference(reference).ok, "Reference import failed");
    juce::AudioBuffer<float> block(2, 512);
    juce::MidiBuffer midi;
    for (int frame = 0; frame < 144000; frame += 512)
    {
        for (int i = 0; i < block.getNumSamples(); ++i)
        {
            const double t = static_cast<double>(frame + i) / 48000.0;
            const auto x = static_cast<float>(0.07 * std::sin(2.0 * juce::MathConstants<double>::pi * 180.0 * t)
                         + 0.17 * std::sin(2.0 * juce::MathConstants<double>::pi * 4200.0 * t)
                         + 0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 900.0 * t));
            block.setSample(0, i, x);
            block.setSample(1, i, x);
        }
        processor.processBlock(block, midi);
    }
    processor.setWorkflowFromUi(3);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (processor.statusCode() == static_cast<int>(tonetrace::capture::Status::Analyzing)
           && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    require(processor.profileActive(), "imported Reference plus live Target did not create a correction");
    const auto snapshot = processor.profileSnapshotCopy();
    require(snapshot != nullptr && snapshot->reference.points.size() == reference.points.size(),
            "live Target analysis did not retain the imported Reference");
    processor.setWorkflowFromUi(4);
    require(processor.statusCode() == static_cast<int>(tonetrace::capture::Status::Frozen),
            "imported Reference workflow did not Freeze");

    // Exercise non-zero per-band edits inside a real learned profile, not only
    // the manual-only state test below. The rebuild is asynchronous, so wait
    // until the committed snapshot carries the same manual curve owned by the UI.
    const auto firstBandBefore = processor.bandValueDb(0);
    const auto middleBand = static_cast<std::size_t>(processor.bandCount() / 2);
    const auto middleBandBefore = processor.bandValueDb(middleBand);
    processor.setBandValueDb(0, firstBandBefore + 1.25);
    processor.setBandValueDb(middleBand, middleBandBefore - 0.75);
    const auto manualDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    for (;;)
    {
        const auto currentManual = processor.manualGainsCopy();
        const auto currentSnapshot = processor.profileSnapshotCopy();
        bool committed = currentSnapshot != nullptr
            && currentSnapshot->renderSettings.manualGains.size() == currentManual.size();
        for (std::size_t index = 0; committed && index < currentManual.size(); ++index)
            committed = near(currentSnapshot->renderSettings.manualGains[index],
                             currentManual[index], 1.0e-9);
        if (committed) break;
        require(std::chrono::steady_clock::now() < manualDeadline,
                "manual correction rebuild did not commit before project-state save");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    // Correction Gain belongs to the JUCE output stage rather than the stored
    // released kernel, but it is still part of the correction and therefore must
    // survive host project state alongside the full frozen profile payload.
    processor.setContinuousFromUi(tonetrace::product::kCorrectionGainIndex, 2.375);
    const auto savedControls = captureState(processor);
    const auto savedSnapshot = processor.profileSnapshotCopy();
    require(savedSnapshot != nullptr, "Frozen correction snapshot disappeared before save");
    const auto ir = processor.exportableImpulseResponse();
    require(ir.has_value() && ir->frames() > 0, "completed correction could not export an IR");

    juce::MemoryBlock state;
    processor.getStateInformation(state);

    // REAPER/VST3 state must be self-contained: a same-rate restore gets back
    // every datum needed to reproduce/export the correction without any .tts,
    // .ttm or IR sidecar file. Compare the complete released snapshot as well
    // as the JUCE-owned controls and the rendered impulse response.
    ToneTraceProcessor exactRestored;
    require(exactRestored.restoreState(state.getData(), static_cast<int>(state.getSize())),
            "valid Frozen state rejected before prepareToPlay");
    exactRestored.prepareToPlay(48000, 512);
    require(exactRestored.profileActive(), "same-rate Frozen profile did not restore");
    expectState(exactRestored, savedControls, "complete Frozen correction restore");
    const auto exactSnapshot = exactRestored.profileSnapshotCopy();
    require(exactSnapshot != nullptr && sameFrozenCorrection(*savedSnapshot, *exactSnapshot),
            "REAPER project state did not preserve the complete Frozen correction payload");
    const auto exactIr = exactRestored.exportableImpulseResponse();
    require(exactIr.has_value() && sameAudio(*ir, *exactIr),
            "REAPER project state changed the rendered correction after restore");
    exactRestored.releaseResources();

    ToneTraceProcessor restored;
    require(restored.restoreState(state.getData(), static_cast<int>(state.getSize())), "valid Frozen state rejected");
    restored.prepareToPlay(44100, 64);
    require(restored.profileActive(), "Frozen profile did not survive a sample-rate change on restore");
    const auto before = captureState(restored);
    require(!restored.restoreState("invalid state", 13), "invalid state accepted");
    expectState(restored, before, "rejected state");

    // A project restore owns a frozen profile, not a live transfer session.
    // Released 1.0.5 clears imported Reference/Target eligibility on state load,
    // so a standalone Target import must still require a fresh/imported Reference.
    const auto restoredTarget = makeSpectrum(100.0, 1000.0, 10000.0, -1.0, 2.0, -1.0);
    require(!restored.importTarget(restoredTarget).ok,
            "project restore incorrectly preserved imported Reference eligibility");

    // Genuine 1.0.5 wrapper format, including global gain in the old kernel.
    auto legacyProfile = *snapshot;
    legacyProfile.renderSettings.correctionGainDb = 2.375;
    const auto core = tonetrace::serializeProjectState(&legacyProfile);
    std::ostringstream legacy;
    legacy << "ToneTraceClapState 3\nparameters 2\nparameter 180 2.375\nparameter 110 0\n"
           << "tracedisplay 0\nmanualgains 0\ncore " << core.size() << '\n' << core;
    ToneTraceProcessor migrated;
    const auto legacyBytes = legacy.str();
    require(migrated.restoreState(legacyBytes.data(), static_cast<int>(legacyBytes.size())), "1.0.5 CLAP state rejected");
    migrated.prepareToPlay(48000, 512);
    require(migrated.profileActive() && near(migrated.continuousValue(tonetrace::product::kCorrectionGainIndex), 2.375),
            "legacy correction or gain was lost");
    require(near(migrated.profileSnapshotCopy()->renderSettings.correctionGainDb, 0.0),
            "legacy global gain would be applied twice");

    // Start a fresh live Reference after the import, then use it for a new match.
    processor.setWorkflowFromUi(1);
    for (int frame = 0; frame < 144000; frame += 512)
    {
        for (int i = 0; i < 512; ++i)
            for (int channel = 0; channel < 2; ++channel)
                block.setSample(channel, i, static_cast<float>(referenceAudio.channels[0][static_cast<std::size_t>(frame + i) % referenceAudio.frames()]));
        processor.processBlock(block, midi);
    }
    const auto acceptedSeconds = processor.captureSeconds();
    processor.reset();
    processor.releaseResources();
    processor.prepareToPlay(48000, 1024);
    require(near(processor.captureSeconds(), acceptedSeconds), "transport stop discarded a live Reference");
    processor.setWorkflowFromUi(2);
    require(processor.exportableReference().has_value(), "new live Reference was not exportable before Target");
    for (int frame = 0; frame < 144000; frame += 512)
    {
        for (int i = 0; i < 512; ++i)
            for (int channel = 0; channel < 2; ++channel)
                block.setSample(channel, i, static_cast<float>(referenceAudio.channels[0][static_cast<std::size_t>(frame + i) % referenceAudio.frames()]));
        processor.processBlock(block, midi);
    }
    processor.setWorkflowFromUi(3);
    const auto liveDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (processor.statusCode() == static_cast<int>(tonetrace::capture::Status::Analyzing)
           && std::chrono::steady_clock::now() < liveDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    require(processor.statusCode() == static_cast<int>(tonetrace::capture::Status::Preview), "live Reference/Target workflow failed");
    processor.setWorkflowFromUi(4);
    processor.setWorkflowFromUi(5);
    processor.setWorkflowFromUi(7);
    require(processor.statusCode() == static_cast<int>(tonetrace::capture::Status::Frozen), "Cancel Reset discarded Frozen correction");
    processor.setWorkflowFromUi(5);
    processor.setWorkflowFromUi(6);
    require(!processor.profileActive(), "confirmed Reset retained the learned correction");
    processor.releaseResources();
}

void testBandDisplaySnapshotConsistency()
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 512);
    processor.setBandValueDb(0, 3.25);
    processor.setBandValueDb(static_cast<std::size_t>(processor.bandCount() / 2), -2.5);

    const auto bands = processor.bandDisplayState();
    require(bands.frequenciesHz.size() == static_cast<std::size_t>(processor.bandCount()),
            "band display snapshot frequency count changed");
    require(bands.automaticDb.size() == bands.frequenciesHz.size()
                && bands.finalDb.size() == bands.frequenciesHz.size(),
            "band display snapshot vectors disagree");
    for (std::size_t index = 0; index < bands.frequenciesHz.size(); ++index)
    {
        require(near(bands.frequenciesHz[index], processor.bandFrequencyHz(index), 1.0e-8),
                "band display snapshot frequency disagrees with processor");
        require(near(bands.automaticDb[index], 0.0, 1.0e-8),
                "band display snapshot automatic value disagrees with processor");
        require(near(bands.finalDb[index], processor.bandValueDb(index), 1.0e-8),
                "band display snapshot final value disagrees with processor");
    }
    require(near(bands.limitDb, 60.0, 1.0e-8),
            "band display snapshot limit disagrees with processor");

    // Manual-only correction still installs a real FIR kernel. The host must see
    // its tail length so latency compensation matches what is actually rendering.
    const auto tailDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (processor.getTailLengthSeconds() <= 0.0
           && std::chrono::steady_clock::now() < tailDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    require(processor.getTailLengthSeconds() > 0.0,
            "manual-only correction reported zero tail length while an FIR was active");
    processor.releaseResources();
}

void testPrematureWorkflowCommands()
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 512);
    for (int step : { 3, 4 })
    {
        processor.setWorkflowFromUi(step);
        require(processor.workflowStep() == 0 && !processor.profileActive() && !processor.captureActive(),
                "Rejected workflow command advanced the visible step from Ready");
    }
    processor.releaseResources();
}

void testGraphicEqWithoutAnalysis()
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000, 512);
    ToneTraceEditor editor(processor);
    ToneTraceCurveDescriptionField* report = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* field = dynamic_cast<ToneTraceCurveDescriptionField*>(child)) report = field;
    require(report && !editor.searching() && !processor.captureActive(), "graphic EQ should start idle");
    const auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(100); };
    auto& gain = processor.continuousParameter(tonetrace::product::kCorrectionGainIndex);
    gain.setValueNotifyingHost(gain.convertTo0to1(2.5f));
    pump();
    require(report->getText().contains("2.50 dB"), "host gain missing from idle curve report");
    require(processor.setBandValueDb(16, -4.0).wasOk(), "manual EQ edit failed");
    waitForCorrection(processor);
    pump();
    require(report->getText().contains("4.00 dB") && !editor.searching() && !processor.captureActive(),
            "manual EQ edit lost its report or started analysis");
    processor.releaseResources();
}

void testPeakSampleRates()
{
    using namespace tonetrace::analysis;
    for (int rate : {8000, 16000, 32000, 44100, 48000, 96000, 192000, 384000})
    {
        for (int bands : {30, 120})
        {
            const int size = juce::nextPowerOfTwo(std::max(1024, rate / (bands > 60 ? 5 : 10)));
            const int top = std::min(size / 2, int(20000.0 * size / rate));
            juce::AudioBuffer<float> block(2, size);
            for (int bin : {top - 1, top - 2})
            {
                PeakSearch search(rate, std::vector<double>(bands), {20, 20000}, 1.0);
                for (int i = 0; i < size; ++i)
                {
                    const float x = float(0.2 * std::sin(juce::MathConstants<double>::twoPi * bin * i / size));
                    block.setSample(0, i, x);
                    block.setSample(1, i, -x);
                }
                while (!search.complete())
                {
                    search.input.push(block);
                    require(search.advance(), "missing multirate window");
                }
                const auto peaks = search.sustainedPeaks();
                require(!peaks.empty() && near(peaks.front(), double(rate) * bin / size),
                        "upper spectrum peak lost");
            }
        }
    }
}

void testMovingPeaks()
{
    using namespace tonetrace::analysis;
    for (int bands : {30, 120})
    {
        const int size = bands == 30 ? 8192 : 16384;
        const double step = 48000.0 / size;
        const auto measure = [&](double centre, double depth, double speed, double other = 0.0)
        {
            PeakSearch search(48000, std::vector<double>(bands), {20, 20000}, 6.0);
            juce::AudioBuffer<float> block(2, size);
            double phase = 0;
            for (int frame = 0; !search.complete(); ++frame)
            {
                for (int i = 0; i < size; ++i)
                {
                    constexpr double turn = juce::MathConstants<double>::twoPi;
                    const double t = (frame * size + i) / 48000.0;
                    phase += turn * (centre + depth * std::sin(speed * turn * t)) / 48000.0;
                    const float sample = float(0.05 * std::sin(phase) + 0.02 * std::sin(other * turn * t));
                    block.setSample(0, i, sample);
                    block.setSample(1, i, -sample);
                }
                search.input.push(block);
                require(search.advance(), "motion test window missing");
            }
            return search.sustainedPeaks();
        };
        const auto check = [&](double hz, double depth, double speed)
        {
            const auto peaks = measure(hz, depth, speed);
            require(!peaks.empty() && std::abs(peaks.front() - hz) <= depth + step, "moving tone lost");
        };
        check((std::floor(1000 / step) + 0.5) * step, 0.1, 0.5);
        check(60, 0.5, 0.5);
        check(440, 5, 5);
        require(measure(1000, 200, 0.5).empty(), "broad pitch sweep reported as sustained");
        const auto pair = measure(843.75, 0, 0, 937.5);
        require(pair == std::vector<double>{843.75, 937.5}, "competing tone hid or displaced a peak");
    }
}

void testPeakBoundaries()
{
    int misses = 0;
    for (int rate : { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000,
                      88200, 96000, 176400, 192000, 352800, 384000 })
    for (int bands : { 30, 120 })
        for (double phase : { 0., 0.8, 1.57 })
            for (double hz : { 15., 19., 19.9, 20., 20.1, 21., 19999., 20000., 20001., 20006. })
            {
                if (hz >= rate * 0.5) continue; // Avoid aliased test signals.
                tonetrace::analysis::PeakSearch search(rate, std::vector<double>(bands), {20, 20000}, 1);
                const int size = juce::nextPowerOfTwo(std::max(1024, rate / (bands > 60 ? 5 : 10)));
                juce::AudioBuffer<float> block(2, size);
                int n = 0;
                while (!search.complete())
                {
                    for (int i = 0; i < size; ++i)
                    {
                        const float x = float(0.1 * std::sin(phase + juce::MathConstants<double>::twoPi * n++ * hz / rate));
                        block.setSample(0, i, x);
                        block.setSample(1, i, x);
                    }
                    search.input.push(block);
                    require(search.advance(), "boundary window");
                }
                const auto peaks = search.sustainedPeaks();
                const bool expected = hz >= 20 && hz <= 20000;
                if (expected != !peaks.empty() || (!peaks.empty() && std::abs(peaks.front() - hz) > 0.51 * rate / size))
                {
                    std::cerr << rate << "/" << bands << " at " << hz << " found "
                              << (peaks.empty() ? 0 : peaks.front()) << '\n';
                    ++misses;
                }
            }
    require(!misses, "peak boundary");
}

void testPeakSearch()
{
    testPeakBoundaries();
    using namespace tonetrace::analysis;
    ToneTraceProcessor p;
    p.prepareToPlay(48000, 128);
    {
        PeakSearch search(48000, p.bandDisplayState().frequenciesHz, p.bandFrequencyRangeHz(), 1.0);
        require(!search.inspect(10000), "measurement before first window");
        juce::AudioBuffer<float> block(2, 8192);
        for (int i = 0; i < block.getNumSamples(); ++i)
        {
            const float value = float(0.5 * std::sin(juce::MathConstants<double>::twoPi * 10200 * i / 48000));
            for (int ch = 0; ch < 2; ++ch) block.setSample(ch, i, value);
        }
        search.input.push(block);
        require(search.advance(), "missing inspection window");
        const auto quiet = search.inspect(10000);
        const auto loud = search.inspect(10200);
        require(quiet && loud && quiet->db < -70 && loud->db > -9
                && near(quiet->hz, 10001.953125) && !search.inspect(30000), "Inspect used the plot maximum");
    }
    for (int count : { 30, 120 })
    {
        p.setContinuousFromUi(tonetrace::product::kCorrectionResolutionIndex, count);
        for (int length : { 0, 959, 960, 2400, 8192, 14500, 24000 })
        {
            PeakSearch search(48000, p.bandDisplayState().frequenciesHz, p.bandFrequencyRangeHz(), 18.0);
            juce::AudioBuffer<float> samples(2, length);
            for (int i = 0; i < length; ++i)
            {
                const auto tone = float(0.04 * std::sin(juce::MathConstants<double>::twoPi * 2625 * i / 48000));
                samples.setSample(0, i, tone);
                samples.setSample(1, i, -tone);
            }
            search.input.push(samples);
            require(search.finishEarly() == (length >= 960), "early search minimum");
            const auto results = search.sustainedPeaks();
            if (length < 960) require(results.empty(), "insufficient input produced peaks");
            else
            {
                require(results.size() == 1 && near(results.front(), 2625), "short tone lost or split");
                require(near(search.inspect(2625)->db, 20 * std::log10(0.04), 0.05), "partial window level");
            }
        }
    }
    p.setContinuousFromUi(tonetrace::product::kCorrectionResolutionIndex, 30);
    const auto quietPeak = [&](Thresholds settings)
    {
        PeakSearch search(48000, p.bandDisplayState().frequenciesHz, p.bandFrequencyRangeHz(), 1.0, settings);
        Tap tap;
        tap.attach(search.input);
        juce::AudioBuffer<float> block(2, 8192);
        for (int i = 0; i < block.getNumSamples(); ++i)
        {
            const double t = juce::MathConstants<double>::twoPi * i / block.getNumSamples();
            const float x = float(1e-5 * (std::sin(200 * t) + 0.5 * std::sin(180 * t) + 0.5 * std::sin(220 * t)));
            for (int ch = 0; ch < 2; ++ch) block.setSample(ch, i, x);
        }
        for (int i = 0; i < 6; ++i)
        {
            tap.push(block);
            require(search.advance(), "quiet window missing");
        }
        tap.detach();
        return !search.sustainedPeaks().empty();
    };
    require(quietPeak({}) && !quietPeak({ -75, 6 }) && quietPeak({ -110, 6 })
            && !quietPeak({ -110, 20 }), "quiet signal thresholds");
    for (int count : { 1, 30, 120 })
    {
        p.setContinuousFromUi(tonetrace::product::kCorrectionResolutionIndex, count);
        for (int signal : { 0, 1, 2 })
        {
            PeakSearch search(48000, p.bandDisplayState().frequenciesHz, p.bandFrequencyRangeHz(), 12.0);
            juce::Random noise(42712);
            Tap tap;
            juce::AudioBuffer<float> block(2, 511);
            block.clear();
            tap.push(block);
            require(search.input.fifo.getNumReady() == 0, "idle analyzer captured audio");
            tap.attach(search.input);
            for (int frame = 0; !search.complete() && frame < 13 * 48000; frame += 511)
            {
                if (signal != 0)
                    for (int i = 0; i < 511; ++i)
                    {
                        const double t = (frame + i) * juce::MathConstants<double>::twoPi / 48000;
                        const float x = signal == 2 ? 0.1f * (noise.nextFloat() - 0.5f) : float(0.04 * std::sin(1000 * t)
                            + (frame < 6000 ? 0.8 * std::sin(3000 * t) : 0.0));
                        block.setSample(0, i, x);
                        block.setSample(1, i, -x);
                    }
                tap.push(block);
                search.advance();
            }
            tap.detach();
            require(search.complete() && !tap.active(), "search failed to terminate");
            const auto peaks = search.sustainedPeaks();
            if (signal != 1)
                require(peaks.empty(), "silence or broadband noise produced a sustained peak");
            else
                require(!peaks.empty() && std::abs(peaks.front() - 1000) < 5, "sustained peak lost to burst or stereo cancellation");
        }
    }
    {
        PeakSearch delayed(48000, std::vector<double>(30), {20, 20000}, 1.0);
        juce::AudioBuffer<float> backlog(2, 4 * 8192);
        backlog.clear();
        require(!delayed.advanceForTimer(), "empty timer tick consumed a window");
        delayed.input.push(backlog);
        require(delayed.advanceForTimer(), "timer failed to process backlog");
        const int left = delayed.input.fifo.getNumReady();
        require(left >= 8192 && left <= 3 * 8192 && left % 8192 == 0, "timer exceeded window budget");
        require(delayed.finishEarly() && delayed.input.fifo.getNumReady() == 0, "early finish lost queued samples");
    }
    {
        // Simulate a writer paused after observing an active search, even
        // when the next search reuses the very same input address.
        Tap tap;
        Input reused(128);
        juce::AudioBuffer<float> block(2, 64);
        block.clear();
        tap.attach(reused);
        TapTestAccess::restartDuringPush(tap, reused, block);
        require(reused.fifo.getNumReady() == 0, "stale block reached a new search");
        tap.push(block);
        require(reused.fifo.getNumReady() == 64, "fresh block missing after restart");
        tap.detach();
    }
    testPeakSampleRates();
    testMovingPeaks();
    Input bounded(64);
    juce::AudioBuffer<float> oversized(2, 65);
    oversized.clear();
    bounded.push(oversized);
    require(bounded.overrun.load() && bounded.fifo.getNumReady() == 0, "analysis overrun was silent");
    p.releaseResources();
}

// Render identical input and edits with a responsive message loop and with
// no message dispatch at all, as in a host doing a full-speed bounce.
void testOfflineAutomation()
{
    using namespace tonetrace::product;
    const auto render = [](bool offline, int bands, bool learned)
    {
        ToneTraceProcessor p;
        p.prepareToPlay(48000, 256);
        if (learned)
        {
            auto model = flatFrozenModel();
            model.nodes[1] = { 1000.0, 3.0, 1.0 };
            require(p.importModel(model).ok, "offline learned fixture failed");
        }
        p.setNonRealtime(offline);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> block(2, 256);
        auto& gain = dynamic_cast<juce::RangedAudioParameter&>(*p.getParameters()[27]);
        auto& resolution = p.continuousParameter(kCorrectionResolutionIndex);
        std::vector<float> result;
        double elapsed = 0;
        for (float db : { 0.f, -12.f, 6.f, -3.f, 0.f })
        {
            resolution.setValueNotifyingHost(resolution.convertTo0to1(static_cast<float>(bands)));
            gain.setValueNotifyingHost(gain.convertTo0to1(db));
            if (!offline) waitForCorrection(p);
            const auto start = juce::Time::getMillisecondCounterHiRes();
            for (int i = 0; i < 80; ++i)
            {
                block.clear();
                if (i == 0 || i == 42) block.setSample(0, 0, 0.25f);
                p.processBlock(block, midi);
                result.insert(result.end(), block.getReadPointer(0), block.getReadPointer(0) + 256);
            }
            elapsed += juce::Time::getMillisecondCounterHiRes() - start;
            if (!near(p.bandValueDb(16), db, 0.001))
                throw std::runtime_error(std::string(offline ? "Offline" : "Playback")
                    + " band 17 expected " + std::to_string(db) + ", got " + std::to_string(p.bandValueDb(16)));
        }
        std::cout << (offline ? "Offline" : "Playback") << ", " << bands
                  << " bands, processing ms " << elapsed << std::endl;
        return result;
    };
    for (const auto [bands, learned] : { std::pair{30, false}, {120, false}, {30, true} })
    {
        const auto reference = render(false, bands, learned);
        const auto bounce = render(true, bands, learned);
        double error = 0;
        for (std::size_t i = 0; i < reference.size(); ++i)
            error = std::max(error, std::abs(double(reference[i]) - bounce[i]));
        std::cout << "Maximum sample difference " << error << std::endl;
        require(error < 1.e-6, "offline band automation differed from settled playback");
    }
}

void benchmarkAutomation()
{
    using namespace tonetrace::product;
    for (int bands : {30, 120})
    {
        ToneTraceProcessor p;
        p.prepareToPlay(48000, 256);
        p.setNonRealtime(true);
        p.setContinuousFromUi(kCorrectionResolutionIndex, bands);
        auto& gain = dynamic_cast<juce::RangedAudioParameter&>(*p.getParameters()[27]);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> block(2, 256);
        for (int scenario = -1; scenario < 4; ++scenario)
        {
            p.setContinuousFromUi(kCorrectionGainIndex, scenario == -1 ? -6.0 : 0.0);
            if (scenario == 1) gain.setValueNotifyingHost(gain.convertTo0to1(-6));
            const int blocks = scenario == 3 ? 192 : 1920;
            double startMs = 0;
            for (int i = -50; i < blocks; ++i)
            {
                if (i == 0) startMs = juce::Time::getMillisecondCounterHiRes();
                if (scenario >= 2 && i >= 0)
                    gain.setValueNotifyingHost(gain.convertTo0to1(scenario == 2 ? -6.f : -6.f + i * .01f));
                block.clear();
                block.setSample(0, 0, .125f);
                p.processBlock(block, midi);
            }
            const double ms = juce::Time::getMillisecondCounterHiRes() - startMs;
            std::cout << bands << " bands " << std::array{"gain-only", "flat", "static", "repeat", "ramp"}[scenario + 1]
                      << " ms per audio second " << ms * 48000 / (blocks * 256) << std::endl;
        }
    }
}

// Compare a dense live envelope (each edit committed before processing)
// to a bounce. A completed crossfade may start only on a block boundary.
void testDenseAutomation()
{
    const auto run = [](bool offline)
    {
        ToneTraceProcessor p;
        p.prepareToPlay(48000, 256);
        p.setNonRealtime(offline);
        auto& gain = dynamic_cast<juce::RangedAudioParameter&>(*p.getParameters()[27]);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> block(2, 256);
        std::vector<float> samples;
        for (int i = 0; i < 160; ++i)
        {
            if (i < 42) gain.setValueNotifyingHost(gain.convertTo0to1(-0.25f * i));
            if (!offline) waitForCorrection(p);
            block.clear();
            block.setSample(0, 0, 0.25f);
            p.processBlock(block, midi);
            samples.insert(samples.end(), block.getReadPointer(0), block.getReadPointer(0) + 256);
        }
        require(near(p.bandValueDb(16), -10.25, 0.001), "lost final automation point");
        return samples;
    };
    const auto reference = run(false);
    const auto bounce = run(true);
    require(reference == bounce, "dense automation changed the crossfade audio");
}

void testInterruptedBounce()
{
    using namespace tonetrace::product;
    ToneTraceProcessor p;
    p.prepareToPlay(48000, 128);
    p.setNonRealtime(true);
    juce::AudioBuffer<float> block(2, 128);
    juce::MidiBuffer midi;
    auto& band = dynamic_cast<juce::RangedAudioParameter&>(*p.getParameters()[27]);
    const auto process = [&]
    {
        block.clear();
        p.processBlock(block, midi);
    };
    process();
    for (float db : { -3.f, -9.f })
    {
        band.setValueNotifyingHost(band.convertTo0to1(db));
        process();
        require(near(band.convertFrom0to1(band.getValue()), db, 0.001), "stale offline readback");
    }
    require(p.correctionNotice().contains("pending"), "deferred edit was reported as applied");
    p.reset();
    p.setNonRealtime(false);
    waitForCorrection(p);
    require(near(p.bandValueDb(16), -9, 0.001), "stopping render discarded the final point");
    p.setNonRealtime(true);
    for (int i = 0; i < 200; ++i) process();
    require(p.correctionNotice().isEmpty(), "interrupted render left the EQ pending");

    p.setContinuousFromUi(kCorrectionRangeLowIndex, 4000);
    p.setContinuousFromUi(kCorrectionRangeHighIndex, 2000);
    process();
    require(p.correctionNotice().contains("Not applied"), "invalid range accepted during bounce");
    p.setContinuousFromUi(kCorrectionRangeLowIndex, 20);
    process();
    require(p.correctionNotice().isEmpty(), "offline range did not recover");
}

// Reuse a processor with a running crossfade, as a host can do between bounces.
// Every sample, including the very first, must match a freshly prepared instance.
void testLearnedAutomationAtStartup()
{
    ToneTraceProcessor source;
    source.prepareToPlay(44100, 256);
    auto model = flatFrozenModel();
    model.nodes[1] = { 1000.0, -4.0, 1.0 };
    require(source.importModel(model).ok, "startup match import failed");
    source.setContinuousFromUi(tonetrace::product::kMaximumCorrectionIndex, 18.f);
    waitForCorrection(source);
    const double initial = source.bandValueDb(16);
    require(initial < -1.0, "startup match needs a learned cut");
    juce::MemoryBlock state;
    source.getStateInformation(state);

    for (bool prepareFirst : { false, true })
    {
        ToneTraceProcessor restored;
        restored.setNonRealtime(true);
        if (prepareFirst) restored.prepareToPlay(48000, 256);
        restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        auto& band = dynamic_cast<juce::RangedAudioParameter&>(*restored.getParameters()[27]);
        // A host can resolve a stored envelope before activation, without a UI timer.
        constexpr float position = 1.f / 6.f;
        require(std::abs(band.convertFrom0to1(position) + 12.f) < 0.001f,
                "restored envelope used the manual range instead of the learned range");
        require(std::abs(band.convertFrom0to1(band.getValue()) - initial) < 0.001,
                "restored learned gain unavailable before processing");
        if (!prepareFirst) restored.prepareToPlay(48000, 256);
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> block(2, 256);
        block.clear();
        band.setValue(position);
        restored.processBlock(block, midi);
        require(std::abs(restored.bandValueDb(16) + 12.0) < 0.001,
                "first offline block misinterpreted learned automation");
    }
}

void testRenderStartup()
{
    testLearnedAutomationAtStartup();
    using namespace tonetrace::product;
    const auto render = [](bool reuse, float db, float trim, bool bypass, bool learned)
    {
        ToneTraceProcessor p;
        p.prepareToPlay(48000, 256);
        juce::MidiBuffer midi;
        auto& gain = dynamic_cast<juce::RangedAudioParameter&>(*p.getParameters()[27]);
        if (learned)
        {
            auto model = flatFrozenModel();
            model.nodes[1] = { 1000.0, 3.0, 1.0 };
            require(p.importModel(model).ok, "render startup model import failed");
        }
        auto setBand = [&](float value) { gain.setValueNotifyingHost(gain.convertTo0to1(value)); };
        if (reuse)
        {
            p.setNonRealtime(true);
            juce::AudioBuffer<float> warm(2, 256);
            for (float value : {0.f, -6.f, 6.f})
            {
                setBand(value);
                warm.clear();
                warm.setSample(0, 0, 0.25f);
                p.processBlock(warm, midi);
            }
            p.reset();
        }
        setBand(db);
        p.setContinuousFromUi(kCorrectionGainIndex, trim);
        p.setToggleFromUi(kBypassIndex, bypass);
        if (!reuse)
        {
            waitForCorrection(p);
            p.prepareToPlay(48000, 256);
        }
        std::vector<float> audio;
        for (int size : {1, 31, 512, 8192, 16384})
        {
            p.setNonRealtime(true);
            juce::AudioBuffer<float> block(2, size);
            block.clear();
            block.setSample(0, 0, 0.25f);
            p.processBlock(block, midi);
            audio.insert(audio.end(), block.getReadPointer(0), block.getReadPointer(0) + size);
        }
        return audio;
    };
    for (auto [db, trim, bypass, learned] : { std::tuple{0.f, 0.f, false, false},
             {-12.f, 0.f, false, false}, {0.f, -6.f, false, false},
             {-12.f, -6.f, true, false}, {-3.f, 0.f, false, true} })
    {
        const auto fresh = render(false, db, trim, bypass, learned);
        const auto reused = render(true, db, trim, bypass, learned);
        require(fresh == reused, "previous EQ leaked into a new offline render");
    }
}

void testOfflineIsolation()
{
    using namespace tonetrace::product;
    ToneTraceProcessor p;
    p.prepareToPlay(48000, 128);
    juce::MidiBuffer midi;
    int frame = 0;
    const auto feed = [&](int size)
    {
        juce::AudioBuffer<float> block(2, size);
        for (int i = 0; i < size; ++i, ++frame)
        {
            const auto sample = static_cast<float>(0.2 * std::sin(
                2.0 * juce::MathConstants<double>::pi * 440.0 * frame / 48000.0));
            block.setSample(0, i, sample);
            block.setSample(1, i, -sample);
        }
        p.processBlock(block, midi);
    };

    for (int step : { 1, 2 })
    {
        p.setWorkflowFromUi(step);
        for (int i = 0; i < 50; ++i) feed(512);
        const auto elapsed = p.captureSeconds();
        const auto confidence = p.captureConfidence();
        const auto drift = p.curveDriftDb();
        const auto status = p.statusCode();
        require(p.workflowStep() == step && elapsed > 0.4, "live capture fixture did not start");

        p.requestNavigationTone(500);
        for (int size : { 1, 17, 128, 8193, 511 })
        {
            p.setNonRealtime(true);
            p.requestNavigationSweep(50, 2000, 10, 1200);
            feed(size);
        }
        require(p.captureSeconds() == elapsed && p.captureConfidence() == confidence
                && p.curveDriftDb() == drift && p.statusCode() == status && p.workflowStep() == step,
                step == 1 ? "offline audio contaminated Reference" : "offline audio contaminated Target");
        p.setNonRealtime(false);
        feed(512);
        require(p.captureSeconds() > elapsed, "capture failed to resume after render");
    }
    p.releaseResources();

    ToneTraceProcessor cues;
    cues.prepareToPlay(48000, 64);
    cues.setToggleFromUi(kToneNotificationsIndex, true);
    juce::AudioBuffer<float> silence(2, 64);
    silence.clear();
    cues.processBlock(silence, midi);
    cues.requestNavigationTone(1000);
    cues.processBlock(silence, midi);
    require(maximumAbsoluteSample(silence) > 1.0e-6, "tone fixture did not start");
    cues.setNonRealtime(true);
    cues.setNonRealtime(false);
    silence.clear();
    cues.processBlock(silence, midi);
    require(maximumAbsoluteSample(silence) < 1.0e-8, "old tone resumed after a cancelled render");
    cues.releaseResources();
}

void testRepeatedWorkflowStepRestartsCapture()
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 512);
    processor.setToggleFromUi(tonetrace::product::kToneNotificationsIndex, false);
    juce::AudioBuffer<float> block(2, 512);
    juce::MidiBuffer midi;
    const auto feed = [&](int blocks)
    {
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < block.getNumSamples(); ++i)
            {
                const double t = static_cast<double>(b * block.getNumSamples() + i) / 48000.0;
                const auto x = static_cast<float>(0.2 * std::sin(
                    2.0 * juce::MathConstants<double>::pi * 440.0 * t));
                block.setSample(0, i, x);
                block.setSample(1, i, x);
            }
            processor.processBlock(block, midi);
        }
    };

    processor.setWorkflowFromUi(1);
    require(processor.workflowStep() == 1, "Capture Reference did not enter step 1");
    feed(40);
    const auto before = processor.captureSeconds();
    require(before > 0.2, "live Reference capture did not accumulate audio");
    require(processor.exportableReference().has_value(),
            "a ready live Reference was not reportable during Reference capture");

    // An explicit second press of the same UI command must restart the
    // capture. Host automation still ignores a stationary parameter value.
    processor.setWorkflowFromUi(1);
    require(processor.workflowStep() == 1,
            "repeated Capture Reference changed the visible workflow step");
    feed(2);
    require(processor.captureSeconds() < before,
            "repeated Capture Reference did not restart the capture");
    processor.releaseResources();
}

void testTransferParity()
{
    using namespace tonetrace::product;

    // The released CLAP checks imports against the user's active correction
    // range, not a hard-coded 10 Hz..30 kHz window.
    ToneTraceProcessor rangeGuard;
    rangeGuard.prepareToPlay(48000.0, 512);
    rangeGuard.setContinuousFromUi(kCorrectionRangeLowIndex, 20.0);
    rangeGuard.setContinuousFromUi(kCorrectionRangeHighIndex, 500.0);
    const auto outOfRangeCurve = makeSpectrum(1000.0, 1500.0, 2000.0, 0.0, 1.0, 0.0);
    require(!rangeGuard.importReference(outOfRangeCurve).ok,
            "Reference import ignored the active correction range");
    require(!rangeGuard.importModel(narrowModel(1000.0, 1500.0, 2000.0)).ok,
            "model import ignored the active correction range");
    rangeGuard.releaseResources();

    // A curve that the released project-state reader cannot load must be
    // rejected at import time instead of appearing to save successfully and
    // then failing on the next project open.
    ToneTraceProcessor capGuard;
    capGuard.prepareToPlay(48000.0, 512);
    auto oversizedCurve = makeSpectrum(20.0, 1000.0, 20000.0, 0.0, 0.0, 0.0);
    oversizedCurve.points.clear();
    oversizedCurve.points.reserve(100001);
    for (int index = 0; index < 100001; ++index)
        oversizedCurve.points.push_back({
            20.0 + static_cast<double>(index) * 0.19, 0.0, 0.9, 0.0 });
    const auto oversizedReference = capGuard.importReference(oversizedCurve);
    require(!oversizedReference.ok
                && oversizedReference.message.containsIgnoreCase("too many points"),
            "oversized Reference import was not rejected before it could break state reload");
    require(!capGuard.importTarget(oversizedCurve).ok,
            "oversized Target import was not rejected before it could break state reload");
    auto oversizedResolution = flatFrozenModel();
    oversizedResolution.resolution = 4096;
    require(!capGuard.importModel(oversizedResolution).ok,
            "model import accepted a band count the project state cannot reload");
    capGuard.releaseResources();

    // Importing a Reference is a new Target-capture transaction and must clear
    // stale live telemetry exactly as 1.0.5 does.
    ToneTraceProcessor telemetry;
    telemetry.prepareToPlay(48000.0, 512);
    telemetry.setToggleFromUi(kToneNotificationsIndex, false);
    telemetry.setWorkflowFromUi(1);
    juce::AudioBuffer<float> block(2, 512);
    juce::MidiBuffer midi;
    for (int frame = 0; frame < 48000; frame += 512)
    {
        for (int i = 0; i < block.getNumSamples(); ++i)
        {
            const double t = static_cast<double>(frame + i) / 48000.0;
            const auto x = static_cast<float>(0.2 * std::sin(
                2.0 * juce::MathConstants<double>::pi * 440.0 * t));
            block.setSample(0, i, x);
            block.setSample(1, i, x);
        }
        telemetry.processBlock(block, midi);
    }
    require(telemetry.captureSeconds() > 0.0, "live Reference did not publish capture telemetry");
    const auto reference = makeSpectrum(100.0, 1000.0, 10000.0, 0.0, 0.0, 0.0);
    require(telemetry.importReference(reference).ok, "valid Reference import failed");
    const auto firstReferenceRevision = telemetry.reportRevision();
    require(telemetry.importReference(reference).ok, "repeated Reference import failed");
    require(telemetry.reportRevision() > firstReferenceRevision,
            "repeated Reference import did not signal a report refresh");
    require(near(telemetry.captureSeconds(), 0.0)
                && near(telemetry.captureConfidence(), 0.0)
                && near(telemetry.curveDriftDb(), 60.0),
            "Reference import left stale capture telemetry visible");
    telemetry.releaseResources();

    // Imported Reference + Target uses the normal background analysis path;
    // the file-dialog call itself must not become a second synchronous matcher.
    ToneTraceProcessor pair;
    pair.prepareToPlay(48000.0, 512);
    const auto target = makeSpectrum(100.0, 1000.0, 10000.0, -2.0, 3.0, -1.0);
    const auto beforePairReference = pair.reportRevision();
    require(pair.importReference(reference).ok, "pair Reference import failed");
    require(pair.reportRevision() > beforePairReference,
            "Reference import did not signal a report refresh");
    const auto beforePairTarget = pair.reportRevision();
    require(pair.importTarget(target).ok, "pair Target import failed");
    require(pair.reportRevision() > beforePairTarget,
            "Target import did not signal a report refresh");
    const auto pairDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!pair.profileActive() && std::chrono::steady_clock::now() < pairDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    require(pair.profileActive(), "imported Target background analysis did not install a profile");
    require(pair.statusCode() == static_cast<int>(tonetrace::capture::Status::Preview),
            "imported Target did not finish in Preview");
    require(pair.getTailLengthSeconds() > 0.0, "imported Target did not publish correction tail length");
    pair.releaseResources();

    // A model import supplies an imported Reference. Learn Target must preserve
    // that Reference but discard the model's old synthetic Target so a new live
    // Target is really what Correct analyzes.
    ToneTraceProcessor recapture;
    recapture.prepareToPlay(48000.0, 512);
    recapture.setToggleFromUi(kToneNotificationsIndex, false);
    require(recapture.importModel(flatFrozenModel()).ok, "model import for Target recapture failed");
    require(recapture.getTailLengthSeconds() > 0.0, "model import did not publish correction tail length");
    recapture.setWorkflowFromUi(2);
    require(recapture.workflowStep() == 2
                && recapture.statusCode() == static_cast<int>(tonetrace::capture::Status::CapturingTarget),
            "Learn Target after model import discarded the imported Reference");
    for (int frame = 0; frame < 144000; frame += 512)
    {
        for (int i = 0; i < block.getNumSamples(); ++i)
        {
            const double t = static_cast<double>(frame + i) / 48000.0;
            const auto x = static_cast<float>(0.12 * std::sin(
                    2.0 * juce::MathConstants<double>::pi * 220.0 * t)
                + 0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 3300.0 * t));
            block.setSample(0, i, x);
            block.setSample(1, i, x);
        }
        recapture.processBlock(block, midi);
    }
    recapture.setWorkflowFromUi(3);
    const auto recaptureDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (recapture.statusCode() == static_cast<int>(tonetrace::capture::Status::Analyzing)
           && std::chrono::steady_clock::now() < recaptureDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const auto recapturedSnapshot = recapture.profileSnapshotCopy();
    require(recapturedSnapshot != nullptr && recapturedSnapshot->target.fftSize > 1,
            "Target recapture reused the old imported Target instead of live audio");
    require(recapture.availableCaptures(recapturedSnapshot.get()) == std::pair{ false, true },
            "target recapture enabled a synthetic Reference or hid the new Target");
    recapture.releaseResources();
}

void testBandEditOrdering()
{
    ToneTraceProcessor p;
    p.prepareToPlay(48000, 256);
    auto& band = dynamic_cast<juce::RangedAudioParameter&>(*p.getParameters()[27]);
    const auto save = [&]
    {
        juce::MemoryBlock state;
        p.getStateInformation(state);
        ToneTraceProcessor restored;
        restored.prepareToPlay(48000, 256);
        restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        return restored.bandValueDb(16);
    };

    // Hold the analysis gate deterministically, independent of worker speed.
    ToneTraceBandTestAccess::setAnalysisBusy(p, true);
    band.setValue(band.convertTo0to1(-7));
    const double saved = save();
    ToneTraceBandTestAccess::setAnalysisBusy(p, false);
    require(near(saved, -7), "save during analysis lost pending host gain");
    require(near(p.bandValueDb(16), 0) && near(save(), -7), "save consumed a deferred host edit");

    band.setValue(band.convertTo0to1(-9));
    require(p.setBandValueDb(16, -7).wasOk() && near(save(), -7),
            "older host write overrode editor returning to the current value");
    band.setValue(band.convertTo0to1(-3));
    require(p.setBandValueDb(16, 0, 120).failed() && near(save(), -3),
            "rejected editor gesture discarded a host edit");

    struct Host final : juce::AudioProcessorListener
    {
        int begins = 0, ends = 0;
        juce::MemoryBlock state;
        void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int) override { ++begins; }
        void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int) override { ++ends; }
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChanged(juce::AudioProcessor* processor, int index, float) override
        {
            if (index != 27) return;
            auto& parameter = dynamic_cast<juce::RangedAudioParameter&>(*processor->getParameters()[index]);
            parameter.setValue(parameter.convertTo0to1(-2));
            processor->getStateInformation(state);
        }
    } host;
    p.addListener(&host);
    const auto result = p.setBandValueDb(16, -5);
    p.removeListener(&host);
    require(result.wasOk() && host.begins == 1 && host.ends == 1 && host.state.getSize() > 0
            && near(p.bandValueDb(16), -2) && near(save(), -2),
            "reentrant host write lost or editor gesture unbalanced");

    auto model = flatFrozenModel();
    model.nodes[1] = { 1000.0, -4.0, 1.0 };
    require(p.importModel(model).ok, "cannot set up learned save");
    waitForCorrection(p);
    ToneTraceBandTestAccess::setAnalysisBusy(p, true);
    band.setValue(band.convertTo0to1(3));
    const double learned = save();
    ToneTraceBandTestAccess::setAnalysisBusy(p, false);
    require(near(learned, 3) && near(save(), 3), "deferred gain counted the learned curve twice");

    p.setContinuousFromUi(tonetrace::product::kCorrectionRangeLowIndex, 1500);
    band.setValue(band.convertTo0to1(-5));
    require(near(save(), 0), "masked host gain leaked through the correction range");
    p.setContinuousFromUi(tonetrace::product::kCorrectionRangeLowIndex, 20);
    require(near(save(), 3), "masked host gain replaced a stored trim");
}

void testBandAutomation()
{
    testBandEditOrdering();
    using namespace tonetrace::product;
    ToneTraceProcessor p;
    p.prepareToPlay(48000, 256);
    const auto& parameters = p.getParameters();
    require(parameters.size() == 133, "wrong host parameter count");
    const auto band = [&](int number) -> juce::RangedAudioParameter&
    {
        return dynamic_cast<juce::RangedAudioParameter&>(*parameters[10 + number]);
    };
    auto& b = band(17);
    require(near(b.convertFrom0to1(0), -60) && near(b.convertFrom0to1(1), 60)
            && near(b.convertFrom0to1(b.getValueForText("-80 dB")), -60), "manual automation limits");
    const auto id = b.paramID;
    const auto label = b.getName(128);
    require(label.startsWith("Band 17 gain, ") && label.endsWith("Hz")
            && b.getName(8) == "Band 17" && b.getName(14) == "Band 17 gain", "band automation label");
    require(!band(31).isAutomatable() && band(30).isAutomatable(), "inactive band exposed");
    // Model a host that reads titles only on notification, as soon as an
    // editor gesture finishes. Do not pump the control timer between edits.
    struct Host final : juce::AudioProcessorListener
    {
        int changes = 0;
        juce::String title;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged(juce::AudioProcessor* processor, const ChangeDetails& details) override
        {
            if (!details.parameterInfoChanged) return;
            ++changes;
            title = processor->getParameters()[27]->getName(128);
        }
    } host;
    p.addListener(&host);
    const auto gesture = [&](int count)
    {
        p.beginContinuousGesture(kCorrectionResolutionIndex);
        p.setContinuousFromUi(kCorrectionResolutionIndex, count);
        p.endContinuousGesture(kCorrectionResolutionIndex);
    };
    gesture(120);
    require(host.changes == 1 && host.title == "Band 17 gain, 50.6 Hz"
            && band(120).isAutomatable(), "120-band edit finished without current host metadata");
    gesture(60);
    require(host.changes == 2 && host.title == "Band 17 gain, 130.194 Hz"
            && !band(61).isAutomatable(), "60-band edit left stale host metadata");
    gesture(30);
    require(host.changes == 3 && host.title == label, "30-band edit failed to restore host metadata");
    const auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(150); };
    pump();
    require(host.changes == 3, "control timer repeated completed resolution edits");
    auto& resolution = p.continuousParameter(kCorrectionResolutionIndex);
    resolution.setValueNotifyingHost(resolution.convertTo0to1(120.0f));
    pump();
    require(host.changes == 4 && host.title == "Band 17 gain, 50.6 Hz", "host resolution refresh missing");
    // A host can leave offline setup selected while its editor is in use.
    p.setNonRealtime(true);
    gesture(60);
    require(host.changes == 5 && host.title == "Band 17 gain, 130.194 Hz",
            "offline setup blocked editor resolution refresh");
    resolution.setValueNotifyingHost(resolution.convertTo0to1(30.0f));
    pump();
    require(host.changes == 6 && host.title == label && !band(31).isAutomatable(),
            "offline setup blocked host resolution refresh");
    pump();
    p.setNonRealtime(false);
    pump();
    require(host.changes == 6, "duplicate resolution notification after offline setup");
    p.removeListener(&host);
    b.setValueNotifyingHost(b.convertTo0to1(-3.141f));
    band(31).setValueNotifyingHost(0.55f);
    pump();
    require(near(p.bandValueDb(16), -3.141, 0.0005) && b.getName(128) == label, "host band edit or title");
    p.setContinuousFromUi(kCorrectionResolutionIndex, 31);
    pump();
    require(b.paramID == id && b.getName(128) != label && band(31).isAutomatable()
            && !band(32).isAutomatable() && near(p.bandValueDb(30), 0), "resolution identity or hidden write");
    require(p.setBandValueDb(16, 4.125).wasOk() && near(b.convertFrom0to1(b.getValue()), 4.125, 0.0005),
            "fader did not update automation");
    p.setContinuousFromUi(kCorrectionResolutionIndex, 10);
    b.setValueNotifyingHost(0.75f);
    pump();
    p.setContinuousFromUi(kCorrectionResolutionIndex, 31);
    pump();
    require(near(p.bandValueDb(16), 4.125), "hidden write replaced stored adjustment");
    p.releaseResources();
}

void testCaptureLayoutChange()
{
    using tonetrace::capture::Status;
    ToneTraceProcessor p;
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> stereo(2, 512), mono(1, 512);
    stereo.clear();
    mono.clear();
    p.prepareToPlay(48000, 512);
    p.setWorkflowFromUi(1);
    p.processBlock(stereo, midi);
    p.prepareToPlay(48000, 512);
    p.processBlock(mono, midi);
    p.processBlock(stereo, midi);
    require(p.statusCode() == int(Status::ChannelLayoutChanged), "layout error lost on resuming stereo");
    require(p.cancelCapture(), "failed capture cannot be cancelled");
    p.setWorkflowFromUi(1);
    p.processBlock(stereo, midi);
    require(p.statusCode() == int(Status::CapturingReference), "layout error survived restart");
    p.releaseResources();
}

void testFullCaptureCue()
{
    using namespace tonetrace::product;
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000, 512);
    juce::AudioBuffer<float> block(2, 512);
    juce::MidiBuffer midi;
    processor.setWorkflowFromUi(1);
    for (int pass = 0; pass < 3; ++pass)
    {
        const int step = pass == 1 ? 2 : 1;
        if (pass != 0) processor.setWorkflowFromUi(step);
        processor.setToggleFromUi(kToneNotificationsIndex, pass != 2);
        int pulses = 0;
        bool audible = false;
        for (int b = 0; b < 3000; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float x = i % 64 < 32 ? 0.1f : -0.1f;
                block.setSample(0, i, x);
                block.setSample(1, i, x);
            }
            processor.processBlock(block, midi);
            if (processor.statusCode() != static_cast<int>(tonetrace::capture::Status::CaptureFull)) continue;
            bool sound = false;
            for (int i = 0; i < 512; ++i)
                sound |= std::abs(block.getSample(0, i) - (i % 64 < 32 ? 0.1f : -0.1f)) > 0.001f;
            if (sound && !audible) ++pulses;
            audible = sound;
        }
        require(processor.workflowStep() == step && processor.statusCode() ==
                static_cast<int>(tonetrace::capture::Status::CaptureFull), "capture fixture never filled");
        require(pulses == (pass == 2 ? 0 : 2), "capture cue missing, repeated or audible when disabled");
    }
    processor.releaseResources();
}

void testReferenceReportAtCaptureFull(bool fillBuffer = true)
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 512);
    processor.setToggleFromUi(tonetrace::product::kToneNotificationsIndex, false);
    ToneTraceEditor editor(processor);

    juce::TextEditor* description = nullptr;
    for (auto* child : editor.getChildren())
        if (child->getName() == "Curve Description")
            description = dynamic_cast<juce::TextEditor*>(child);
    require(description != nullptr, "curve description field missing from editor");

    juce::AudioBuffer<float> block(2, 512);
    juce::MidiBuffer midi;
    const auto feed = [&](int blocks, double lowHz = 220.0)
    {
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < block.getNumSamples(); ++i)
            {
                const double t = static_cast<double>(b * block.getNumSamples() + i) / 48000.0;
                const auto x = static_cast<float>(
                    0.18 * std::sin(2.0 * juce::MathConstants<double>::pi * lowHz * t)
                    + 0.08 * std::sin(2.0 * juce::MathConstants<double>::pi * 3300.0 * t));
                block.setSample(0, i, x);
                block.setSample(1, i, x);
            }
            processor.processBlock(block, midi);
        }
    };

    processor.setWorkflowFromUi(1);
    feed(fillBuffer ? 3000 : 150);
    require(processor.captureSeconds() > 1.0, "Reference capture did not accumulate audio");
    require((processor.statusCode() == static_cast<int>(tonetrace::capture::Status::CaptureFull)) == fillBuffer,
            "Reference capture did not reach the full-capture state");

    // The report is useful on its own. Reaching Capture Full must be enough to
    // produce it; the user must not have to press Learn Target or begin a Target
    // capture merely to inspect the completed Reference spectrum.
    require(processor.workflowStep() == 1,
            "Reference report test advanced workflow before checking the completed capture");

    bool ready = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        const auto text = description->getText();
        if (text.startsWith("Reference\n") && !text.contains("being prepared")
            && !text.contains("unavailable"))
        {
            ready = true;
            break;
        }
    }
    require(ready, "Reference report did not reach the field at Reference Capture Full");

    if (!fillBuffer)
    {
        const auto firstReport = description->getText();
        feed(150, 880.0);
        bool refreshed = false;
        const auto refreshDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < refreshDeadline)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
            const auto text = description->getText();
            if (text.startsWith("Reference\n") && text != firstReport)
            {
                refreshed = true;
                break;
            }
        }
        require(refreshed, "Short Reference report did not refresh after more audio and stopped playback");
        require(processor.workflowStep() == 1, "Reporting changed the capture workflow");
    }
    // Advancing afterward must keep the already-useful report available; Learn
    // Target is a workflow action, not a prerequisite for the Reference summary.
    processor.setWorkflowFromUi(2);
    feed(2);
    require(processor.workflowStep() == 2, "Learn Target did not enter step 2");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    require(description->getText().startsWith("Reference\n"),
            "Reference report disappeared when Target capture began");
}

void testRestoredEditorControls()
{
    ToneTraceProcessor processor;
    ToneTraceEditor editor(processor);
    ToneTraceCheckbox* solo = nullptr;
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Solo selected band") solo = dynamic_cast<ToneTraceCheckbox*>(child);
    require(solo && solo->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)) && solo->getToggleState(), "solo Space failed");
    require(solo->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey, juce::ModifierKeys::shiftModifier, ' '))
            && !solo->getToggleState(), "solo Shift+Space failed");
    require(!editor.isCurrentlyBlockedByAnotherModalComponent(), "modal window blocking Solo shortcut");
    require(editor.keyPressed(juce::KeyPress('S')), "editor rejected Solo shortcut");
    require(solo->getToggleState() && processor.soloSelection().range.active(), "Solo shortcut did not engage");
    require(editor.keyPressed(juce::KeyPress('B')) && processor.toggleValue(tonetrace::product::kBypassIndex), "bypass shortcut failed");
    require(editor.keyPressed(juce::KeyPress('B')) && !processor.toggleValue(tonetrace::product::kBypassIndex), "bypass did not restore");
    require(editor.keyPressed(juce::KeyPress('S')) && !solo->getToggleState(), "solo S did not release");
    juce::ToggleButton* trace = nullptr;
    juce::TextButton* exportButton = nullptr;
    juce::TextButton* importButton = nullptr;
    bool readout = false, description = false, copy = false;
    for (auto* child : editor.getChildren())
    {
        if (auto* button = dynamic_cast<juce::ToggleButton*>(child); button != nullptr && button->getButtonText() == "Trace Curve") trace = button;
        if (child->getName() == "Curve Readout") readout = true;
        if (child->getName() == "Curve Description" && dynamic_cast<juce::TextEditor*>(child) != nullptr) description = true;
        if (auto* button = dynamic_cast<juce::TextButton*>(child); button != nullptr)
        {
            if (button->getButtonText() == "Copy Curve Description") copy = true;
            if (button->getButtonText() == "Export...") exportButton = button;
            if (button->getButtonText() == "Import...") importButton = button;
        }
    }
    require(trace != nullptr && readout && description && copy, "released curve inspection controls missing");
    require(exportButton != nullptr && static_cast<bool>(exportButton->onClick),
            "Export button exists but has no activation callback");
    require(importButton != nullptr && static_cast<bool>(importButton->onClick),
            "Import button exists but has no activation callback");
    require(editor.keyPressed(juce::KeyPress(juce::KeyPress::F2Key)) && trace->getToggleState(), "editor F2 failed to enable Trace Curve");
    require(editor.keyPressed(juce::KeyPress('T')) && !trace->getToggleState(), "editor T failed to disable Trace Curve");
    editor.setSnapshotPage(3);
    ToneTraceParameterSlider* resolution = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* slider = dynamic_cast<ToneTraceParameterSlider*>(child);
            slider != nullptr && slider->isVisible()) resolution = slider;
    require(resolution != nullptr, "band page resolution control missing");
    const auto initialBands = processor.bandCount();
    const auto range = processor.soloSelection();
    const juce::ModifierKeys voiceOver(juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier);
    require(!resolution->keyPressed(juce::KeyPress(juce::KeyPress::rightKey, voiceOver, 0)),
            "Resolution intercepted VoiceOver navigation");
    require(editor.keyPressed(juce::KeyPress('R')) && resolution->isVisible(),
            "Resolution shortcut on band page");
    editor.setSnapshotPage(1);
    require(!resolution->isVisible(), "Resolution must start hidden on Capture");
    require(!editor.keyPressed(juce::KeyPress('R', voiceOver, 0)) && !resolution->isVisible(),
            "VoiceOver R changed page");
    require(editor.keyPressed(juce::KeyPress('R')) && resolution->isVisible()
            && !resolution->getBounds().isEmpty() && resolution->getWantsKeyboardFocus(),
            "R from Capture must reveal focusable Resolution");
    require(editor.keyPressed(juce::KeyPress('R')) && processor.bandCount() == initialBands
            && processor.soloSelection() == range, "R changed resolution or solo");
    editor.setSnapshotPage(3);
    require(resolution->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)),
            "band page resolution exact entry failed");
    bool visibleExactEntry = false;
    for (auto* child : editor.getChildren())
        if (auto* field = dynamic_cast<juce::TextEditor*>(child);
            field != nullptr && !field->isReadOnly() && field->isVisible())
            visibleExactEntry = !field->getBounds().isEmpty()
                && editor.getLocalBounds().contains(field->getBounds());
    require(!editor.keyPressed(juce::KeyPress('S')), "single-letter command stole exact entry");
    require(!editor.keyPressed(juce::KeyPress('R')), "R stole exact entry");
    require(visibleExactEntry, "band page exact entry was invisible or outside editor");
}
}

void testReopenBandFocus()
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 256);
    processor.setToggleFromUi(tonetrace::product::kToneNotificationsIndex, false);
    auto* loop = juce::MessageManager::getInstance();
    auto checkBand = [](ToneTraceEditor& editor)
    {
        auto* band = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
        require(band && editor.isParentOf(band) && band->isShowing() && band->bandIndex() == 16,
                "reopened editor must focus the original 1k band on its visible page");
    };
    {
        ToneTraceEditor editor(processor);
        showTestEditor(editor);
        editor.keyPressed(juce::KeyPress('F'));
        loop->runDispatchLoopUntil(60);
        auto& field = editor.snapshotFrequency();
        if (!field.hasKeyboardFocus(true))
        {
            std::cout << "SKIP reopen, no foreground peer\n";
            return;
        }
        field.setText("1k");
        field.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        loop->runDispatchLoopUntil(100);
        checkBand(editor);
        editor.setVisible(false);
        loop->runDispatchLoopUntil(60);
        editor.setVisible(true);
        loop->runDispatchLoopUntil(100);
        checkBand(editor);
        editor.setVisible(false);
    }
    ToneTraceEditor reopened(processor);
    showTestEditor(reopened);
    loop->runDispatchLoopUntil(100);
    checkBand(reopened);
    require(juce::Component::getCurrentlyFocusedComponent()->keyPressed(juce::KeyPress(juce::KeyPress::upKey))
            && near(processor.bandValueDb(16), 1.0, 1e-6), "Up after reopen must edit the restored band");
    std::cout << "Band reopen passed for hidden and recreated editors\n";
}

void testFindBandFocus()
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 256);
    processor.setToggleFromUi(tonetrace::product::kToneNotificationsIndex, false);
    ToneTraceEditor editor(processor);
    showTestEditor(editor);
    auto* loop = juce::MessageManager::getInstance();
    auto& field = editor.snapshotFrequency();
    auto focusedBand = []() -> int
    {
        if (auto* band = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent()))
            return static_cast<int>(band->bandIndex());
        return -1;
    };

    require(editor.keyPressed(juce::KeyPress('F')), "open Find");
    loop->runDispatchLoopUntil(60);
    if (!field.hasKeyboardFocus(true))
    {
        std::cout << "SKIP Find focus unavailable without a focused native peer\n";
        return;
    }
    field.setText("1k");
    field.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    loop->runDispatchLoopUntil(200);
    require(focusedBand() == 16, "Return must leave focus on the reported band, not Find");
    auto* slider = juce::Component::getCurrentlyFocusedComponent();
    require(slider->keyPressed(juce::KeyPress(juce::KeyPress::upKey))
            && near(processor.bandValueDb(16), 1.0, 1e-6) && near(processor.bandValueDb(17), 0.0, 1e-6),
            "Up after Find must edit only the found band");
    require(slider->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)) && focusedBand() == 17,
            "Right after Find must navigate from the found band");
    editor.keyPressed(juce::KeyPress('F'));
    field.setText("bad");
    field.onReturnKey();
    require(field.hasKeyboardFocus(true), "invalid frequency lost focus");
    field.onEscapeKey();
    require(focusedBand() == 17, "Escape must restore the original band");
    editor.keyPressed(juce::KeyPress('F'));
    field.setText("25k");
    for (auto* child : editor.getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getTitle() == "Go to nearest band")
        {
            button->grabKeyboardFocus();
            button->triggerClick();
        }
    loop->runDispatchLoopUntil(250);
    require(!field.isVisible() && focusedBand() == 29, "Go must focus the last band across pages");
    editor.keyPressed(juce::KeyPress('F'));
    for (auto* child : editor.getChildren())
        if (auto* button = dynamic_cast<juce::Button*>(child); button && button->getTitle() == "Cancel frequency search")
            button->triggerClick();
    loop->runDispatchLoopUntil(150);
    require(!field.isVisible() && focusedBand() == 29, "Cancel must restore the last band");
    processor.setBandValueDb(0, -2.0);
    require(editor.keyPressed(juce::KeyPress('P')) && focusedBand() == 16, "boost jump focus");
    require(editor.keyPressed(juce::KeyPress('C')) && focusedBand() == 0, "cut jump focus");
    editor.keyPressed(juce::KeyPress('S'));
    editor.keyPressed(juce::KeyPress('F'));
    field.setText("1k");
    field.onReturnKey();
    require(focusedBand() == 16 && processor.soloSelection().first == 16
            && processor.soloSelection().count == 1, "unlocked Solo must follow Find");
    require(editor.keyPressed(juce::KeyPress('L')), "lock solo after Find");
    const auto locked = processor.soloSelection();
    editor.keyPressed(juce::KeyPress('F'));
    field.setText("1");
    field.onReturnKey();
    require(focusedBand() == 0 && processor.soloSelection() == locked,
            "locked Solo must hold its range while Find moves focus");
    require(editor.keyPressed(juce::KeyPress('L')) && processor.soloSelection().first == 0
            && !processor.soloSelection().locked, "unlock did not follow the focused fader");
    std::cout << "Find focus passed for Return, Go, editing, navigation, cancel, extrema and Solo\n";
}

void testGuardDuringBypass()
{
    using namespace tonetrace::product;
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 128);
    processor.setToggleFromUi(kToneNotificationsIndex, false);
    processor.setContinuousFromUi(kCorrectionGainIndex, 12.0);
    processor.setContinuousFromUi(kEmergencyClipGuardIndex, 0.0);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block(2, 512);
    const auto process = [&](float input)
    {
        for (int ch = 0; ch < 2; ++ch)
            std::fill_n(block.getWritePointer(ch), block.getNumSamples(), ch ? -input : input);
        processor.processBlock(block, midi);
    };
    for (int i = 0; i < 5; ++i) process(0.5f);
    require(near(block.getSample(0, 511), 1.0, 1e-6), "guard did not settle");
    for (bool bypass : { true, false })
    {
        processor.setToggleFromUi(kBypassIndex, bypass);
        process(0.5f);
        std::cout << "Bypass " << bypass << " first sample " << block.getSample(0, 0) << std::endl;
        for (int i = 0; i < block.getNumSamples(); ++i)
        {
            const double fade = std::min(1.0, (i + 1) / 480.0);
            const double expected = bypass ? 1.0 - 0.5 * fade : 0.5 + 0.5 * fade;
            require(near(block.getSample(0, i), expected, 1e-6)
                    && near(block.getSample(1, i), -expected, 1e-6),
                    "bypass crossfade must mix guarded wet with untouched dry");
        }
    }
    auto& enable = processor.toggleParameter(kGuardEnabledIndex);
    require(enable.get() && enable.isAutomatable() && enable.getParameterIndex() == 8,
            "guard must follow gain");
    enable.setValueNotifyingHost(0.0f);
    const double unguarded = 0.5 * juce::Decibels::decibelsToGain(12.0f);
    for (bool bypass : { true, false })
    {
        processor.setToggleFromUi(kBypassIndex, bypass);
        process(0.5f);
        for (int i = 0; i < 512; ++i)
        {
            const double t = std::min(1.0, (i + 1) / 480.0);
            const double expected = 0.5 + (unguarded - 0.5) * (bypass ? 1.0 - t : t);
            require(near(block.getSample(0, i), expected, 2e-6)
                    && near(block.getSample(1, i), -expected, 2e-6), "disabled guard affected wet/dry fade");
        }
    }
    processor.setContinuousFromUi(kEmergencyClipGuardIndex, 20.0);
    process(4.0f);
    require(block.getSample(0, 511) > 10.0f, "guard off still clamps at +20 dBFS");
    juce::MemoryBlock saved;
    processor.getStateInformation(saved);
    enable.setValueNotifyingHost(1.0f);
    process(4.0f);
    require(near(block.getSample(0, 511), 10.0), "+20 ceiling treated as Off");
    require(processor.restoreState(saved.getData(), static_cast<int>(saved.getSize())) && !enable.get(),
            "host state did not restore guard off");
    auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
    require(xml != nullptr, "missing host XML");
    xml->removeAttribute("emergencyClipGuardEnabled");
    juce::AudioProcessor::copyXmlToBinary(*xml, saved);
    require(processor.restoreState(saved.getData(), static_cast<int>(saved.getSize())) && enable.get(),
            "legacy state missing guard enable must default to on");
    processor.setContinuousFromUi(kEmergencyClipGuardIndex, -12.0);
    processor.setToggleFromUi(kBypassIndex, true);
    process(0.5f);
    require(block.getSample(0, 511) == 0.5f && block.getSample(1, 511) == -0.5f,
            "guard clipped fully bypassed input");
}

void saveEditorView(ToneTraceEditor& editor, juce::String name)
{
    const auto directory = juce::SystemStats::getEnvironmentVariable("TONETRACE_MATCH_RESULTS", {});
    if (directory.isEmpty()) return;
    const auto image = editor.createComponentSnapshot(editor.getLocalBounds());
    juce::MemoryOutputStream stream;
    require(juce::PNGImageFormat().writeImageToStream(image, stream)
        && juce::File(directory).getChildFile(name + ".png").replaceWithData(stream.getData(), stream.getDataSize()),
        "native editor evidence");
}

#include "EditorTransactionTests.inc"

void testManualImpulseRange()
{
    using namespace tonetrace::product;
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 128);
    ToneTraceEditor editor(processor);
    require(editor.keyPressed(juce::KeyPress('I')) && editor.snapshotReadout().contains("No matching curve"),
            "flat manual export should report no curve");
    processor.setContinuousFromUi(kCorrectionGainIndex, 1.0);
    processor.setContinuousFromUi(kCorrectionRangeLowIndex, 1000.0);
    require(processor.setBandValueDb(0, 3.0).failed(), "masked band accepted an invisible edit");
    processor.setContinuousFromUi(kCorrectionRangeLowIndex, 10.0);
    require(processor.bandValueDb(0) == 0.0, "expanding the range revealed an unrequested trim");
    processor.setContinuousFromUi(kCorrectionRangeLowIndex, 1000.0);
    for (double high : { 500.0, 1000.0 })
    {
        processor.setContinuousFromUi(kCorrectionRangeHighIndex, high);
        require(editor.keyPressed(juce::KeyPress('I')), "IR shortcut not handled");
        juce::String error;
        require(!processor.exportableImpulseResponse(&error) && error == editor.snapshotReadout(),
                "final render did not reject the invalid range with the same diagnostic");
        require(editor.snapshotReadout().contains("Correction Range High")
                && editor.snapshotReadout().contains("Correction Range Low"),
                "invalid manual range must explain how to fix the export");
    }
    processor.setContinuousFromUi(kCorrectionRangeHighIndex, 5000.0);
    waitForCorrection(processor);
    require(processor.correctionExportError().isEmpty(), "valid manual export blocked");
    require(processor.exportableImpulseResponse().has_value(), "valid manual IR failed after range repair");
}

void testAuditRegressions()
{
    using namespace tonetrace::product;
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 256);
    require(processor.captureStorageBytes() == 0, "Idle processor allocated raw capture storage");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    require(processor.captureStorageBytes() == 0, "Control timer eagerly allocated capture storage");
    ToneTraceProcessor deferred;
    deferred.setWorkflowFromUi(1);
    deferred.prepareToPlay(48000.0, 256);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    require(deferred.captureActive() && deferred.captureStorageBytes() > 0,
        "Capture requested before prepare did not resume after audio preparation");
    require(processor.importModel(flatFrozenModel()).ok, "audit model import failed");
    require(processor.captureStorageBytes() == 0, "Frozen model allocated unused capture storage");
    processor.setContinuousFromUi(kCorrectionGainIndex, 6.0);
    auto snapshot = processor.profileSnapshotCopy();
    auto render = processor.graphRenderSettings();
    require(near(tonetrace::ui::displayedCorrectionDb(snapshot.get(), render,
        processor.graphMaximumCorrectionDb(), 1000.0), 6.0), "Graph/readout lost output gain");
    render.manualGains.assign(30, 0.0);
    require(near(tonetrace::ui::displayedCorrectionDb(nullptr, render, 18.0, 1000.0), 6.0),
        "Manual graph/readout lost output gain");

    require(processor.continuousParameter(kCorrectionGainIndex).isAutomatable(), "Output gain automation disabled");
    require(processor.toggleParameter(kBypassIndex).isAutomatable(), "Bypass automation disabled");
    for (const auto index : { kMaximumCorrectionIndex, kCorrectionStrengthIndex,
                              kCorrectionRangeLowIndex, kCorrectionRangeHighIndex,
                              kCorrectionSharpnessIndex })
        require(processor.continuousParameter(index).isAutomatable(),
                "Safe correction control hidden from host automation/OSARA");
    require(processor.toggleParameter(kFullCorrectionRangeIndex).isAutomatable(),
            "Full Correction Range hidden from host automation/OSARA");
    require(processor.continuousParameter(kCorrectionResolutionIndex).isAutomatable(),
            "Resolution unavailable for automation");
    require(!processor.matchModeParameter().isAutomatable(), "Async mode advertised as realtime automation");
    ToneTraceEditor editor(processor);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    juce::TextEditor* readout = nullptr;
    ToneTraceGraphSurface* graph = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (child->getName() == "Curve Readout") readout = dynamic_cast<juce::TextEditor*>(child);
        if (auto* surface = dynamic_cast<ToneTraceGraphSurface*>(child)) graph = surface;
    }
    require(readout != nullptr && graph != nullptr, "Graph/readout controls unavailable");
    graph->onInspectFrequency(1000.0);
    require(readout->getText().contains("Correction + gain 6.000 dB"), "Actual pointer readout disagrees with graph gain");

    // Compare identical audio with and without concurrent report extraction.
    // Accepted time must not depend on whether someone is reading the report.
    ToneTraceProcessor control, reporting;
    for (auto* p : { &control, &reporting })
    {
        p->prepareToPlay(48000.0, 256);
        p->setToggleFromUi(kToneNotificationsIndex, false);
        p->setWorkflowFromUi(1);
        require(p->captureStorageBytes() == 48000ULL * 30 * 4 * sizeof(float),
            "Capture request did not provision its bounded storage");
    }
    juce::AudioBuffer<float> block(2, 256);
    juce::MidiBuffer midi;
    const auto feed = [&]
    {
        for (auto* p : { &control, &reporting })
        {
            for (int channel = 0; channel < 2; ++channel)
                juce::FloatVectorOperations::fill(block.getWritePointer(channel), 0.1f, 256);
            p->processBlock(block, midi);
        }
    };
    for (int i = 0; i < 500; ++i) feed();
    require(reporting.referenceReady(), "Report concurrency fixture not ready");
    std::atomic<bool> started { false };
    std::atomic<int> reports { 0 };
    std::thread reader([&]
    {
        started.store(true);
        for (int i = 0; i < 5; ++i)
            if (reporting.exportableReference().has_value()) reports.fetch_add(1);
    });
    while (!started.load()) std::this_thread::yield();
    for (int i = 0; i < 2000; ++i) feed();
    reader.join();
    require(reports.load() == 5, "Concurrent reports failed");
    require(near(control.captureSeconds(), reporting.captureSeconds(), 1.0e-9),
        "Concurrent report dropped capture frames");
}

void testScreenReaderAnnouncements();

void testRestoreExceptionRecovery()
{
    ToneTraceProcessor source, restored;
    source.prepareToPlay(48000.0, 256);
    restored.prepareToPlay(48000.0, 256);
    juce::MemoryBlock state;
    source.getStateInformation(state);
    struct ThrowingListener final : juce::AudioProcessorParameter::Listener
    {
        void parameterValueChanged(int, float) override { throw std::runtime_error("host listener failure"); }
        void parameterGestureChanged(int, bool) override {}
    } listener;
    auto& parameter = restored.continuousParameter(0);
    parameter.addListener(&listener);
    bool threw = false;
    try { restored.restoreState(state.getData(), static_cast<int>(state.getSize())); }
    catch (const std::runtime_error&) { threw = true; }
    parameter.removeListener(&listener);
    require(threw, "restore failure fixture did not throw");
    restored.setWorkflowFromUi(1);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    require(restored.captureActive(), "restore exception left workflow permanently busy");
}

void testRevisionRefresh()
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000.0, 256);
    require(processor.importModel(flatFrozenModel()).ok, "revision fixture import failed");
    ToneTraceEditor editor(processor);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    juce::TextEditor* readout = nullptr;
    ToneTraceGraphSurface* graph = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (child->getName() == "Curve Readout") readout = dynamic_cast<juce::TextEditor*>(child);
        if (auto* surface = dynamic_cast<ToneTraceGraphSurface*>(child)) graph = surface;
    }
    require(readout && graph, "revision fixture controls missing");
    auto model = flatFrozenModel();
    for (auto& band : model.nodes) band.gainDb = 3.0;
    // Same workflow and parameter values: only the committed model changes.
    require(processor.importModel(model).ok, "replacement model import failed");
    juce::MessageManager::getInstance()->runDispatchLoopUntil(150);
    graph->onInspectFrequency(1000.0);
    require(readout->getText().contains("Correction + gain 3.000 dB"),
            "editor retained stale model without a parameter change");
}

void testEditorTransactions()
{
    using namespace tonetrace::product;
    using Key = juce::KeyPress;
    using Mods = juce::ModifierKeys;
    ToneTraceProcessor p;
    p.prepareToPlay(48000, 256);
    ToneTraceEditor editor(p);
    showTestEditor(editor);
    const auto wait = [](int ms = 50) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); };
    const auto key = [&](int code, int mods = 0)
    {
        const Key press(code, Mods(mods), 0);
        if (!editor.getPeer()->handleKeyPress(press))
        {
            const auto* focus = juce::Component::getCurrentlyFocusedComponent();
            std::cerr << "Unhandled " << press.getTextDescription() << " on "
                      << (focus ? focus->getTitle() : juce::String("no focus")) << std::endl;
            require(false, "unhandled native key");
        }
        wait();
    };
    const auto host = [&](std::size_t index, float value)
    {
        auto& param = p.continuousParameter(index);
        param.setValueNotifyingHost(param.convertTo0to1(value));
    };
    const auto slider = [&](std::size_t i)
    {
        for (auto* child : editor.getChildren())
            if (auto* s = dynamic_cast<ToneTraceParameterSlider*>(child);
                s && s->spec().parameter == kImplementedContinuousControls[i].parameter)
                return s;
        require(false, "missing slider");
        return static_cast<ToneTraceParameterSlider*>(nullptr);
    };
    // The editor receives host changes asynchronously. Wait for the actual
    // control value, then audit the grid independently of that value.
    const auto waitForSlider = [&](std::size_t index, double expected)
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        auto* control = slider(index);
        do wait(20);
        while (!near(control->getValue(), expected, 0.003) && std::chrono::steady_clock::now() < until);
        if (!near(control->getValue(), expected, 0.003))
            std::cerr << "Control " << index << " expected " << expected << ", host "
                      << p.continuousValue(index) << ", editor " << control->getValue() << std::endl;
        require(near(control->getValue(), expected, 0.003), "host to editor mismatch");
    };
    for (int count : { 1, 30, 120 })
    {
        host(kCorrectionResolutionIndex, float(count));
        waitForSlider(kCorrectionResolutionIndex, count);
        for (auto [width, height] : { std::pair{720,640}, {960,780}, {1500,1000} })
        {
            editor.setSize(width, height);
            int visibleBands = 0;
            for (int page = 1; page <= editor.getSnapshotPageCount(); ++page)
            {
                editor.setSnapshotPage(page);
                auto traversal = juce::KeyboardFocusTraverser().getAllComponents(&editor);
                require(traversal.size() > 2 && traversal.front()->getExplicitFocusOrder() == 1,
                        "selector must start traversal");
                if (page > 1)
                    require(traversal[1] == slider(page == 2 ? kMaximumCorrectionIndex : kCorrectionResolutionIndex),
                            "shared tools interrupted page navigation");
                bool status = false;
                for (auto* child : editor.getChildren())
                {
                    const auto reachable = std::find(traversal.begin(), traversal.end(), child) != traversal.end();
                    require(!reachable || child->isVisible(), "hidden tab stop");
                    if (child->getTitle() == "Workflow status and progress") status = reachable;
                    if (auto* band = dynamic_cast<ToneTraceBandSlider*>(child))
                    {
                        require(reachable == band->isVisible(), "wrong band traversal");
                        if (reachable) ++visibleBands;
                    }
                    if (auto* toggle = dynamic_cast<ToneTraceToggleControl*>(child))
                        require(reachable == (toggle->getTitle() == "Bypass"
                            || (page == 2 && toggle->getTitle() != "Tone Notifications")), "wrong toggle traversal");
                    if (reachable)
                        require(!child->getBounds().isEmpty() && editor.getLocalBounds().contains(child->getBounds()),
                                "inaccessible control bounds");
                }
                require(status, "status unreachable");
                for (std::size_t i = 0; i < kImplementedContinuousControls.size(); ++i)
                {
                    auto* s = slider(i);
                    const bool expected = (page == 2 && i != kConfidenceToneVolumeIndex)
                        || (page > 2 && i == kCorrectionResolutionIndex);
                    require(s->isVisible() == expected, "wrong global slider visibility");
                    if (!expected) continue;
                    require(std::find(traversal.begin(), traversal.end(), s) != traversal.end(), "slider absent from traversal");
                    auto* handler = s->getAccessibilityHandler();
                    require(handler && handler->getValueInterface()
                        && handler->getValueInterface()->getCurrentValueAsString() == s->formatValue(s->getValue(), true),
                        "accessible numeric value lost units");
                }
            }
            if (visibleBands != count)
                std::cerr << "Expected " << count << " bands, found " << visibleBands << " across "
                          << editor.getSnapshotPageCount() << " pages at " << width << "x" << height << std::endl;
            require(visibleBands == count, "band missing or duplicated across pages");
        }
    }

    host(kCorrectionResolutionIndex, 30);
    editor.setSize(960, 780);
    waitForSlider(kCorrectionResolutionIndex, 30);
    editor.setSnapshotPage(3);
    editor.snapshotSolo(true);
    const auto pageSolo = p.soloSelection();
    require(pageSolo.count == 10, "expected first page solo before resize");
    editor.setSize(720, 640);
    require(p.soloSelection() == pageSolo, "resize changed audible page solo");
    editor.setSize(960, 780);
    editor.snapshotSolo(false);
    editor.setSnapshotPage(2);
    auto* gain = slider(kCorrectionGainIndex);
    auto* ceiling = slider(kEmergencyClipGuardIndex);
    gain->grabKeyboardFocus();
    wait();
    if (!gain->hasKeyboardFocus(true))
    {
        std::cout << "SKIP native editor transactions, no foreground peer\n";
        return;
    }
    const auto draft = [&](const juce::String& value)
    {
        key(Key::returnKey);
        auto* field = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent());
        require(field && field->getTitle().contains("exact value"), "exact field not focused");
        field->setText(value, false);
    };
    const auto& params = p.getParameters();
    require(params.size() == 133, "incomplete parameter list");
    for (const auto& spec : kReleasedParameters)
    {
        int matches = 0;
        for (auto* parameter : params)
        {
            auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(parameter);
            if (!ranged || ranged->paramID != spec.key) continue;
            ++matches;
            const auto& range = ranged->getNormalisableRange();
            require(near(range.start, spec.minimum) && near(range.end, spec.maximum)
                    && near(ranged->convertFrom0to1(ranged->getDefaultValue()), spec.defaultValue, 0.003)
                    && ranged->isAutomatable() == supportsHostAutomation(spec)
                    && ranged->getLabel() == spec.unit, spec.key);
        }
        require(matches == int(supportsHostAutomation(spec)), "wrong host control exposure");
    }
    const float values[] = { 15, 0.7f, 31, 120, 10000, 1.2f, 1, 5 };
    for (std::size_t i = 0; i < kConfidenceToneVolumeIndex; ++i)
    {
        auto* control = slider(i);
        const auto& spec = kImplementedContinuousControls[i];
        host(i, values[i]);
        waitForSlider(i, values[i]);
        control->grabKeyboardFocus();
        const auto expected = values[i] + spec.keyboardStep;
        require(control->hasKeyboardFocus(true), "slider lost focus before Up");
        require(editor.getPeer()->handleKeyPress(Key(Key::upKey)), "unhandled slider Up");
        require(near(p.continuousValue(i), expected, 0.003), "slider Up missing at dispatch");
        wait();
        if (!near(p.continuousValue(i), expected, 0.003))
            std::cerr << spec.parameter->name << " expected " << expected << " host " << p.continuousValue(i)
                      << " slider " << control->getValue() << " focused " << control->hasKeyboardFocus(true) << std::endl;
        require(near(p.continuousValue(i), expected, 0.003), "keyboard to host mismatch");
        draft(control->formatValue(spec.parameter->defaultValue, true));
        key(Key::returnKey);
        require(control->hasKeyboardFocus(true) && near(p.continuousValue(i), spec.parameter->defaultValue, 0.003),
                "exact value to host mismatch");
    }
    for (auto i : { kBypassIndex, kFullCorrectionRangeIndex, kGuardEnabledIndex })
    {
        auto& param = p.toggleParameter(i);
        const bool initial = param.get();
        param.setValueNotifyingHost(initial ? 0.f : 1.f);
        wait();
        juce::ToggleButton* control = nullptr;
        for (auto* child : editor.getChildren())
            if (child->getTitle() == kImplementedToggleControls[i]->name)
                control = dynamic_cast<juce::ToggleButton*>(child);
        require(control && control->getToggleState() != initial, "host to checkbox mismatch");
        control->grabKeyboardFocus();
        key(Key::spaceKey);
        require(param.get() == initial, "Space to host mismatch");
    }
    gain->grabKeyboardFocus();
    struct Gestures final : juce::AudioProcessorParameter::Listener
    {
        int starts{}, ends{}, changes{};
        void parameterValueChanged(int, float) override { ++changes; }
        void parameterGestureChanged(int, bool start) override { if (start) ++starts; else ++ends; }
    } gestures;
    auto& bypass = p.toggleParameter(kBypassIndex);
    bypass.addListener(&gestures);
    key('B');
    bypass.removeListener(&gestures);
    require(gestures.starts == 1 && gestures.ends == 1 && gestures.changes == 1 && bypass.get(), "B gesture");

    draft("-3 dB");
    key(Key::tabKey, Mods::ctrlModifier);
    require(!gain->isVisible() && ceiling->isVisible(), "Ctrl+Tab left a draft");
    key(Key::tabKey);
    require(near(p.continuousValue(kCorrectionGainIndex), -3)
            && juce::Component::getCurrentlyFocusedComponent()->getTitle() == "Enable Emergency Clip Guard",
            "Tab did not commit and focus guard");
    key(Key::tabKey);
    require(ceiling->hasKeyboardFocus(true), "guard ceiling unreachable");
    host(kEmergencyClipGuardIndex, 4);
    wait();
    require(near(ceiling->getValue(), 4), "host to ceiling");
    key(Key::upKey);
    require(p.continuousValue(kEmergencyClipGuardIndex) > 4, "ceiling keyboard to host");
    draft("-5 dBFS");
    key(Key::tabKey, Mods::shiftModifier);
    require(near(p.continuousValue(kEmergencyClipGuardIndex), -5)
            && juce::Component::getCurrentlyFocusedComponent()->getTitle() == "Enable Emergency Clip Guard",
            "Shift+Tab did not commit");
    gain->grabKeyboardFocus();
    draft("8");
    key(Key::escapeKey);
    require(gain->hasKeyboardFocus(true) && near(gain->getValue(), -3), "Escape changed gain");
    draft("2");
    key(Key::returnKey);
    require(gain->hasKeyboardFocus(true) && near(p.continuousValue(kCorrectionGainIndex), 2), "Return commit");

    auto* low = slider(kCorrectionRangeLowIndex);
    host(kCorrectionRangeHighIndex, 500);
    require(p.correctionNotice().contains("pending"), "pending notice");
    wait();
    low->grabKeyboardFocus();
    draft("500 Hz");
    key(Key::tabKey);
    require(low->hasKeyboardFocus(true) && near(low->getValue(), 10)
        && near(p.continuousValue(kCorrectionRangeHighIndex), 500), "crossed pair not rejected");
    host(kCorrectionRangeLowIndex, 600);
    wait(100);
    require(p.correctionNotice().contains("Not applied") && near(low->getValue(), 600), "host range error");
    host(kCorrectionRangeHighIndex, 30000);
    host(kCorrectionRangeLowIndex, 10);
    for (int i = 0; i < 60 && p.correctionNotice().isNotEmpty(); ++i) wait();
    require(p.correctionNotice().isEmpty(), "valid range did not recover");

    for (auto* child : editor.getChildren())
        require(!child->isVisible() || child->getTitle() != "Correction range error", "stale range error");

    for (bool cancel : { false, true })
    {
        key('O');
        auto* window = dynamic_cast<juce::DialogWindow*>(juce::Component::getCurrentlyModalComponent());
        require(window, "Options missing");
        juce::Button* button = nullptr;
        juce::TextEditor *volume = nullptr, *minimum = nullptr, *prominence = nullptr;
        for (auto* child : window->getContentComponent()->getChildren())
        {
            if (auto* b = dynamic_cast<juce::Button*>(child); b && b->getButtonText() == (cancel ? "Cancel" : "OK")) button = b;
            if (auto* field = dynamic_cast<juce::TextEditor*>(child))
            {
                if (field->getTitle() == "Confidence Tone Volume") volume = field;
                if (field->getTitle() == "Peak minimum (dBFS)") minimum = field;
                if (field->getTitle() == "Peak prominence (dB)") prominence = field;
            }
        }
        require(volume && button && minimum && prominence, "Options fields missing");
        for (auto* field : { minimum, prominence })
        {
            const auto* handler = field->getAccessibilityHandler();
            require(handler && handler->getRole() == juce::AccessibilityRole::editableText
                    && handler->getTitle() == field->getTitle() && handler->getHelp().isNotEmpty()
                    && field->getWantsKeyboardFocus(), "peak option lacks accessible name, help or focus");
        }
        require(volume->getExplicitFocusOrder() < minimum->getExplicitFocusOrder()
                && minimum->getExplicitFocusOrder() < prominence->getExplicitFocusOrder(),
                "peak options out of order");
        if (!cancel)
        {
            require(minimum->getText() == "Auto", "minimum default");
            for (const auto* invalid : { "-90oops", "-90,5", "nan", "1e999", "dBFS" })
            {
                minimum->setText(invalid);
                button->onClick();
                require(!p.peakThresholds().minimumDbfs && minimum->hasKeyboardFocus(true), "invalid minimum");
            }
            minimum->setText("-100.5 dBFS");
            prominence->setText("0");
            button->onClick();
            require(!p.peakThresholds().minimumDbfs && prominence->hasKeyboardFocus(true), "invalid prominence");
        }
        else minimum->setText("Auto");
        prominence->setText(cancel ? "6" : "9 dB");
        volume->setText(cancel ? "-48" : "-21");
        bypass.setValueNotifyingHost(cancel ? 1.f : 0.f);
        p.toggleParameter(kToneNotificationsIndex).setValueNotifyingHost(cancel ? 1.f : 0.f);
        button->onClick();
        wait(160);
        require(p.peakThresholds() == tonetrace::analysis::Thresholds{ -100.5, 9 }, "Options thresholds");
        juce::MemoryBlock saved;
        p.getStateInformation(saved);
        ToneTraceProcessor restored;
        require(restored.restoreState(saved.getData(), static_cast<int>(saved.getSize()))
                && restored.peakThresholds() == p.peakThresholds(), "peak settings round trip");
        require(bypass.get() == cancel && p.toggleValue(kToneNotificationsIndex) == cancel
                && near(p.continuousValue(kConfidenceToneVolumeIndex), -21), "Options overwrote host or ignored Cancel");
    }

    editor.setSnapshotPage(3);
    ToneTraceGraphSurface* graph = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (auto* s = dynamic_cast<ToneTraceBandSlider*>(child); s && s->bandIndex() == 2) s->grabKeyboardFocus();
        if (auto* g = dynamic_cast<ToneTraceGraphSurface*>(child)) graph = g;
    }
    bypass.setValueNotifyingHost(0.f);
    key('S');
    key('T');
    require(graph && near(graph->traceFrequency(), p.bandFrequencyHz(2))
        && editor.snapshotReadout().contains("Band 3 of 30") && p.soloSelection().first == 2, "trace moved focus");
    saveEditorView(editor, "selected");
    key(Key::rightKey);
    key(Key::upKey);
    saveEditorView(editor, "edited");
    require(near(graph->traceFrequency(), p.bandFrequencyHz(3)), "trace frequency stale");
    require(p.soloSelection().first == 3, "trace Solo stale");
    require(editor.snapshotReadout().contains("Band 4 of 30"), "trace band number stale");
    if (!editor.snapshotReadout().contains("1.000 dB"))
        std::cerr << "Trace readout " << editor.snapshotReadout() << " gain " << p.bandValueDb(3) << std::endl;
    require(editor.snapshotReadout().contains("1.000 dB"), "trace gain stale");
    key('L');
    const auto locked = p.soloSelection();
    draft("3");
    key(Key::tabKey);
    require(near(p.bandValueDb(3), 3) && near(graph->traceFrequency(), p.bandFrequencyHz(4))
            && p.soloSelection() == locked, "band Tab or lock");
    draft("7");
    editor.setSize(720, 640);
    wait();
    auto* retained = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent());
    require(retained && retained->getText() == "7" && p.soloSelection() == locked, "resize lost draft or changed solo");
    key(Key::escapeKey);
    auto* band = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
    require(band && band->bandIndex() == 4 && near(p.bandValueDb(4), 0), "Escape lost focus or changed gain");
    // A synchronous slider event can arrive before JUCE refreshes the grid.
    const auto previous = p.manualGainsCopy();
    host(kCorrectionResolutionIndex, 120);
    const auto expanded = p.manualGainsCopy();
    require(expanded.size() == 120, "resolution did not project immediately");
    require(band->keyPressed(Key(Key::upKey)), "old fader rejected Up");
    require(expanded == p.manualGainsCopy(), "stale fader changed the new grid");
    host(kCorrectionResolutionIndex, 30);
    require(previous == p.manualGainsCopy(), "stale fader wrote a different frequency");
    wait();
    draft("8");
    // Queue Return first. The processor grid can change before the editor
    // receives the asynchronous notification to replace its old faders.
    require(editor.getPeer()->handleKeyPress(Key(Key::returnKey)), "queued band Return failed");
    host(kCorrectionResolutionIndex, 120);
    wait(180);
    band = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
    require(!near(p.bandValueDb(4), 8.0) && !near(p.bandValueDb(16), 8.0),
            "stale band draft was applied after the grid changed");
    require(band && band->bandIndex() == 16 && near(graph->traceFrequency(), p.bandFrequencyHz(16)),
            "resolution lost focus or trace");
    const juce::Point<float> point(48.0f + float(graph->getWidth() - 74) * float(std::log(100.0) / std::log(3000.0)),
                                   graph->getHeight() * 0.5f);
    const juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(), point,
        juce::ModifierKeys(Mods::leftButtonModifier), 1, 0, 0, 0, 0, graph, graph, {}, point, {}, 1, false);
    graph->mouseDown(click);
    graph->mouseExit(click);
    wait();
    band = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
    require(band && band->bandIndex() == 67 && near(graph->traceFrequency(), p.bandFrequencyHz(67))
            && p.soloSelection() == locked && editor.snapshotReadout().contains("Band 68 of 120"),
            "clicking graph lost the trace, focus, or solo lock");
    saveEditorView(editor, "locked");
    key('L');
    require(p.soloSelection().first == 67 && !p.soloSelection().locked, "unlock must follow Trace");
    key(Key::tabKey, Mods::ctrlModifier);
    auto* tab = juce::Component::getCurrentlyFocusedComponent();
    require(tab && tab->getExplicitFocusOrder() == 1, "Ctrl+Tab must focus the page selector");
    key(Key::rightKey);
    require(!tab->hasKeyboardFocus(true), "Trace stole page selector arrows");
    key('T');
    require(graph->traceFrequency() == 0, "Trace left a stale graph marker");
    editor.setSnapshotPage(1);
    for (const auto* name : { "Import...", "Export..." })
    {
        juce::TextButton* button = nullptr;
        for (auto* child : editor.getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*>(child); b && b->getButtonText() == name) button = b;
        require(button && button->isShowing(), "missing transfer button");
        editor.toFront(true);
        button->grabKeyboardFocus();
        wait();
        require(button->hasKeyboardFocus(true), "transfer button did not receive focus");
        require(editor.getPeer()->handleKeyPress(Key(Key::returnKey)), "transfer Return not handled");
        for (int i = 0; i < 100 && !juce::Component::getCurrentlyModalComponent(); ++i) wait(2);
        auto* menu = juce::Component::getCurrentlyModalComponent();
        require(menu && menu->isShowing() && editor.isParentOf(menu), name);
        std::cout << name << " menu shown, foreground " << juce::Process::isForegroundProcess() << "\n";
        if (juce::Process::isForegroundProcess())
        {
            wait(150);
            require(juce::Component::getCurrentlyModalComponent() == menu, "transfer menu closed unexpectedly");
            key(Key::downKey);
            key(Key::escapeKey);
        }
        else
        {
            std::cout << "SKIP sustained menu interaction, no foreground process\n";
            require(menu->keyPressed(Key(Key::downKey)) && menu->keyPressed(Key(Key::escapeKey)),
                    "menu navigation and dismissal");
        }
        wait();
        require(!juce::Component::getCurrentlyModalComponent(), "menu still open after Escape");
    }
    std::cout << "Native editor transactions, trace, range and traversal passed\n";
}

void testConcurrentHostParameterChanges()
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(96000.0, 1024);
    ToneTraceEditor editor(processor);
    showTestEditor(editor, 0);
    auto* const loop = juce::MessageManager::getInstance();
    juce::Component* origin = nullptr;
    for (auto* child : editor.getChildren())
        if (child->getTitle() == "Solo selected band") origin = child;
    require(origin != nullptr, "focus fixture missing");
    for (int shortcut : { 'H', 'O' })
    {
        origin->grabKeyboardFocus();
        loop->runDispatchLoopUntil(50);
        const bool focused = origin->hasKeyboardFocus(true);
        require(editor.keyPressed(juce::KeyPress(shortcut)), "dialog shortcut not handled");
        loop->runDispatchLoopUntil(80);
        auto* dialog = juce::Component::getCurrentlyModalComponent();
        auto* window = dynamic_cast<juce::DialogWindow*>(dialog);
        require(window, "missing keyboard dialog");
        if (shortcut == 'H')
        {
            ToneTraceReadOnlyField* guide = nullptr;
            for (auto* child : window->getContentComponent()->getChildren())
                if (child->getTitle() == "Keyboard shortcuts")
                    guide = dynamic_cast<ToneTraceReadOnlyField*>(child);
            require(guide && guide->isReadOnly() && guide->getCaretPosition() == 0, "guide did not open at start");
            auto words = juce::StringArray::fromTokens(guide->getText(), " \n\t", "");
            words.removeEmptyStrings();
            const auto text = words.joinIntoString(" ");
            for (const auto* entry : { "Shift+A Repeat", "W Next weaker", "Shift+W Next stronger",
                                       "U Next higher", "Shift+U Next lower", "0 or N", "Shift+M", "Ctrl+Shift+Tab" })
                require(text.contains(entry), "missing keyboard guide entry");
            require(guide->keyPressed(juce::KeyPress(juce::KeyPress::pageDownKey))
                    && guide->getCaretPosition() > 0, "guide cannot scroll by keyboard");
        }
        dialog->exitModalState(0);
        loop->runDispatchLoopUntil(100);
        require(!juce::Component::getCurrentlyModalComponent(), "dialog did not close");
        if (focused && juce::Process::isForegroundProcess())
            require(origin->hasKeyboardFocus(true), "dialog lost original focus");
        else std::cout << "SKIP return focus for " << char(shortcut) << "; tested open/close only\n";
    }
    std::atomic<bool> finished { false };
    std::jthread automation([&]
    {
        juce::Random random(42712);
        for (int block = 0; block < 100; ++block)
        {
            for (auto* parameter : processor.getParameters())
                parameter->setValueNotifyingHost(random.nextFloat());
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        finished.store(true);
    });
    while (!finished.load())
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    automation.join();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    editor.removeFromDesktop();
}

// What is heard survives an export with edits; an export without them holds the
// learned correction and nothing else.
void testModelExportWithEdits()
{
    using namespace tonetrace::product;
    const auto heard = [](const ToneTraceProcessor& processor)
    {
        const auto audio = processor.exportableImpulseResponse();
        require(audio.has_value(), "no impulse response to compare");
        return audio->channels.front();
    };
    const auto same = [](const std::vector<double>& a, const std::vector<double>& b)
    {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (!near(a[i], b[i], 1.0e-6)) return false;
        return true;
    };

    tonetrace::CorrectionModel model;
    model.mode = tonetrace::MatchMode::Voice;
    model.analysisLowHz = 10.0;
    model.analysisHighHz = 20000.0;
    for (int i = 0; i <= 60; ++i)
        model.nodes.push_back({ 10.0 * std::pow(2000.0, i / 60.0), 8.0 * std::sin(i * 0.25), 0.9 });

    ToneTraceProcessor source;
    source.prepareToPlay(48000.0, 512);
    source.setToggleFromUi(kToneNotificationsIndex, false);
    require(!source.correctionHasEdits() && !source.exportableModel(true).has_value(),
            "edits were reported without a correction");
    require(source.importModel(model).ok, "model import failed");
    waitForCorrection(source);
    require(!source.correctionHasEdits(), "an untouched correction was reported as edited");
    require(!source.exportableReference() && !source.exportableTarget(), "synthetic spectra leaked from version 1");
    {
        ToneTraceEditor editor(source);
        editor.setSize(720, 640);
        const auto data = source.bandDisplayState();
        const auto& db = data.finalDb;
        const auto pair = std::minmax_element(db.begin(), db.end());
        require(*pair.first < 0 && *pair.second > 0, "extrema fixture needs both signs");
        for (int key : { 'P', 'C' })
        {
            const auto selected = static_cast<std::size_t>((key == 'P' ? pair.second : pair.first) - db.begin());
            editor.setSnapshotPage(1);
            require(editor.keyPressed(juce::KeyPress(key)), "extreme shortcut unhandled");
            bool shown = false;
            for (auto* child : editor.getChildren())
                if (auto* band = dynamic_cast<ToneTraceBandSlider*>(child); band && band->bandIndex() == selected)
                    shown = band->isVisible() && !band->getBounds().isEmpty();
            require(shown, "wrong page for extreme band");
        }
        require(source.availableCaptures(source.profileSnapshotCopy().get()) == std::pair{ false, false },
                "unavailable spectra enabled in menu");
    }
    const auto learned = heard(source);

    source.setContinuousFromUi(kCorrectionResolutionIndex, 24.0);
    source.setContinuousFromUi(kCorrectionStrengthIndex, 0.5);
    source.setContinuousFromUi(kCorrectionSharpnessIndex, 1.25);
    source.setContinuousFromUi(kCorrectionGainIndex, 3.0);
    source.setContinuousFromUi(kMaximumCorrectionIndex, 5.0);
    source.setContinuousFromUi(kCorrectionRangeLowIndex, 60.0);
    source.setContinuousFromUi(kCorrectionRangeHighIndex, 12000.0);
    waitForCorrection(source);
    source.setBandValueDb(13, 4.5);
    waitForCorrection(source);
    require(source.correctionHasEdits(), "edits were not reported");
    const auto edited = heard(source);
    require(!same(learned, edited), "the edits changed nothing");

    const auto roundTrip = [&source](bool withEdits)
    {
        const auto file = source.exportableModel(withEdits);
        require(file.has_value(), "model was not exportable");
        return tonetrace::jucebridge::deserializeModelFile(tonetrace::jucebridge::serializeModelFile(*file));
    };

    // Into an instance with other settings of its own.
    const auto withEdits = roundTrip(true);
    require(withEdits.edits.has_value(), "edits were not exported");
    ToneTraceProcessor target;
    target.prepareToPlay(48000.0, 512);
    target.setToggleFromUi(kToneNotificationsIndex, false);
    target.setContinuousFromUi(kCorrectionStrengthIndex, -0.75);
    target.setToggleFromUi(kFullCorrectionRangeIndex, true);
    target.setContinuousFromUi(kCorrectionRangeHighIndex, 40.0);
    require(target.importModel(withEdits.model, &*withEdits.edits).ok, "model with edits was refused");
    require(same(edited, heard(target)), "the edited correction sounds different after import");
    waitForCorrection(target);
    require(same(edited, heard(target)), "the edited correction did not last");
    require(target.manualGainsCopy() == source.manualGainsCopy(), "band edits changed");
    for (const auto index : { kMaximumCorrectionIndex, kCorrectionStrengthIndex, kCorrectionResolutionIndex,
                              kCorrectionRangeLowIndex, kCorrectionRangeHighIndex,
                              kCorrectionSharpnessIndex, kCorrectionGainIndex })
        require(near(target.continuousValue(index), source.continuousValue(index), 1.0e-2), "a setting changed");
    require(!target.exportableReference() && !target.exportableTarget(), "synthetic spectra leaked from version 2");
    require(!target.toggleValue(kFullCorrectionRangeIndex), "Full Correction Range did not follow the file");

    const auto learnedOnly = roundTrip(false);
    require(!learnedOnly.edits.has_value(), "edits were exported without being asked for");
    ToneTraceProcessor plain;
    plain.prepareToPlay(48000.0, 512);
    plain.setToggleFromUi(kToneNotificationsIndex, false);
    require(plain.importModel(learnedOnly.model).ok, "learned model was refused");
    waitForCorrection(plain);
    require(same(learned, heard(plain)), "the learned correction changed");

    for (auto* imported : { &target, &plain })
    {
        const auto checkTelemetry = [](ToneTraceProcessor& p)
        {
            require(p.captureConfidence() == 0.0 && p.captureSeconds() == 0.0
                    && !p.statusSummary().contains("Confidence:"), "model reported measured confidence");
        };
        checkTelemetry(*imported);
        juce::MemoryBlock saved;
        imported->getStateInformation(saved);
        ToneTraceProcessor reopened;
        require(reopened.restoreState(saved.getData(), static_cast<int>(saved.getSize())), "model restore failed");
        reopened.prepareToPlay(48000, 512);
        require(reopened.profileActive(), "model lost on reopen");
        checkTelemetry(reopened);
    }

    auto wrongBands = *withEdits.edits;
    wrongBands.manualGains.push_back(0.0);
    require(!target.importModel(withEdits.model, &wrongBands).ok, "edits for other bands were accepted");
    require(same(edited, heard(target)), "a refused import changed the correction");
    for (auto* processor : { &source, &target, &plain }) processor->releaseResources();
}

void testManualModelRoundTrip()
{
    using namespace tonetrace::jucebridge;
    ToneTraceProcessor source, target;
    source.prepareToPlay(48000, 512);
    target.prepareToPlay(48000, 512);
    require(target.importModel(flatFrozenModel()).ok, "manual replacement fixture failed");
    require(!source.exportableModel(false), "empty model export");
    source.setBandValueDb(13, -57);
    waitForCorrection(source);
    const auto file = source.exportableModel(false);
    require(file && file->edits && file->edits->manualOnly && !source.correctionHasEdits(), "manual export offered learned-only");
    auto edited = *file;
    auto& gains = edited.edits->manualGains;
    require(gains.size() == 30 && gains[13] == -57, "manual export lost band");
    gains[14] = -59; gains[15] = -60; gains[16] = -24; gains[17] = -18; gains[24] = -14;
    const auto bytes = serializeModelFile(edited);
    const auto loaded = deserializeModelFile(bytes);
    require(loaded.edits && loaded.edits->manualOnly, "manual marker missing");
    require(target.importModel(loaded.model, &*loaded.edits).ok, "manual EQ import failed");
    require(!target.profileActive() && !target.exportableReference() && !target.exportableTarget(), "manual import retained learned data");
    const auto again = target.exportableModel(false);
    require(again && again->edits && again->edits->manualOnly && again->edits->manualGains == gains, "manual re-export changed gains");
    const auto report = describeEq(loaded.model, target.graphRenderSettings(), 60);
    std::cout << report;
    require(report.find("Cut from 349 Hz to 1456 Hz, reaching 60.00 dB at 712 Hz") != std::string::npos
         && report.find("Cut from 4790 Hz to 7713 Hz, reaching 14.00 dB at 6078 Hz") != std::string::npos,
            "manual cut boundaries or depths incorrect");
    require(again->edits->correctionGainDb == 0, "unity gain drifted");
    source.setBandValueDb(13, 0);
    source.setContinuousFromUi(tonetrace::product::kCorrectionGainIndex, 3);
    waitForCorrection(source);
    const auto gainOnly = source.exportableModel(false);
    require(gainOnly && gainOnly->edits && target.importModel(gainOnly->model, &*gainOnly->edits).ok
            && std::abs(target.graphRenderSettings().correctionGainDb - 3) < 1e-5, "gain-only model lost trim");
    auto render = target.graphRenderSettings();
    render.manualGains = { 4, -6, 0, 5 };
    const auto crossing = describeEq(manualBase(4), render, 60);
    require(crossing.find("Boost from 20.0 Hz to 50.2 Hz") != std::string::npos
         && crossing.find("Cut from 50.2 Hz to 2000 Hz") != std::string::npos,
            "interpolated zero crossing missed");
    source.releaseResources();
    target.releaseResources();
}

void testSoloLifetimeAndReading()
{
    using namespace tonetrace::product;
    ToneTraceReadOnlyField text("Test", "Read only", true);
    text.setSize(400, 150);
    text.setContent("First word\nSecond line", false);
    require(text.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)) && text.getCaretPosition() == 1,
            "read-only arrow failed");
    text.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    require(text.getCaretPosition() >= 11, "read-only line down failed");
    text.keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    text.keyPressed(juce::KeyPress(juce::KeyPress::homeKey));
    require(text.getCaretPosition() == 0, "read-only line up/home failed");
    text.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0));
    require(text.getHighlightedText() == "F", "read-only selection failed");
    require(!text.keyPressed(juce::KeyPress('X')) && text.isReadOnly(), "read-only text editable");

    ToneTraceProcessor a;
    a.prepareToPlay(48000, 256);
    a.setToggleFromUi(kToneNotificationsIndex, false);
    juce::MemoryBlock clear, saved;
    a.getStateInformation(clear);
    tonetrace::monitor::Selection original;
    {
        ToneTraceEditor editor(a);
        editor.setSnapshotPage(3);
        editor.snapshotSolo(true);
        require(editor.snapshotBandSolo() && editor.snapshotLock(), "could not lock solo");
        original = a.soloSelection();
        auto& field = editor.snapshotFrequency();
        // JUCE constructs accessibility handlers only for components with a native peer.
        editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        using Role = juce::AccessibilityRole;
        const auto checkControl = [&](const juce::String& title, Role role)
        {
            for (auto* child : editor.getChildren())
            {
                if (child->getTitle() != title) continue;
                const auto* handler = child->getAccessibilityHandler();
                require(child->isVisible() && child->isEnabled() && child->getWantsKeyboardFocus()
                        && child->getExplicitFocusOrder() > 0, "control missing from focus order");
                require(handler != nullptr, ("no accessibility handler for " + title).toRawUTF8());
                require(handler->getRole() == role, ("incorrect role for " + title).toRawUTF8());
                require(handler->getTitle() == title
                        && handler->getHelp().isNotEmpty(), ("missing accessible title or help for " + title).toRawUTF8());
                if (role == Role::button)
                    require(handler->getActions().contains(juce::AccessibilityActionType::press),
                            "missing accessible press action");
                if (role == Role::toggleButton)
                {
                    require(handler->getActions().contains(juce::AccessibilityActionType::toggle),
                            "missing accessible toggle action");
                    require(handler->getCurrentState().isChecked(), "solo state not exposed");
                }
                return;
            }
            require(false, "accessible control not found");
        };
        editor.setSnapshotPage(1);
        checkControl("Match and Analysis - Graphic EQ", Role::button);
        editor.setSnapshotPage(3);
        checkControl("Solo selected band", Role::toggleButton);
        checkControl("Lock solo", Role::toggleButton);
        checkControl("Find nearest frequency (F)", Role::button);
        checkControl("Go to greatest positive boost (P)", Role::button);
        checkControl("Go to greatest negative cut (C)", Role::button);
        checkControl("Keyboard help (H)", Role::button);
        const juce::ModifierKeys vo(juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier);
        for (int code : { 'A', 'W', 'U', 'M', 'R' })
            for (int shift : { 0, static_cast<int>(juce::ModifierKeys::shiftModifier) })
                require(!editor.keyPressed(juce::KeyPress(code, juce::ModifierKeys(vo.getRawFlags() | shift), 0)),
                        "editor intercepted a VoiceOver chord");
        require(!editor.keyPressed(juce::KeyPress('F', vo, 0)) && !field.isVisible(), "intercepted VoiceOver Find");
        require(editor.keyPressed(juce::KeyPress('F')), "open search for accessibility checks");
        checkControl("Find nearest frequency in Hz or kHz", Role::editableText);
        checkControl("Go to nearest band", Role::button);
        checkControl("Cancel frequency search", Role::button);
        checkControl("Inspect graph at frequency", Role::button);
        ToneTraceGraphSurface graph;
        tonetrace::ProfileSnapshot spectrum;
        spectrum.reference.points = { { 200.0, -10.0 }, { 100.0, -20.0 } };
        graph.updateFromState(&spectrum, {}, 18);
        require(graph.spectrumReadout(150).contains("Reference -5.000 dB rel. | Target unavailable")
                && graph.spectrumReadout(250).contains("Reference 5.000 dB rel."),
                "spectrum lookup lost mean, lower tie or endpoint");
        field.setText("1234 Hz");
        for (auto* child : editor.getChildren())
            if (child->getTitle() == "Inspect graph at frequency")
                dynamic_cast<juce::Button*>(child)->onClick();
        require(field.isVisible() && editor.snapshotReadout().startsWith("1234 Hz |")
                && original == a.soloSelection(), "inspection snapped to band or changed Solo");
        field.grabKeyboardFocus();
        require(!editor.keyPressed(juce::KeyPress('R')) && field.isVisible(), "R stole frequency entry");
        require(!editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey, vo, 0))
                && field.isVisible(), "intercepted VoiceOver Escape");
        require(editor.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)) && !field.isVisible(),
                "plain Escape must close search");
        editor.removeFromDesktop();
        for (auto entry : { "1k", "1 kHz", "1000 Hz", "1.0K" })
        {
            require(editor.keyPressed(juce::KeyPress('F')) && field.isVisible(), "frequency shortcut");
            field.setText(entry);
            field.onReturnKey();
            require(!field.isVisible() && editor.snapshotReadout().startsWith("Nearest, band 17,"),
                    "wrong nearest frequency");
            require(original == a.soloSelection(), "frequency jump changed locked solo");
        }
        editor.keyPressed(juce::KeyPress('F'));
        field.setText("1");
        field.onReturnKey();
        require(editor.snapshotReadout().startsWith("Nearest, band 1,"), "below first band");
        editor.keyPressed(juce::KeyPress('F'));
        field.setText("25kHz");
        field.onReturnKey();
        require(editor.snapshotReadout().startsWith("Nearest, band 30,"), "above last band");
        editor.keyPressed(juce::KeyPress('F'));
        for (auto entry : { "0", "-7", "1.2.3", "abc", "1k2", "" })
        {
            field.setText(entry);
            field.onReturnKey();
            require(field.isVisible() && editor.snapshotReadout().startsWith("Enter a positive"), "invalid frequency");
        }
        field.onEscapeKey();
        require(!field.isVisible() && original == a.soloSelection(), "frequency cancel");
    }
    require(a.getTailLengthSeconds() >= original.range.tailSeconds(), "host tail omits solo filter decay");
    require(original.locked && original.range.active() && a.soloSelection() == original, "editor close lost solo");
    a.getStateInformation(saved);
    ToneTraceProcessor b;
    require(!b.soloSelection().range.active(), "solo leaked across instances");
    require(b.restoreState(saved.getData(), static_cast<int>(saved.getSize())), "solo state rejected");
    b.prepareToPlay(48000, 256);
    {
        ToneTraceEditor editor(b);
        require(b.soloSelection() == original, "reopen changed solo");
        bool checked = false;
        for (auto* child : editor.getChildren())
            if (auto* button = dynamic_cast<juce::ToggleButton*>(child); button && button->getTitle() == "Lock solo")
                checked = button->getToggleState();
        require(checked, "reopened editor lost lock");
    }
    for (bool offline : {false, true})
    {
        b.setNonRealtime(offline);
        b.reset();
        juce::AudioBuffer<float> block(2, 256);
        block.clear();
        block.setSample(0, 0, 0.25f);
        juce::MidiBuffer midi;
        b.processBlock(block, midi);
        tonetrace::monitor::Filter expected;
        expected.tune(original.range, 48000);
        for (int i = 0; i < 256; ++i)
            require(near(block.getSample(0, i), expected.run(i ? 0.0 : 0.25, 0), 1e-7), "solo render mismatch");
        for (int size : { 1, 31, 1025 })
        {
            b.setNonRealtime(offline);
            block.setSize(2, size);
            block.clear();
            b.processBlock(block, midi);
            for (int i = 0; i < size; ++i)
                require(near(block.getSample(0, i), expected.run(0, 0), 1e-7),
                        "repeated render mode reset Solo history");
        }
    }
    require(b.restoreState(clear.getData(), static_cast<int>(clear.getSize())) && !b.soloSelection().range.active(),
            "state without solo failed to clear it");
    a.releaseResources();
    b.releaseResources();
}

#if JUCE_MAC
void initialiseMacTestApplication();
#endif

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
   #if JUCE_MAC
    initialiseMacTestApplication();
   #endif
    if (argc == 2 && std::string(argv[1]) == "--benchmark") { benchmarkAutomation(); return 0; }
    if (argc == 2 && std::string(argv[1]) == "--shortcuts")
    {
        for (int i = 0; i < 30; ++i) testRestoredEditorControls();
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--offline") { testRenderStartup(); testOfflineAutomation(); testDenseAutomation(); testInterruptedBounce(); return 0; }
    if (argc == 2 && std::string(argv[1]) == "--automation") { testBandAutomation(); return 0; }
    if (argc == 2 && std::string(argv[1]) == "--editor")
    {
        testEditorTransactions();
        testEditorAudit();
        testFindBandFocus();
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--transactions")
    {
        testEditorTransactions();
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--agreement") { testCorrectionAgreement(); return 0; }
    if (argc == 2 && std::string(argv[1]) == "--correction-recall")
    {
        testResolutionRecall();
        testSoloLifetimeAndReading();
        testCorrectionRecallAudit();
        testManualModelRoundTrip();
        testModelExportWithEdits();
        std::cout << "PASS resolution, correction and model recall\n";
        return 0;
    }
    if (argc == 2 && std::string(argv[1]) == "--peak-analysis")
    {
        testPeakSearch();
        std::cout << "PASS full and early peak analysis\n";
        return 0;
    }
    testGraphicEqWithoutAnalysis();
    testPeakSearch();
    testRenderStartup();
    testOfflineIsolation();
    testOfflineAutomation();
    testDenseAutomation();
    testInterruptedBounce();
    testEditorTransactions();
    testCorrectionAgreement();
    testMatchDetail();
    testResolutionRecall();
    testCorrectionRecallAudit();
    testManualModelRoundTrip();
    testSoloLifetimeAndReading();
    testModelExportWithEdits();
    testConcurrentHostParameterChanges();
    using namespace tonetrace::product;

    ToneTraceProcessor source;
    source.setContinuousFromUi(kMaximumCorrectionIndex, 23.125);
    source.setContinuousFromUi(kCorrectionStrengthIndex, 0.731);
    source.setContinuousFromUi(kCorrectionResolutionIndex, 37.0);
    source.setContinuousFromUi(kCorrectionRangeLowIndex, 73.0);
    source.setContinuousFromUi(kCorrectionRangeHighIndex, 17321.0);
    source.setContinuousFromUi(kCorrectionSharpnessIndex, 1.237);
    source.setContinuousFromUi(kCorrectionGainIndex, 2.375);
    source.setContinuousFromUi(kEmergencyClipGuardIndex, 4.125);
    source.setContinuousFromUi(kConfidenceToneVolumeIndex, -17.0);
    source.setMatchModeFromUi(3);
    source.setToggleFromUi(kFullCorrectionRangeIndex, true);
    source.setToggleFromUi(kToneNotificationsIndex, false);
    source.setToggleFromUi(kBypassIndex, true);

    // Manual-band persistence is part of project/preset state. These calls update
    // the owned manual state synchronously; any renderer rebuild is background work.
    source.setBandValueDb(0, 1.250);
    source.setBandValueDb(18, -2.500);
    source.setBandValueDb(36, 3.750);

    const auto expected = captureState(source);
    require(expected.manualGains.size() == 37, "resolution change did not resize manual band state");

    juce::MemoryBlock saved;
    source.getStateInformation(saved);
    require(saved.getSize() > 0, "getStateInformation returned an empty block");

    // This specifically covers the host lifecycle where state arrives before
    // prepareToPlay. Tone Trace intentionally retains a validated pending core state.
    ToneTraceProcessor restoreBeforePrepare;
    restoreBeforePrepare.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    expectState(restoreBeforePrepare, expected, "restore before prepareToPlay");
    restoreBeforePrepare.prepareToPlay(48000.0, 512);
    expectState(restoreBeforePrepare, expected, "after prepareToPlay of pending restore");
    restoreBeforePrepare.releaseResources();

    // Also cover an already-prepared processor, which exercises the immediate
    // controller restore path used by hosts that replace state on a live instance.
    ToneTraceProcessor restoreAfterPrepare;
    restoreAfterPrepare.prepareToPlay(48000.0, 512);
    restoreAfterPrepare.setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
    expectState(restoreAfterPrepare, expected, "restore after prepareToPlay");

    juce::MemoryBlock resaved;
    restoreAfterPrepare.getStateInformation(resaved);
    require(resaved.getSize() > 0, "restored processor could not save state again");
    restoreAfterPrepare.releaseResources();

    ToneTraceProcessor secondGeneration;
    secondGeneration.setStateInformation(resaved.getData(), static_cast<int>(resaved.getSize()));
    expectState(secondGeneration, expected, "second-generation state round-trip");

    {
        auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
        require(xml != nullptr, "missing state for tone migration");
        xml->setAttribute("schema", 4);
        for (const double position : { 0.0, 0.5, 1.0 })
        {
            xml->setAttribute("confidenceToneVolume", position);
            juce::MemoryBlock legacy;
            juce::AudioProcessor::copyXmlToBinary(*xml, legacy);
            secondGeneration.setStateInformation(legacy.getData(), static_cast<int>(legacy.getSize()));
            require(near(secondGeneration.continuousValue(kConfidenceToneVolumeIndex), -60 + 48 * position),
                    "saved tone level changed on upgrade");
        }
    }

    // Released trace tones are navigation aids, so they remain audible after a
    // model import puts the workflow into Frozen. Exercise the real processor
    // path rather than a test-only policy shim.
    ToneTraceProcessor navigation;
    navigation.prepareToPlay(48000.0, 512);
    require(near(navigation.continuousValue(kConfidenceToneVolumeIndex), -12), "tone default changed");
    const auto imported = navigation.importModel(flatFrozenModel());
    require(imported.ok, "flat model import did not create a Frozen test profile");
    require(navigation.statusCode() == static_cast<int>(tonetrace::capture::Status::Frozen),
            "model import did not enter Frozen state");

    juce::AudioBuffer<float> toneBuffer(2, 512);
    juce::MidiBuffer midi;
    // Simulate the host entering active processing before testing the normal
    // audio-path navigation behavior.
    toneBuffer.clear();
    navigation.processBlock(toneBuffer, midi);

    for (const double level : { -12.0, -6.0 })
    {
        navigation.setContinuousFromUi(kConfidenceToneVolumeIndex, level);
        navigation.requestNavigationTone(1000.0);
        // The 20 ms attack ends during the second block at 48 kHz.
        for (int block = 0; block < 3; ++block)
        {
            toneBuffer.clear();
            navigation.processBlock(toneBuffer, midi);
        }
        require(std::abs(maximumAbsoluteSample(toneBuffer) - std::pow(10.0, level / 20.0)) < 0.0001,
                "Frozen navigation tone did not reach the selected level");
    }

    toneBuffer.clear();
    navigation.requestNavigationSweep(100.0, 2000.0, 10, 1200.0);
    navigation.processBlock(toneBuffer, midi);
    require(maximumAbsoluteSample(toneBuffer) > 1.0e-5,
            "page navigation sweep was muted while Frozen");

    // An active sweep must be stopped even without another navigation request.
    navigation.reset();
    toneBuffer.clear();
    navigation.processBlock(toneBuffer, midi);
    require(maximumAbsoluteSample(toneBuffer) < 1.0e-8,
            "active page sweep survived reset");

    // A queued, not-yet-rendered sweep must also be discarded at reset.
    navigation.requestNavigationSweep(100.0, 2000.0, 10, 1200.0);
    navigation.reset();
    toneBuffer.clear();
    navigation.processBlock(toneBuffer, midi);
    require(maximumAbsoluteSample(toneBuffer) < 1.0e-8,
            "queued page sweep survived reset");

    // VST3 setProcessing(false) reaches AudioProcessor::reset() in JUCE 8.0.12.
    // Released CLAP used its Beep worker for a stopped page sweep and returned
    // without queueing that sweep for later audio processing. Keep that exact
    // no-stale-sweep behavior. The validation target disables actual OS Beeps.
    navigation.reset();
    toneBuffer.clear();
    navigation.requestNavigationSweep(100.0, 2000.0, 10, 1200.0);
    navigation.processBlock(toneBuffer, midi);
    require(maximumAbsoluteSample(toneBuffer) < 1.0e-8,
            "stopped-transport page sweep leaked into resumed audio");

    // Released CLAP did queue a stopped single-band tone for the audio path as
    // well as asking the Beep worker to sound it immediately. Preserve that
    // released asymmetry rather than normalizing the two request types.
    navigation.reset();
    toneBuffer.clear();
    navigation.requestNavigationTone(1000.0);
    navigation.processBlock(toneBuffer, midi);
    require(maximumAbsoluteSample(toneBuffer) > 1.0e-5,
            "stopped-transport band tone lost released resume parity");

    navigation.setToggleFromUi(kToneNotificationsIndex, false);
    toneBuffer.clear();
    navigation.requestNavigationTone(1000.0);
    navigation.processBlock(toneBuffer, midi);
    require(maximumAbsoluteSample(toneBuffer) < 1.0e-8,
            "Tone Notifications Off did not suppress navigation tone");

    navigation.setToggleFromUi(kToneNotificationsIndex, true);
    navigation.reset();
    navigation.setToggleFromUi(kToneNotificationsIndex, false);
    navigation.requestNavigationSweep(100.0, 2000.0, 10, 1200.0);
    navigation.requestNavigationTone(1000.0);
    navigation.setToggleFromUi(kToneNotificationsIndex, true);
    toneBuffer.clear();
    navigation.processBlock(toneBuffer, midi);
    require(maximumAbsoluteSample(toneBuffer) < 1.0e-8,
            "navigation requested while muted was replayed after unmuting");

    navigation.setToggleFromUi(kBypassIndex, true);
    toneBuffer.clear();
    navigation.requestNavigationTone(1000.0);
    navigation.processBlock(toneBuffer, midi);
    require(maximumAbsoluteSample(toneBuffer) < 1.0e-8,
            "Bypass did not suppress navigation tone");

    navigation.setToggleFromUi(kBypassIndex, false);
    navigation.setNonRealtime(true);
    toneBuffer.clear();
    navigation.requestNavigationTone(1000.0);
    navigation.processBlock(toneBuffer, midi);
    require(maximumAbsoluteSample(toneBuffer) < 1.0e-8,
            "offline rendering did not suppress navigation tone");
    navigation.setNonRealtime(false);
    navigation.releaseResources();

    testImportedReferenceWithLiveTarget();
    testPrematureWorkflowCommands();
    testRepeatedWorkflowStepRestartsCapture();
    testTransferParity();
    testBandDisplaySnapshotConsistency();
    testBandAutomation();
    testCaptureLayoutChange();
    testFullCaptureCue();
    testReferenceReportAtCaptureFull(false);
    testReferenceReportAtCaptureFull();
    testRestoredEditorControls();
    testEditorAudit();
    testPeakReopen();
    const auto demo = juce::SystemStats::getEnvironmentVariable("TONETRACE_PEAK_DEMO", {});
    if (demo.isNotEmpty()) testPeakDemo(juce::File(demo));
    testManualImpulseRange();
    testFindBandFocus();
    testReopenBandFocus();
    testGuardDuringBypass();
    testAuditRegressions();
    testRestoreExceptionRecovery();
    testRevisionRefresh();
    testScreenReaderAnnouncements();

    std::cout << "PASS: processor state round-trip plus Frozen navigation-tone policy\n";
    return 0;
}
