#pragma once
#include <cstdint>

namespace fx::controls {
// One knob: its raw 8-bit codes, once per scan, become a position 0..1 that stands still while the knob does, moves
// in even small steps while it turns slowly and follows a fast turn within KNOB_SMOOTHING_MS.
class KnobConditioner {
 public:
    // The codes the knob reads at the two ends of its travel; a code outside them reads as that end.
    explicit KnobConditioner(int lowCode = 0, int highCode = 255) : lowCode_(lowCode), highCode_(highCode) {}

    // The position after this scan's code. The first code is taken at once.
    float next(uint8_t code);

 private:
    float followTarget(float code) const;
    float positionOfTarget(float target) const;

    int lowCode_;
    int highCode_;
    float target_ = 0.0f;  // in codes
    float output_ = 0.0f;
    bool isSet_ = false;
};
}  // namespace fx::controls
