#pragma once
#include <cstddef>

#include "audio_signal.h"

namespace fx::test {
// How far above the bound of a smooth signal a second difference has to be to count as a click.
inline constexpr float CLICK_RATIO_LIMIT = 3.0f;
// Second differences up to this size (-100 dBFS) are inaudible and never count.
inline constexpr float CLICK_MIN_STEP = 1e-5f;
// How a test chooses fMax: highest input tone * largest pitch ratio the effect can apply *
// CLICK_FMAX_PER_TONE. The headroom lets control changes that are smoothed properly but not
// perfectly pass, while a jump of 0.01 or a halved slope on a 0.5 sine at 100 Hz is still
// caught. Calibrated for a tone of 100 Hz or higher: there a one-pole gain change of 10 ms or
// more between non-zero gains passes. A one-pole fade starting from exact silence is flagged
// whatever its time constant (its slope kink at the start meets a local level near zero); a
// fade with no slope kink, such as two cascaded one-poles, passes. Keep fMax as low as the
// rule allows: the smallest step the detector flags grows with fMax squared.
inline constexpr float CLICK_FMAX_PER_TONE = 2.0f;
// The expected frequency is kept between this and Nyquist, so the bound stays defined.
inline constexpr float CLICK_LOWEST_EXPECTED_FREQUENCY_HZ = 1.0f;

struct ClickReport {
    bool found;
    size_t firstFrame;  // valid when found
    float worstRatio;   // over the frames whose step is above CLICK_MIN_STEP, 0 when none
};

// Finds steps and kinks in a signal whose frequencies are all at or below
// `highestExpectedFrequencyHz`. Assumes nothing before the first frame.
ClickReport detectClicks(const Signal& signal, float highestExpectedFrequencyHz);
}  // namespace fx::test
