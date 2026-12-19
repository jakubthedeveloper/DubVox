#include <unity.h>

void runAds7830Tests();
void runAudioBlockTests();
void runBenchCasesTests();
void runBenchSignalTests();
void runBlockCyclesTests();
void runBoxStageTests();
void runBypassDelayTests();
void runCodecSettingsTests();
void runConsoleCommandTests();
void runControlStepTests();
void runInputMeterTests();
void runSampleFormatTests();
void runMemoryPlanTests();
void runSelfCheckTests();

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    runAds7830Tests();
    runAudioBlockTests();
    runBenchCasesTests();
    runBenchSignalTests();
    runBlockCyclesTests();
    runBoxStageTests();
    runBypassDelayTests();
    runCodecSettingsTests();
    runConsoleCommandTests();
    runControlStepTests();
    runInputMeterTests();
    runSampleFormatTests();
    runMemoryPlanTests();
    runSelfCheckTests();
    return UNITY_END();
}
