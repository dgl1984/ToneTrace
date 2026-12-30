#include "ToneTraceManualBands.h"
#include "ToneTraceModelFile.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace tonetrace::jucebridge
{
namespace
{
constexpr std::size_t kMaximumBands = 120;
constexpr std::size_t kMaximumSectionLines = 100000;
constexpr std::size_t kCurvePoints = 361; // 36 per octave from 20 Hz to 20 kHz
// The finished curve does not depend on a project: this only has to be high
// enough for every model.
constexpr int kCurveSampleRate = 192000;

[[noreturn]] void malformed() { throw std::runtime_error("Malformed Tone Trace model"); }

// The limits are those of the controls. Host parameters are single precision,
// so a control at its limit may come out a little beyond it.
void requireWithin(double value, double low, double high)
{
    if (!std::isfinite(value) || value < low - 0.01 || value > high + 0.01)
        throw std::runtime_error("Invalid edit in Tone Trace model");
}

void validateEdits(const CorrectionEdits& edits)
{
    requireWithin(edits.maximumCorrectionDb, 1.0, 60.0);
    requireWithin(edits.correctionStrength, -1.0, 1.0);
    requireWithin(edits.correctionSharpness, 0.5, 1.5);
    requireWithin(edits.correctionGainDb, -24.0, 12.0);
    requireWithin(edits.rangeLowHz, 10.0, 18000.0);
    requireWithin(edits.rangeHighHz, 20.0, 30000.0);
    if (edits.rangeHighHz <= edits.rangeLowHz)
        throw std::runtime_error("Invalid edit in Tone Trace model");
    if (edits.manualGains.empty() || edits.manualGains.size() > kMaximumBands)
        throw std::runtime_error("Tone Trace model must have between 1 and 120 edited bands");
    for (const double gain : edits.manualGains) requireWithin(gain, -120.0, 120.0);
}

class Lines
{
public:
    explicit Lines(const std::string& bytes) : stream_(bytes) {}

    bool next(std::string& line)
    {
        while (std::getline(stream_, line))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.find_first_not_of(" \t") != std::string::npos) return true;
        }
        return false;
    }

    std::string require()
    {
        std::string line;
        if (!next(line)) malformed();
        return line;
    }

private:
    std::istringstream stream_;
};

template <typename... Values>
void parse(const std::string& line, Values&... values)
{
    std::istringstream stream(line);
    stream.imbue(std::locale::classic());
    (stream >> ... >> values);
    if (stream.fail()) malformed();
    stream >> std::ws;
    if (!stream.eof()) malformed();
}

void readSettings(const std::vector<std::string>& lines, CorrectionEdits& edits)
{
    double fullRange = 0.0;
    const std::pair<const char*, double*> known[] {
        { "maximum-correction", &edits.maximumCorrectionDb },
        { "full-correction-range", &fullRange },
        { "strength", &edits.correctionStrength },
        { "sharpness", &edits.correctionSharpness },
        { "gain", &edits.correctionGainDb },
        { "range-low", &edits.rangeLowHz },
        { "range-high", &edits.rangeHighHz },
    };
    std::vector<std::string> seen;
    const auto isSeen = [&seen](const std::string& name)
    {
        return std::find(seen.begin(), seen.end(), name) != seen.end();
    };
    for (const auto& line : lines)
    {
        std::string name;
        double value = 0.0;
        parse(line, name, value);
        if (isSeen(name)) malformed();
        seen.push_back(name);
        for (const auto& [key, target] : known)
            if (name == key) *target = value;
    }
    for (const auto& entry : known)
        if (!isSeen(entry.first)) malformed();
    if (fullRange != 0.0 && fullRange != 1.0) malformed();
    edits.fullCorrectionRange = fullRange == 1.0;
}
}

double finishedGainDbAt(const CorrectionModel& model, const CorrectionEdits& edits, double frequencyHz)
{
    IrRenderSettings render;
    render.sampleRate = kCurveSampleRate;
    render.correctionStrength = edits.correctionStrength;
    render.correctionSharpness = edits.correctionSharpness;
    render.correctionGainDb = edits.correctionGainDb;
    render.rangeLowHz = edits.rangeLowHz;
    render.rangeHighHz = edits.rangeHighHz;
    render.manualGains = edits.manualGains;
    return evaluateCorrectionAt(model,
                                edits.fullCorrectionRange ? 60.0 : edits.maximumCorrectionDb,
                                render, frequencyHz).outputDb;
}

