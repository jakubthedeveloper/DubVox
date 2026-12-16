#include "controls/switch_decoder.h"

#include "fx_config.h"

namespace fx::controls {
namespace {
constexpr int MIDDLE_CODE = 128;
}

SwitchPosition SwitchDecoder::next(uint8_t code) {
    if (!isSet_) {
        position_ = code > MIDDLE_CODE ? SwitchPosition::High : SwitchPosition::Low;
        isSet_ = true;
    } else if (code > SWITCH_HIGH_ABOVE_CODE) {
        position_ = SwitchPosition::High;
    } else if (code < SWITCH_LOW_BELOW_CODE) {
        position_ = SwitchPosition::Low;
    }
    return position_;
}
}  // namespace fx::controls
