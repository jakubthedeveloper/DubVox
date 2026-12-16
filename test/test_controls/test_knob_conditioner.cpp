#include <unity.h>

#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "controls/knob_conditioner.h"
#include "fx_config.h"
#include "knob_codes.h"

using fx::controls::KnobConditioner;
using namespace knob_model;

namespace {
// One code per scan: where RudeBox's follower jumps 2 codes.
constexpr float LARGEST_STEP_ON_A_SLOW_TURN = 1.0f / 255.0f;
constexpr float POSITION_TOLERANCE = 1e-6f;  // float rounding of the mapping
constexpr double ARRIVAL_WITHIN = 0.01;      // "within 1 %", the meaning of every smoothing time
constexpr double ARRIVAL_RELATIVE_TOLERANCE = 1e-4;  // float rounding of the smoothing share, on that 1 %
constexpr size_t SLOW_TURN_SCANS = 10 * SCANS_PER_SECOND;
constexpr int SEEDS_PER_DIRECTION = 100;
constexpr size_t RESTING_POSITIONS = 20;

// RudeBox: a change is applied only after it reaches 2 LSB, then the value jumps to the code.
class RudeBoxFollower {
 public:
    float next(uint8_t code) {
        if (std::abs(code - held_) >= 2) held_ = code;
        return static_cast<float>(held_) / TOP_CODE;
    }

 private:
    int held_ = 0;
};

float scanPosition(size_t scan, bool upwards) {
    double along = static_cast<double>(scan) / static_cast<double>(SLOW_TURN_SCANS - 1);
    return static_cast<float>(upwards ? along : 1.0 - along);
}

float finalOutputAfterHolding(KnobConditioner& knob, uint8_t code, size_t scans) {
    float output = 0.0f;
    for (size_t scan = 0; scan < scans; ++scan) output = knob.next(code);
    return output;
}

void assertNoWobble(double position, uint32_t seed) {
    KnobConditioner knob;
    NoisyReader reader(seed);
    float settled = 0.0f;
    for (size_t scan = 0; scan < 10 * SCANS_PER_SECOND; ++scan) {
        float output = knob.next(reader.read(position));
        if (scan == SCANS_PER_SECOND) settled = output;
        if (scan > SCANS_PER_SECOND) {
            char message[96];
            std::snprintf(message, sizeof message, "position %.4f scan %zu moved", position, scan);
            TEST_ASSERT_TRUE_MESSAGE(settled == output, message);
        }
    }
}

// The largest scan-to-scan step and whether it ever moved against the turn, for one slow turn.
struct TurnResult {
    float largestStep = 0.0f;
    bool movedAgainstTurn = false;
};

template <typename Follower, typename Reader>
TurnResult slowTurn(Follower& follower, Reader&& read, bool upwards) {
    TurnResult result;
    float previous = follower.next(read(scanPosition(0, upwards)));
    for (size_t scan = 1; scan < SLOW_TURN_SCANS; ++scan) {
        float output = follower.next(read(scanPosition(scan, upwards)));
        float step = upwards ? output - previous : previous - output;
        result.largestStep = std::max(result.largestStep, std::abs(output - previous));
        if (step < 0.0f) result.movedAgainstTurn = true;
        previous = output;
    }
    return result;
}

void assertSmoothTurn(const TurnResult& result) {
    TEST_ASSERT_TRUE(result.largestStep <= LARGEST_STEP_ON_A_SLOW_TURN);
    TEST_ASSERT_FALSE(result.movedAgainstTurn);
}
}  // namespace

void testKnobFirstCodeIsTakenAtOnce() {
    for (int code : {0, 1, 2, 100, 128, 253, 254, 255}) {
        KnobConditioner knob;
        TEST_ASSERT_FLOAT_WITHIN(POSITION_TOLERANCE, settledPosition(code), knob.next(static_cast<uint8_t>(code)));
    }
    KnobConditioner low;
    TEST_ASSERT_EQUAL_FLOAT(0.0f, low.next(0));
    KnobConditioner nearLow;
    TEST_ASSERT_EQUAL_FLOAT(0.0f, nearLow.next(1));
    KnobConditioner high;
    TEST_ASSERT_EQUAL_FLOAT(1.0f, high.next(255));
    KnobConditioner nearHigh;
    TEST_ASSERT_EQUAL_FLOAT(1.0f, nearHigh.next(254));
    KnobConditioner middle;
    TEST_ASSERT_FLOAT_WITHIN(POSITION_TOLERANCE, 127.0f / 253.0f, middle.next(128));
}

