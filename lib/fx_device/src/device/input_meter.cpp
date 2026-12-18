#include "device/input_meter.h"

#include <algorithm>

#include "device/sample_format.h"
#include "device_config.h"

namespace fx::device {
namespace {
constexpr size_t SLOTS = audio_io::SLOTS;
constexpr size_t INPUT = audio_io::INPUT_SLOT;
constexpr size_t OTHER = SLOTS - 1 - INPUT;
// A sample at the largest magnitude of either sign counts as clipped.
constexpr uint32_t CLIPPED_FROM_MAGNITUDE = SIXTEEN_BIT_FULL_SCALE - 1;

uint32_t magnitude(int16_t sample) {
    const int32_t wide = sample;
    return static_cast<uint32_t>(wide < 0 ? -wide : wide);
}
}  // namespace

void InputMeter::measure(const int16_t* frames, size_t count) {
    for (size_t frame = 0; frame < count; ++frame) {
        const uint32_t input = magnitude(frames[frame * SLOTS + INPUT]);
        period_.inputPeak = std::max(period_.inputPeak, input);
        period_.otherPeak = std::max(period_.otherPeak, magnitude(frames[frame * SLOTS + OTHER]));
        period_.inputSquares += static_cast<uint64_t>(input) * input;
        if (input >= CLIPPED_FROM_MAGNITUDE) period_.clipped += 1;
    }
    period_.frames += static_cast<uint32_t>(count);
}

LevelReport InputMeter::finishPeriod() {
    const LevelReport finished = period_;
    period_ = LevelReport{};
    return finished;
}
}  // namespace fx::device
