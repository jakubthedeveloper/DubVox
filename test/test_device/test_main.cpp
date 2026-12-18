#include <unity.h>

#include "device_config.h"

void runMemoryPlanTests();

void setUp() {}
void tearDown() {}

void testDeviceSuiteSeesDeviceConfig() {
    TEST_ASSERT_TRUE(fx::device::EXTERNAL_RAM_START < fx::device::INTERNAL_RAM_START);
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(testDeviceSuiteSeesDeviceConfig);
    runMemoryPlanTests();
    return UNITY_END();
}