void testKnobAtRestWithNoiseDoesNotWobble() {
    for (size_t index = 0; index < RESTING_POSITIONS; ++index) {
        assertNoWobble(static_cast<double>(index) / (RESTING_POSITIONS - 1), 1000 + static_cast<uint32_t>(index));
    }
    for (int code : {1, 2, 253, 254}) assertNoWobble(code / 255.0, 2000 + static_cast<uint32_t>(code));
    assertNoWobble(100.5 / 255.0, 3000);  // half-way between two codes
}

void testKnobSlowTurnMovesInSmallStepsWithoutNoise() {
    for (bool upwards : {true, false}) {
        KnobConditioner knob;
        assertSmoothTurn(slowTurn(knob, [](float position) { return codeAt(position); }, upwards));
    }
}

void testKnobSlowTurnMovesInSmallStepsWithNoise() {
    for (bool upwards : {true, false}) {
        for (int seed = 0; seed < SEEDS_PER_DIRECTION; ++seed) {
            KnobConditioner knob;
            NoisyReader reader(static_cast<uint32_t>(seed));
            assertSmoothTurn(slowTurn(knob, [&](float position) { return reader.read(position); }, upwards));
        }
    }
}

void testKnobFastTurnArrivesWithinTheSmoothingTime() {
    struct Jump { uint8_t from, to; };
    for (Jump jump : {Jump{0, 255}, Jump{255, 0}, Jump{60, 190}, Jump{190, 60}}) {
        KnobConditioner knob;
        knob.next(jump.from);
        double start = settledPosition(jump.from);
        // The follower stops H codes short of the new code, on the side it came from.
        int targetCode = jump.to > jump.from ? jump.to - KNOB_HYSTERESIS_LSB : jump.to + KNOB_HYSTERESIS_LSB;
        double settled = settledPosition(targetCode);
        double change = std::abs(settled - start);
        float output = 0.0f;
        for (size_t scan = 1; scan <= SCANS_IN_SMOOTHING_TIME; ++scan) {
            output = knob.next(jump.to);
            double left = std::abs(settled - static_cast<double>(output));
            double reached = static_cast<double>(output);
            bool overshot = (settled > start) ? reached > settled : reached < settled;
            TEST_ASSERT_FALSE(overshot);
            if (scan == SCANS_IN_SMOOTHING_TIME / 2) TEST_ASSERT_TRUE(left > ARRIVAL_WITHIN * change);
            if (scan == SCANS_IN_SMOOTHING_TIME) {
                TEST_ASSERT_TRUE(left <= ARRIVAL_WITHIN * change * (1.0 + ARRIVAL_RELATIVE_TOLERANCE));
            }
        }
    }
}

void testKnobEndsReadExactlyZeroAndOne() {
    KnobConditioner knob;
    TEST_ASSERT_TRUE_MESSAGE(0.0f == finalOutputAfterHolding(knob, 0, 10 * SCANS_PER_SECOND), "code 0 is not 0");
    TEST_ASSERT_TRUE_MESSAGE(1.0f == finalOutputAfterHolding(knob, 255, 10 * SCANS_PER_SECOND), "code 255 is not 1");
    TEST_ASSERT_TRUE_MESSAGE(0.0f == finalOutputAfterHolding(knob, 0, 10 * SCANS_PER_SECOND), "back to 0 is not 0");
}

void testKnobOutputIsFiniteAndInRangeForAnyCodes() {
    KnobConditioner knob;
    std::mt19937 engine(7);
    for (int scan = 0; scan < 10000; ++scan) {
        float output = knob.next(static_cast<uint8_t>(engine() % 256));
        TEST_ASSERT_TRUE(std::isfinite(output));
        TEST_ASSERT_TRUE(output >= 0.0f && output <= 1.0f);
    }
}

void testRudeBoxThresholdWouldStepTooFarOnTheSameSlowTurn() {
    RudeBoxFollower rudeBox;
    TurnResult result = slowTurn(rudeBox, [](float position) { return codeAt(position); }, true);
    TEST_ASSERT_TRUE(result.largestStep > LARGEST_STEP_ON_A_SLOW_TURN);
}

void runKnobConditionerTests() {
    RUN_TEST(testKnobFirstCodeIsTakenAtOnce);
    RUN_TEST(testKnobAtRestWithNoiseDoesNotWobble);
    RUN_TEST(testKnobSlowTurnMovesInSmallStepsWithoutNoise);
    RUN_TEST(testKnobSlowTurnMovesInSmallStepsWithNoise);
    RUN_TEST(testKnobFastTurnArrivesWithinTheSmoothingTime);
    RUN_TEST(testKnobEndsReadExactlyZeroAndOne);
    RUN_TEST(testKnobOutputIsFiniteAndInRangeForAnyCodes);
    RUN_TEST(testRudeBoxThresholdWouldStepTooFarOnTheSameSlowTurn);
}
