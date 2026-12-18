# Stage 2 - checklist

The "done when" of stage 2 (SPEC.md section 10: noise and level accepted, CPU headroom confirmed) and the tests of [DEVICE_PLAN.md](../../DEVICE_PLAN.md), each with its measured result or Jakub's verdict, the date and the firmware commit. This is the hardware test of CONTRIBUTING rule 4: the stage 2 pull request opens when every line is filled in.

Claude's tests run on the rig of [docs/hardware-testing.md](../hardware-testing.md). Jakub's tests (DEVICE_PLAN section 6) are marked as his.

## D1 - core memory on the device

- [x] **Boot report and self check** (Claude, serial only), 2026-12-18, firmware of the D01 round 4 commit (repeated on round 3, `d35db2a`, with the same numbers). The first flash of `a46657b` without the flag stopped with `error memory delay-samples`: the `esp32dev` board leaves Arduino's PSRAM support compiled out (docs/platform/FACTS.md). With the flag:

| Line | Measured |
|---|---|
| Internal heap at the start of `setup()` (plate caps) | 267,608 bytes free, largest block 110,580 |
| PSRAM heap at the start of `setup()` | 4,194,304 bytes total (the 4 MB window of the 8 MB chip), 4,192,124 free |
| `delay-samples`, 267,284 bytes | 0x3F800884, external |
| `delay-positions`, 267,284 bytes | 0x3F842888, external |
| `plate-piece-0`, 68,584 bytes | 0x3FFC6218, internal |
| `plate-piece-1`, 64,980 bytes | 0x3FFE46C4, internal |
| `VocalFxBox`, 976 bytes | 0x3FFC1DA0, internal (static) |
| `PanelInbox`, 112 bytes | 0x3FFBDB60, internal (static) |
| Internal heap after the core's memory | 132,432 bytes free, largest block 47,092 |
| Self check: 0xFF-filled memory, every knob at 1, 2000 ms of silence | 88,192 frames, 0 non-zero samples, pass |
| Boot to `ready`, self check included | about 4 s |

- [x] **A failed allocation names its cause** (Claude, serial only), 2026-12-18: the round 4 firmware built once without `-DBOARD_HAS_PSRAM` printed `heap before ...`, `psram total=0 free=0`, `error memory delay-samples` and stopped. The firmware with the flag was flashed back afterwards.
