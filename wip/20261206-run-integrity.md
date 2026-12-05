# Run integrity: rows that say what really ran

## TL;DR

**Goal:** Rows record what really ran and why it failed, and no published run uses the public seed or a budget ruling out a task.

**Context:** The first outside run (Haiku, podman, a gateway) found rows wrong or thin: provider and runtime mislabeled, the public seed used silently, no diagnostics, mixed commits unrecorded, c60 unpassable within the output budget.

**In:**
- Seed guard, true metadata, commit per row.
- Diagnostics beside each row.
- Output budget scaled per task.

**Out:**
- Scoring changes and new tasks.

## Decisions

- `lr run` refuses the public `dev` seed unless `--public-seed` is given; rows already carry `seed_key`, and the report marks public-seed runs as unofficial.
- `runtime` is read from the runtime itself (`docker version` names podman when it is podman), not from `LR_RUNTIME`.
- A plug-in provider is recorded under its spec (`module:Class`), with the class it extends in `provider_base`.
- Each row records `commit` (`git describe --always --dirty`) and the image digest it ran on; `lr score` warns when a run mixes commits.
- The trial transcript, already beside the rows, adds build and lint output (tails) and, for up to five failing cases, the grader's reason with input, expected and actual output (first 4 KB each). Rows stay small.
- The output budget is per task: the larger of 60,000 tokens and 12 times the largest reference across languages, so it is still the same in every language (Rule 8). One response stays capped at 64,000 tokens. The README states the rule.

## Done when

- Unit tests cover each item: seed refusal, podman detection through a stub, plug-in naming, commit field, diagnostics content, per-task budget.
- A reference run of one task per tier writes diagnostics and true metadata.
- c60's budget allows 12 times its largest reference.

## Plan

1. Seed guard, metadata, commit and image fields.
2. Diagnostics files.
3. Per-task output budget, README; close.
