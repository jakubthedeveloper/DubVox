# D09 - Steady CPU load against the hum on the codec output

A device task in the lighter device mode Jakub chose on 2026-12-18: one implementer, one reviewer, the relevant suite per round, a short rig test.

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-architect` only (the FreeRTOS idle hook on both cores, the watchdogs, the CPU budget of the audio core, the supply of the ESP32-A1S module)
- **Level:** device: a constant in `lib/fx_device/src/device_config.h`, a thin driver in `lib/fx_device_drivers/`, orchestration in `src/main.cpp`
- **Branch:** `firmware/steady-cpu-load`
- **Base:** `c7d8c7e` (`main`)

## Goal

The box no longer hums. Each of the ESP32's two cores keeps running when it has nothing to do, instead of stopping until the next interrupt, so the module's supply current stays steady and the codec output no longer carries a tone at the rate of the audio blocks and the control scans. A constant switches it off for comparison.

## Specification

### The fault (found on the box, 2026-12-20)

- With the box running, its output carries a hum: a tone at 689 Hz with its harmonics (1378, 2756, 3445 Hz ...) and a series at 100 Hz with its harmonics (200, 300, 500, 600, 900 Hz). 689 Hz is 44,100 Hz / 64 frames: one audio block. 100 Hz is one control scan every `CONTROL_SCAN_MS` = 10 ms.
- It is on the codec's headphone output itself, against that output's own ground: it is there with the analog board disconnected. The ES8388 codec sits inside the ESP32-A1S module, which has one 3.3 V supply pin for both. It disappears while the ESP32 is held in reset.
- Cause, as far as tested: when a core waits (the audio task waiting for the next I2S block, the control task waiting for its next scan), FreeRTOS runs that core's idle task, and the idle task stops the CPU with the WAITI instruction until the next interrupt. The supply current then rises at every block and every scan, and the codec's output drivers carry the change.
- **A trial proved the fix** (commit `a0094fc` on branch `firmware/headphone-both-channels`, not merged): a busy task at priority 1 on each core, with the idle watchdogs switched off. The hum was gone by ear. At full VOLUME on the mixer, against the same setup without the trial: the 100 Hz line −87.3 dBFS instead of −44.1 dBFS, the 689 Hz line −57.8 dBFS instead of −40.0 dBFS, all noise together −50.1 dBFS RMS instead of −37.0 dBFS RMS.
- The trial is not the shipped form: it switches the idle tasks' watchdogs off (a hung task would no longer be noticed) and starves the idle tasks (they also free the memory of deleted tasks, such as `loopTask`, which `setup()` deletes).

### The shipped form: an idle hook that keeps the idle task awake

ESP-IDF lets a program register a callback with a core's idle task (`esp_freertos_hooks.h`, in the Arduino-ESP32 3.x framework of this project):

```cpp
typedef bool (*esp_freertos_idle_cb_t)(void);
esp_err_t esp_register_freertos_idle_hook_for_cpu(esp_freertos_idle_cb_t new_idle_cb, UBaseType_t cpuid);
```

From the header: the callback "should return true if it should be called by the idle hook once per interrupt (or FreeRTOS tick), and return false if it should be called repeatedly as fast as possible by the idle hook", and it must never call anything that might block. A callback that returns `false` keeps the idle task from executing WAITI: the idle task loops, calling the callback again, and the core never stops. The idle task itself still runs, so its watchdog is fed and its housekeeping still happens. The registration returns `ESP_OK`, `ESP_ERR_NO_MEM` (no free slot on that core) or `ESP_ERR_INVALID_ARG` (a bad core).

- The callback spins `IDLE_SPIN_NOPS` `nop` instructions, then returns `false`. One callback, registered for core 0 and for core 1. **Decided by Jakub on 2026-12-20** from the round 1 recordings: a callback that returns at once left the 689 Hz line at −59.6 dBFS; one that first spins 1,000 nops took it to −82.1 dBFS, the line he found most annoying, while the 100 Hz line stayed at about −57 dBFS (−46.5 without the fix). Spinning between returns also feeds the task watchdog (on core 0) less often: every 13 to 20 µs instead of every pass.
- It is registered in `setup()` after the console task starts, the last step before `vTaskDelete(nullptr)`. If either registration fails, the firmware halts with `error idle hook` through the existing `haltWithError`, so a box that would hum does not run silently.
- The callback is in IRAM (`IRAM_ATTR`), for the sound and not for safety: no task runs while the flash cache is off. On the box, 689 Hz measured −81.5 dBFS with the callback in IRAM and −54.5 dBFS in flash (rounds 2 and 3). `tools/hot_code_check.sh` keeps it there for the `esp32dev` build. Cost, measured: the audio core's blocks take about 12 points of the deadline more, probably because both cores fetch from IRAM. Jakub chose this sound on 2026-12-20, knowing the cost; moving the plate to core 0 is to win the margin back (DEVICE_PLAN D10).
- Nothing else changes: no task is added, no watchdog is touched, the priorities, cores and stacks of the audio, control and console tasks stay as they are.

### The switch

- `STEADY_CPU_LOAD` (bool) in `device_config.h`, true. With it false, nothing is registered and the box behaves as on `main`: the rig test uses it for the A/B.
- The `ready ...` line the console prints after start gains `steady_load=1` or `steady_load=0` at its end, so a recording can be matched to the build. `tools/codec_check.py` reads only lines that start with `level `, so it is not disturbed.

### What it may cost (checked on the rig, not by tests)

- The audio core: the busy idle loop only runs when the audio task waits, so a block's own time should not change. Both cores share the flash and PSRAM cache bus, so a busy core 0 could slow core 1's cache misses. The console's `level ...` line shows `dropouts` and `block_cycles_max`; D6 measured the worst block at 94 % of the 348,299-cycle deadline in two minutes.
- The supply current of the box rises by a steady amount; Jakub measures it at the 9 V input with the switch on and off.

## Interfaces

Read: `src/main.cpp` (`setup()`, `haltWithError`), `lib/fx_device/src/device_config.h` (where the platform constants live; `diagnostics` namespace), `lib/fx_device_drivers/src/console.h` and `console.cpp` (`printReady`). Sketch; names may improve:

```cpp
// lib/fx_device/src/device_config.h, namespace fx::device
// Keeps each core's idle task from stopping the CPU between blocks and scans: the module's supply current then stays
// steady and the codec output carries no tone at the block rate (docs/analog/README.md, Hum).
inline constexpr bool STEADY_CPU_LOAD = true;
// How many nop instructions the idle callback spins before it returns: about 4 µs at 240 MHz.
inline constexpr uint32_t IDLE_SPIN_NOPS = 1000;

