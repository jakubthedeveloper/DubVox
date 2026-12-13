# Txx - <task title>

- **Implementer:** `fx-implementer` | `fx-dsp-implementer`
- **Reviewers:** `fx-spec-reviewer`, `fx-code-reviewer`[, `fx-dsp-reviewer`], and always `fx-architect`
- **Level:** 1 panel | 2 effects and routing | 3 technical details
- **Branch:** `<area>/<topic>`
- **Base:** `<commit the work starts from>`

## Goal

<One paragraph: what exists after this task that did not exist before, in domain words.>

## Specification

<Everything the implementer needs to know about the device for this task, copied in, not linked. Only what this task touches.>

## Interfaces

<Existing code this task builds on: class names, signatures, header paths. New interfaces this task creates: their signatures as a sketch.>

## Files

- **Read:** <files the implementer may read besides this brief and CODING_STANDARDS.md>
- **Create or change:** <files the implementer may create or change>

## Configuration

<New constants for fx_config.h with starting values, units and valid ranges.>

## Acceptance criteria

1. <One observable behaviour, checkable by an automated test.>
2. <...>

## Sound guide

<For a feature a musician can hear: what the guide page must show, as pairs of input and settings, for example "a short burst with FEEDBACK at noon: repeats getting quieter". For other tasks: "none".>

## Out of scope

- <What looks related but belongs to another task.>

## Log

<Filled in by the orchestrator: each round, the implementer status, the test result and each reviewer's verdict.>
