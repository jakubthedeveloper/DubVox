#pragma once
#include <cstdint>

namespace fx::controls {
// One knob: its raw 8-bit codes, once per scan, become a position 0..1 that stands still while the knob does, moves
// in even small steps while it turns slowly and follows a fast turn within KNOB_SMOOTHING_MS.
class KnobConditioner {
 public:
    // The position after this scan's code. The first code is taken at once.
    float next(uint8_t code);

 private:
    float followTarget(float code) const;
    static float positionOfTarget(float target);

    float target_ = 0.0f;  // in codes
    float output_ = 0.0f;
    bool isSet_ = false;
};
}  // namespace fx::controls
