#pragma once
#include <cstddef>

namespace fx::dsp {
// A ring buffer of past samples over memory handed in from outside; it never allocates or frees.
// A null pointer or 0 frames is an empty line: nothing is cleared, `write` does nothing, `read` gives 0.
class DelayLine {
 public:
    // Clears the memory once, here: memory handed over (PSRAM on the device) may hold anything, even NaN.
    DelayLine(float* memory, size_t frames);
    DelayLine(const DelayLine&) = delete;
    DelayLine& operator=(const DelayLine&) = delete;

    // The frames a line needs to read back a delay of `longestDelayFrames`: the latest sample is one of them.
    static constexpr size_t framesToHold(size_t longestDelayFrames) { return longestDelayFrames + 1; }

    void write(float sample);

    // The sample written `delayFrames` writes before the latest; read(0) is the latest.
    // Not checked here: the caller keeps delayFrames <= longestDelay() (TapeDelay does, in setDelayMs).
    float read(size_t delayFrames) const;

    // For a feedback structure that must not include the current input: called before `write`, it gives the
    // sample that will be `delayFrames` old once the next sample is written (read(delayFrames - 1) now).
    // The delay is kept between 1 and longestDelay() (1 on a one-frame line); an empty line gives 0.
    float readBeforeWrite(size_t delayFrames) const;

    size_t frames() const;

    // The longest delay this line can read back, 0 for an empty line.
    size_t longestDelay() const;

 private:
    float* memory_;
    size_t frames_;
    // Where the latest sample is.
    size_t latest_ = 0;
};
}  // namespace fx::dsp
