#pragma once
#include <cstddef>

#include "dsp/delay_line.h"
#include "dsp/one_pole_highpass.h"
#include "dsp/one_pole_lowpass.h"
#include "dsp/smoother.h"

namespace fx::effects {
// The delay of the box, everything of it in one place: the send (smoothed gain, then a high-pass that cuts the low
// end), the feedback loop (the line, a low-pass and a high-pass that only cut, the smoothed loop gain and a soft clip
// that bounds the level), and LEVEL (smoothed) on the repeats, outside the loop. The first repeat is the sent voice;
// each later one has been once more through the loop filters, so it is darker and thinner.
// Each setting takes effect at once the first time it is set (a new box starts at its first panel), then glides.
// Memory of fewer than two frames could only give a delay of 0, that is direct sound, so it counts as no memory and
// the delay gives silence.
class TapeDelay {
 public:
    // The shortest delay: 0 frames would be direct sound, and the box is wet only.
    static constexpr size_t SHORTEST_DELAY_FRAMES = 1;

    TapeDelay(float* memory, size_t frames);
    TapeDelay(const TapeDelay&) = delete;
    TapeDelay& operator=(const TapeDelay&) = delete;

    // Each once per block. Separate setters, so each states its own range and T9b changes setDelayMs alone.

    // Rounded to whole frames, then kept between SHORTEST_DELAY_FRAMES and the longest delay the memory holds.
    // A time that rounds to 0 frames, a negative time or NaN gives the shortest delay. Takes effect in a step (T9b
    // makes it the target of the tape glide).
    void setDelayMs(float delayMs);
    // The gain of the voice into the delay (SEND and the pedal), smoothed over SEND_SMOOTHING_MS. Kept between 0 and
    // 1; negative and NaN give 0.
    void setSendGain(float sendGain);
    // The loop gain, smoothed over FEEDBACK_SMOOTHING_MS. Kept between 0 and CHAOS_FEEDBACK_MAX; negative and NaN give
    // 0. Below 1 the repeats die out; above it the loop self-oscillates under the loop clip ceiling.
    void setFeedback(float loopGain);
    // The gain of the repeats, smoothed over LEVEL_SMOOTHING_MS. Kept between 0 and DELAY_LEVEL_MAX; negative and NaN
    // give 0.
    void setLevel(float level);

    // One sample of voice in, one sample of repeats out.
    float process(float voice);

 private:
    float loopInput(float voice, float repeat);
    float sent(float voice);
    float repeatAt(size_t delayFrames) const;
    float fedBack(float repeat);
    float atLevel(float repeat);

    fx::dsp::DelayLine line_;
    // The delay in frames; T9b turns it into a value glided per sample.
    size_t delayFrames_ = SHORTEST_DELAY_FRAMES;
    fx::dsp::Smoother sendGain_;
    fx::dsp::OnePoleHighpass sendHighpass_;
    fx::dsp::OnePoleLowpass loopLowpass_;
    fx::dsp::OnePoleHighpass loopHighpass_;
    fx::dsp::Smoother feedback_;
    fx::dsp::Smoother level_;
};
}  // namespace fx::effects
