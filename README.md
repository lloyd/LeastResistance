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
lr/            the harness, Python 3.12 or later, run as python3 -m lr
langs/<lang>/  one Dockerfile per language, base image pinned by digest, plus fixed lint config
tasks/<id>/    task.json, spec.md (the prompt), gen.py (tests and oracle), ref/<lang>/ (reference solutions)
tests/         python3 -m unittest discover -s tests -t .
out/           generated: tests, calibration, reference token counts, runs, reports (not committed)
wip/           SOWs in flight
```

- **Languages.** `lr/langs.py` is the table of the seven languages: source file, build manifest, toolchain line for the prompt, the build, run and lint commands, and a probe that proves the tools are really there. C and C++ have a second, sanitizer build used for grading. Lint rules are fixed per language and aim at bugs, not style: Python runs ruff with `langs/python/ruff.toml` (pyflakes, syntax errors, bugbear, pylint errors), JavaScript eslint with `langs/javascript/eslint.config.mjs`.
- **Environment.** `python3 -m lr images` builds `lr-<lang>` images from `langs/`; behind a proxy add `--network host --proxy`, and `--registry <mirror>` pulls the same pinned digests from a mirror. `--save lr-images.tar` writes all seven to one tarball and `--load lr-images.tar` loads one, for hosts that cannot build; tagged releases publish that tarball. `lr/sandbox.py` runs commands either in a per-trial container (`docker`: no network, 4 vCPU, 8 GB, workspace mounted at `/work`, files owned by the caller) or on the host (`local`: for development only, no isolation or pinning). `LR_RUNTIME=podman` uses podman, rootless included, with `--userns=keep-id` in place of `--user`.
- **Doctor.** `python3 -m lr doctor [--provider anthropic --opt ...]` checks Python, the runtime, that a container starts and writes the workspace as the caller, each image's tools, each language's `a01` reference, and with a provider one model call and token counting. Every failure names a fix. `lr run` runs the same reference check first and refuses to start when a language fails it (`--skip-preflight` to override).
- **Tasks.** Tier A has ten tasks, `a01-hello` to `a10-heap`. Each `gen.py` defines `public()` (5 fixed cases), `hidden(rng)` (30 to 100 cases) and `solve(input)`, the oracle that produces every expected output. The three worked examples in each `spec.md` are checked against the oracle.
- **Tests.** `python3 -m lr gen` generates the hidden tests into `out/tests/`, keyed by `LR_SEED` (default `dev`; a release uses a private seed). Generated tests are never committed.
- **Verification.** `python3 -m lr verify` lints every reference solution and grades it on all public and hidden cases (`lr/verify.py`). All 70 cells pass and lint clean in the docker backend.
- **Grading.** `lr/grade.py` copies a workspace into a fresh sandbox, runs the grading build, then each case with a 10 s timeout; a case passes on exit code 0 and byte-identical stdout.
- **Harness.** `lr/prompt.py` holds the one system prompt and the six tools. `lr/trial.py` runs one trial: an empty workspace with the build manifest, the model's tool loop under the budgets (40 tool calls, 60,000 output tokens, 20 minutes; build 120 s, run 10 s), then grading and one row. A model that stops without calling submit is graded as if it had. A refusal, a provider error or any exceeded budget fails the trial. A failure that is the environment's, not the model's (a toolchain command not found, a container that will not start), ends the trial as `harness_error`; analysis leaves those rows out and counts them, and rerunning the run retries them.
- **Providers.** `lr/providers.py` has `anthropic` (the official SDK, provider-default sampling, `--effort` optional, prompt caching on, no fallback model) and `reference`, a scripted agent that writes the reference solution, builds, runs one public case and submits, so the loop can be checked without a model. `--opt key=value` configures `anthropic`: `platform` (`anthropic`, `bedrock`, `bedrock-runtime`, `vertex`, `foundry`), `base_url` for a gateway, `header` (repeatable, `Name: value`), `cert`, `key` and `ca` for mTLS, `region`, `project`, and `token_count` (`auto` uses the count endpoint and falls back to a one-token request's input tokens when a gateway refuses it; `api`; `probe`). `--provider module:Class` or `path/file.py:Class` loads a plug-in: a subclass of `Provider` taking `model`, `effort` and its own `--opt`s.
- **Rows.** Each trial row records pass, partial score, first-build success and who built first (`model`, or `harness` when the model ran or submitted without building; for JavaScript, Lua and Python the build is a syntax check), calls to green (checked silently after each `run`), lint clean, tokens (input, cache write, cache read, output), cost at the list prices in `lr/prices.py`, reference and program size in the model's tokens and in bytes, resistance, bloat, model time, tool time and tool time over the cell's calibration time. Transcripts are kept beside the rows.
- **Running.** `python3 -m lr calibrate` times every reference build and hidden-test run on this host. `python3 -m lr run --provider anthropic --model <id> [--tasks A] [--langs go,rust] [--trials 5]` appends rows to `out/runs/<run>/trials.jsonl`; rerunning resumes. Reference token counts are cached per tokenizer in `out/reftokens/`.
- **Analysis.** `lr/analysis.py` scores each language (mean pass over tasks, with tier subtotals) and compares two sets of rows paired by task, with a 95% bootstrap interval over task families (10,000 draws, fixed seed). A verdict names a winner only when the interval excludes zero. Resistance is all output tokens over the reference tokens of passing trials. The path of least resistance is the language with the lowest; it is named as decided only when the bootstrap interval of every other language's resistance minus its own excludes zero, and otherwise the report lists the languages it cannot be told apart from. `python3 -m lr score <run>`, `python3 -m lr compare <run>:go <run>:rust` (or `--versions <old> <new>`), and `python3 -m lr report <run> [--panel a,b] [--base <run>] [--previous <run>]`, which writes `out/reports/<run>.md`.
- **CI.** `.github/workflows/ci.yml` runs the Sassy check, builds the images, runs the unit tests in docker and verifies every reference solution; on a `v*` tag it attaches the image tarball to the release. The unit tests use docker when the runtime answers and all images exist, else the host's toolchains, skipping any language whose probe fails; `LR_TEST_BACKEND` overrides.
