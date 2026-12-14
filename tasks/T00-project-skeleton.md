# T00 - Project skeleton

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, and always `fx-architect`
- **Level:** 3 technical details (project setup, no audio code)
- **Branch:** `firmware/fx-core-skeleton`
- **Base:** `8aeb168`

## Goal

After this task the repository is a PlatformIO project with two environments: `native`, where the tests run on the PC, and `esp32dev`, which builds the firmware for the ESP32 board. The folders for the hardware-free FX core, the test support library and one test suite per level exist, each suite has one trivial passing test, and a GitHub Actions job runs the native tests on every push and pull request. Nothing that makes sound exists yet.

## Specification

VocalFxBox is an effects box for voice and melodica (delay, filter, reverb) built on an ESP32 audio board. Its firmware has a hardware-free **FX core**: the whole wet signal path written in plain C++17, so it can be built and tested on a PC. Hardware drivers come in later stages and are not part of this task.

The core is organised in three levels of abstraction. Each level has a source folder and a test suite:

| Level | Source folder | Test suite | Will hold (later tasks) |
|---|---|---|---|
| 1. Panel | `lib/fx_core/src/panel/` | `test/test_panel/` | what each panel control means musically |
| 2. Effects and routing | `lib/fx_core/src/effects/` | `test/test_effects/` | the delay, filter, reverb and how they are connected |
| 3. Technical details, audio | `lib/fx_core/src/dsp/` | `test/test_dsp/` | DSP building blocks: delay line, filters, soft clip |
| 3. Technical details, controls | `lib/fx_core/src/controls/` | `test/test_controls/` | knob conditioning and the handoff between the two CPU cores |

Two more pieces sit next to the core:

- `lib/fx_core/src/fx_config.h`: the single file that will hold every tuning constant of the core. Each constant lives in a namespace per area, has its unit in its name (for example `SAMPLE_RATE_HZ`) and a `static_assert` on its valid range.
- `lib/fx_test_support/`: a library used only by the tests (signal generators, analyzers, WAV and SVG writers come in task T1). It may use the C++ standard library freely (files, `std::vector`), because it never runs on the device. It must not be built for `esp32dev`. Its suite is `test/test_support/`.

Pictures and sound files the tests write for a person to look at go to `test/artifacts/`, which git ignores. The test support library owns the location of that folder.

Facts about the build:

- Language: C++17 for the core and the tests, in both environments.
- The audio format of the device is mono, 44.1 kHz. That is the only constant this task adds: `SAMPLE_RATE_HZ = 44100` in an `audio` area of `fx_config.h`.
- The core is hardware-free: no Arduino, ESP-IDF or driver headers under `lib/fx_core/`.
- `esp32dev` environment: `platform = https://github.com/pioarduino/platform-espressif32/releases/download/55.03.39/platform-espressif32.zip` (pioarduino platform-espressif32 55.3.39: Arduino-ESP32 3.3.9, ESP-IDF v5.5.4, GCC 14.2; this is the platform the RudeBox firmware was built with and tested on the board, and the RudeBox drivers this project will reuse rely on it), `board = esp32dev`, `framework = arduino`. This toolchain compiles C++ as `-std=gnu++2b` (and `-std=gnu++2a` in places) by default, so the environment removes both flags (`build_unflags`) and sets `-std=gnu++17`. It ignores `fx_test_support` (`lib_ignore`). Its firmware entry point is `src/main.cpp`: an Arduino sketch with empty `setup()` and `loop()` that includes `fx_config.h`, so that building `esp32dev` compiles the core. `[platformio] default_envs = esp32dev`.
- `native` environment: `platform = native`, `test_framework = unity`, `-std=gnu++17` and warnings on (`-Wall -Wextra -Werror -Wdouble-promotion`). On the ESP32, `float` arithmetic runs on the hardware FPU while `double` arithmetic is a slow software call, so the core computes in `float`; `-Wdouble-promotion` makes the native build (the one CI runs) catch accidental `double` math. Where test support code wants `double`, it casts explicitly. The native tests do not build `src/` (leave `test_build_src` at its default, off), because `src/main.cpp` is Arduino code.
- PlatformIO runs every folder `test/test_*` as its own suite. Each suite needs a `main()` that calls `UNITY_BEGIN()`, `RUN_TEST(...)` for each test and returns `UNITY_END()`, plus empty `setUp()` and `tearDown()`. The working directory during `pio test` is the project root.
- Git does not track empty folders. Each source folder that has no code yet (`panel/`, `effects/`, `dsp/`, `controls/`) gets a `README.md` of one or two lines that names its level and what will live there, taken from the table above.
- CI: a GitHub Actions workflow on `push` and `pull_request`, on `ubuntu-latest`, that checks out the code, sets up Python, installs PlatformIO 6.1.19 with pip, caches `~/.platformio` and `~/.cache/pip`, and runs `pio test -e native`. It does not build `esp32dev` (that needs the ESP32 toolchain download and is checked locally).

