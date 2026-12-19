#include "correction/ToneTraceModelFile.h"

#include <cmath>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace tonetrace;
using namespace tonetrace::jucebridge;

namespace
{
void require(bool condition, const std::string& message)
{
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}

void requireRejected(const std::string& bytes, const std::string& message)
{
    try { (void)deserializeModelFile(bytes); }
    catch (const std::runtime_error&) { return; }
    require(false, "accepted: " + message);
}

std::string replaced(std::string text, const std::string& from, const std::string& to)
{
    const auto at = text.find(from);
    require(at != std::string::npos, "test text has no " + from);
    return text.replace(at, from.size(), to);
}

CorrectionModel testModel()
{
    CorrectionModel model;
    model.mode = MatchMode::Voice;
    model.analysisLowHz = 20.0;
    model.analysisHighHz = 20000.0;
    model.resolution = 3;
    for (int i = 0; i <= 60; ++i)
        model.nodes.push_back({ 20.0 * std::pow(1000.0, i / 60.0), 7.0 * std::sin(i * 0.3), 0.9 });
    return model;
}

CorrectionEdits testEdits()
{
    CorrectionEdits edits;
    edits.maximumCorrectionDb = 6.125;
    edits.correctionStrength = -0.25;
    edits.correctionSharpness = 1.237;
    edits.correctionGainDb = -2.3;
    edits.rangeLowHz = 73.0;
    edits.rangeHighHz = 17321.0;
    edits.manualGains = { 1.25, -2.1, 0.3 };
    return edits;
}
}

int main()
{
    const auto model = testModel();
    const auto edits = testEdits();

    // Learned only: the same bytes as ever, readable by every release.
    const auto learned = serializeModelFile({ model, std::nullopt });
    require(learned == serializeCorrectionModel(model), "a learned model is not written as version 1");
    const auto learnedAgain = deserializeModelFile(learned);
    require(!learnedAgain.edits.has_value(), "a learned model came back with edits");
    require(serializeCorrectionModel(learnedAgain.model) == learned, "a learned model changed");

    // With edits: everything comes back exactly.
    const auto text = serializeModelFile({ model, edits });
    const auto again = deserializeModelFile(text);
    require(again.edits.has_value(), "the edits are missing");
    require(serializeModelFile(again) == text, "a model with edits changed");
    require(again.edits->manualGains == edits.manualGains, "band edits changed");
    require(again.edits->correctionStrength == edits.correctionStrength
                && again.edits->correctionSharpness == edits.correctionSharpness
                && again.edits->correctionGainDb == edits.correctionGainDb
                && again.edits->maximumCorrectionDb == edits.maximumCorrectionDb
                && again.edits->rangeLowHz == edits.rangeLowHz
                && again.edits->rangeHighHz == edits.rangeHighHz
                && !again.edits->fullCorrectionRange,
            "settings changed");
    auto full = edits;
    full.fullCorrectionRange = true;
    require(deserializeModelFile(serializeModelFile({ model, full })).edits->fullCorrectionRange,
            "Full Correction Range was lost");

    // The released reader refuses it instead of silently dropping the edits.
    bool refused = false;
    try { (void)deserializeCorrectionModel(text); }
    catch (const std::runtime_error&) { refused = true; }
    require(refused, "the released reader accepted version 2");

    // The finished curve is there for other programs.
    require(text.find("section curve 361\n20 ") != std::string::npos, "the finished curve is missing");
    require(std::abs(finishedGainDbAt(model, edits, 30.0) - edits.correctionGainDb) < 1.0e-12,
            "outside the range only Correction Gain applies");

    // Line ends of Windows, and a section from the future.
    std::string windows;
    for (const char c : text)
    {
        if (c == '\n') windows += '\r';
        windows += c;
    }
    require(serializeModelFile(deserializeModelFile(windows)) == text, "Windows line ends were refused");
    require(serializeModelFile(deserializeModelFile(text + "section sparkle 2\na b c\nd\n")) == text,
            "an unknown section was not skipped");

    // What counts as an edit.
    CorrectionEdits none;
    none.rangeLowHz = model.analysisLowHz;
    none.rangeHighHz = model.analysisHighHz;
    none.manualGains.assign(3, 0.0);
    require(!changesLearnedCorrection(model, none), "untouched controls count as edits");
    require(changesLearnedCorrection(model, edits), "edits were not noticed");
    const std::vector<std::function<void(CorrectionEdits&)>> changes {
        [](CorrectionEdits& e) { e.correctionGainDb = 0.1; },
        [](CorrectionEdits& e) { e.correctionStrength = 0.99; },
        [](CorrectionEdits& e) { e.correctionSharpness = 1.1; },
        [](CorrectionEdits& e) { e.rangeHighHz = 5000.0; },
        [](CorrectionEdits& e) { e.maximumCorrectionDb = 3.0; },
        [](CorrectionEdits& e) { e.manualGains[1] = 0.5; },
    };
    for (const auto& change : changes)
    {
        auto one = none;
        change(one);
        require(changesLearnedCorrection(model, one), "a single edit was not noticed");
    }

    auto capped = model;
    capped.nodes[2].gainDb = 29;
    require(!changesLearnedCorrection(capped, CorrectionEdits{}), "default cap or wider default range caused an edits prompt");
    auto quiet = none;
    quiet.maximumCorrectionDb = 30;
    require(changesLearnedCorrection(model, quiet), "inaudible limit edit ignored");
    quiet = none;
    quiet.fullCorrectionRange = true;
    require(changesLearnedCorrection(model, quiet), "full range toggle ignored");
    requireRejected(replaced(text, "section bands 3\n20 ", "section bands 3\n200 "), "wrong band frequency");
    // Damaged files.
    requireRejected("", "an empty file");
    requireRejected("hello 2\n", "another kind of file");
    requireRejected(replaced(text, "ToneTraceModel 2", "ToneTraceModel 3"), "a newer version");
    requireRejected(text.substr(0, text.rfind('\n', text.size() - 2) + 1), "a file that was cut off");
    requireRejected(replaced(text, "section bands 3", "section bandz 3"), "missing bands");
    requireRejected(replaced(text, "section settings 7", "section manual-eq 0\nsection settings 7"), "manual tag on learned model");
    requireRejected(replaced(text, "section settings 7", "section settings 6"), "a wrong count");
    requireRejected(replaced(text, "strength -0.25", "strength 5"), "impossible strength");
    requireRejected(replaced(text, "strength -0.25", "strength nan"), "strength that is no number");
    requireRejected(replaced(text, "sharpness", "strength"), "a setting twice");
    requireRejected(replaced(text, "range-low 73", "range-low 17500"), "a range that is upside down");
    requireRejected(text + "section bands 1\n20 1\n", "a section twice");
    requireRejected(text + "more\n", "something after the end");
    std::cout << "Model file tests passed\n";
    return 0;
}
