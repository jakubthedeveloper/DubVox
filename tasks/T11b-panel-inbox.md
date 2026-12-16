# T11b - PanelInbox: the handoff between the control core and the audio core

- **Implementer:** `fx-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`, and `fx-architect` (the seam between the two CPU cores; memory ordering on the ESP32)
- **Level:** 3 technical details (controls)
- **Branch:** `firmware/fx-core-delay`
- **Base:** the commit named in the dispatch message (T11a is in)

## Goal

After this task the control core can hand the latest `PanelState` to the audio core, and the audio core can tell the control core that its output clipped, through one small object, `PanelInbox`, that neither side ever waits on. The audio core always gets a whole `PanelState`, never one half written. On the host the behaviour is proven with two threads; on the device the same object will sit between the two ESP32 cores (stage 3).

## Specification

**The device, briefly.** VocalFxBox runs on an ESP32 (two Xtensa LX6 cores at 240 MHz). One core runs only the audio: every audio block of 64 frames (1.45 ms) it takes the panel once, before processing the block (`VocalFxBox::setPanel`, then `process`). The other core, the control core, reads the panel every `CONTROL_SCAN_MS` (10 ms, from T11a) through I2C, turns the readings into a `PanelState` (`PanelReader`, T11a), and drives the clip LED. The audio core never touches I2C, so a slow or failed control read cannot cause a dropout; for the same reason the audio core must never wait for the control core: no lock, no mutex, no spinning until the other side has finished, no allocation, no system call.

**What crosses between the cores.**
- From the control core to the audio core: the latest `PanelState` (about 32 bytes: seven `float`s and the mode). Only the latest one matters: if the control core writes twice between two audio blocks, the audio core takes the second; if it does not write, the audio core takes the same one again. Before the first write, the audio core gets a default `PanelState` (all knobs 0, pedal unplugged, SONG): the box is silent then, because it is wet only and SEND and SPACE are 0.
- From the audio core to the control core: one clip flag. The audio core reports a clip at most once per block (the clip meter that decides when comes in T17); the control core asks once per scan whether any clip was reported since it last asked, and the answer clears the flag. A clip reported between two asks is never lost; several clips between two asks are one answer `true`.

