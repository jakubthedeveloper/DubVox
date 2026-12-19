#pragma once

namespace fx::dsp {
// A second-order state variable filter in the topology-preserving-transform form, with a low-pass and a high-pass
// output: a Butterworth (Q = 1 / sqrt(2)), so neither output has a resonance peak and neither is above 1 at any
// frequency. -3 dB at the corner, 12 dB per octave in the stop band, stable and quiet while the corner moves.
class Svf {
 public:
    // Once per block: computes tan and the coefficients here, not per sample. Kept between 0 and
    // HIGHEST_CORNER_PER_SAMPLE_RATE of the sample rate; NaN counts as 0. At 0 Hz the low-pass holds its value and the
    // high-pass passes the input less the held states; a consumer keeps its corner above 0.
    void setCornerHz(float hz);
    // The same with another quality factor Q (the damping is 1 / Q): above 0.707 the high-pass has a resonance peak at
    // the corner. Q is kept between the Butterworth's and 10 (NaN counts as the Butterworth's), so the filter stays
    // stable.
    void setCornerHz(float hz, float q);
    // One sample in; both outputs are read after it.
    void process(float input);
    float lowpass() const;
    float highpass() const;

 private:
    void advanceStates(float ic1, float ic2);
    void setCoefficients(float g, float damping);

    // 1 / (1 + g (g + k)), g times that, g^2 times that; g = tan(pi fc / fs), k = 1 / Q.
    float a1_ = 1.0f;
    float a2_ = 0.0f;
    float a3_ = 0.0f;
    // k = 1 / Q of the coefficients above: the Butterworth's until a Q is given.
    float damping_ = 1.41421356237f;
    // The two trapezoidal integrators' states, flushed together (a silent tail ends in exact zeros), and each one on
    // its own below the normal range (no state stays a denormal).
    float ic1_ = 0.0f;
    float ic2_ = 0.0f;
    float lowpass_ = 0.0f;
    float highpass_ = 0.0f;
};
}  // namespace fx::dsp
