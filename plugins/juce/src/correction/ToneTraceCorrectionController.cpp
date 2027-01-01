#include "correction/ToneTraceCorrectionController.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>

namespace tonetrace::jucebridge
{
namespace
{
// Touched only at controller construction and destruction. Reuse the lowest
// free slot so a single instance always starts on the original boundaries.
std::mutex slotMutex;
std::vector<bool> occupiedSlots;

std::size_t acquireSlot()
{
    const std::lock_guard<std::mutex> lock(slotMutex);
    const auto freeSlot = std::find(occupiedSlots.begin(), occupiedSlots.end(), false);
    if (freeSlot == occupiedSlots.end())
    {
        occupiedSlots.push_back(true);
        return occupiedSlots.size() - 1;
    }
    *freeSlot = true;
    return static_cast<std::size_t>(freeSlot - occupiedSlots.begin());
}

CorrectionResult failure(ProfileIssue issue, const std::string& message)
{
    return { false, issue, message, 0.0 };
}
}

CorrectionController::CorrectionController()
    : schedulingIndex_(acquireSlot())
{
}

CorrectionController::~CorrectionController()
{
    const std::lock_guard<std::mutex> lock(slotMutex);
    occupiedSlots[schedulingIndex_] = false;
}

CorrectionResult CorrectionController::resultFromValidation(const ProfileValidation& validation,
                                                            double confidence)
{
    return { validation.accepted, validation.issue, validation.message, confidence };
}

MatchSettings CorrectionController::makeMatchSettings(const CorrectionSettings& settings,
                                                       bool uncapped)
{
    MatchSettings match;
    match.mode = settings.mode;
    // Released 1.0.5 captures/retains the full analysis range. Low/High are a
    // render mask and therefore live in IrRenderSettings below.
    match.rangeLowHz = 10.0;
    match.rangeHighHz = 30000.0;
    match.resolution = std::clamp(settings.resolution, 1, 120);
    match.maximumCorrectionDb = (uncapped || settings.fullCorrectionRange)
        ? 60.0
        : std::clamp(settings.maximumCorrectionDb, 1.0, 60.0);
    return match;
}

IrRenderSettings CorrectionController::makeRenderSettings(const CorrectionSettings& settings) const
{
    IrRenderSettings render;
    render.sampleRate = sampleRate_;
    render.correctionStrength = settings.correctionStrength;
    render.correctionSharpness = settings.correctionSharpness;
    // The processor smooths output gain after filtering. Keep it out of
    // the rendered profile so the gain is applied exactly once.
    render.correctionGainDb = 0.0;
    render.rangeLowHz = settings.rangeLowHz;
    render.rangeHighHz = settings.rangeHighHz;
    render.manualGains = settings.manualGains;
    return render;
}

void CorrectionController::clearInProgressTarget()
{
    const std::lock_guard<std::mutex> lock(analysisCaptureMutex_);
    analysisCaptureActive_ = false;
    analysisReportToken_ = 0;
    inProgressTarget_.reset();
}

CorrectionResult CorrectionController::prepare(int sampleRate, std::size_t channels)
{
    if (sampleRate < 8000 || sampleRate > 768000 || channels == 0 || channels > 2)
        return failure(ProfileIssue::InvalidModel, "Invalid realtime configuration");

    clearInProgressTarget();
    const std::lock_guard<std::mutex> lock(controlMutex_);
    if (core_ != nullptr && sampleRate_ == sampleRate && channels_ == channels)
        return { true, ProfileIssue::None, "Realtime core already prepared", 0.0 };

    return replaceRendererLocked(sampleRate, channels);
}

CorrectionResult CorrectionController::startOfflineRender()
{
    // resetAudio clears history but keeps both sides of an unfinished fade.
    // A fresh renderer installs the accepted correction directly instead.
    if (!processed_) return { true, ProfileIssue::None, {}, 0.0 };
    const std::lock_guard<std::mutex> lock(controlMutex_);
    return replaceRendererLocked(sampleRate_, channels_);
}

CorrectionResult CorrectionController::replaceRendererLocked(int sampleRate, std::size_t channels)
{
    std::optional<IrRenderSettings> manual;
    auto preserved = snapshotCopy(&manual);

    try
    {
        RealtimeConvolverConfig config;
        config.sampleRate = sampleRate;
        config.channels = channels;
        // Keep the per-sample direct filter short. Larger tail partitions at
        // high rates limit the number of FFT blocks in a fixed-duration IR.
        config.schedulingIndex = schedulingIndex_;
        config.directHeadFrames = 64;
        config.earlyTailEndFrames = sampleRate <= 48000 ? 512 : 1024;
        auto replacement = std::make_unique<HeadlessPluginCore>(config);

        if (preserved != nullptr)
        {
            preserved->renderSettings.sampleRate = sampleRate;
            const auto validation = replacement->commitCandidate(*preserved);
            if (!validation.accepted)
                return resultFromValidation(validation);
        }
        else if (manual)
        {
            manual->sampleRate = sampleRate;
            const auto validation = replacement->commitManualCorrection(*manual);
            if (!validation.accepted)
                return resultFromValidation(validation);
        }

        core_ = std::move(replacement);
        processed_ = false;
        sampleRate_ = sampleRate;
        channels_ = channels;
        refreshCachedStateLocked(std::move(manual));
        return { true, ProfileIssue::None, "Realtime core prepared", 0.0 };
    }
    catch (const std::exception& error)
    {
        return failure(ProfileIssue::InvalidModel, error.what());
    }
}

CorrectionResult CorrectionController::analyze(const AudioBuffer& referenceAudio,
                                                const AudioBuffer& targetAudio,
                                                const CaptureDiagnostics& referenceDiagnostics,
                                                const CaptureDiagnostics& targetDiagnostics,
                                                const CorrectionSettings& settings,
                                                const SpectrumCapture* importedReference,
                                                const SpectrumCapture* importedTarget,
                                                const std::function<bool()>& isCancelled,
                                                std::uint64_t reportToken)
{
    clearInProgressTarget();
    const std::lock_guard<std::mutex> lock(controlMutex_);
    if (core_ == nullptr || sampleRate_ <= 0)
        return failure(ProfileIssue::RendererBusy, "Realtime core is not prepared");

    {
        const std::lock_guard<std::mutex> captureLock(analysisCaptureMutex_);
        analysisCaptureActive_ = true;
        analysisReportToken_ = reportToken;
    }

    const auto finishReportWindow = [this]
    {
        const std::lock_guard<std::mutex> captureLock(analysisCaptureMutex_);
        analysisCaptureActive_ = false;
    };

    try
    {
        MatchEngine engine;
        const auto uncapped = makeMatchSettings(settings, true);

        // Target is computed first so its report is available while Reference
        // analysis and matching continue. If Target capture itself fails, defer
        // that exception until Reference has been checked so released Reference-
        // first validation/error precedence remains unchanged.
        std::optional<SpectrumCapture> targetCapture;
        std::exception_ptr targetFailure;
        try
        {
            targetCapture = importedTarget != nullptr
                ? *importedTarget : engine.capture(targetAudio, uncapped);
            const std::lock_guard<std::mutex> captureLock(analysisCaptureMutex_);
            inProgressTarget_ = *targetCapture;
        }
        catch (...)
        {
            targetFailure = std::current_exception();
        }

        const auto reference = importedReference != nullptr
            ? *importedReference : engine.capture(referenceAudio, uncapped);
        if (targetFailure != nullptr) std::rethrow_exception(targetFailure);
        const auto target = std::move(*targetCapture);
        auto model = engine.match(reference, target, uncapped);

        ProfileSnapshot candidate;
        candidate.reference = reference;
        candidate.target = target;
        candidate.uncappedModel = std::move(model);
        candidate.matchSettings = makeMatchSettings(settings, false);
        candidate.renderSettings = makeRenderSettings(settings);
        candidate.referenceDiagnostics = referenceDiagnostics;
        candidate.targetDiagnostics = targetDiagnostics;

        if (isCancelled && isCancelled())
        {
            finishReportWindow();
            return failure(ProfileIssue::RendererBusy, "Analysis was superseded");
        }

        const auto validation = core_->commitCandidate(candidate);
        if (validation.accepted) refreshCachedStateLocked();
        const auto confidence = std::min(reference.confidence, target.confidence);
        finishReportWindow();
        return resultFromValidation(validation, confidence);
    }
    catch (const std::exception& error)
    {
        finishReportWindow();
        return failure(ProfileIssue::InvalidCapture, error.what());
    }
}

CorrectionResult CorrectionController::rebuild(
    const CorrectionSettings& settings,
    const std::function<bool()>& isCancelled)
{
    clearInProgressTarget();
    const std::lock_guard<std::mutex> lock(controlMutex_);
    if (core_ == nullptr)
        return failure(ProfileIssue::RendererBusy, "Realtime core is not prepared");
    const auto* current = core_->frozenSnapshot();
    if (current == nullptr)
        return failure(ProfileIssue::NoUsableProfile, "No learned profile is available");

    try
    {
        auto candidate = *current;
        const auto requestedAudible = makeMatchSettings(settings, false);
        const auto requestedUncapped = makeMatchSettings(settings, true);

        if (candidate.uncappedModel.mode != requestedUncapped.mode)
        {
            MatchEngine engine;
            candidate.uncappedModel = engine.match(
                candidate.reference, candidate.target, requestedUncapped);
        }

        candidate.matchSettings.mode = requestedAudible.mode;
        candidate.matchSettings.maximumCorrectionDb = requestedAudible.maximumCorrectionDb;
        candidate.matchSettings.resolution = requestedAudible.resolution;
        candidate.uncappedModel.resolution = requestedAudible.resolution;
        candidate.renderSettings = makeRenderSettings(settings);

        if (isCancelled && isCancelled())
            return failure(ProfileIssue::RendererBusy, "Rebuild was superseded");

        const auto validation = core_->commitCandidate(candidate);
        if (validation.accepted) refreshCachedStateLocked();
        auto result = resultFromValidation(validation,
            std::min(candidate.reference.confidence, candidate.target.confidence));
        if (result.accepted) result.committedTailSeconds = candidate.renderSettings.durationSeconds;
        return result;
    }
    catch (const std::exception& error)
    {
        return failure(ProfileIssue::InvalidModel, error.what());
    }
}

CorrectionResult CorrectionController::commitManualCorrection(
    const CorrectionSettings& settings,
    const std::function<bool()>& isCancelled)
{
    clearInProgressTarget();
    const std::lock_guard<std::mutex> lock(controlMutex_);
    if (core_ == nullptr)
        return failure(ProfileIssue::RendererBusy, "Realtime core is not prepared");

    try
    {
        auto render = makeRenderSettings(settings);
        if (isCancelled && isCancelled())
            return failure(ProfileIssue::RendererBusy, "Manual correction was superseded");
        const auto validation = core_->commitManualCorrection(render);
        if (validation.accepted) refreshCachedStateLocked(render);
        auto result = resultFromValidation(validation);
        if (result.accepted && hasManualCorrection(render))
        {
            // Released renderMinimumPhaseIr rounds to whole samples, minimum 64.
            // Read only the settings just committed; never render again for metadata.
            result.committedTailSeconds = std::max(64.0,
                std::ceil(render.durationSeconds * render.sampleRate)) / render.sampleRate;
        }
        return result;
    }
    catch (const std::exception& error)
    {
        return failure(ProfileIssue::InvalidModel, error.what());
    }
}

CorrectionResult CorrectionController::commitSnapshot(const ProfileSnapshot& snapshot)
{
    clearInProgressTarget();
    const std::lock_guard<std::mutex> lock(controlMutex_);
    if (core_ == nullptr)
        return failure(ProfileIssue::RendererBusy, "Realtime core is not prepared");

    try
    {
        auto candidate = snapshot;
        candidate.renderSettings.sampleRate = sampleRate_;
        const auto validation = core_->commitCandidate(candidate);
        if (validation.accepted) refreshCachedStateLocked();
        return resultFromValidation(validation,
            std::min(candidate.reference.confidence, candidate.target.confidence));
    }
    catch (const std::exception& error)
    {
        return failure(ProfileIssue::InvalidModel, error.what());
    }
}

CorrectionResult CorrectionController::reset()
{
    clearInProgressTarget();
    const std::lock_guard<std::mutex> lock(controlMutex_);
    if (core_ == nullptr)
    {
        refreshCachedStateLocked();
        return { true, ProfileIssue::None, "Tone Trace reset", 0.0 };
    }

    try
    {
        core_->clearProfile();
        refreshCachedStateLocked();
        return { true, ProfileIssue::None, "Tone Trace reset", 0.0 };
    }
    catch (const std::exception& error)
    {
        return failure(ProfileIssue::InvalidModel, error.what());
    }
}

CorrectionResult CorrectionController::restoreProjectState(
    const std::string& bytes, const std::optional<IrRenderSettings>& manual)
{
    clearInProgressTarget();
    RestoredProjectState restored;
    try
    {
        restored = deserializeProjectState(bytes);
    }
    catch (const std::exception& error)
    {
        return failure(ProfileIssue::InvalidModel, error.what());
    }

    const std::lock_guard<std::mutex> lock(controlMutex_);
    if (core_ == nullptr)
        return failure(ProfileIssue::RendererBusy, "Realtime core is not prepared");

    try
    {
        if (restored.phase == WorkflowPhase::Frozen && restored.snapshot != nullptr)
        {
            restored.snapshot->renderSettings.sampleRate = sampleRate_;
            const auto validation = core_->commitCandidate(*restored.snapshot);
            if (validation.accepted) refreshCachedStateLocked();
            return resultFromValidation(validation,
                std::min(restored.snapshot->reference.confidence,
                         restored.snapshot->target.confidence));
        }

        auto render = manual.value_or(IrRenderSettings{});
        render.sampleRate = sampleRate_;
        render.correctionGainDb = 0.0;
        const auto validation = core_->commitManualCorrection(render);
        if (validation.accepted) refreshCachedStateLocked(std::move(render));
        return resultFromValidation(validation);
    }
    catch (const std::exception& error)
    {
        return failure(ProfileIssue::InvalidModel, error.what());
    }
}

std::string CorrectionController::saveProjectState(
    std::optional<IrRenderSettings>* manual, std::unique_ptr<ProfileSnapshot>* profile) const
{
    const std::lock_guard<std::mutex> lock(stateCacheMutex_);
    if (profile != nullptr)
        *profile = cachedSnapshot_ ? std::make_unique<ProfileSnapshot>(*cachedSnapshot_) : nullptr;
    if (manual != nullptr) *manual = cachedManual_;
    return cachedProjectState_;
}

void CorrectionController::refreshCachedStateLocked(std::optional<IrRenderSettings> manual)
{
    const auto state = core_ != nullptr ? core_->saveProjectState()
                                        : serializeProjectState(nullptr);
    std::unique_ptr<ProfileSnapshot> snapshot;
    if (core_ != nullptr)
    {
        if (const auto* frozen = core_->frozenSnapshot(); frozen != nullptr)
            snapshot = std::make_unique<ProfileSnapshot>(*frozen);
    }

    const std::lock_guard<std::mutex> cacheLock(stateCacheMutex_);
    cachedProjectState_ = state;
    cachedSnapshot_ = std::move(snapshot);
    if (manual && !hasManualCorrection(*manual)) manual.reset();
    cachedManual_ = std::move(manual);
}

bool CorrectionController::hasProfile() const
{
    const std::lock_guard<std::mutex> cacheLock(stateCacheMutex_);
    return cachedSnapshot_ != nullptr;
}

std::unique_ptr<ProfileSnapshot> CorrectionController::snapshotCopy(
    std::optional<IrRenderSettings>* manual) const
{
    const std::lock_guard<std::mutex> cacheLock(stateCacheMutex_);
    if (manual != nullptr) *manual = cachedManual_;
    if (cachedSnapshot_ == nullptr) return {};
    return std::make_unique<ProfileSnapshot>(*cachedSnapshot_);
}

std::optional<SpectrumCapture> CorrectionController::inProgressTargetCopy(
    std::uint64_t reportToken) const
{
    const std::lock_guard<std::mutex> lock(analysisCaptureMutex_);
    return analysisCaptureActive_ && analysisReportToken_ == reportToken
        ? inProgressTarget_ : std::nullopt;
}

void CorrectionController::resetAudio() noexcept
{
    if (core_ != nullptr) core_->resetAudio();
}

void CorrectionController::process(const float* const* inputs,
                                   float* const* outputs,
                                   std::size_t channelCount,
                                   std::size_t frames, bool offline) noexcept
{
    auto* core = core_.get();
    if (core == nullptr) return;
    processed_ = true;
    core->process(inputs, outputs, channelCount, frames, offline);
}

void CorrectionController::collectRetiredKernels() noexcept
{
    if (!controlMutex_.try_lock()) return;
    if (core_ != nullptr) core_->collectRetiredKernels();
    controlMutex_.unlock();
}

} // namespace tonetrace::jucebridge
