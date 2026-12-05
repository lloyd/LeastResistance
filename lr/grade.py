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


def run_cases(sb, lang: Lang, cases: list[Case], stop_on_fail=False) -> tuple[int, list]:
    env = SANITIZER_ENV if lang.grade_build else None
    passed, failures = 0, []
    for n, c in enumerate(cases):
        r = sb.exec(lang.run, stdin=c.input, timeout=RUN_TIMEOUT, env=env)
        why = harness_fault(r)
        if why:
            raise HarnessError(why)
        if r.ok and r.stdout == c.expected:
            passed += 1
            continue
        failures.append({"case": n, "exit": r.exit_code, "timed_out": r.timed_out,
                         "stderr": r.stderr[-2000:].decode(errors="replace")})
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
