#pragma once

namespace fx::test {
// The name of the target that passes the input through.
inline constexpr const char* BYPASS_TARGET_NAME = "bypass";
// The name of the target that plays the input through the FX core, with the configured tape character.
inline constexpr const char* BOX_TARGET_NAME = "box";

// T9c listening targets: the FX core with one tape character each, to compare the candidates by ear.
// No character: the T9b repeats, exact copies.
inline constexpr const char* BOX_PLAIN_TARGET_NAME = "box-plain";
// Wow, flutter and drift scaled up to TAPE_WOBBLE_MAX_DEPTH, to hear what the wobble does.
inline constexpr const char* BOX_WOW_STRONG_TARGET_NAME = "box-wow-strong";
// The hiss at the read head or in the loop, raised to HISS_LEVEL_MAX (about -50 dB) to be heard.
inline constexpr const char* BOX_HISS_HEAD_TARGET_NAME = "box-hiss-head";
inline constexpr const char* BOX_HISS_LOOP_TARGET_NAME = "box-hiss-loop";
// The cubic and the rational tanh loop saturation (box has the knee).
inline constexpr const char* BOX_SAT_CUBIC_TARGET_NAME = "box-sat-cubic";
inline constexpr const char* BOX_SAT_TANH_TARGET_NAME = "box-sat-tanh";
// A darker loop low-pass.
inline constexpr const char* BOX_DARK_4500_TARGET_NAME = "box-dark-4500";
inline constexpr const char* BOX_DARK_3500_TARGET_NAME = "box-dark-3500";
}  // namespace fx::test
