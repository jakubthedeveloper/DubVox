#include "steady_load.h"

#include <esp_attr.h>
#include <esp_freertos_hooks.h>

namespace fx::device {
namespace {
// Returning false makes the idle task call this again at once instead of executing WAITI, so the core never stops
// and the module's supply current stays steady. It does nothing else and never blocks.
// IRAM_ATTR: the idle task may run while the flash cache is off (a flash write), when code in flash cannot execute.
// To be confirmed by the architect.
bool IRAM_ATTR keepAwake() { return false; }

constexpr unsigned CORES = 2;
}  // namespace

bool keepCoresAwake() {
    for (unsigned core = 0; core < CORES; ++core) {
        if (esp_register_freertos_idle_hook_for_cpu(keepAwake, core) != ESP_OK) return false;
    }
    return true;
}
}  // namespace fx::device
