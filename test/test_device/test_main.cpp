#include <unity.h>

void runBenchCasesTests();
void runBenchSignalTests();
void runBlockCyclesTests();
void runMemoryPlanTests();
void runSelfCheckTests();

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    runBenchCasesTests();
    runBenchSignalTests();
    runBlockCyclesTests();
    runMemoryPlanTests();
    runSelfCheckTests();
    return UNITY_END();
}