**The design: a single-writer, single-reader slot, wait-free on both sides.** A `PanelState` is too large to write in one atomic step, so use one of these, whichever reads better:
- a triple buffer: three `PanelState` slots and one atomic index word; the writer fills its private slot, then swaps it in with one atomic exchange that also marks "new"; the reader, when it sees "new", swaps the fresh slot for its own private slot with one atomic exchange. Each side does a bounded number of steps: no loop of our own that waits for the other side. (On the ESP32 an atomic exchange is itself a hardware compare-and-swap loop that repeats only if the other core wrote the same word in between; that is fine, it is not waiting for the other side.)
- a sequence lock (seqlock) is **not** acceptable here: its reader retries while the writer is mid-write, so the audio core could spin.
The atomics are `std::atomic<uint32_t>`, the index and the clip flag each in its own word (always lock-free on the host. On `esp32dev` they are not: the platform builds with `-mdisable-hardware-atomics` because PSRAM is on, so loads and stores stay inline and the exchanges call ESP-IDF's `__atomic_exchange_4`, which runs the same S32C1I compare-and-swap loop for an object in internal RAM and takes a global spinlock for an object in PSRAM; see docs/platform/FACTS.md. So: no `static_assert` on `is_always_lock_free` in the code, do not unflag `-mdisable-hardware-atomics`, and say in the header comment and the controls README that the inbox is wait-free only in internal RAM). A `std::atomic<bool>` exchange on the ESP32 is a compare-and-swap on the whole 32-bit word around it, so do not use it. **Both index exchanges are `memory_order_acq_rel`**, not just release on the writer and acquire on the reader: the triple buffer recycles slots, so the writer's exchange hands it the slot the reader just gave up, and the reader's reads of that slot must happen before the writer writes into it again (release on the reader, acquire on the writer as well). Without it the code has a data race by the C++ memory model that no test can catch (x86 and the Xtensa `memw` hide it), so the reviewers check it in the code. The reader's "is there a new panel" check before its exchange may be a relaxed or acquire load. The clip flag: the audio core stores 1 with release, the control core takes it with `exchange(0, acq_rel)`.

Writer and reader are roles, not threads: exactly one context writes (the control core) and exactly one reads (the audio core). The object is not copyable or movable.

## Interfaces

Existing (read at the base):

```cpp
// lib/fx_core/src/panel/panel_state.h: struct PanelState (see T11a); a plain struct, trivially copyable.
// lib/fx_core/src/controls/panel_reader.h (T11a): PanelState PanelReader::next(const std::array<uint8_t, 8>&);
```

New (sketch):

```cpp
// lib/fx_core/src/controls/panel_inbox.h
namespace fx::controls {
class PanelInbox {
 public:
    // Control core.
    void post(const fx::panel::PanelState& panel);   // publishes the latest panel
    bool takeClip();                                  // true once if a clip was reported since the last call
    // Audio core, once per block.
    fx::panel::PanelState latest();                   // the latest published panel, or the default before any
    void reportClip();
};
}
```

Level rule: `controls` is level 3; `PanelInbox` may include `panel/panel_state.h` under the exception in CODING_STANDARDS.md ("Levels of abstraction") (the plain data type that crosses the hardware seam), and the standard library; nothing else from `panel/`, `effects` or `dsp`.

## Files

- **Read:** `lib/fx_core/src/panel/panel_state.h`, `lib/fx_core/src/controls/*` (T11a), `test/test_controls/*`, `platformio.ini`, `CODING_STANDARDS.md`.
- **Create or change:** `lib/fx_core/src/controls/panel_inbox.{h,cpp}`, `lib/fx_core/src/controls/README.md`, `test/test_controls/` (a new test file and `test_main.cpp`), `platformio.ini` only if the native test build needs `-pthread` for `std::thread` (say so in the report), `FX_CORE_PLAN.md` (the T11b "Built" line only).

## Configuration

None: the inbox has no tuning value.

## Acceptance criteria

Single thread (`test/test_controls`):
1. Before any `post`, `latest()` returns the default `PanelState` (compare every field).
2. `latest()` returns the last posted panel: after posting A then B, it returns B; called again with nothing new posted, it returns B again; after posting C, C.
3. `takeClip()` is false before any `reportClip()`, true once after one or more `reportClip()` calls, then false until the next report.

Two threads (writer and reader roles on `std::thread`, as the two cores). Unity's asserts jump out of the test with `longjmp`, so they must not run in a worker thread: the threads record their first failure and their counts, and the main thread asserts after `join`.
4. Never torn: the writer posts, as fast as it can, until it has done at least 1,000,000 posts and the reader has reported (through an atomic) at least 1,000 distinct counters, with a cap below 2^24 posts and a 10 s timeout, either of which fails the test (counters stay below 2^24, or neighbouring counters round to the same `float` and a torn panel goes unseen). Its panels have every field encoding the same counter (for example `send = time = ... = counter * a small step`, the mode from its lowest bit, each value exact in `float`); the reader, also as fast as it can, checks every panel it takes: all fields belong to one counter. The test fails with the first mixed panel.
5. Never older: the counters the reader sees never go down.
6. The reader takes fresh panels: the run of criterion 4 ends only when the reader has seen at least 1,000 distinct counters, and after both joins, `latest()` called on the main thread returns the writer's last counter.
7. No clip lost: the audio-side thread reports a clip at random moments (seeded) and counts its reports in windows between the control-side thread's takes, using a sequence of its own that the test controls (for example: the control side takes, then signals; the audio side reports k times, then signals; the control side takes again): whenever at least one report happened between two takes, the second take is true; with none, false. Keep it in lockstep: a free-running check of "reports between takes" would fail a correct inbox when the previous take already consumed a report.
8. Wait-free by construction: `latest()`, `post()`, `reportClip()` and `takeClip()` contain no loop of our own that waits for the other side, no lock and no allocation (a code-level fact for the reviewers; the compare-and-swap inside an atomic exchange is fine). A test on the host shows `is_always_lock_free` for each atomic type used (on `esp32dev` the exchanges go through ESP-IDF's libatomic, wait-free for an object in internal RAM, FACTS.md), and an allocation counter (copy the approach of `test_panel/test_allocation.cpp`, but as a `std::atomic<size_t>`, since this suite runs threads) sees no allocation around the four calls, measured on the main thread only (creating a `std::thread` allocates).

`tools/check.sh` passes (native and every build, `esp32dev` included).

## Sound guide

none.

## Out of scope

- The device's tasks pinned to the cores, the scan timer, the I2C reads, the LED driver: stage 3.
- When a clip counts as a clip and how long the LED stays on (150 ms): `ClipMeter`, T17.
- `VocalFxBox` and `WetChain`: unchanged; the device harness calls `setPanel(inbox.latest())` once per block.
- The pedal channel: T18.
- For stage 3 (notes, not this task): the inbox lives in internal RAM (a member or static object of the device harness), never in a heap block (blocks above 4096 bytes go to PSRAM), and at startup the harness checks `esp_ptr_internal(&inbox)` (esp_memory_utils.h) and stops with an error if it fails; never in a PSRAM allocation: each CPU has its own cache for external memory; no IRAM attribute; the device posts the first scan before the audio task starts, so the box takes its first panel at once (T7).

## Log

**Pre-check by `fx-architect` (2026-12-16):** applied: `memory_order_acq_rel` on both index exchanges (with the reason), `std::atomic<uint32_t>` for the index and the clip flag, the wording of "never waits" (the hardware compare-and-swap is fine), criteria 4 to 8 made deterministic (asserts on the main thread, counters below 2^24, run until 1 M posts and 1,000 counters with a cap and a timeout, lockstep clip test, an atomic allocation counter), stage 3 notes on internal RAM and the first post.

**Architect answer on `is_always_lock_free` (2026-12-16):** the implementer found it false on `esp32dev` (`-mdisable-hardware-atomics`, PSRAM is on); the pre-check claim was wrong and is corrected in docs/platform/FACTS.md. Option (b): keep the flag, accept ESP-IDF's libatomic (wait-free in internal RAM, a spinlock in PSRAM), drop the `static_assert`, document the internal RAM condition. Brief changed accordingly.

**Round 1 (2026-12-16), base aa61ef6, commit 55aaffa:** implementer BLOCKED once ([PLATFORM]: `is_always_lock_free` false on esp32dev), answered by the architect (see above), then DONE; `tools/check.sh` green (native 532/532, pending 88/88, all builds ok). `fx-spec-reviewer` APPROVE (M1, M2 minor), `fx-architect` APPROVE (A1, A2 minor, both applied by the orchestrator: plan wording "no loop of our own", PSRAM reason in header and README), `fx-code-reviewer` CHANGES_REQUESTED with one blocking finding B1 (FACTS.md and the brief outside the implementer file list): dropped, those are the orchestrator's and the architect's own edits and ship with the task. Its minor M1-M3 left open (namespace-level allocation counter as in test_panel, redundant initialiser, criterion numbers in test comments). Implementer mutation check: criteria 5 and 6 do not fail a single-slot copy (only 4 does); the spec reviewer confirmed 5 and 6 fail on their own failure modes (stale re-take, frozen reader). Open, not required: free-running stress for takeClip (spec M2).
