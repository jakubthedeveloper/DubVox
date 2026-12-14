#include "render.h"

#include <algorithm>
#include <cstring>

#include "fx_config.h"

namespace fx::test {
namespace {
using TargetFactory = std::unique_ptr<RenderTarget> (*)();

struct TargetEntry {
    const char* name;
    TargetFactory make;
};

// The one list of targets; later tasks add their entries here.
const TargetEntry TARGETS[] = {
    {BYPASS_TARGET_NAME, [] { return std::unique_ptr<RenderTarget>(std::make_unique<BypassTarget>()); }},
};

const TargetEntry* findTarget(const std::string& name) {
    for (const TargetEntry& entry : TARGETS) {
        if (name == entry.name) return &entry;
    }
    return nullptr;
}

float secondsAtFrame(size_t frame) { return static_cast<float>(frame) / static_cast<float>(fx::audio::SAMPLE_RATE_HZ); }
}  // namespace

void BypassTarget::setPanel(const ScenarioPanel&) {}

void BypassTarget::process(const float* input, float* output, size_t frames) {
    std::memcpy(output, input, frames * sizeof(float));
}

bool isKnownTarget(const std::string& name) { return findTarget(name) != nullptr; }

std::unique_ptr<RenderTarget> makeTarget(const std::string& name) {
    const TargetEntry* entry = findTarget(name);
    return entry ? entry->make() : nullptr;
}

RenderResult render(const Signal& input, const Scenario& scenario, RenderTarget& target) {
    const size_t block = static_cast<size_t>(fx::audio::BLOCK_FRAMES);
    Signal output(input.size(), 0.0f);
    for (size_t start = 0; start < input.size(); start += block) {
        target.setPanel(panelAt(scenario, secondsAtFrame(start)));
        target.process(input.data() + start, output.data() + start, std::min(block, input.size() - start));
    }
    return {input, output};
}
}  // namespace fx::test
