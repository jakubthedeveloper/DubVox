#pragma once
#include <unity.h>

// FX_PENDING_UNTIL("T9") at the top of a test marks behaviour that the named task has yet to build. The test is
// skipped (Unity ignore, "pending until T9") unless FX_RUN_PENDING is defined, as it is in the `pending` environment,
// where the line does nothing and the test runs, failing until the task is done.
#ifdef FX_RUN_PENDING
#define FX_PENDING_UNTIL(task) ((void)0)
#else
#define FX_PENDING_UNTIL(task) TEST_IGNORE_MESSAGE("pending until " task)
#endif
