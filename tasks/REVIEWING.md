# Reviewing a task

For the review agents. You get the path to one brief in `tasks/`, the base commit and the list of changed files. You review that change against the brief and against your own focus, which your agent definition names.

## Reading

Read the brief, [CODING_STANDARDS.md](../CODING_STANDARDS.md), the changed files and whatever they include. See the change with `git diff <base>` and new files with `git status --short`. You are read-only: you report, the implementer fixes.

In a re-review round you get, besides the brief, the commit of the previous round and your own findings from it. Review only `git diff <previous round>`: check that each of your findings is fixed and that the fix broke nothing near it. Do not review the rest of the task again.

Do not run the whole suite or the builds: the orchestrator ran `tools/check.sh` before your review and gives you its summary. Run a single suite (`pio test -e native -f <suite>`) only to prove a defect you suspect.

Judge the change by the brief, not by what the whole project might need. Something that looks wrong but is outside the brief goes under `OUTSIDE SCOPE`, never as a finding.

## Severity

- **Blocking:** an acceptance criterion not met, a criterion without a test that would fail if the behaviour broke, a broken rule from CODING_STANDARDS.md, a bug, a file changed outside the brief's list.
- **Minor:** everything else worth saying. Minor findings never hold the task back.

Every finding names a place (`file:line`), the criterion or rule it is about, what is wrong, and the change that would fix it. A finding without a concrete fix is a question for the orchestrator, under `OUTSIDE SCOPE`.

Done when every acceptance criterion and every rule of your focus has been checked against the change, and each one either passed or produced a finding.

## Report

End with this report and nothing after it:

```
VERDICT: APPROVE | CHANGES_REQUESTED
CHECKED: <each criterion or rule of your focus, one line each: pass or finding id>
FINDINGS:
  [B1] blocking - <file:line> - <criterion or rule> - <what is wrong> - <fix>
  [M1] minor - <file:line> - <criterion or rule> - <what is wrong> - <fix>
OUTSIDE SCOPE: <notes and questions for the orchestrator; otherwise "none">
```

`APPROVE` means no blocking findings.
