#pragma once

namespace fx::dsp {
// A sine of amplitude 1 without a transcendental function per sample: a point on the unit circle turned by a fixed
// angle each frame (cos and sin are computed once, when the rate is set), pulled back onto the circle now and then so
// its amplitude does not drift. Starts at phase 0; silent (0) until a rate is set.
class QuadratureOscillator {
 public:
    // Once, before the audio: the frequency of the sine. The phase goes on from where it is.
    void setRateHz(float hz);

    // One frame: the sine at this frame's phase, then the phase moves on.
    float next();

 private:
    void pullOntoTheCircle();

    // cos(w) - 1 and sin(w), w = 2 pi f / fs.
    float cosineMinusOne_ = 0.0f;
    float sine_ = 0.0f;
    // The point on the circle: the sine and the cosine of the phase. Fed back: flushed to exact 0.
    float x_ = 0.0f;
    float y_ = 1.0f;
    // Frames since the point was last pulled onto the circle: an integer.
    unsigned framesSincePull_ = 0;
};
}  // namespace fx::dsp
