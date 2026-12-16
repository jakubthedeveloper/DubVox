#pragma once
#include <unity.h>

#include <cstdarg>
#include <cstddef>
#include <cstdio>

// Failure messages with the measured values in them, for the Unity tests. Header only, like pending.h: the render and
// bench tools build this library without Unity.
namespace fx::test {
// Long enough for a sentence and a few numbers; longer messages are cut.
inline constexpr size_t FAILURE_MESSAGE_CHARS = 256;

// Fails the running test with a printf-formatted message.
__attribute__((format(printf, 1, 2))) inline void failWith(const char* format, ...) {
    char message[FAILURE_MESSAGE_CHARS];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(message, sizeof message, format, arguments);
    va_end(arguments);
    TEST_FAIL_MESSAGE(message);
}

// "<what>: <value>, limit <limit>".
inline void failWithLimit(const char* what, double value, double limit) {
    failWith("%s: %.9g, limit %.9g", what, value, limit);
}

// "<what> at frame <frame>: <value>, limit <limit>".
inline void failAtFrame(const char* what, size_t frame, double value, double limit) {
    failWith("%s at frame %zu: %.9g, limit %.9g", what, frame, value, limit);
}
}  // namespace fx::test
