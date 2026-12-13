# Contributing

VocalFxBox is a public project, documented while it is being developed.

## Rules

1. **Everything we share is public.** Assess the risks before sharing anything.
2. **No unfinished work on `main`.**
3. **Current work lives on branches.**
4. **A pull request is opened only when a stage is complete and has tests.**
   For hardware stages the test is a written checklist with measured results,
   based on the "done when" criteria of each stage in the specification.
5. **Everything in the project is in English:** documentation, code, comments,
   file names, commit messages, branch names, issues and pull requests.
   A conversation about the project may be in another language,
   but whatever is written into the repository or onto GitHub is in English.

A branch pushed to a public repository is public too, including its whole history.
Removing a file later does not remove it from that history.

## Proposed, not confirmed yet

### Check before sharing

- Secrets: passwords, tokens, Wi-Fi credentials.
- Personal data: other people, addresses, serial numbers, photos, file metadata (EXIF, GPS).
- Third-party code, images and samples: licence and attribution.
- Safety: anything that could damage hearing or speakers if someone builds it as described.
- Claims: untested things are marked as untested.

### What counts as a test

- Firmware: automated tests on the host for DSP and control mapping.
  DSP code stays independent of the hardware drivers.

### Branch names

- `<area>/<topic>`, for example `design/spec-and-panel` or `stage-1/analog-board`.
