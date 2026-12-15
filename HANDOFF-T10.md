# Handoff: T10 (delay building blocks), paused in round 2

Branch: `firmware/fx-core-delay` (draft PR #7). Authoritative description of the task:
`tasks/T10-delay-building-blocks.md` (brief, 24 acceptance criteria, Log with "Round 1").

## State at the pause

- Round 1 implemented. Reviewers: architect, DSP and code APPROVE; spec reviewer CHANGES (B1, M1-M3).
- Round 2 partly applied. `pio test -e native`: 524/524 passed.
- Done in round 2: per-state subnormal guard in `Svf` (`normalOrZero`), pair-flush exception in
  CODING_STANDARDS.md, `ramp` generator (+ test, used in test_hermite_interpolator.cpp),
  `NOT_AN_INTERPOLATION` constant, `#include <iterator>` in test_svf.cpp, svf.h 0 Hz comment,
  plan "Built" entry for T10 (FX_CORE_PLAN.md:221), scenario test reading
  `interpolation-time-glide.scenario` (test_render.cpp ~280).

## What remains to finish T10

1. Plan notes in FX_CORE_PLAN.md (not found by grep at the pause):
   - section 4.4: new memory numbers (`DELAY_MEMORY_FRAMES` 66,822; `SHORTEST_DELAY_FRAMES` 2;
     `FEWEST_USABLE_FRAMES` 4; `TapeDelay::OLDER_TAPS/NEWER_TAPS` = the larger of the two interpolators').
   - T13: a "(From T10: ...)" hand-over note about `Svf` (TPT Butterworth, k = sqrt(2), `tan` only in
     `setCornerHz`, pair flush of states).
   - section 4.5: note to run bench case `hermite` on the device (ESP32 cost is only estimated, <2 % of the audio core).
2. Comment cleanups: remove history comments ("it was ...") in test_tape_delay.cpp (~67, ~270) and the bench
   measurement comment in tape_delay.cpp (~143); add a comment on
   `testAfterTheTailAnImpulseGivesTheResponseOfANewFilter` (the exact-zero test guards the flush);
   state in a comment that the `Svf` constant-input denormal guard has no public-interface test.
3. M5: confirm the shortest-delay burst test (test_tape_delay.cpp ~1365) goes RED with a wrapping `newerBy`
   (mutate, run, revert).
4. Full checks (see environment notes): `pio test -e native`, `pio test -e pending -f test_panel`,
   `pio run -e render`, `pio run -e bench`, `tools/bench.sh --runs 3`,
   `tools/render-candidates.sh tools/render/examples/interpolation-time-glide.scenario`.
   Reference bench (this container, ns/frame): typical ~68, plain ~50, hermite ~68-71, loud ~90, silent ~65.
5. Re-review round 2 (fx-spec-reviewer at least; code, dsp, architect as needed). Append "Round 2" to the
   brief's Log. Run reviewers one at a time or sequentially for builds: never two pio builds in the same `.pio`.
6. Commit and push (always `git pull --rebase origin firmware/fx-core-delay` first).

## After that: Jakub's decision and the closing round

- Jakub listens to `box-linear` vs `box-hermite` renders (interpolation-time-glide scenario and
  tape-character-count scenario) and picks Linear or Hermite.
- Closing round: keep the winner, remove the other. If Hermite wins, `none()` moves to Hermite and BOTH golden
  checksums are re-recorded (`T9B_GOLDEN_CHECKSUMS`: gcc13/glibc2.39 locally; gcc15/glibc2.43 only from a CI run).
  If Linear wins, remove Hermite and the T10 numbers.
- Re-check the 4500 Hz loop low-pass with a real voice.
- Add a short "Interpolation" note with render commands to docs/guide/delay.md (commands only; never commit
  rendered example files).
- Jakub must build `esp32dev` and `pot_check` locally for T9b/T9c/T10 (not buildable in the cloud).

## Next plan items

T11 (control conditioning, no pedal) -> PR #7 out of draft (no FX_PENDING_UNTIL marks left), T12-T13 (TONE; Svf
consumer), T14-T15 reverb, T16, T17, T18 (expression pedal, last).

## Environment notes (cloud container, ephemeral)

- `source /home/user/pio-env.sh`; pio at `/home/user/pio-venv/bin/pio`.
- `export PLATFORMIO_BUILD_FLAGS="-Wno-dangling-pointer -Wno-error=dangling-pointer"` (GCC 13, pre-existing
  warning in lib/fx_test_support/src/wav_file.cpp).
- PlatformIO registry is blocked: copy Unity v2.6.1 into `.pio/libdeps/{native,render,bench}`.
- Rules: work only on jakubthedeveloper/DubVox; everything written to the repo is in English; branch commits are
  allowed, merges are Jakub's.
