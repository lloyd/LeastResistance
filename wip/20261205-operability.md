# Run anywhere, and never blame the model for the harness

## TL;DR

**Goal:** The benchmark runs behind a gateway, on rootless podman and behind a proxy, and no harness fault is ever scored as a model failure.

**Context:** LeastResistance measures which languages a model writes fluently. A first outside run needed patches for a gateway, podman and a proxy, and harness faults read as fluency results.

**In:**
- Provider plug-ins, gateway options and SDK Bedrock and Vertex clients.
- Container runtime choice, build network options, image export and import, and `lr doctor`.
- Metric fixes: harness errors, fixed Python lint, first build, resistance intervals.

**Out:**
- Hosting images or an internal mirror.
- New tasks or metrics.

## Decisions

- A provider is a built-in name or a `module:Class` path implementing `lr.providers.Provider`.
- Token counts fall back to the input tokens of a one-token request when the count endpoint fails.
- `LR_RUNTIME=podman` runs containers with `--userns=keep-id`.
- A missing tool (exit 126 or 127) ends the trial as `harness_error`; analysis drops those rows and says how many.
- `lr run` refuses to start unless each language's reference for a01 builds, runs and lints in the chosen backend.
- Python lint is a pinned, bug-oriented ruff rule set; style rules are out.
- When a model runs a program it never built, the harness builds it silently first, and that counts as the first build.
- The path of least resistance names one language only when its resistance interval beats every other.
- Tests default to docker when the images exist; local tests skip a language whose tools are missing.
- Python 3.12 or later is supported.

## Done when

- `lr doctor` reports runtime, images, provider authentication, token counting and one model call.
- A run with a broken lint image records `harness_error`, not a lint failure.
- Unit tests pass on docker and on a host without ruff or eslint.

## Plan

1. Providers, gateway options and token-count fallback.
2. Runtimes, build options, image export, preflight and `lr doctor`.
3. Metric fixes, test defaults, README; close this SOW.
