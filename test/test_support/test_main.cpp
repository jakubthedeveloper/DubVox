#include <unity.h>

#include <filesystem>
#include <string>

#include "test_artifacts.h"

void runSignalTests();
void runGeneratorTests();
void runAnalyzerTests();
void runClickDetectorTests();
void runWavFileTests();
void runWaveformSvgTests();
void runInstrumentTests();
void runScenarioTests();
void runRenderTests();
void runThroughputTests();
void runTailBoundsTests();

void setUp() {}
void tearDown() {}

void testArtifactsDirectoryIsCreatedWhenMissing() {
    const std::string expectedPath = "test/artifacts";
    std::filesystem::remove_all(expectedPath);

    const std::string path = fx::test::artifactsDirectory();

    TEST_ASSERT_EQUAL_STRING(expectedPath.c_str(), path.c_str());
    TEST_ASSERT_TRUE(std::filesystem::is_directory(expectedPath));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(testArtifactsDirectoryIsCreatedWhenMissing);
    runSignalTests();
    runGeneratorTests();
    runAnalyzerTests();
    runClickDetectorTests();
    runWavFileTests();
    runWaveformSvgTests();
    runInstrumentTests();
    runScenarioTests();
    runRenderTests();
    runThroughputTests();
    runTailBoundsTests();
    return UNITY_END();
}
