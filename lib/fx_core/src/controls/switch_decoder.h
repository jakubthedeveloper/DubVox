#pragma once
#include <cstdint>

namespace fx::controls {
enum class SwitchPosition { Low, High };

// The SONG/CHAOS channel read as a voltage: a Schmitt trigger on the raw code.
class SwitchDecoder {
 public:
    // The position after this scan's code. The first code decides at once; a code between the thresholds keeps the
    // last position.
    SwitchPosition next(uint8_t code);

 private:
    SwitchPosition position_ = SwitchPosition::Low;
    bool isSet_ = false;
};
}  // namespace fx::controls
