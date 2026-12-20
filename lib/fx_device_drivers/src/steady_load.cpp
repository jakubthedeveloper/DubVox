#include "steady_load.h"

#include <freertos/FreeRTOS.h>

#include <esp_attr.h>
#include <esp_freertos_hooks.h>

#include "device_config.h"

namespace fx::device {
namespace {
// Spins, then returns false, so the idle task calls this again instead of executing WAITI: the core never stops and
// the module's supply current stays steady. Spinning between returns also feeds the idle task's watchdog less often
// (see tasks/D09-steady-cpu-load.md). It does nothing else and never blocks.
// In IRAM for the sound, not for safety (no task runs while the flash cache is off: a flash write suspends both
// schedulers). Measured on the box (D09 round 2): the same loop in flash leaves the 689 Hz tone at -54.5 dBFS, in
// IRAM at -81.5 dBFS.
bool IRAM_ATTR keepAwake() {
    for (uint32_t i = 0; i < IDLE_SPIN_NOPS; ++i) __asm__ __volatile__("nop");
    return false;
}
}  // namespace

bool keepCoresAwake() {
    for (UBaseType_t core = 0; core < portNUM_PROCESSORS; ++core) {
        if (esp_register_freertos_idle_hook_for_cpu(keepAwake, core) != ESP_OK) return false;
    }
    return true;
}
}  // namespace fx::device
