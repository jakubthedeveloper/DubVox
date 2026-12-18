// Steady-sine measurements of the whole box with LEVEL and TONE in mind, shared by the panel tests of the wet path.
#pragma once

#include <cmath>
#include <cstddef>

#include "analyzers.h"
#include "audio_signal.h"
#include "fx_config.h"
#include "generators.h"
#include "panel/panel_state.h"
#include "render_target.h"
#include "targets.h"

namespace tone_measuring {

using fx::panel::PanelState;
using fx::test::Signal;

inline constexpr float KNOB_MIN = 0.0f;
inline constexpr float KNOB_MAX = 1.0f;
// Quiet enough that the output stays below the soft clip knee, so a level compared is a level of the filters alone.
inline constexpr float SINE_LEVEL = 0.1f;
inline constexpr float FADE_IN_SECONDS = 0.1f;
inline constexpr float REPEATS_RUN_SECONDS = 2.0f;
// The plate is steady after this long (its longest decay is under 2 s).
inline constexpr float REVERB_SETTLE_SECONDS = 3.0f;
inline constexpr float MEASURED_SECONDS = 0.5f;
inline constexpr float VOICE_HZ = 220.0f;
// A loud voice, still under the soft clip knee (0.6) at the box's output.
inline constexpr float VOICE_LEVEL = 0.5f;
// Far above the corner (2 kHz at most) TONE has to leave the voice alone; the real ToneFilter changes 5 kHz by
// 0.1 dB at TONE 1, so 1.5 dB is a margin of 1.4 dB.
inline constexpr float HIGHS_MAX_CHANGE_DB = 1.5f;
inline constexpr float DB_PER_AMPLITUDE_DECADE = 20.0f;

inline size_t framesOf(float seconds) { return fx::test::framesFor(seconds); }

inline Signal steadySine(float seconds, float hz, float level) {
    const size_t frames = framesOf(seconds);
    const size_t fade = framesOf(FADE_IN_SECONDS);
    return fx::test::sineBurst(frames, hz, level, 0, frames + fade, fade);
}

inline Signal play(const Signal& input, const PanelState& panel) {
    fx::test::BoxTarget box{fx::effects::TapeCharacter::none()};
    return fx::test::processInBlocks(box, input, panel);
}

inline float lastRms(const Signal& signal) {
    const size_t frames = framesOf(MEASURED_SECONDS);
    return fx::test::rms(fx::test::slice(signal, signal.size() - frames, frames));
}

inline float dbOf(float amplitudeRatio) { return DB_PER_AMPLITUDE_DECADE * std::log10(amplitudeRatio); }

// Only the repeats reach the output: SEND full, the shortest TIME, LEVEL full, no reverb.
inline PanelState repeatsOnly(float tone) {
    PanelState panel;
    panel.send = KNOB_MAX;
    panel.time = KNOB_MAX;  // the shortest delay: TIME is a speed
    panel.level = KNOB_MAX;
    panel.tone = tone;
    return panel;
}

// Only the reverb reaches the output: no SEND, so no repeats, and SPACE full unless given.
inline PanelState reverbOnly(float tone, float space = KNOB_MAX) {
    PanelState panel;
    panel.send = KNOB_MIN;
    panel.space = space;
    panel.tone = tone;
    return panel;
}

inline float repeatLevelAt(float hz, float tone) {
    return lastRms(play(steadySine(REPEATS_RUN_SECONDS, hz, SINE_LEVEL), repeatsOnly(tone)));
}

inline float reverbLevelAt(float hz, float tone) {
    return lastRms(play(steadySine(REVERB_SETTLE_SECONDS + MEASURED_SECONDS, hz, SINE_LEVEL), reverbOnly(tone)));
}

}  // namespace tone_measuring