Project rules that apply here: everything is in English; in Markdown, each paragraph and list item is one source line; state never lives in globals (constants are fine).

## Interfaces

No code exists yet. New:

```cpp
// lib/fx_core/src/fx_config.h
#pragma once

static_assert(__cplusplus >= 201703L, "The FX core needs C++17");

namespace fx::audio {
inline constexpr int SAMPLE_RATE_HZ = 44100;
static_assert(SAMPLE_RATE_HZ >= 22050 && SAMPLE_RATE_HZ <= 96000, "...");
}  // namespace fx::audio
```

```cpp
// lib/fx_test_support/src/test_artifacts.h
#pragma once
#include <string>

namespace fx::test {
// The folder where tests write files for a person to look at or listen to.
// Creates it when it is missing and returns its path, "test/artifacts".
std::string artifactsDirectory();
}  // namespace fx::test
```

The `__cplusplus` check makes every environment that compiles the core fail unless it compiles as C++17 or later.

## Files

- **Read:** `CODING_STANDARDS.md`, `.gitignore`
- **Create or change:**
  - `platformio.ini`
  - `src/main.cpp`
  - `lib/fx_core/src/fx_config.h`
  - `lib/fx_core/src/panel/README.md`, `lib/fx_core/src/effects/README.md`, `lib/fx_core/src/dsp/README.md`, `lib/fx_core/src/controls/README.md`
  - `lib/fx_test_support/src/test_artifacts.h`, `lib/fx_test_support/src/test_artifacts.cpp`
  - `test/test_panel/test_main.cpp`, `test/test_effects/test_main.cpp`, `test/test_dsp/test_main.cpp`, `test/test_controls/test_main.cpp`, `test/test_support/test_main.cpp`
  - `.github/workflows/native-tests.yml`
  - `.gitignore` (add `test/artifacts/`)
  - `CODING_STANDARDS.md` (only if it no longer matches the folders, see criterion 8)

## Configuration

- `fx::audio::SAMPLE_RATE_HZ = 44100`, hertz, valid range 22050..96000.

## Acceptance criteria

