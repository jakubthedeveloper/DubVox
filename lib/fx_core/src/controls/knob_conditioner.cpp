#include "controls/knob_conditioner.h"

#include <algorithm>
#include <cmath>

#include "fx_config.h"

namespace fx::controls {
namespace {
constexpr float HYSTERESIS_CODES = static_cast<float>(KNOB_HYSTERESIS_LSB);
// Not a tuning value: the output takes the position when this close to it, so the ends read exactly 0 and 1.
constexpr float TAKE_POSITION_WITHIN = 1e-6f;

// The share of the distance to the position kept per scan: within 1 % after KNOB_SMOOTHING_MS.
float keepPerScan() {
    return std::exp(-std::log(100.0f) * CONTROL_SCAN_MS / KNOB_SMOOTHING_MS);
}
}  // namespace

float KnobConditioner::followTarget(float code) const {
    if (code > target_ + HYSTERESIS_CODES) return code - HYSTERESIS_CODES;
    if (code < target_ - HYSTERESIS_CODES) return code + HYSTERESIS_CODES;
    return target_;
}

float KnobConditioner::positionOfTarget(float target) const {
    const float low = static_cast<float>(lowCode_) + HYSTERESIS_CODES;
    const float high = static_cast<float>(highCode_) - HYSTERESIS_CODES;
    float position = (target - low) / (high - low);
    return std::min(1.0f, std::max(0.0f, position));
}

float KnobConditioner::next(uint8_t code) {
    float codeValue = static_cast<float>(code);
    if (!isSet_) {
        target_ = codeValue;
        output_ = positionOfTarget(target_);
        isSet_ = true;
        return output_;
    }
    target_ = followTarget(codeValue);
    float position = positionOfTarget(target_);
    output_ = position + (output_ - position) * keepPerScan();
    if (std::abs(output_ - position) < TAKE_POSITION_WITHIN) output_ = position;
    return output_;
}
}  // namespace fx::controls