bool changesLearnedCorrection(const CorrectionModel& model, const CorrectionEdits& edits)
{
    // Non-default controls can be inaudible on a flat or quiet model.
    const CorrectionEdits defaults;
    if (edits.fullCorrectionRange || std::abs(edits.maximumCorrectionDb - defaults.maximumCorrectionDb) > 1e-4
        || std::abs(edits.correctionStrength - defaults.correctionStrength) > 1e-6
        || std::abs(edits.correctionSharpness - defaults.correctionSharpness) > 1e-6
        || std::abs(edits.correctionGainDb) > 1e-5
        || (std::abs(edits.rangeLowHz - model.analysisLowHz) > 0.01
            && std::abs(edits.rangeLowHz - defaults.rangeLowHz) > 0.01)
        || (std::abs(edits.rangeHighHz - model.analysisHighHz) > 0.01
            && std::abs(edits.rangeHighHz - defaults.rangeHighHz) > 0.01))
        return true;
    return std::any_of(edits.manualGains.begin(), edits.manualGains.end(),
                       [](double gain) { return std::abs(gain) > 1.0e-6; });
}

CorrectionModel manualBase(int resolution)
{
    CorrectionModel model;
    model.mode = MatchMode::FullMix;
    model.analysisLowHz = 20;
    model.analysisHighHz = 20000;
    model.resolution = resolution;
    model.nodes = {{20, 0, 1}, {20000, 0, 1}};
    return model;
}

static void validateFile(const ModelFile& file)
{
    const auto& edits = *file.edits;
    validateEdits(edits);
    if (file.model.resolution != static_cast<int>(edits.manualGains.size())) malformed();
    if (!edits.sourceBands.empty())
    {
        if (edits.sourceBands.size() > kMaximumBands) malformed();
        const double limit = edits.manualOnly ? 60.0 : 120.0;
        for (auto gain : edits.sourceBands) requireWithin(gain, -limit, limit);
        if (!matchesProjection(edits.sourceBands, edits.manualGains))
            malformed();
    }
    if (edits.manualOnly)
    {
        if (file.model.analysisLowHz != 20 || file.model.analysisHighHz != 20000
            || file.model.nodes.size() != 2 || file.model.nodes.front().frequencyHz != 20
            || file.model.nodes.back().frequencyHz != 20000
            || file.model.nodes.front().gainDb != 0 || file.model.nodes.back().gainDb != 0)
            malformed();
        for (auto gain : edits.manualGains) requireWithin(gain, -60, 60);
    }
}

std::string serializeModelFile(const ModelFile& file)
{
    const auto learned = serializeCorrectionModel(file.model);
    if (!file.edits.has_value()) return learned;

    const auto& edits = *file.edits;
    validateFile(file);
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(17);
    stream << "ToneTraceModel 2\n" << learned.substr(learned.find('\n') + 1);
    if (edits.manualOnly) stream << "section manual-eq 0\n";
    stream << "section settings 7\n"
           << "maximum-correction " << edits.maximumCorrectionDb << '\n'
           << "full-correction-range " << (edits.fullCorrectionRange ? 1 : 0) << '\n'
           << "strength " << edits.correctionStrength << '\n'
           << "sharpness " << edits.correctionSharpness << '\n'
           << "gain " << edits.correctionGainDb << '\n'
           << "range-low " << edits.rangeLowHz << '\n'
           << "range-high " << edits.rangeHighHz << '\n';
    const auto bands = edits.manualGains.size();
    stream << "section bands " << bands << '\n';
    for (std::size_t i = 0; i < bands; ++i)
        stream << bandFrequencyHz(bandRange(file.model), i, bands) << ' ' << edits.manualGains[i] << '\n';
    if (!edits.sourceBands.empty())
    {
        stream << "section source-bands " << edits.sourceBands.size() << '\n';
        for (const auto gain : edits.sourceBands) stream << gain << '\n';
    }
    // For other programs: the result, so that they need not know how Tone Trace
    // gets there. Tone Trace itself calculates it again and does not read this.
    stream << "section curve " << kCurvePoints << '\n';
    for (std::size_t i = 0; i < kCurvePoints; ++i)
    {
        const double hz = 20.0 * std::pow(1000.0, static_cast<double>(i) / (kCurvePoints - 1));
        stream << hz << ' ' << finishedGainDbAt(file.model, edits, hz) << '\n';
    }
    if (!stream) throw std::runtime_error("Failed while serializing model");
    return stream.str();
}

