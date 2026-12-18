#include <unity.h>

void runAudioBlockTests();
void runBenchCasesTests();
void runBenchSignalTests();
void runBlockCyclesTests();
void runBypassDelayTests();
void runCodecSettingsTests();
void runConsoleCommandTests();
void runInputMeterTests();
void runSampleFormatTests();
void runMemoryPlanTests();
void runSelfCheckTests();

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    runAudioBlockTests();
    runBenchCasesTests();
    runBenchSignalTests();
    runBlockCyclesTests();
    runBypassDelayTests();
    runCodecSettingsTests();
    runConsoleCommandTests();
    runInputMeterTests();
    runSampleFormatTests();
    runMemoryPlanTests();
    runSelfCheckTests();
    return UNITY_END();
}
