#include <unity.h>

#include <cstring>

#include "fx_build.h"
#include "fx_hot.h"

#define TEXT_OF_(x) #x
#define TEXT_OF(x) TEXT_OF_(x)

void setUp() {}
void tearDown() {}

// The expected name is written out here from the compiler's own macros, not from a helper shared with fx_build.cpp.
const char* expectedNameOnThisBuild() {
#if defined(FX_HOT_IN_IRAM)
#if defined(__OPTIMIZE_SIZE__)
    return "Os-iram";
#elif defined(__OPTIMIZE__)
    return "O2-iram";
#else
    return "O0-iram";
#endif
#else
#if defined(__OPTIMIZE_SIZE__)
    return "Os";
#elif defined(__OPTIMIZE__)
    return "O2";
#else
    return "O0";
#endif
#endif
}

void test_build_name_follows_the_flags_of_this_build() {
    TEST_ASSERT_EQUAL_STRING(expectedNameOnThisBuild(), fx::buildName());
}

void test_build_name_on_the_host_is_the_unoptimised_one() {
    TEST_ASSERT_EQUAL_STRING("O0", fx::buildName());
}

void test_the_hot_marker_is_empty_on_the_host() {
    TEST_ASSERT_EQUAL_STRING("", TEXT_OF(FX_HOT));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_build_name_follows_the_flags_of_this_build);
    RUN_TEST(test_the_hot_marker_is_empty_on_the_host);
    RUN_TEST(test_build_name_on_the_host_is_the_unoptimised_one);
    return UNITY_END();
}
