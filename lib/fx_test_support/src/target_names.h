#pragma once

namespace fx::test {
// The name of the target that passes the input through.
inline constexpr const char* BYPASS_TARGET_NAME = "bypass";
// The name of the target that plays the input through the FX core, with the configured tape character.
inline constexpr const char* BOX_TARGET_NAME = "box";
// The FX core without the tape character (TapeCharacter::none()): the repeats as exact copies, to hear what the
// character does beside `box`. It has the configured loop low-pass corner too (DELAY_LOOP_LOWPASS_HZ, not the T9b
// 6000 Hz), so the two differ only in the wobble and the saturation.
inline constexpr const char* BOX_PLAIN_TARGET_NAME = "box-plain";
// The box with the configured tape character, its delay line read with the linear or the cubic Hermite interpolation
// (T10), to choose between them by ear. `box` follows DELAY_INTERPOLATION, so it equals one of the two.
inline constexpr const char* BOX_LINEAR_TARGET_NAME = "box-linear";
inline constexpr const char* BOX_HERMITE_TARGET_NAME = "box-hermite";
}  // namespace fx::test