ModelFile deserializeModelFile(const std::string& bytes)
{
    Lines lines(bytes);
    std::string magic;
    int version = 0;
    parse(lines.require(), magic, version);
    if (magic != "ToneTraceModel") throw std::runtime_error("Unsupported Tone Trace model");
    if (version == 1) return { deserializeCorrectionModel(bytes), std::nullopt };
    if (version != 2) throw std::runtime_error("This model needs a newer version of Tone Trace");

    // The learned part is exactly version 1, so the released reader checks it.
    std::string learned = "ToneTraceModel 1\n";
    for (int i = 0; i < 3; ++i) learned += lines.require() + '\n'; // mode, range, resolution
    const auto nodeLine = lines.require();
    std::string key;
    std::size_t count = 0;
    parse(nodeLine, key, count);
    if (key != "nodes" || count == 0 || count > kMaximumSectionLines) malformed();
    learned += nodeLine + '\n';
    for (std::size_t i = 0; i < count; ++i) learned += lines.require() + '\n';
    ModelFile file { deserializeCorrectionModel(learned), CorrectionEdits {} };

    std::vector<std::string> seen;
    const auto isSeen = [&seen](const std::string& name)
    {
        return std::find(seen.begin(), seen.end(), name) != seen.end();
    };
    std::string line;
    while (lines.next(line))
    {
        std::string section, name;
        parse(line, section, name, count);
        if (section != "section" || count > kMaximumSectionLines || isSeen(name)) malformed();
        seen.push_back(name);
        std::vector<std::string> content;
        for (std::size_t i = 0; i < count; ++i) content.push_back(lines.require());
        if (name == "manual-eq")
        {
            if (count != 0) malformed();
            file.edits->manualOnly = true;
        }
        if (name == "settings") readSettings(content, *file.edits);
        if (name == "source-bands")
        {
            if (count == 0 || count > kMaximumBands) malformed();
            file.edits->sourceBands.resize(count);
            for (std::size_t i = 0; i < count; ++i)
                parse(content[i], file.edits->sourceBands[i]);
        }
        if (name == "bands")
        {
            if (count == 0 || count > kMaximumBands || static_cast<int>(count) != file.model.resolution)
                malformed();
            for (const auto& band : content)
            {
                double hz = 0.0, gain = 0.0;
                parse(band, hz, gain);
                const auto expected = bandFrequencyHz(bandRange(file.model), file.edits->manualGains.size(), count);
                if (!std::isfinite(hz) || hz <= 0 || std::abs(hz - expected) > expected * 1.0e-6)
                    malformed();
                file.edits->manualGains.push_back(gain);
            }
        }
    }
    if (!isSeen("settings") || !isSeen("bands")) malformed();
    validateFile(file);
    return file;
}

void saveModelFile(const std::filesystem::path& path, const ModelFile& file)
{
    // Complete before the file is opened: a failure must not leave half a model.
    const auto bytes = serializeModelFile(file);
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path);
    if (!stream) throw std::runtime_error("Cannot write model: " + path.string());
    stream << bytes;
    stream.close();
    if (!stream) throw std::runtime_error("Failed while writing model: " + path.string());
}

ModelFile loadModelFile(const std::filesystem::path& path)
{
    std::ifstream stream(path);
    if (!stream) throw std::runtime_error("Cannot open model: " + path.string());
    const std::string bytes { std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>() };
    return deserializeModelFile(bytes);
}
}
