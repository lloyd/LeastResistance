import json
import tempfile
import time
from pathlib import Path

from . import prices
from .grade import RUN_TIMEOUT, BUILD_TIMEOUT, grade_workspace, run_cases
from .langs import Lang
from .prompt import MAX_OUTPUT_TOKENS, MAX_SECONDS, MAX_TOOL_CALLS, system_prompt
from .providers import Provider, empty_usage
from .sandbox import BACKENDS
from .tasks import Task
from .workspace import prepare

LINT_TIMEOUT = 120
# What a tool result may show the model. Enough for any diagnostic; a print
# loop must not flood the context.
MAX_RESULT_CHARS = 20_000


def _clip(b: bytes) -> str:
    s = b.decode(errors="replace")
    if len(s) > MAX_RESULT_CHARS:
        s = s[:MAX_RESULT_CHARS] + f"\n[... {len(s) - MAX_RESULT_CHARS} more characters cut]"
    return s


def _result(r, with_output=True) -> str:
    parts = [f"exit code: {r.exit_code}" + (" (timed out)" if r.timed_out else "")]
    if with_output:
        parts.append("stdout:\n" + _clip(r.stdout))
    parts.append("stderr:\n" + _clip(r.stderr))
    return "\n".join(parts)


class Tools:
    """The six tools over one sandbox. Records what the trial row needs."""

    def __init__(self, sb, lang: Lang, task: Task):
        self.sb, self.lang, self.task = sb, lang, task
        self.public = task.public()
        self.calls = 0
        self.tool_seconds = 0.0
        self.first_build_ok = None
        self.calls_to_green = None

    def call(self, name: str, inp: dict) -> tuple[str, bool]:
        self.calls += 1
        start = time.monotonic()
        try:
            text, err = getattr(self, "t_" + name)(**inp)
        except (TypeError, ValueError, OSError) as e:
            text, err = f"error: {e}", True
        finally:
            self.tool_seconds += time.monotonic() - start
        if name == "run":
            self._check_green()
        return text, err

    def _check_green(self):
        # Outside tool time: the harness's own check, invisible to the model.
        if self.calls_to_green is None:
            passed, _ = run_cases(self.sb, self.lang, self.public, stop_on_fail=True)
            if passed == len(self.public):
                self.calls_to_green = self.calls

    def t_write_file(self, path, content):
        p = self.sb.path(path)
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(content)
        return f"wrote {len(content.encode())} bytes to {path}", False

    def t_read_file(self, path):
        p = self.sb.path(path)
        if not p.is_file():
            return f"error: no such file: {path}", True
        return _clip(p.read_bytes()), False

    def t_lint(self):
        r = self.sb.exec(self.lang.lint, timeout=LINT_TIMEOUT)
        return ("no diagnostics" if r.ok and not (r.stdout + r.stderr).strip() else _result(r)), not r.ok

    def t_build(self):
        r = self.sb.exec(self.lang.build, timeout=BUILD_TIMEOUT)
        if self.first_build_ok is None:
            self.first_build_ok = r.ok
        return ("build succeeded\n" if r.ok else "build failed\n") + _result(r), not r.ok

    def t_run(self, stdin):
        r = self.sb.exec(self.lang.run, stdin=stdin.encode(), timeout=RUN_TIMEOUT)
        return _result(r), False

    def t_submit(self):
        return "submitted", False