1. `pio test -e native` runs five suites, `test_panel`, `test_effects`, `test_dsp`, `test_controls` and `test_support`, and all of them pass.
2. Each of the four level suites has one test that includes `fx_config.h` and checks that `fx::audio::SAMPLE_RATE_HZ` is positive, so the suite proves it can see the core. For these trivial tests the red step is a deliberately wrong assertion run once; say so in the report.
3. `test_support` has a test that removes `test/artifacts/` if present, calls `fx::test::artifactsDirectory()`, and checks that the returned path is `test/artifacts` and that the folder now exists. It goes red before `artifactsDirectory()` is implemented.
4. `pio run -e esp32dev` builds on the pinned pioarduino platform, and the build compiles `src/main.cpp` with `fx_config.h` included, with `-std=gnu++17` as the only `-std` flag on its command line (check with `pio run -e esp32dev -v`). `fx_config.h` asserts `__cplusplus >= 201703L`.
5. `fx_test_support` is not part of the `esp32dev` build, and no file under `lib/fx_core/` includes an Arduino, ESP-IDF or driver header.
6. The native build has no warnings with `-Wall -Wextra -Werror -Wdouble-promotion`.
7. The workflow `.github/workflows/native-tests.yml` runs `pio test -e native` on push and pull request, with PlatformIO 6.1.19 and the cache described above. It is valid YAML (check it with Python's `yaml.safe_load` if available). Whether it passes on GitHub is checked by the orchestrator after a push, not by you.
8. `CODING_STANDARDS.md` matches the folders that now exist. In particular, its table and test paragraph mention only the four level suites today; add one line saying that `lib/fx_test_support/` and `test/test_support/` hold the test tools and their own tests. Change nothing else in that file.
9. `test/artifacts/` is ignored by git.

## Sound guide

none

## Out of scope

- Signal generators, analyzers, WAV and SVG writers (task T1).
- Any class of the core (`PanelState`, `VocalFxBox`, effects, DSP blocks): later tasks.
- Hardware drivers, the I2S setup, task setup on the two CPU cores.
- Building `esp32dev` in CI.
- Committing, pushing, or opening a pull request.

## Log

### Round 1

- **Implementer:** BLOCKED on criterion 4 only. The `esp32dev` build compiled `src/main.cpp` as C++17, then failed making `bootloader.bin`: the freshly installed PlatformIO package `tool-esptoolpy` was missing its Python dependencies (`intelhex`). The orchestrator reran that package's own `package-postinstall.py` on the host, which installed its pinned dependencies into the package folder; the build then succeeded. No project file changed for this.
- **Tests:** `pio test -e native` 5/5 passed; `pio run -e esp32dev` ok.
- **fx-code-reviewer:** APPROVE. M1 (the four level suites share one test name), M2 (red steps not visible in the files). M2 dropped: the implementer's report lists the red step and its failure message for criteria 2 and 3.
- **fx-spec-reviewer:** APPROVE. M1 (red step of the level suites), dropped for the same reason as code-review M2.
- **fx-architect:** CHANGES_REQUESTED. A1 blocking: the brief's premise is wrong. RudeBox's hardware-tested firmware is built with pioarduino platform-espressif32 55.3.39 (Arduino-ESP32 3.3.9, ESP-IDF v5.5.4, GCC 14.2), confirmed by the orchestrator from the strings in RudeBox's `firmware.elf` of 2026-11-03 and the platform's `.piopm`; nothing in RudeBox uses `espressif32@7.0.1`. A2 minor: add `static_assert(__cplusplus >= 201703L)` to `fx_config.h`. A3 minor, brief change: add `-Wdouble-promotion` to the native flags. Brief changes 3 and 4 (include convention for T3, PSRAM flag for stage 2) are notes for later briefs. A1 and A3 go to Jakub.
- **Jakub's decision:** pin the pioarduino platform 55.3.39 (release URL checked, it resolves) and add `-Wdouble-promotion`. Brief updated: Specification (esp32dev and native lines), Interfaces (`__cplusplus` check, A2), criteria 4 and 6. Sent to the implementer as round 2.

### Round 2

- **Implementer:** DONE. Pinned the pioarduino 55.03.39 platform with `build_unflags = -std=gnu++2b -std=gnu++2a`, added `-Wdouble-promotion` to the native flags, added the `__cplusplus` check to `fx_config.h`, and renamed the four level tests per level (code-review M1 from round 1).
- **Tests:** `pio test -e native` 5/5 passed; `pio run -e esp32dev` ok on Espressif 32 55.3.39 (Arduino-ESP32 3.3.9, ESP-IDF v5.5.4).
- **fx-code-reviewer:** APPROVE, no findings.
- **fx-spec-reviewer:** APPROVE, no findings. It also built a clean copy and confirmed `-std=gnu++17` is the only `-std` flag on `src/main.cpp`.
- **fx-architect:** APPROVE, no findings. It confirmed that a C++11 build now fails on the `__cplusplus` check. Outside scope: two facts to add to `docs/platform/FACTS.md` (the RudeBox-tested platform, and float on the FPU versus double as a software call).


### Close

- Committed as `65b904b` on `firmware/fx-core-skeleton` and pushed with Jakub's go-ahead. CI run 49152357995 (`Native tests`) passed in 21 s, so the task is done: native tests pass locally and in CI, and `esp32dev` builds the core.
- After the run, GitHub warned that `checkout@v4`, `setup-python@v5` and `cache@v4` run on the deprecated Node.js 20. The workflow now uses `checkout@v7`, `setup-python@v7` and `cache@v6`, which run on Node.js 24.
