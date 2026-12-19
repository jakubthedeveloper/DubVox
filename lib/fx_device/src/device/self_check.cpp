#include "device/self_check.h"

#include <cstring>

#include "fx_config.h"

namespace fx::device {
void fillWithByte(const std::array<void*, CORE_MEMORY_BLOCKS>& blocks, unsigned char byte) {
    const auto requests = coreMemoryRequests();
    for (size_t i = 0; i < requests.size(); ++i) std::memset(blocks[i], byte, requests[i].bytes);
}

fx::panel::PanelState allKnobsAtMaximum() {
    fx::panel::PanelState panel;
    panel.send = panel.time = panel.feedback = panel.level = panel.tone = panel.space = 1.0f;
    panel.mode = fx::panel::DelayMode::Song;
    return panel;
}

SilenceCheck feedSilence(fx::panel::VocalFxBox& box, uint32_t silenceMs) {
    const size_t blockCount = static_cast<size_t>(fx::audio::SAMPLE_RATE_HZ) * silenceMs / 1000 / fx::audio::BLOCK_FRAMES;
    const float silence[fx::audio::BLOCK_FRAMES] = {};
    float wet[fx::audio::BLOCK_FRAMES];
    SilenceCheck result{0, 0};
    box.setPanel(allKnobsAtMaximum());
    for (size_t block = 0; block < blockCount; ++block) {
        box.process(silence, wet, fx::audio::BLOCK_FRAMES);
        for (float sample : wet) result.nonzero += (sample == 0.0f) ? 0 : 1;
        result.frames += fx::audio::BLOCK_FRAMES;
    }
    return result;
}

SilenceCheck selfCheckThenRestart(std::optional<fx::panel::VocalFxBox>& box, fx::effects::FxMemory memory,
                                  uint32_t silenceMs) {
    box.emplace(memory);
    const SilenceCheck result = feedSilence(*box, silenceMs);
    box.emplace(memory);
    return result;
}
}  // namespace fx::device
