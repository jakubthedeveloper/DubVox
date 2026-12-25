#include <unity.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include "dsp/cubic_saturation.h"
#include "failure_messages.h"
#include "fx_config.h"

namespace {
using fx::dsp::CubicSaturation;

// The input, as a share of the ceiling, from which the cubic sits at the ceiling.
constexpr float CUBIC_SATURATES_FROM = 1.5f;
// The loop's ceiling and the largest a curve may have.
constexpr float CEILINGS[] = {fx::delay::DELAY_LOOP_SATURATION_CEILING, 1.0f};
constexpr size_t SWEEP_POINTS = 200001;
constexpr float SWEEP_END = 4.0f;
constexpr float INFINITY_F = std::numeric_limits<float>::infinity();
// Float rounding: a slope of 1 may show as up to two ulps of the ceiling between neighbours, and the curve may step
// back by one ulp where it flattens out at the ceiling.
constexpr double SLOPE_ULPS = 2.0;
constexpr double STEP_BACK_ULPS = 1.0;

// The reference points on the polynomial, as shares of the ceiling.
constexpr float CUBIC_REFERENCE_SHARES[] = {0.1f, 0.5f, 1.0f, 1.4f};
// The float curve against its formula in double: half an ulp for each of about six roundings, so a few ulps.
constexpr double REFERENCE_ULPS = 4.0;
// The cubic just below its flat point: c - y = 4 / (27 c^2) (1.5 c - x)^2 (x + 3 c), under 1e-13 one float step below
// 1.5 c; the float rounding of the polynomial there is a few ulps of c (a few 1e-7).
constexpr double JUST_BELOW_THE_FLAT_POINT_TOLERANCE = 1e-5;
// Near 0 the cubic is the identity: at |x| = 1e-3 c its own bend lowers the slope by under 1e-6, and the central
// difference over +-1e-4 c rounds by a few 1e-6.
constexpr float SMALL_SHARE = 1e-3f;
constexpr float SLOPE_STEP_SHARE = 1e-4f;
constexpr double SMALL_SLOPE_TOLERANCE = 1e-5;
// y = x - 4 / (27 c^2) x^3: the brief's formula.
constexpr double CUBIC_FOUR = 4.0;
constexpr double CUBIC_TWENTY_SEVEN = 27.0;

void failAt(float ceiling, const char* what, float x, double value) {
    fx::test::failWith("cubic, ceiling %.2f: %s at x = %.9g (%.9g)", static_cast<double>(ceiling), what,
                       static_cast<double>(x), value);
}

float sweepPoint(size_t i) {
    return -SWEEP_END + 2.0f * SWEEP_END * static_cast<float>(i) / static_cast<float>(SWEEP_POINTS - 1);
}

std::vector<float> inputs() {
    std::vector<float> points;
    for (size_t i = 0; i < SWEEP_POINTS; ++i) points.push_back(sweepPoint(i));
    for (float special : {0.0f, fx::audio::EXACT_ZERO_BELOW, INFINITY_F}) {
        points.push_back(special);
        points.push_back(-special);
    }
    return points;
}

double ulpOf(float value) {
    const float magnitude = std::fabs(value);
    return static_cast<double>(std::nextafter(magnitude, INFINITY_F) - magnitude);
}

template <typename Check>
void forEachCeilingAndInput(Check check) {
    for (float ceiling : CEILINGS) {
        const CubicSaturation curve(ceiling);
        for (float x : inputs()) check(curve, ceiling, x, curve.process(x));
    }
}

void testTheCubicIsOdd() {
    forEachCeilingAndInput([](const CubicSaturation& curve, float ceiling, float x, float y) {
        if (!(curve.process(-x) == -y)) failAt(ceiling, "not odd", x, static_cast<double>(y));
    });
}

void testTheCubicIsExactlyZeroAtZero() {
    for (float ceiling : CEILINGS)
        if (!(CubicSaturation(ceiling).process(0.0f) == 0.0f)) failAt(ceiling, "not 0", 0.0f, 0.0);
}

void testTheCubicNeverGoesAboveTheCeiling() {
    forEachCeilingAndInput([](const CubicSaturation&, float ceiling, float x, float y) {
        if (!(std::fabs(y) <= ceiling)) failAt(ceiling, "above the ceiling", x, static_cast<double>(y));
    });
}

void testTheCubicIsNeverAboveItsInputInMagnitude() {
    forEachCeilingAndInput([](const CubicSaturation&, float ceiling, float x, float y) {
        if (!(std::fabs(y) <= std::fabs(x))) failAt(ceiling, "above |x|", x, static_cast<double>(y));
    });
}

void testTheCubicSitsAtTheCeilingFromItsFlatPoint() {
    forEachCeilingAndInput([](const CubicSaturation&, float ceiling, float x, float y) {
        if (std::fabs(x) >= CUBIC_SATURATES_FROM * ceiling && !(std::fabs(y) == ceiling))
            failAt(ceiling, "not at the ceiling", x, static_cast<double>(y));
    });
}

void testInfinityGivesTheCeilingWithItsSign() {
    for (float ceiling : CEILINGS) {
        const CubicSaturation curve(ceiling);
        if (!(curve.process(INFINITY_F) == ceiling)) failAt(ceiling, "not the ceiling", INFINITY_F, 0.0);
        if (!(curve.process(-INFINITY_F) == -ceiling)) failAt(ceiling, "not -ceiling", -INFINITY_F, 0.0);
    }
}

void testNanGivesNan() {
    for (float ceiling : CEILINGS)
        if (!std::isnan(CubicSaturation(ceiling).process(std::numeric_limits<float>::quiet_NaN())))
            failAt(ceiling, "NaN does not give NaN", 0.0f, 0.0);
}

// The rise between neighbouring sweep points, in double.
template <typename Check>
void forEachNeighbourRise(Check check) {
    for (float ceiling : CEILINGS) {
        const CubicSaturation curve(ceiling);
        float before = sweepPoint(0);
        for (size_t i = 1; i < SWEEP_POINTS; ++i) {
            const float x = sweepPoint(i);
            const double rise = static_cast<double>(curve.process(x)) - static_cast<double>(curve.process(before));
            check(ceiling, x, rise, static_cast<double>(x) - static_cast<double>(before));
            before = x;
        }
    }
}

void testTheCubicRisesWithASlopeOfAtMostOne() {
    forEachNeighbourRise([](float ceiling, float x, double rise, double run) {
        if (rise > run + SLOPE_ULPS * ulpOf(ceiling)) failAt(ceiling, "slope above 1", x, rise / run);
    });
}

void testTheCubicNeverFallsByMoreThanAnUlpOfTheCeiling() {
    forEachNeighbourRise([](float ceiling, float x, double rise, double) {
        if (rise < -STEP_BACK_ULPS * ulpOf(ceiling)) failAt(ceiling, "falling", x, rise);
    });
}

// ---- The curve is the brief's formula, in double.

double cubicReference(double x, double c) { return x - CUBIC_FOUR / (CUBIC_TWENTY_SEVEN * c * c) * x * x * x; }

void testTheCubicIsItsPolynomialBelowTheFlatPoint() {
    for (float ceiling : CEILINGS)
        for (float share : CUBIC_REFERENCE_SHARES)
            for (float sign : {1.0f, -1.0f}) {
                const float x = sign * share * ceiling;
                const double expected = cubicReference(static_cast<double>(x), static_cast<double>(ceiling));
                const double y = static_cast<double>(CubicSaturation(ceiling).process(x));
                if (std::fabs(y - expected) > REFERENCE_ULPS * ulpOf(static_cast<float>(expected)))
                    failAt(ceiling, "off its formula", x, y - expected);
            }
}

void testJustBelowItsFlatPointTheCubicIsAtTheCeiling() {
    for (float ceiling : CEILINGS) {
        const float x = std::nextafter(CUBIC_SATURATES_FROM * ceiling, 0.0f);
        const double y = static_cast<double>(CubicSaturation(ceiling).process(x));
        if (std::fabs(y - static_cast<double>(ceiling)) > JUST_BELOW_THE_FLAT_POINT_TOLERANCE)
            failAt(ceiling, "not at the ceiling just below its flat point", x, y);
    }
}

void testNearZeroTheCubicHasASlopeOfOne() {
    for (float ceiling : CEILINGS) {
        const CubicSaturation curve(ceiling);
        for (float sign : {1.0f, -1.0f}) {
            const float x = sign * SMALL_SHARE * ceiling;
            const float step = SLOPE_STEP_SHARE * ceiling;
            const double rise =
                static_cast<double>(curve.process(x + step)) - static_cast<double>(curve.process(x - step));
            const double run = static_cast<double>(x + step) - static_cast<double>(x - step);
            if (std::fabs(rise / run - 1.0) > SMALL_SLOPE_TOLERANCE)
                failAt(ceiling, "slope not 1 near 0", x, rise / run);
        }
    }
}

// The device's curve is built at compile time from the configured ceiling: its coefficients cost nothing per sample.
constexpr CubicSaturation CONFIGURED_CURVE{fx::delay::DELAY_LOOP_SATURATION_CEILING};

void testACurveBuiltAtCompileTimeIsTheSameCurve() {
    const CubicSaturation built(fx::delay::DELAY_LOOP_SATURATION_CEILING);
    for (float x : inputs()) {
        const float y = CONFIGURED_CURVE.process(x);
        if (!(y == built.process(x)) && !(std::isnan(y) && std::isnan(built.process(x))))
            failAt(fx::delay::DELAY_LOOP_SATURATION_CEILING, "differs from the curve built at run time", x,
                   static_cast<double>(y));
    }
}
}  // namespace

void runCubicSaturationTests() {
    RUN_TEST(testTheCubicIsOdd);
    RUN_TEST(testTheCubicIsExactlyZeroAtZero);
    RUN_TEST(testTheCubicNeverGoesAboveTheCeiling);
    RUN_TEST(testTheCubicIsNeverAboveItsInputInMagnitude);
    RUN_TEST(testTheCubicSitsAtTheCeilingFromItsFlatPoint);
    RUN_TEST(testInfinityGivesTheCeilingWithItsSign);
    RUN_TEST(testNanGivesNan);
    RUN_TEST(testTheCubicRisesWithASlopeOfAtMostOne);
    RUN_TEST(testTheCubicNeverFallsByMoreThanAnUlpOfTheCeiling);
    RUN_TEST(testTheCubicIsItsPolynomialBelowTheFlatPoint);
    RUN_TEST(testJustBelowItsFlatPointTheCubicIsAtTheCeiling);
    RUN_TEST(testNearZeroTheCubicHasASlopeOfOne);
    RUN_TEST(testACurveBuiltAtCompileTimeIsTheSameCurve);
}
