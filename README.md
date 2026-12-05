# LeastResistance

A benchmark for LLM programming-language fluency.

## Purpose

LeastResistance measures which programming languages a model writes fluently. Every task is a stdin-to-stdout program in Rust, Go, JavaScript, Lua, C, C++ and Python, run in an identical tool harness, so every cross-language comparison is paired on the same task. It answers, with a stated confidence: is a model better at Go or Rust, at JavaScript or Lua, how much does a Lua fine-tune gain over its base, and how much better is a new model version than the last.

## Rules

1. **No documentation.** The only hand-maintained prose in the tree is this README, `wip/`, and the task specs in `tasks/*/spec.md`, which are product: they are the prompts models see. `CLAUDE.md` and `AGENTS.md` say one thing: read the README. Generated artifacts (tests, results, reports) are allowed if one command regenerates them and nobody edits them by hand; they live outside the tree. *Why:* every extra prose file is a place for drift to hide. (Amends the Sassy default to name the task specs.)
2. **Comments say why, never what.** No commented-out code, TODOs, changelogs or SOW references in code. *Why:* the code says what.
3. **SOW refs live in commit titles only.** *Why:* `git log --grep` is the archive.
4. **Every non-trivial change has a SOW** in `wip/`, shaped and sized per Sassy v0.2. *Why:* the approver must be able to read what they approve.
5. **Every task exists in all seven languages,** with one spec and one hidden test corpus graded by byte comparison. *Why:* comparisons are only fair when paired on the same task.
6. **Every task is deterministic.** Hashes, PRNGs and tie-breaks are specified, so there is exactly one correct output. *Why:* grading is byte comparison.
7. **No task is trivialized by one language's built-ins,** and language-specific traps are kept on purpose. *Why:* the benchmark measures fluency, not library luck.
8. **The harness is identical across languages.** One system prompt differing only in language name and toolchain line, the same six tools, the same budgets. *Why:* any difference would be measured as fluency.
9. **Every reference solution passes its hidden tests and lints clean.** *Why:* resistance is measured against it.
10. **Who rules:** Lloyd Hilaiel accepts SOWs and amendments to Purpose and Rules.

## How it works

```
lr/            the harness, Python 3.13, run as python3 -m lr
langs/<lang>/  one Dockerfile per language, base image pinned by digest, plus fixed lint config
tasks/<id>/    task.json, spec.md (the prompt), gen.py (tests and oracle), ref/<lang>/ (reference solutions)
wip/           SOWs in flight
```

- **Languages.** `lr/langs.py` is the table of the seven languages: source file, build manifest, toolchain line for the prompt, and the build, run and lint commands. C and C++ have a second, sanitizer build used for grading.
- **Environment.** `python3 -m lr images` builds `lr-<lang>` images from `langs/`. `lr/sandbox.py` runs commands either in a per-trial container (`docker`: no network, 4 vCPU, 8 GB, workspace mounted at `/work`) or on the host (`local`: for development only, no isolation or pinning).
- **Tasks.** Tier A has ten tasks, `a01-hello` to `a10-heap`. Each `gen.py` defines `public()` (5 fixed cases), `hidden(rng)` (30 to 100 cases) and `solve(input)`, the oracle that produces every expected output. The three worked examples in each `spec.md` are checked against the oracle.
- **Tests.** `python3 -m lr gen` generates the hidden tests into `out/tests/`, keyed by `LR_SEED` (default `dev`; a release uses a private seed). Generated tests are never committed.
- **Verification.** `python3 -m lr verify` lints every reference solution and grades it on all public and hidden cases (`lr/verify.py`). All 70 cells pass and lint clean in the docker backend.
- **Grading.** `lr/grade.py` copies a workspace into a fresh sandbox, runs the grading build, then each case with a 10 s timeout; a case passes on exit code 0 and byte-identical stdout.
