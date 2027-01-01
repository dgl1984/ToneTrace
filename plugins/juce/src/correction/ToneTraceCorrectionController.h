#pragma once

#include "tonetrace/tonetrace_realtime.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace tonetrace::jucebridge
{
struct CorrectionSettings
{
    MatchMode mode = MatchMode::Voice;
    int resolution = 30;
    double maximumCorrectionDb = 18.0;
    bool fullCorrectionRange = false;
    double correctionStrength = 1.0;
    double correctionSharpness = 1.0;
    double rangeLowHz = 10.0;
    double rangeHighHz = 30000.0;
    std::vector<double> manualGains;
};

struct CorrectionResult
{
    bool accepted = false;
    ProfileIssue issue = ProfileIssue::NoUsableProfile;
    std::string message;
    double confidence = 0.0;
    // Tail of this accepted rebuild, derived from its validated render settings.
    double committedTailSeconds = 0.0;
};

// Format-neutral ownership seam between the JUCE wrapper and the released
// Tone Trace 1.0.5 engine. The audio thread calls only process(). All methods
// that allocate, analyse, render, serialize, or mutate profiles are control-
// thread operations and are serialized by controlMutex_.
class CorrectionController
{
public:
    CorrectionController();
    ~CorrectionController();

    CorrectionController(const CorrectionController&) = delete;
    CorrectionController& operator=(const CorrectionController&) = delete;

    // Host lifecycle operation. prepareToPlay is expected not to race the host's
    // process callback. A same-rate re-prepare keeps the active renderer/profile.
    CorrectionResult prepare(int sampleRate, std::size_t channels);
    // First offline block only, after automation has settled.
    CorrectionResult startOfflineRender();

    CorrectionResult analyze(const AudioBuffer& referenceAudio,
                             const AudioBuffer& targetAudio,
                             const CaptureDiagnostics& referenceDiagnostics,
                             const CaptureDiagnostics& targetDiagnostics,
                             const CorrectionSettings& settings,
                             const SpectrumCapture* importedReference = nullptr,
                             const SpectrumCapture* importedTarget = nullptr,
                             // Checked immediately before the candidate is committed.
                             // A superseded job must not install its stale profile.
                             const std::function<bool()>& isCancelled = {},
                             // Identifies this analysis to report readers so a
                             // superseded job's in-progress Target cannot leak
                             // into a newer analysis report.
                             std::uint64_t reportToken = 0);

    CorrectionResult rebuild(const CorrectionSettings& settings,
                             const std::function<bool()>& isCancelled = {});
    CorrectionResult commitManualCorrection(const CorrectionSettings& settings,
                                            const std::function<bool()>& isCancelled = {});
    CorrectionResult commitSnapshot(const ProfileSnapshot& snapshot);
    CorrectionResult reset();

    // Applies a previously validated ToneTraceProjectState to the live renderer.
    // Unlike HeadlessPluginCore::loadProjectState(), this path is safe after
    // processing has begun because it uses commitCandidate()/clearProfile(),
    // preserving the released click-free renderer transition.
    CorrectionResult restoreProjectState(const std::string& bytes,
                                         const std::optional<IrRenderSettings>& manual = {});

    [[nodiscard]] std::string saveProjectState(
        std::optional<IrRenderSettings>* manual = nullptr,
        std::unique_ptr<ProfileSnapshot>* profile = nullptr) const;
    [[nodiscard]] bool hasProfile() const;
    [[nodiscard]] int sampleRate() const noexcept { return sampleRate_; }
    [[nodiscard]] std::unique_ptr<ProfileSnapshot> snapshotCopy(
        std::optional<IrRenderSettings>* manual = nullptr) const;
    [[nodiscard]] std::optional<SpectrumCapture> inProgressTargetCopy(
        std::uint64_t reportToken = 0) const;

    // Audio-thread operation. No lock, allocation, waiting, host call, or UI.
    void process(const float* const* inputs,
                 float* const* outputs,
                 std::size_t channelCount,
                 std::size_t frames, bool offline = false) noexcept;

    // Only call during processing, when the host guarantees a prepared core.
    [[nodiscard]] bool hasRetiredKernel() const noexcept { return core_ && core_->hasRetiredKernel(); }
    void collectRetiredKernels() noexcept;
    void resetAudio() noexcept;

private:
    [[nodiscard]] static MatchSettings makeMatchSettings(const CorrectionSettings& settings,
                                                         bool uncapped);
    [[nodiscard]] IrRenderSettings makeRenderSettings(const CorrectionSettings& settings) const;
    [[nodiscard]] static CorrectionResult resultFromValidation(const ProfileValidation& validation,
                                                               double confidence = 0.0);

    CorrectionResult replaceRendererLocked(int sampleRate, std::size_t channels);
    void refreshCachedStateLocked(std::optional<IrRenderSettings> manual = {}); // caller owns controlMutex_
    void clearInProgressTarget();

    mutable std::mutex controlMutex_; // never acquired by process()
    mutable std::mutex stateCacheMutex_;
    mutable std::mutex analysisCaptureMutex_;
    std::string cachedProjectState_ { serializeProjectState(nullptr) };
    // Mirrors the last committed core snapshot under stateCacheMutex_. Readers on
    // the message thread copy this instead of waiting for a long analysis to
    // release controlMutex_.
    std::unique_ptr<ProfileSnapshot> cachedSnapshot_;
    // The core stores a manual kernel as Ready. Keep its accepted settings
    // alongside the cache so readers always get one coherent correction.
    std::optional<IrRenderSettings> cachedManual_;
    std::optional<SpectrumCapture> inProgressTarget_;
    std::uint64_t analysisReportToken_ = 0; // guarded by analysisCaptureMutex_
    bool analysisCaptureActive_ = false; // guarded by analysisCaptureMutex_
    const std::size_t schedulingIndex_;
    std::unique_ptr<HeadlessPluginCore> core_;
    bool processed_ = false; // owned by the processing thread between preparations
    std::atomic<int> sampleRate_ { 0 };
    std::size_t channels_ = 0;
};

} // namespace tonetrace::jucebridge
