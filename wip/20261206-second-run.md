# Second run: fix what four models found

## TL;DR

**Goal:** A run measures the model, not the serving hardware or the harness, and leads with efficiency beside pass rate.

**Context:** Four models ran at `37778b7`. Pass rate could not tell Haiku from Sonnet, but output tokens could. Audits found one ambiguous spec (c59). They also found a grading flake, a wall clock that times hardware, misnamed failures, and leaked containers.

**In:**
- Harness fixes from the report, and the c59 spec.
- Efficiency in the headline, and an audit of identical failures.

**Out:**
- New tasks.
- Changes to scoring weights.

## Decisions

- c28: already fixed by `4cb1b69`, after that run. Skipping an adjacent marker reproduces doc2 33 instead of 35.
- c32: model error, recorded. Assuming the root is node 1 reproduces 24/40 exactly. The spec says `root` and the API has @@dw_root.
- c59: the spec names @@rewind for the records after the watermark. The oracle already uses it, and the log stays graded.
- Each case's stdin comes from a file in the workspace, not an attached pipe.
- The wall clock counts tool time only: 20 minutes of tools, plus a 2 hour safety cap on the whole trial.
- Deadlines and context overflow end a trial as `time_budget` and `context_budget`, never as `provider_error`.
- The run tool marks output that lacks a final newline. The system prompt says every output line ends with one.
- `meta.json` records the runtime as it names itself, and a plug-in's spec and base provider.
- Trial containers carry a run label. `lr run` removes stale labelled containers at start.
- `--tasks` takes any prefix of an id.
- The headline pairs the score with resistance and cost per pass. `lr compare` adds the efficiency difference with its interval.
- `lr report` lists tasks failing on identical hidden-case counts in 3 or more languages.

## Done when

- Unit tests cover:
  - stdin from a file;
  - the time and context endings;
  - the newline marker;
  - the meta fields;
  - the container sweep;
  - prefix selection;
  - the efficiency headline;
  - the identical-failure list.
- c59 and every other task pass `lr verify` in docker.
- Killing `lr run` and starting it again leaves no stale containers.

## Plan

1. Grading, budgets, endings, the run tool, meta, containers and `--tasks`.
2. c59, the efficiency headline, the audit list, README; close.
