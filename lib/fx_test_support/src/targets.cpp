#include "targets.h"

#include <cstring>

#include "effects/tape_character.h"

namespace fx::test {
namespace {
using fx::effects::DelayInterpolation;
using fx::effects::TapeCharacter;
using TargetFactory = std::unique_ptr<RenderTarget> (*)();

struct TargetEntry {
    const char* name;
    TargetFactory make;
};

std::unique_ptr<RenderTarget> boxWith(const TapeCharacter& character) {
    return std::make_unique<BoxTarget>(character);
}

// The configured tape character with its delay line read with `interpolation`.
TapeCharacter configuredWith(DelayInterpolation interpolation) {
    TapeCharacter character = TapeCharacter::configured();
    character.interpolation = interpolation;
    return character;
}

// The one list of targets; later tasks add their entries here.
const TargetEntry TARGETS[] = {
    {BYPASS_TARGET_NAME, [] { return std::unique_ptr<RenderTarget>(std::make_unique<BypassTarget>()); }},
    {BOX_TARGET_NAME, [] { return boxWith(TapeCharacter::configured()); }},
    {BOX_PLAIN_TARGET_NAME, [] { return boxWith(TapeCharacter::none()); }},
    {BOX_LINEAR_TARGET_NAME, [] { return boxWith(configuredWith(DelayInterpolation::Linear)); }},
    {BOX_HERMITE_TARGET_NAME, [] { return boxWith(configuredWith(DelayInterpolation::Hermite)); }},
};

const TargetEntry* findTarget(const std::string& name) {
    for (const TargetEntry& entry : TARGETS) {
        if (name == entry.name) return &entry;
    }
    return nullptr;
}
}  // namespace

void BypassTarget::setPanel(const fx::panel::PanelState&) {}

void BypassTarget::process(const float* input, float* output, size_t frames) {
    std::memcpy(output, input, frames * sizeof(float));
}

BoxTarget::BoxTarget(const fx::effects::TapeCharacter& character) : box_(memory_.memory(), character) {}

void BoxTarget::setPanel(const fx::panel::PanelState& panel) { box_.setPanel(panel); }

void BoxTarget::process(const float* input, float* output, size_t frames) { box_.process(input, output, frames); }

bool isKnownTarget(const std::string& name) { return findTarget(name) != nullptr; }

std::variant<std::string, TargetError> renderTargetName(const std::optional<std::string>& targetArgument,
                                                       const std::string& scenarioTarget) {
    if (targetArgument) {
        if (isKnownTarget(*targetArgument)) return *targetArgument;
        return TargetError{"unknown target \"" + *targetArgument + "\"\n" + RENDER_USAGE};
    }
    if (isKnownTarget(scenarioTarget)) return scenarioTarget;
    return TargetError{"unknown target \"" + scenarioTarget + "\" in the scenario's target line"};
}

std::unique_ptr<RenderTarget> makeTarget(const std::string& name) {
    const TargetEntry* entry = findTarget(name);
    return entry ? entry->make() : nullptr;
}
}  // namespace fx::test
