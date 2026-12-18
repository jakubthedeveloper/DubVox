#include "fx_build.h"

namespace fx {

#if defined(FX_HOT_IN_IRAM)
#if defined(__OPTIMIZE_SIZE__)
const char* buildName() { return "Os-iram"; }
#elif defined(__OPTIMIZE__)
const char* buildName() { return "O2-iram"; }
#else
const char* buildName() { return "O0-iram"; }
#endif
#else
#if defined(__OPTIMIZE_SIZE__)
const char* buildName() { return "Os"; }
#elif defined(__OPTIMIZE__)
const char* buildName() { return "O2"; }
#else
const char* buildName() { return "O0"; }
#endif
#endif

}  // namespace fx
