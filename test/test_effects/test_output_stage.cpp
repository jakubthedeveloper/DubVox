#include <unity.h>

#include <initializer_list>

#include "dsp/soft_clip.h"
#include "effects/output_stage.h"
#include "fx_config.h"

namespace {
// Below the knee, at it, above it, and far above it, of either sign.
constexpr float QUIET = 0.1f;
constexpr float LOUD = 0.45f;
constexpr float VERY_LOUD = 2.0f;

void testTheOutputIsTheSoftClippedSumOfRepeatsAndReverb() {
    const fx::effects::OutputStage output;
    const fx::dsp::SoftClip clip{fx::output::OUTPUT_SOFT_CLIP_KNEE, fx::output::OUTPUT_CEILING};
    for (float repeats : {0.0f, QUIET, -LOUD, LOUD, VERY_LOUD}) {
        for (float reverb : {0.0f, -QUIET, LOUD, -VERY_LOUD}) {
            TEST_ASSERT_TRUE_MESSAGE(output.process(repeats, reverb) == clip.process(repeats + reverb),
                                     "not softClip(repeats + reverb)");
        }
    }
}
}  // namespace

void runOutputStageTests() {
    RUN_TEST(testTheOutputIsTheSoftClippedSumOfRepeatsAndReverb);
}
