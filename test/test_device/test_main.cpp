#include <unity.h>

void runMemoryPlanTests();
void runSelfCheckTests();

void setUp() {}
void tearDown() {}

int main() {
    UNITY_BEGIN();
    runMemoryPlanTests();
    runSelfCheckTests();
    return UNITY_END();
}