def run_trial(provider: Provider, task: Task, lang: Lang, backend: str, ref_tokens: int,
              calibration: float | None, transcript: Path | None = None) -> dict:
    usage = empty_usage()
    model_seconds = 0.0
    ended, error = None, None
    log = []
    started = time.monotonic()
    with tempfile.TemporaryDirectory(prefix="lr-trial-") as tmp:
        ws = Path(tmp)
        prepare(ws, lang, task)
        with BACKENDS[backend](lang, ws) as sb:
            tools = Tools(sb, lang, task)
            convo = provider.conversation(system_prompt(lang), task.prompt(), {"lang": lang, "task": task})
            while ended is None:
                left_out = MAX_OUTPUT_TOKENS - usage["output"]
                left_s = MAX_SECONDS - (time.monotonic() - started)
                if left_out <= 0:
                    ended = "output_budget"
                    break
                if left_s <= 0:
                    ended = "time_budget"
                    break
                try:
                    turn = convo.next(left_out, left_s)
                except Exception as e:  # any provider failure ends this trial, not the run
                    ended, error = "provider_error", f"{type(e).__name__}: {e}"
                    break
                model_seconds += turn.seconds
                for k in usage:
                    usage[k] += turn.usage[k]
                log.append({"turn": turn.raw or {"text": turn.text, "calls": [c.__dict__ for c in turn.calls]},
                            "stop": turn.stop, "usage": turn.usage})
                if turn.stop == "refusal":
                    ended = "refusal"
                    break
                if usage["output"] > MAX_OUTPUT_TOKENS or turn.stop == "max_tokens":
                    ended = "output_budget"
                    break
                if not turn.calls:
                    ended = "implicit_submit"
                    break
                results = []
                for c in turn.calls:
                    if tools.calls >= MAX_TOOL_CALLS:
                        ended = "call_budget"
                        break
                    if c.name == "submit":
                        tools.calls += 1
                        ended = "submit"
                        break
                    if c.name not in ("write_file", "read_file", "lint", "build", "run"):
                        text, err = f"error: unknown tool {c.name}", True
                    else:
                        text, err = tools.call(c.name, c.input)
                    results.append((c.id, text, err))
                    log.append({"tool": c.name, "result": text[:4000], "is_error": err})
                if ended is None:
                    convo.reply(results)
                if time.monotonic() - started > MAX_SECONDS:
                    ended = "time_budget"

            graded = ended in ("submit", "implicit_submit")
            g = grade_workspace(ws, lang, task.hidden(), backend) if graded else None
            src = ws / lang.source
            program = src.read_text(errors="replace") if src.exists() else ""
            lint = sb.exec(lang.lint, timeout=LINT_TIMEOUT) if program else None

    passed = bool(g and g.ok)
    out_tokens = usage["output"]
    program_tokens = provider.count_tokens(program) if program else 0
    row = {
        "task": task.id, "tier": task.tier, "family": task.family, "lang": lang.name,
        "provider": provider.name, "model": provider.model, "tokenizer": provider.tokenizer,
        **provider.settings(), "backend": backend,
        "pass": int(passed), "partial": g.partial if g else 0.0,
        "hidden_passed": g.passed if g else 0, "hidden_total": len(task.hidden()),
        "first_build_ok": None if tools.first_build_ok is None else int(tools.first_build_ok),
        "calls_to_green": tools.calls_to_green,
        "lint_clean": int(bool(lint and lint.ok)),
        "tool_calls": tools.calls, "ended": ended, "error": error,
        "tokens_input": usage["input"], "tokens_cache_write": usage["cache_write"],
        "tokens_cache_read": usage["cache_read"], "tokens_output": out_tokens,
        "cost_usd": prices.cost(provider.model, usage),
        "ref_tokens": ref_tokens, "ref_bytes": len(task.reference(lang).read_bytes()),
        "program_tokens": program_tokens, "program_bytes": len(program.encode()),
        "resistance": out_tokens / ref_tokens if ref_tokens else None,
        "bloat": program_tokens / ref_tokens if program and ref_tokens else None,
        "model_seconds": round(model_seconds, 3), "tool_seconds": round(tools.tool_seconds, 3),
        "calibration_seconds": calibration,
        "tool_time": round(tools.tool_seconds / calibration, 3) if calibration else None,
        "wall_seconds": round(time.monotonic() - started, 3),
    }
    if transcript:
        transcript.parent.mkdir(parents=True, exist_ok=True)
        transcript.write_text(json.dumps({"row": row, "log": log, "grade_failures": g.failures[:5] if g else None},
                                         default=str, indent=1))
    return row
