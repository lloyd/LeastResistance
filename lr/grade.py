import re
import shutil
import tempfile
from dataclasses import dataclass, field
from pathlib import Path

from .langs import SANITIZER_ENV, Lang
from .sandbox import BACKENDS, HarnessError, harness_fault
from .tasks import Case

BUILD_TIMEOUT = 120
RUN_TIMEOUT = 10
# Build products are rebuilt by the grader, never trusted from the workspace.
_SKIP = {"target", "__pycache__", "main", "node_modules"}


@dataclass
class Grade:
    built: bool
    passed: int
    total: int
    build_log: str = ""
    failures: list = field(default_factory=list)
    seconds: float = 0.0

    @property
    def ok(self) -> bool:
        return self.built and self.total > 0 and self.passed == self.total

    @property
    def partial(self) -> float:
        return self.passed / self.total if self.total else 0.0


def copy_workspace(src: Path, dst: Path):
    for p in src.iterdir():
        if p.name in _SKIP:
            continue
        if p.is_dir():
            shutil.copytree(p, dst / p.name, ignore=shutil.ignore_patterns(*_SKIP))
        else:
            shutil.copy2(p, dst / p.name)


def _state_problem(sb, c: Case) -> str | None:
    """Tier C: the library state a run left, against the oracle's, and its
    call count against the ceiling."""
    from .libs import state_file
    for lib, want, ceiling in c.state:
        p = sb.path(state_file(lib))
        got = p.read_bytes() if p.exists() else _untouched(lib, c)
        head, _, last = got.removesuffix(b"\n").rpartition(b"\n")
        body = head + b"\n" if head else b""
        if not re.fullmatch(rb"calls \d+", last):
            return f"{lib}: the state file is damaged"
        if body != want:
            return f"{lib}: final library state differs from the expected state"
        calls = int(last.split()[1])
        if calls > ceiling:
            return f"{lib}: {calls} library calls, more than the ceiling of {ceiling}"
    return None


def _untouched(lib: str, c: Case) -> bytes:
    """A run that never calls a library leaves no state file; its state is
    then the fixture's own."""
    from .libs import fixture_file, oracle
    fixture = dict(c.files).get(fixture_file(lib), b"").decode()
    return oracle(lib, fixture).connect()._dump().encode() + b"calls 0\n"


def _head(b: bytes, n: int = 4096) -> str:
    s = b[:n].decode(errors="replace")
    return s + (f"[... {len(b) - n} more bytes]" if len(b) > n else "")


def _stage(sb, c: Case):
    from .libs import state_file
    for rel, data in c.files:
        sb.path(rel).write_bytes(data)
    for lib, _, _ in c.state:
        sb.path(state_file(lib)).unlink(missing_ok=True)


def run_cases(sb, lang: Lang, cases: list[Case], stop_on_fail=False) -> tuple[int, list]:
    env = SANITIZER_ENV if lang.grade_build else None
    passed, failures = 0, []
    for n, c in enumerate(cases):
        _stage(sb, c)
        r = sb.exec(lang.run, stdin=c.input, timeout=RUN_TIMEOUT, env=env)
        why = harness_fault(r)
        if why:
            raise HarnessError(why)
        state = _state_problem(sb, c) if r.ok and r.stdout == c.expected else None
        if r.ok and r.stdout == c.expected and not state:
            passed += 1
            continue
        failures.append({"case": n, "exit": r.exit_code, "timed_out": r.timed_out,
                         "reason": state or ("timed out" if r.timed_out else "exit code" if not r.ok
                                             else "stdout differs"),
                         "input": _head(c.input), "expected": _head(c.expected), "actual": _head(r.stdout),
                         "stderr": (state + "\n" if state else "") + r.stderr[-2000:].decode(errors="replace")})
        if stop_on_fail:
            break
    return passed, failures


def grade_workspace(workspace: Path, lang: Lang, cases: list[Case], backend: str,
                    stop_on_fail=False) -> Grade:
    """Grade a copy of the workspace in a fresh sandbox: the grading build
    (sanitizers for C and C++), then every case by byte comparison."""
    with tempfile.TemporaryDirectory(prefix="lr-grade-") as tmp:
        copy_workspace(workspace, Path(tmp))
        with BACKENDS[backend](lang, Path(tmp)) as sb:
            b = sb.exec(lang.grade_build or lang.build, timeout=BUILD_TIMEOUT)
            why = harness_fault(b)
            if why:
                raise HarnessError(why)
            log = (b.stdout + b.stderr).decode(errors="replace")[-4000:]
            if not b.ok:
                return Grade(False, 0, len(cases), log, seconds=b.seconds)
            passed, failures = run_cases(sb, lang, cases, stop_on_fail)
            return Grade(True, passed, len(cases), log, failures)
