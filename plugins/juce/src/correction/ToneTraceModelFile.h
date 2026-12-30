#pragma once

#include "tonetrace/tonetrace_engine.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace tonetrace::jucebridge
{
// Everything a user can change about a learned correction: what the project
// state keeps beside the model.
struct CorrectionEdits
{
    bool manualOnly = false;
    double maximumCorrectionDb = 18.0;
    bool fullCorrectionRange = false;
    double correctionStrength = 1.0;
    double correctionSharpness = 1.0;
    double correctionGainDb = 0.0;
    double rangeLowHz = 10.0;
    double rangeHighHz = 30000.0;
    // Manual trim per trace band, as in IrRenderSettings::manualGains.
    std::vector<double> manualGains;
    // Present only when the displayed bands are a projection of another grid.
    std::vector<double> sourceBands;
};

// Manual EQ uses the same flat base and 20 Hz to 20 kHz grid as the IR renderer.
[[nodiscard]] CorrectionModel manualBase(int resolution);

// The contents of a ".ttm" file. Without edits it is written as version 1, byte
// for byte as the released engine writes it, so every Tone Trace can open it.
// With edits it is version 2: the same lines, followed by named sections.
struct ModelFile
{
    CorrectionModel model;
    std::optional<CorrectionEdits> edits;
};

[[nodiscard]] std::string serializeModelFile(const ModelFile& file);
// Reads both versions. Sections with an unknown name are skipped, so that later
// versions can add some. Throws std::runtime_error when the file is malformed.
[[nodiscard]] ModelFile deserializeModelFile(const std::string& bytes);

void saveModelFile(const std::filesystem::path& path, const ModelFile& file);
[[nodiscard]] ModelFile loadModelFile(const std::filesystem::path& path);

// The correction in dB that is heard at one frequency.
[[nodiscard]] double finishedGainDbAt(const CorrectionModel& model,
                                      const CorrectionEdits& edits,
                                      double frequencyHz);

// Whether the edits make any difference to the learned correction.
[[nodiscard]] bool changesLearnedCorrection(const CorrectionModel& model,
                                            const CorrectionEdits& edits);
}
