# Harness and tier A in all seven languages

## TL;DR

**Goal:** Any model can be run on tier A in Rust, Go, JavaScript, Lua, C, C++ and Python, producing one graded row per trial.

**Context:** LeastResistance measures which languages a model writes fluently. Nothing runs yet; a harness and a first tier must exist before any question is answered.

**In:**
- Pinned per-language containers and the six-tool harness with fixed budgets.
- Ten tier A tasks with generated hidden tests and 70 reference solutions.
- Grading and the trial row of every metric.

**Out:**
- Tiers B and C, and the invented libraries.
- Scores, comparisons and reports across trials.
- Providers other than Anthropic.

## Decisions

- The harness is Python with no dependencies, except the Anthropic SDK inside its provider.
- Hidden tests come from a seeded generator per task; a release uses a private seed. Generated tests are not committed.
- Two sandbox backends: docker (the benchmark) and local (development only). Every row records which one ran.
- A model that stops without calling submit is graded as if it had submitted; the row records it.
- Refusals fail the trial. No fallback model: it would score a different model.
- Effort is left at the provider default unless a run sets it; the row records it.
- C and C++ grading builds with ASan and UBSan. Any nonzero exit fails a test.
- JavaScript runs under Node's permission model, so only stdin, stdout and its own file are reachable.
- A scripted reference agent exercises the whole loop without a model, and its rows are flagged.
- Reference token counts use the provider's token counter and are cached per model.

## Done when

- `lr verify` builds every reference solution in its container and passes all hidden tests, lint clean.
- `lr run --provider reference` produces 70 passing rows with every metric filled.
- `lr run --provider anthropic` runs a trial end to end when a key is present.
- Unit tests and the Sassy check pass in CI.

## Plan

1. Land the README and this SOW.
2. Language table, Dockerfiles pinned by digest, docker and local sandboxes.
3. Tier A specs, generators and reference solutions; `lr gen` and `lr verify`.
4. Tools, agent loop, providers, budgets and grading; `lr run` writes trial rows.
5. Calibration times and reference token counts; close this SOW.
