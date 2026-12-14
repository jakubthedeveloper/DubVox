#include "targets.h"

#include <cstring>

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
    {BOX_TARGET_NAME, [] { return std::unique_ptr<RenderTarget>(std::make_unique<BoxTarget>()); }},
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

BoxTarget::BoxTarget() : box_(memory_.memory()) {}

void BoxTarget::setPanel(const fx::panel::PanelState& panel) { box_.setPanel(panel); }

void BoxTarget::process(const float* input, float* output, size_t frames) { box_.process(input, output, frames); }

bool isKnownTarget(const std::string& name) { return findTarget(name) != nullptr; }

std::unique_ptr<RenderTarget> makeTarget(const std::string& name) {
    const TargetEntry* entry = findTarget(name);
    return entry ? entry->make() : nullptr;
}
}  // namespace fx::test
