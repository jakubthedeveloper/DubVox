# Tasks

The firmware is built task by task from [FX_CORE_PLAN.md](../FX_CORE_PLAN.md). Each task is carried out by an agent that sees only the task's brief, then checked by review agents. The agents are defined in `.claude/agents/`; the orchestrator is the main Claude Code session, following the `fx-task` skill in `.claude/skills/fx-task/`.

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

## Flow

1. The orchestrator writes the brief and shows it to Jakub.
2. The implementer named in the brief does the work and reports.
3. `fx-test-runner` confirms the tests and the build.
4. The reviewers named in the brief review in parallel.
5. Blocking findings go back to the same implementer, then steps 3 and 4 repeat, at most three rounds.
6. The orchestrator records the rounds in the brief's log and reports to Jakub. Commits happen only on his word.
