# Tasks

The firmware is built task by task from [FX_CORE_PLAN.md](../FX_CORE_PLAN.md). Each task is carried out by an agent that sees only the task's brief, then checked by review agents. The agents are defined in `.claude/agents/`; the orchestrator is the main Claude Code session, following the `fx-task` skill in `.claude/skills/fx-task/`.

## Pending design changes

Decided, written into the specification, not yet in the code. Check this list before writing a brief. The task that applies a change removes its entry.

| Decided | Change | Applied by |
|---|---|---|
| 2026-12-14 | Knobs FILTER and FOCUS are replaced by LEVEL (delay repeats) and TONE (one-knob high-pass), spec 0.6 | T7a in [FX_CORE_PLAN.md](../FX_CORE_PLAN.md): after T7, before T8 |

A task already under way (T7) finishes as its brief says, with the old names; they are not a review finding until T7a.

## Files

- `TEMPLATE.md`: the shape of a brief.
- `Tnn-<slug>.md`: one brief per task, with a log of its review rounds. Briefs stay in the repository as a record of how the code was built.
- `IMPLEMENTING.md`: how an implementer agent works and reports.
- `REVIEWING.md`: how a review agent works and reports.

## Agents

| Agent | Model | Job |
|---|---|---|
| `fx-implementer` | Sonnet | Test-first implementation of tasks with clear logic: project setup, test tools, panel mapping, routing, controls |
| `fx-dsp-implementer` | Opus | Test-first implementation of signal-processing algorithms: delay and glide, filters, reverb, soft clip |
| `fx-test-runner` | Haiku | Runs the tests and the device build, reports the result |
| `fx-spec-reviewer` | Sonnet | Checks the change against the brief: every criterion met and tested, nothing outside scope |
| `fx-code-reviewer` | Sonnet | Checks the change against CODING_STANDARDS.md: levels, real-time rules, readability |
| `fx-dsp-reviewer` | Opus | Checks the signal processing: numerical correctness, stability, clicks, denormals, CPU cost on the ESP32 |
| `fx-architect` | Opus | Knows the whole project and the platform datasheets ([docs/platform/](../docs/platform/README.md)). Answers questions from the other agents, and reviews every task for fit with the architecture and the platform, independently of the reviewers |
| `fx-guide-writer` | Sonnet | After a feature is approved, writes its page in the [sound guide](../docs/guide/README.md): what the musician hears, with pictures of the input and the output |

## Flow

1. The orchestrator writes the brief and shows it to Jakub.
2. The implementer named in the brief does the work and reports. Its questions about the architecture or the platform go to `fx-architect`, through the orchestrator.
3. `fx-test-runner` confirms the tests and the build.
4. The reviewers named in the brief and `fx-architect` review in parallel. The architect's verdict is its own: the orchestrator never sets it aside without Jakub.
5. Blocking findings go back to the same implementer, then steps 3 and 4 repeat, at most three rounds.
6. For a feature a musician can hear, `fx-guide-writer` writes its sound guide page.
7. The orchestrator records the rounds in the brief's log and reports to Jakub with a link to the guide page. Commits happen only on his word.

## Pending tests

A test written before the behaviour it checks exists starts with `FX_PENDING_UNTIL("T9");` (from `pending.h` in `fx_test_support`), naming the task that makes it pass. In `pio test -e native` that line skips the test with the message "pending until T9", so the gate stays green and the run lists the pending tests. In `pio test -e pending` the line does nothing and the test runs, failing until the task is done; a pending test that passes there has lost its reason to be marked, so the task that makes it pass removes the mark. Rule: a stage's pull request is opened only when no `FX_PENDING_UNTIL` mark is left for its tasks. The mark goes at the top of the test body, not in a helper. CI runs the informational step with `-f test_panel`: its filter has to cover every suite that holds marks, so add a suite there when it gets its first mark.
