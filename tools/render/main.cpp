// The listening render: plays a scenario through a target and writes a WAV and an SVG.
//   render <scenario file> [--target <name>] [--wav <path>] [--svg <path>]
// --target plays the scenario through that target instead of the one its `target` line names, so one scenario can be
// heard through every candidate.
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <variant>

#include "analyzers.h"
#include "render.h"
#include "scenario.h"
#include "targets.h"
#include "wav_file.h"
#include "waveform_svg.h"

namespace {
using fx::test::Scenario;
using fx::test::ScenarioError;
namespace fs = std::filesystem;

constexpr const char* DEFAULT_OUTPUT_FOLDER = "renders";
constexpr const char* USAGE = fx::test::RENDER_USAGE;
constexpr float DB_PER_AMPLITUDE_DECADE = 20.0f;
// "-12.345" is enough digits for a peak level.
constexpr size_t PEAK_TEXT_CHARS = 7;

struct Arguments {
    std::string scenarioPath;
    std::optional<std::string> wavPath;
    std::optional<std::string> svgPath;
    std::optional<std::string> targetName;
};

struct Failure {
    std::string message;
};

Arguments parseArguments(int argc, char** argv) {
    Arguments arguments;
    for (int i = 1; i < argc; ++i) {
        const std::string word = argv[i];
        if (word == "--wav" || word == "--svg") {
            if (i + 1 >= argc) throw Failure{word + " needs a path"};
            (word == "--wav" ? arguments.wavPath : arguments.svgPath) = argv[++i];
        } else if (word == "--target") {
            if (i + 1 >= argc) throw Failure{word + " needs a name\n" + USAGE};
            arguments.targetName = argv[++i];
            const std::string error = fx::test::unknownTargetError(*arguments.targetName);
            if (!error.empty()) throw Failure{error};
        } else if (arguments.scenarioPath.empty()) {
            arguments.scenarioPath = word;
        } else {
            throw Failure{USAGE};
        }
    }
    if (arguments.scenarioPath.empty()) throw Failure{USAGE};
    return arguments;
}

Scenario loadScenario(const std::string& path) {
    const auto result = fx::test::readScenario(path);
    if (const auto* error = std::get_if<ScenarioError>(&result)) throw Failure{path + ": " + fx::test::describe(*error)};
    return std::get<Scenario>(result);
}

std::string defaultPath(const std::string& scenarioPath, const char* extension) {
    return (fs::path(DEFAULT_OUTPUT_FOLDER) / fs::path(scenarioPath).stem()).string() + extension;
}

void makeFolderOf(const std::string& path) {
    const fs::path folder = fs::path(path).parent_path();
    if (folder.empty()) return;
    std::error_code problem;
    fs::create_directories(folder, problem);
    if (problem) throw Failure{"cannot create " + folder.string() + ": " + problem.message()};
}

std::string peakDbfs(const fx::test::Signal& signal) {
    const float level = fx::test::peak(signal);
    if (!(level > 0.0f)) return "-inf dBFS";
    return std::to_string(DB_PER_AMPLITUDE_DECADE * std::log10(level)).substr(0, PEAK_TEXT_CHARS) + " dBFS";
}

void printSummary(const Scenario& scenario, const fx::test::RenderResult& result, const std::string& wavPath,
                  const std::string& svgPath) {
    std::cout << "length: " << fx::test::lengthSeconds(scenario) << " s\n"
              << "input peak: " << peakDbfs(result.input) << "\n"
              << "output peak: " << peakDbfs(result.output) << "\n"
              << "output has NaN or Inf: " << (fx::test::containsNanOrInf(result.output) ? "yes" : "no") << "\n"
              << "wrote " << wavPath << "\n"
              << "wrote " << svgPath << "\n";
}

int run(int argc, char** argv) {
    const Arguments arguments = parseArguments(argc, argv);
    const Scenario scenario = loadScenario(arguments.scenarioPath);
    const auto input = fx::test::buildInput(scenario);
    if (!input) throw Failure{arguments.scenarioPath + ": a wav input cannot be read or is not at 44100 Hz"};
    const std::string targetName = arguments.targetName.value_or(fx::test::targetName(scenario));
    const auto target = fx::test::makeTarget(targetName);
    if (!target) throw Failure{arguments.scenarioPath + ": unknown target \"" + targetName + "\""};
    const fx::test::RenderResult result = fx::test::render(*input, scenario, *target);

    const std::string wavPath = arguments.wavPath.value_or(defaultPath(arguments.scenarioPath, ".wav"));
    const std::string svgPath = arguments.svgPath.value_or(defaultPath(arguments.scenarioPath, ".svg"));
    const std::string title = fs::path(arguments.scenarioPath).filename().string() + " - " + targetName;
    makeFolderOf(wavPath);
    makeFolderOf(svgPath);
    // The picture first, the sound last: when the WAV cannot be written, the picture is removed.
    if (!fx::test::writeWaveformSvg(svgPath, title, {{"input", result.input}, {"output", result.output}})) {
        throw Failure{"cannot write " + svgPath};
    }
    if (!fx::test::writeWav(wavPath, result.output)) {
        std::error_code ignored;
        fs::remove(svgPath, ignored);
        throw Failure{"cannot write " + wavPath};
    }
    printSummary(scenario, result, wavPath, svgPath);
    return EXIT_SUCCESS;
}
}  // namespace

int main(int argc, char** argv) {
    try {
        return run(argc, argv);
    } catch (const Failure& failure) {
        std::cerr << failure.message << "\n";
        return EXIT_FAILURE;
    }
}
