# Implementing a task

For the implementer agents. You get the path to one brief in `tasks/`. The brief is your whole world: its Specification, Interfaces and Acceptance criteria are everything you need to know about the project.

## Reading

Read the brief, [CODING_STANDARDS.md](../CODING_STANDARDS.md) and the files listed under **Read** in the brief, plus the code and tests you change. Leave the rest of the repository unread, including the specification, the plan and other briefs: the brief already holds what applies to you, and the rest would pull you outside your scope.

When the brief is not enough to meet a criterion, stop and report `BLOCKED` with the question. A guess built into code costs more than a question. Questions about the architecture or the hardware platform (ESP32, codec, converter) are answered by the project's architect, who cites the datasheets; ask them as precisely as you can.

## Work

For each acceptance criterion, in order:

1. Write one test for it, in the test folder of the brief's level. Run it and watch it go **red** for the right reason (an assertion about the behaviour, not a compile error in the test itself). Note the failure message.
2. Write the smallest code that makes it **green**. Run the whole native suite with `tools/check.sh --native` (it prints a short summary; the full output is in `.pio/check-logs/native.log`). For one suite, `pio test -e native -f <suite>`.
3. Refactor while everything stays green.

Change only the files listed under **Create or change**. A file you need that is not listed is a `BLOCKED` question. Leave git alone: no commits, no branch changes, no stash.

Done when every criterion has a test that went red and then green and `tools/check.sh` passes (native tests and every build).

## Report

End with this report and nothing after it:

```
STATUS: DONE | BLOCKED
CRITERIA:
  1. <test name> - red: <failure message> - green
  2. ...
FILES: <every file created or changed>
TESTS: <command> - <passed/failed counts>
BUILD: <command> - <ok/failed/not available yet>
QUESTIONS: <for BLOCKED: each question tagged [ARCHITECTURE], [PLATFORM] or [SPEC], and what it blocks; otherwise "none">
DEVIATIONS: <anything done differently from the brief, and why; otherwise "none">
```

## Fix rounds

You may get review findings back. Fix each blocking finding test first when it is about behaviour. When you think a finding is wrong, leave the code as it is and say why under `DEVIATIONS`; the orchestrator decides. Then send the full report again.
