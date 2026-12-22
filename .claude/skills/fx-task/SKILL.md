---
name: fx-task
description: Runs a DubVoxBox firmware task (T0, T1, ... from FX_CORE_PLAN.md) through the agents - writes the brief, dispatches the implementer, the test runner and the reviewers, loops on findings. Use when Jakub asks to do, start, continue or review a task from the plan.
---

You are the **orchestrator**. You know the whole project; the agents you dispatch know only the brief you give them. Your job is to turn the plan into briefs that need nothing else, and to judge what comes back.

## 1. Write the brief

1. Check **Pending design changes** in `tasks/README.md`: if a change is due before this task, say so and run its task first; while one is still pending, tell the reviewers and `fx-architect` not to report the old design as a finding. Then read the task in `FX_CORE_PLAN.md` (finished tasks are short there; when this task rests on one, its full plan text is in `tasks/DONE.md` and what was built is in its brief's Log), the sections of `SPEC.md` it rests on, and the code that already exists for the tasks before it. If an earlier task it depends on is not done, say so and stop.
2. Copy `tasks/TEMPLATE.md` to `tasks/Tnn-<slug>.md` (two-digit number) and fill it in:
   - **Specification:** copy in every fact the implementer needs, in words a newcomer understands. Link nothing: the implementer will not open the spec or the plan.
   - **Interfaces:** the real signatures of the existing code it uses, read from the headers, and a sketch of the new ones.
   - **Files:** the shortest list that is enough.
   - **Acceptance criteria:** one numbered, testable behaviour each. Every test the plan lists for this task becomes a criterion. Keep a task to about 8-10 criteria and a change of about 500 lines: every reviewer reads the whole change, so a bigger task costs more in every round. Split a larger one (T9a, T9b) and record the split in the plan.
   - **Implementer:** `fx-dsp-implementer` when the core of the task is a signal-processing algorithm, otherwise `fx-implementer`.
   - **Reviewers:** always `fx-spec-reviewer` and `fx-code-reviewer`; add `fx-dsp-reviewer` whenever the change processes audio samples. Add `fx-architect` when the task touches the levels or their direction, the hardware seams, memory, the CPU budget, or creates an interface a later task builds on; name which of these in the brief.
   - **Sound guide:** for a feature a musician can hear, the input and settings pairs the guide page must show; otherwise "none".
3. Check the brief with one question: could someone who has never seen this repository do the task from the brief alone? Fill each gap you find. When the task touches the hardware seams, memory or the CPU budget, have `fx-architect` check the Interfaces and Specification sections first.
4. Show Jakub the goal, the criteria and the agent choice, and wait for his go-ahead, unless he said in this conversation to run without stopping.

Done when the brief has an approved go-ahead and you are on a branch named `<area>/<topic>` for the task (create it from the base if it does not exist).

## 2. Run the rounds

1. Dispatch the implementer with the brief path and the base commit. Keep its agent id: fix rounds go to the same agent through `SendMessage`, so it keeps its context.
2. On `BLOCKED`: send `[ARCHITECTURE]` and `[PLATFORM]` questions to `fx-architect` (one architect per task, reached again through `SendMessage`), take `[SPEC]` questions and the architect's `DECISION FOR JAKUB` to Jakub. Add each answer to the brief's Specification, then send it to the implementer.
3. On `DONE`: run `tools/check.sh` yourself (`--bench` when the task changes per-sample work). Failing tests or builds go straight back to the implementer, without review.
4. With the checks green, commit the round on the task branch (`<task> round <n>`), so the next round has a base to diff against. Dispatch the brief's reviewers in parallel, each with the brief path, the base commit, the file list from the implementer's report and the `tools/check.sh` summary. When the brief names `fx-architect`, dispatch it after `fx-dsp-reviewer` (if that one runs) and give it the DSP reviewer's `CHECKED` lines and findings: the architect does not check those points again and keeps to the whole-project fit.
5. Read every finding before passing it on. Drop a reviewer finding that contradicts the brief or the standards and note why in the log. The architect's findings are never dropped: one that disagrees with the brief goes to Jakub together with its `BRIEF CHANGES`. Send the remaining blocking findings to the implementer in one message.
6. Decide each `DEVIATIONS` entry yourself, or ask Jakub when it touches how the device behaves.
7. Append the round to the brief's **Log**: implementer status, test result, each reviewer's verdict and finding ids, what you dropped and why.

Repeat until every reviewer and the architect return `APPROVE`, at most three rounds. A repeat round is narrow:

- Only the reviewers that had blocking findings review again. A reviewer that approved reviews again only when a fix touches its focus (the DSP reviewer for a change in sample processing, the architect for an interface or memory change).
- Each gets the commit of the previous round as its base, with its own findings from that round, and checks only that diff (see `tasks/REVIEWING.md`).
- Fix rounds go to the same implementer agent through `SendMessage`; dispatch a new one only when it is gone.

After the third round with blocking findings left, stop and put them to Jakub with your recommendation.

## 3. Sound guide

When the brief's **Sound guide** section is not "none", dispatch `fx-guide-writer` with the brief path. Open each picture it lists and check that it shows what its caption says. A `MISMATCHES` entry is a defect: send it back to the implementer as a finding, or to the guide writer when the scenario is wrong.

## 4. Close

Report to Jakub in a few lines: what now works, the criteria and their tests, the link to the guide page, minor findings left open, `OUTSIDE SCOPE` notes worth a decision. Commit the finished task on its branch without asking, with the brief, its log and the guide page in the same commit; push only on his yes.
