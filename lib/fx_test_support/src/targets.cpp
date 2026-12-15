#include "targets.h"

#include <cstring>

#include "effects/tape_character.h"
#include "fx_config.h"

namespace fx::test {
namespace {
using fx::effects::HissPlacement;
using fx::effects::LoopSaturation;
using fx::effects::TapeCharacter;
using TargetFactory = std::unique_ptr<RenderTarget> (*)();

struct TargetEntry {
    const char* name;
    TargetFactory make;
};

std::unique_ptr<RenderTarget> boxWith(const TapeCharacter& character) {
    return std::make_unique<BoxTarget>(character);
}

// The hiss at `placement`, at the loudest level a character may have, so it is heard.
TapeCharacter withAudibleHissAt(HissPlacement placement) {
    TapeCharacter character = TapeCharacter::configured();
    character.hissPlacement = placement;
    character.hissLevel = fx::delay::HISS_LEVEL_MAX;
    return character;
}

TapeCharacter withSaturation(LoopSaturation saturation) {
    TapeCharacter character = TapeCharacter::configured();
    character.saturation = saturation;
    return character;
}

TapeCharacter withLoopLowpass(float hz) {
    TapeCharacter character = TapeCharacter::configured();
    character.loopLowpassHz = hz;
    return character;
}

// The one list of targets; later tasks add their entries here.
const TargetEntry TARGETS[] = {
    {BYPASS_TARGET_NAME, [] { return std::unique_ptr<RenderTarget>(std::make_unique<BypassTarget>()); }},
    {BOX_TARGET_NAME, [] { return boxWith(TapeCharacter::configured()); }},
    {BOX_PLAIN_TARGET_NAME, [] { return boxWith(TapeCharacter::none()); }},
    {BOX_WOW_STRONG_TARGET_NAME, [] { return boxWith(TapeCharacter::configured().withWobbleAtMaximum()); }},
    {BOX_HISS_HEAD_TARGET_NAME, [] { return boxWith(withAudibleHissAt(HissPlacement::ReadHead)); }},
    {BOX_HISS_LOOP_TARGET_NAME, [] { return boxWith(withAudibleHissAt(HissPlacement::Loop)); }},
    {BOX_SAT_CUBIC_TARGET_NAME, [] { return boxWith(withSaturation(LoopSaturation::Cubic)); }},
    {BOX_SAT_TANH_TARGET_NAME, [] { return boxWith(withSaturation(LoopSaturation::RationalTanh)); }},
    {BOX_DARK_4500_TARGET_NAME,
     [] { return boxWith(withLoopLowpass(fx::delay::DELAY_LOOP_LOWPASS_CANDIDATE_DARK_HZ)); }},
    {BOX_DARK_3500_TARGET_NAME,
     [] { return boxWith(withLoopLowpass(fx::delay::DELAY_LOOP_LOWPASS_CANDIDATE_DARKER_HZ)); }},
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

std::string unknownTargetError(const std::string& name) {
    if (isKnownTarget(name)) return "";
    return "unknown target \"" + name + "\"\n" + RENDER_USAGE;
}

std::unique_ptr<RenderTarget> makeTarget(const std::string& name) {
    const TargetEntry* entry = findTarget(name);
    return entry ? entry->make() : nullptr;
}
}  // namespace fx::test
