#include <unity.h>

#include "fx_config.h"

void runDelayLineTests();
void runFramesTests();
void runSoftClipTests();
void runOnePoleLowpassTests();
void runAllpassTests();
void runModulatedAllpassTests();
void runFlushToZeroTests();
void runSmootherTests();
void runOnePoleHighpassTests();
void runTapePositionsTests();
void runLinearInterpolatorTests();
void runTapeMotorTests();
void runTapeReadHeadTests();
void runXorshiftNoiseTests();
void runQuadratureOscillatorTests();
void runTapeWobbleTests();
void runCubicSaturationTests();
void runSvfTests();
void runTwoStageSmootherTests();
void runLimiterTests();

void setUp() {}
void tearDown() {}

void testDspSuiteSeesCoreConfig() {
    TEST_ASSERT_TRUE(fx::audio::SAMPLE_RATE_HZ > 0);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(testDspSuiteSeesCoreConfig);
    runDelayLineTests();
    runFramesTests();
    runSoftClipTests();
    runOnePoleLowpassTests();
    runAllpassTests();
    runModulatedAllpassTests();
    runFlushToZeroTests();
    runSmootherTests();
    runOnePoleHighpassTests();
    runTapePositionsTests();
    runLinearInterpolatorTests();
    runTapeMotorTests();
    runTapeReadHeadTests();
    runXorshiftNoiseTests();
    runQuadratureOscillatorTests();
    runTapeWobbleTests();
    runCubicSaturationTests();
    runSvfTests();
    runTwoStageSmootherTests();
    runLimiterTests();
    return UNITY_END();
}
