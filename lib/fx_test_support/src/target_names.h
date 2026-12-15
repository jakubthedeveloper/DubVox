#pragma once

namespace fx::test {
// The name of the target that passes the input through.
inline constexpr const char* BYPASS_TARGET_NAME = "bypass";
// The name of the target that plays the input through the FX core, with the configured tape character.
inline constexpr const char* BOX_TARGET_NAME = "box";
// The FX core without the tape character (TapeCharacter::none()): the repeats as exact copies, to hear what the
// character does beside `box`.
inline constexpr const char* BOX_PLAIN_TARGET_NAME = "box-plain";
}  // namespace fx::test
