#pragma once

namespace fx::dsp {
// A one-pole low-pass in the topology-preserving-transform form: gain 1 at DC, -3 dB at the corner, and stable
// while the corner moves.
class OnePoleLowpass {
 public:
    // Once per block: computes tan here, not per sample. Kept between 0 and
    // HIGHEST_CORNER_PER_SAMPLE_RATE of the sample rate; NaN counts as 0.
    void setCornerHz(float hz);
    float process(float input);

 private:
    // g / (1 + g), g = tan(pi fc / fs).
    float gain_ = 0.0f;
    float state_ = 0.0f;
};
}  // namespace fx::dsp
