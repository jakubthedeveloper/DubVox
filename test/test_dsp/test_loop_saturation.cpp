#include <unity.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include "dsp/loop_saturation.h"
#include "failure_messages.h"
#include "fx_config.h"

namespace {
using Curve = float (*)(float, float);

struct NamedCurve {
    const char* name;
    Curve curve;
    // The input, as a share of the ceiling, from which the curve sits at the ceiling.
    float saturatesFromShareOfCeiling;
};

constexpr float CUBIC_SATURATES_FROM = 1.5f;
constexpr float RATIONAL_TANH_SATURATES_FROM = 3.0f;
const NamedCurve CUBIC = {"cubic", fx::dsp::cubicSaturation, CUBIC_SATURATES_FROM};
const NamedCurve RATIONAL_TANH = {"rational tanh", fx::dsp::rationalTanhSaturation, RATIONAL_TANH_SATURATES_FROM};
const NamedCurve CURVES[] = {CUBIC, RATIONAL_TANH};
// The loop's ceiling and the largest a curve may have.
constexpr float CEILINGS[] = {fx::delay::DELAY_LOOP_CLIP_CEILING, 1.0f};
constexpr size_t SWEEP_POINTS = 200001;
constexpr float SWEEP_END = 4.0f;
constexpr float INFINITY_F = std::numeric_limits<float>::infinity();
// Float rounding: a slope of 1 may show as up to two ulps of the ceiling between neighbours, and the curve may step
// back by one ulp where it flattens out at the ceiling.
constexpr double SLOPE_ULPS = 2.0;
constexpr double STEP_BACK_ULPS = 1.0;

// The reference points, as shares of the ceiling: the cubic's on its polynomial, the rational tanh's on both sides of
// the switch of its form at |u| = 1.5.
constexpr float CUBIC_REFERENCE_SHARES[] = {0.1f, 0.5f, 1.0f, 1.4f};
constexpr float RATIONAL_TANH_REFERENCE_SHARES[] = {0.5f, 1.0f, 2.0f, 2.9f};
// The float curves against their formulas in double: half an ulp for each of about six roundings, so a few ulps.
constexpr double REFERENCE_ULPS = 4.0;
// The cubic just below its flat point: c - y = 4 / (27 c^2) (1.5 c - x)^2 (x + 3 c), under 1e-13 one float step below
// 1.5 c; the float rounding of the polynomial there is a few ulps of c (a few 1e-7).
constexpr double JUST_BELOW_THE_FLAT_POINT_TOLERANCE = 1e-5;
// The rational tanh against c tanh(x / c): the approximant's largest error is 0.0235 c, near |u| = 1.57.
constexpr double TANH_APPROXIMATION_SHARE = 0.024;
// Near 0 both curves are the identity: at |x| = 1e-3 c their own bend lowers the slope by under 1e-6, and the central
// difference over +-1e-4 c rounds by a few 1e-6.
constexpr float SMALL_SHARE = 1e-3f;
constexpr float SLOPE_STEP_SHARE = 1e-4f;
constexpr double SMALL_SLOPE_TOLERANCE = 1e-5;
// y = x - 4 / (27 c^2) x^3 and c u (27 + u^2) / (27 + 9 u^2): the brief's formulas.
constexpr double CUBIC_FOUR = 4.0;
constexpr double PADE_CONSTANT = 27.0;
constexpr double PADE_SQUARE_WEIGHT = 9.0;

void failAt(const char* curve, float ceiling, const char* what, float x, double value) {
    fx::test::failWith("%s, ceiling %.2f: %s at x = %.9g (%.9g)", curve, static_cast<double>(ceiling), what,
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
void forEachCurveCeilingAndInput(Check check) {
    for (const NamedCurve& named : CURVES)
        for (float ceiling : CEILINGS)
            for (float x : inputs()) check(named, ceiling, x, named.curve(x, ceiling));
}

void testEachCurveIsOdd() {
    forEachCurveCeilingAndInput([](const NamedCurve& named, float ceiling, float x, float y) {
        if (!(named.curve(-x, ceiling) == -y)) failAt(named.name, ceiling, "not odd", x, static_cast<double>(y));
    });
}

void testEachCurveIsExactlyZeroAtZero() {
    for (const NamedCurve& named : CURVES)
        for (float ceiling : CEILINGS)
            if (!(named.curve(0.0f, ceiling) == 0.0f)) failAt(named.name, ceiling, "not 0", 0.0f, 0.0);
}

void testNoCurveGoesAboveTheCeiling() {
    forEachCurveCeilingAndInput([](const NamedCurve& named, float ceiling, float x, float y) {
        if (!(std::fabs(y) <= ceiling)) failAt(named.name, ceiling, "above the ceiling", x, static_cast<double>(y));
    });
}

void testNoCurveIsEverAboveItsInputInMagnitude() {
    forEachCurveCeilingAndInput([](const NamedCurve& named, float ceiling, float x, float y) {
        if (!(std::fabs(y) <= std::fabs(x))) failAt(named.name, ceiling, "above |x|", x, static_cast<double>(y));
    });
}

void testEachCurveSitsAtTheCeilingFromItsFlatPoint() {
    forEachCurveCeilingAndInput([](const NamedCurve& named, float ceiling, float x, float y) {
        const float saturatesFrom = named.saturatesFromShareOfCeiling * ceiling;
        if (std::fabs(x) >= saturatesFrom && !(std::fabs(y) == ceiling))
            failAt(named.name, ceiling, "not at the ceiling", x, static_cast<double>(y));
    });
}

void testInfinityGivesTheCeilingWithItsSign() {
    for (const NamedCurve& named : CURVES)
        for (float ceiling : CEILINGS) {
            if (!(named.curve(INFINITY_F, ceiling) == ceiling))
                failAt(named.name, ceiling, "not the ceiling", INFINITY_F, 0.0);
            if (!(named.curve(-INFINITY_F, ceiling) == -ceiling))
                failAt(named.name, ceiling, "not -ceiling", -INFINITY_F, 0.0);
        }
}

void testNanGivesNan() {
    for (const NamedCurve& named : CURVES)
        for (float ceiling : CEILINGS)
            if (!std::isnan(named.curve(std::numeric_limits<float>::quiet_NaN(), ceiling)))
                failAt(named.name, ceiling, "NaN does not give NaN", 0.0f, 0.0);
}

// The rise between neighbouring sweep points, in double.
template <typename Check>
void forEachNeighbourRise(Check check) {
    for (const NamedCurve& named : CURVES)
        for (float ceiling : CEILINGS) {
            float before = sweepPoint(0);
            for (size_t i = 1; i < SWEEP_POINTS; ++i) {
                const float x = sweepPoint(i);
                const double rise =
                    static_cast<double>(named.curve(x, ceiling)) - static_cast<double>(named.curve(before, ceiling));
                check(named, ceiling, x, rise, static_cast<double>(x) - static_cast<double>(before));
                before = x;
            }
        }
}

void testEachCurveRisesWithASlopeOfAtMostOne() {
    forEachNeighbourRise([](const NamedCurve& named, float ceiling, float x, double rise, double run) {
        if (rise > run + SLOPE_ULPS * ulpOf(ceiling)) failAt(named.name, ceiling, "slope above 1", x, rise / run);
    });
}

void testNoCurveFallsByMoreThanAnUlpOfTheCeiling() {
    forEachNeighbourRise([](const NamedCurve& named, float ceiling, float x, double rise, double) {
        if (rise < -STEP_BACK_ULPS * ulpOf(ceiling)) failAt(named.name, ceiling, "falling", x, rise);
    });
}

// ---- The curves are the brief's formulas, in double.

double cubicReference(double x, double c) { return x - CUBIC_FOUR / (PADE_CONSTANT * c * c) * x * x * x; }

double rationalTanhReference(double x, double c) {
    const double u = x / c;
    return c * u * (PADE_CONSTANT + u * u) / (PADE_CONSTANT + PADE_SQUARE_WEIGHT * u * u);
}

void assertOnTheFormula(const NamedCurve& named, float ceiling, float x, double expected) {
    const float y = named.curve(x, ceiling);
    const double off = std::fabs(static_cast<double>(y) - expected);
    if (off > REFERENCE_ULPS * ulpOf(static_cast<float>(expected)))
        failAt(named.name, ceiling, "off its formula", x, static_cast<double>(y) - expected);
}

void testTheCubicIsItsPolynomialBelowTheFlatPoint() {
    for (float ceiling : CEILINGS)
        for (float share : CUBIC_REFERENCE_SHARES)
            for (float sign : {1.0f, -1.0f}) {
                const float x = sign * share * ceiling;
                const double expected = cubicReference(static_cast<double>(x), static_cast<double>(ceiling));
                assertOnTheFormula(CUBIC, ceiling, x, expected);
            }
}

void testJustBelowItsFlatPointTheCubicIsAtTheCeiling() {
    for (float ceiling : CEILINGS) {
        const float x = std::nextafter(CUBIC_SATURATES_FROM * ceiling, 0.0f);
        const double y = static_cast<double>(fx::dsp::cubicSaturation(x, ceiling));
        if (std::fabs(y - static_cast<double>(ceiling)) > JUST_BELOW_THE_FLAT_POINT_TOLERANCE)
            failAt(CUBIC.name, ceiling, "not at the ceiling just below its flat point", x, y);
    }
}

void testTheRationalTanhIsItsRationalFunctionOnBothSidesOfItsFormSwitch() {
    for (float ceiling : CEILINGS)
        for (float share : RATIONAL_TANH_REFERENCE_SHARES)
            for (float sign : {1.0f, -1.0f}) {
                const float x = sign * share * ceiling;
                const double expected = rationalTanhReference(static_cast<double>(x), static_cast<double>(ceiling));
                assertOnTheFormula(RATIONAL_TANH, ceiling, x, expected);
            }
}

void testTheRationalTanhIsCloseToTanh() {
    for (float ceiling : CEILINGS)
        for (float share : RATIONAL_TANH_REFERENCE_SHARES) {
            const float x = share * ceiling;
            const double c = static_cast<double>(ceiling);
            const double tanh = c * std::tanh(static_cast<double>(x) / c);
            const double y = static_cast<double>(fx::dsp::rationalTanhSaturation(x, ceiling));
            if (std::fabs(y - tanh) > TANH_APPROXIMATION_SHARE * c)
                failAt(RATIONAL_TANH.name, ceiling, "far from c tanh(x / c)", x, y - tanh);
        }
}

void testNearZeroEachCurveHasASlopeOfOne() {
    for (const NamedCurve& named : CURVES)
        for (float ceiling : CEILINGS)
            for (float sign : {1.0f, -1.0f}) {
                const float x = sign * SMALL_SHARE * ceiling;
                const float step = SLOPE_STEP_SHARE * ceiling;
                const double rise = static_cast<double>(named.curve(x + step, ceiling)) -
                                    static_cast<double>(named.curve(x - step, ceiling));
                const double run = static_cast<double>(x + step) - static_cast<double>(x - step);
                if (std::fabs(rise / run - 1.0) > SMALL_SLOPE_TOLERANCE)
                    failAt(named.name, ceiling, "slope not 1 near 0", x, rise / run);
            }
}
}  // namespace

void runLoopSaturationTests() {
    RUN_TEST(testEachCurveIsOdd);
    RUN_TEST(testEachCurveIsExactlyZeroAtZero);
    RUN_TEST(testNoCurveGoesAboveTheCeiling);
    RUN_TEST(testNoCurveIsEverAboveItsInputInMagnitude);
    RUN_TEST(testEachCurveSitsAtTheCeilingFromItsFlatPoint);
    RUN_TEST(testInfinityGivesTheCeilingWithItsSign);
    RUN_TEST(testNanGivesNan);
    RUN_TEST(testEachCurveRisesWithASlopeOfAtMostOne);
    RUN_TEST(testNoCurveFallsByMoreThanAnUlpOfTheCeiling);
    RUN_TEST(testTheCubicIsItsPolynomialBelowTheFlatPoint);
    RUN_TEST(testJustBelowItsFlatPointTheCubicIsAtTheCeiling);
    RUN_TEST(testTheRationalTanhIsItsRationalFunctionOnBothSidesOfItsFormSwitch);
    RUN_TEST(testTheRationalTanhIsCloseToTanh);
    RUN_TEST(testNearZeroEachCurveHasASlopeOfOne);
}