// lib/fx_device_drivers/src/steady_load.h  (driver)
// Registers the keep-awake idle callback on both cores; false if either registration fails.
bool keepCoresAwake();

// lib/fx_device_drivers/src/console.h
void printReady(HeapSnapshot heap);  // the line gains steady_load=<0|1>
```

## Files

- **Read:** `src/main.cpp`, `lib/fx_device/src/device_config.h`, `lib/fx_device_drivers/src/console.h`, `lib/fx_device_drivers/src/console.cpp`, `~/.platformio/packages/framework-arduinoespressif32-libs/esp32/include/esp_system/include/esp_freertos_hooks.h`, `CODING_STANDARDS.md`.
- **Create or change:** `tools/hot_code_check.sh`, `lib/fx_device/src/device_config.h`, `lib/fx_device_drivers/src/steady_load.h`, `lib/fx_device_drivers/src/steady_load.cpp`, `lib/fx_device_drivers/src/console.cpp`, `src/main.cpp`.

## Configuration

`STEADY_CPU_LOAD`, bool, `true`. No range.
`IDLE_SPIN_NOPS`, count of `nop` instructions, `1000`; valid 1 to 100,000 (a `static_assert`: at the upper end at least 1.25 ms between the watchdog feeds of core 0, far under its 5 s timeout).

## Acceptance criteria

1. With `STEADY_CPU_LOAD` true, `setup()` registers one idle callback for each core (`portNUM_PROCESSORS`) with `esp_register_freertos_idle_hook_for_cpu`; the callback spins `IDLE_SPIN_NOPS` nops, returns `false` and does nothing else.
2. If either registration does not return `ESP_OK`, the firmware prints `error idle hook` and halts.
3. With `STEADY_CPU_LOAD` false, no callback is registered.
4. No watchdog is disabled and no task is added: `disableCore0WDT`, `disableCore1WDT`, `esp_task_wdt_*` and `xTaskCreate*` do not appear in the change.
5. The `ready` line ends with `steady_load=1` or `steady_load=0`, matching the constant.
6. `pio test -e native -f test_device` passes and the `esp32dev` build succeeds.
7. Rig, smoke (Claude, serial): the box boots and prints `ready ... steady_load=1`. Over two minutes, and over five minutes while Jakub turns TIME end to end, it shows `dropouts=0`, `errors=0` and no watchdog reset. The worst block is recorded. Changed on 2026-12-20: the original limit of 3 points above the build without the fix cannot hold with the IRAM callback Jakub chose (rounds 2 and 3).
8. Rig, hum (Claude records the box output through the mixer over USB, with the mixer and the box's knobs as Jakub left them for his noise-*.wav recordings, VOLUME at full): against a recording of the same setup with `STEADY_CPU_LOAD` false, the 689 Hz line is at least 30 dB lower and the 100 Hz line at least 10 dB lower (changed by Jakub's choice, 2026-12-20).
9. `tools/hot_code_check.sh` fails the `esp32dev` build when the callback is not in IRAM (added 2026-12-20 from the architect's A5). Jakub notes the current at the 9 V input both ways, when he has time.

## Sound guide

None: it removes a fault, it adds nothing to play.

## Out of scope

- The trial's busy tasks and the `flat_load` environment: they stay on the unmerged trial branch.
- Driving both channels of the headphone jack (commit `52beeff` on the trial branch): it did not change the hum and is not part of this task.
- What is left of the 689 Hz line, probably the I2S DMA and PSRAM traffic at every block; a capacitor on the module's 3.3 V pin; the wet level and the 3.6 kΩ at SUM (docs/analog/README.md). These are hardware decisions for Jakub.
- D8's soak and digital checks.

## Log
### Round 1 (2026-12-20)

- Implementer (`fx-implementer`): DONE. `test_device` 108 passed, `esp32dev` builds. Commit `1fbc405`.
- `fx-architect`: CHANGES_REQUESTED.
  - A1, blocking: drop `IRAM_ATTR`, because no task runs while the flash cache is off and ESP-IDF's idle dispatcher is in flash too. Fix the comment.
  - A2, minor: use `portNUM_PROCESSORS` instead of `CORES = 2`.
  - A3, minor: the comment cites a Hum section that does not exist on this branch.
  - Verified in the ELF: the idle hook skips WAITI with no sdkconfig dependency, the watchdog and idle housekeeping keep working, and the risk to core 1's budget is low because each CPU has its own cache.
  - Added three facts to `docs/platform/FACTS.md`.
  - Brief change: `haltWithError` stops only loopTask, so after `error idle hook` the box plays on.
- Rig criterion 7: passed. Two minutes each way, `dropouts=0`, `errors=0`, no reset. Worst block 94.6 % of the deadline with the hook, 94.1 % without.
- Rig criterion 8: **failed at 100 Hz.** Recordings were made by Claude through the ZEDi-10 at Jakub's levels, VOLUME full.

  | Build | 100 Hz | 689 Hz | All |
  |---|---|---|---|
  | `STEADY_CPU_LOAD` false | −46.5 | −42.3 | −37.9 |
  | Idle hook (round 1) | −61.6 | −59.6 | −50.5 |
  | Idle hook that spins 1,000 nops before returning | −57.3 | −82.1 | −48.8 |
  | Trial: busy tasks on both cores, watchdogs off | −87.8 | −57.5 | −50.2 |

  Values are dBFS. A repeat of one build agreed within 0.5 dB.
  - Excluded as causes: driving both J2 channels (no change), a busy task on one core only with the hook on the other (both orders), and the spinning hook on core 1 only. Each left 100 Hz at about −61 dBFS.
  - Only busy tasks on both cores, with no idle task running anywhere, remove the 100 Hz line. Why is not known.
- Listening files at +25 dB, all at the same gain: `renders/hum-d9/` (git-ignored).
- Stopped for Jakub's decision on the method.

### Round 2 (2026-12-20)

- Jakub chose the spinning callback (1,000 nops) from the round 1 recordings: it best removes the 689 Hz tone, the most annoying one. The brief was updated in `d502cb4`, and criterion 8 changed to 689 Hz at least 30 dB lower and 100 Hz at least 10 dB lower.
- Implementer: DONE. The spin was added, and A1 (callback in flash), A2 and A3 were applied. `test_device` 108 passed, `esp32dev` builds. Commit `06e75da`.
- Rig, with the callback in flash:
  - 100 Hz at −57.0 dBFS, 689 Hz at −54.5 dBFS. Criterion 8 failed: 689 Hz is only 12 dB lower.
  - Smoke run: worst block 93.9 %, `dropouts=0`.
- The same code with `IRAM_ATTR` gave 689 Hz at −81.5 dBFS. The placement decides the tone.

### Round 3 (2026-12-20)

- `IRAM_ATTR` is back, with the measured reason in the comment. Commit `bf79b34`.
- `fx-architect`: APPROVE.
  - A1 to A3 are resolved.
  - A4, minor: the spin is a three-instruction loop, so at least 12.5 µs, not 4 µs.
  - A5, minor: no check keeps the callback in IRAM. `tools/hot_code_check.sh` does not cover `fx::device`.
  - Brief changes: the IRAM bullet, the watchdog figures, and a criterion 7 run on the spinning build.
  - Added one line to FACTS.md.
- Rig, round 3:
  - 689 Hz at −82.1 dBFS and 100 Hz at −57.3 dBFS. Criterion 8 passes: 689 Hz is 40 dB lower, 100 Hz 11 dB lower.
  - **Criterion 7 failed.** Worst block 105.1 % of the deadline, median 92.2 % against 80.0 % without the fix. Nine report periods were over 95 %, but there were no dropouts, thanks to the one block of slack.
  - Likely cause, not proven: core 0 fetches its spin loop from IRAM without pause, and core 1 runs its hot code from IRAM (D3a), so the two cores contend for IRAM.
- Experiment, not committed: the spin in IRAM on core 1 only, in flash on core 0.
  - 689 Hz at −68.2 dBFS (26 dB lower) and 100 Hz at −55.9 dBFS.
  - Worst block 94.3 %, median 80.4 %, the same as without the fix.
  - Neither variant meets both criteria 7 and 8.
- Listening files in `renders/hum-d9/` (git-ignored), all at +25 dB: `5-round3-iram-both-cores.wav` and `6-iram-core1-flash-core0.wav`.
- Stopped for Jakub's decision.

### Close (2026-12-20)

- Jakub chose the round 3 sound from `5-round3-iram-both-cores.wav` over the mixed variant (`6-iram-core1-flash-core0.wav`). He accepted the cost to the audio core.
- Tried and dropped: the core-0 callback in RTC fast memory (`RTC_IRAM_ATTR`). It left the audio core's timing unchanged (worst block 93.6 %, median 80.7 %), but 689 Hz stayed at −61.1 dBFS. The tone's drop seems to come with the IRAM fetches themselves.
- Criterion 7, round 3 build:
  - Two minutes: `dropouts=0`, `errors=0`, no reset. Worst block 105.1 %, median 92.2 %.
  - Five minutes while Jakub turned TIME end to end 78 times: `dropouts=0`, `errors=0`, and he heard no dropouts. Worst block 129.4 %, median 92.5 %; 35 of 595 report periods had a block over the deadline. The one block of slack absorbs it.
  - **The margin of the audio core is gone until the plate moves to core 0 (DEVICE_PLAN D11).**
- Criterion 8: 689 Hz −82.1 dBFS, 40 dB lower than without the fix. 100 Hz −57.3 dBFS, 11 dB lower.
- Criterion 9 and A5: `tools/hot_code_check.sh` now requires `keepAwake` in IRAM in the `esp32dev` build. A build without `IRAM_ATTR` fails the check (tried).
- A4: the comment on `IDLE_SPIN_NOPS` now says at least 12.5 µs. The brief takes the architect's other changes.
- `tools/check.sh`: native 836 passed, pending 157 passed, every build ok, hot code check ok.
- Not done: the 9 V current with and without the fix (Jakub, when he has time).
