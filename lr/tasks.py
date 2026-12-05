import hashlib
import importlib.util
import json
import os
import random
import re
from dataclasses import dataclass
from functools import cached_property
from pathlib import Path

from .langs import ROOT, Lang

TASKS_DIR = ROOT / "tasks"
OUT_DIR = Path(os.environ.get("LR_OUT", ROOT / "out"))
PUBLIC_CASES = 5
HIDDEN_MIN, HIDDEN_MAX = 30, 100


def release_seed() -> str:
    """Published results use a private seed, so hidden tests from the public
    tree are not the ones that decide a release."""
    return os.environ.get("LR_SEED", "dev")


@dataclass(frozen=True)
class Case:
    input: bytes
    expected: bytes


@dataclass(frozen=True)
class Task:
    id: str
    tier: str
    family: str
    title: str
    dir: Path

    @property
    def number(self) -> int:
        return int(re.match(r"[a-z](\d+)", self.id).group(1))

    @cached_property
    def spec(self) -> str:
        return (self.dir / "spec.md").read_text()

    @cached_property
    def gen(self):
        spec = importlib.util.spec_from_file_location(f"lr_gen_{self.id.replace('-', '_')}", self.dir / "gen.py")
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        return mod

    def reference(self, lang: Lang) -> Path:
        return self.dir / "ref" / lang.name / lang.source

    def examples(self) -> list[tuple[str, str]]:
        """The worked examples in spec.md, as (input, output) pairs."""
        pat = re.compile(r"Input:\n```\n(.*?)```\n+Output:\n```\n(.*?)```", re.S)
        return pat.findall(self.spec)

    def public(self) -> list[Case]:
        inputs = self.gen.public()
        if len(inputs) != PUBLIC_CASES:
            raise ValueError(f"{self.id}: {len(inputs)} public cases, want {PUBLIC_CASES}")
        return [Case(i.encode(), self.gen.solve(i).encode()) for i in inputs]

    def hidden(self, seed: str | None = None) -> list[Case]:
        seed = seed or release_seed()
        src = (self.dir / "gen.py").read_bytes()
        key = hashlib.sha256(src + seed.encode()).hexdigest()[:16]
        cache = OUT_DIR / "tests" / self.id / f"{key}.json"
        if cache.exists():
            data = json.loads(cache.read_text())
            return [Case(i.encode(), o.encode()) for i, o in data]
        rng = random.Random(f"{seed}:{self.id}")
        inputs = self.gen.hidden(rng)
        if not HIDDEN_MIN <= len(inputs) <= HIDDEN_MAX:
            raise ValueError(f"{self.id}: {len(inputs)} hidden cases, want {HIDDEN_MIN}-{HIDDEN_MAX}")
        data = [(i, self.gen.solve(i)) for i in inputs]
        cache.parent.mkdir(parents=True, exist_ok=True)
        cache.write_text(json.dumps(data))
        return [Case(i.encode(), o.encode()) for i, o in data]

    def prompt(self) -> str:
        """The user message: the spec, then the public cases verbatim."""
        parts = [self.spec.rstrip(), "", "## Public test cases", ""]
        for n, c in enumerate(self.public(), 1):
            parts += [f"### Public case {n}", "", "Input:", "```", c.input.decode().rstrip("\n"), "```", "",
                      "Output:", "```", c.expected.decode().rstrip("\n"), "```", ""]
        parts.append("Each input and output ends with a single newline.")
        return "\n".join(parts) + "\n"


def load_all() -> list[Task]:
    tasks = []
    for meta in sorted(TASKS_DIR.glob("*/task.json")):
        d = json.loads(meta.read_text())
        tasks.append(Task(id=d["id"], tier=d["tier"], family=d.get("family", d["id"]),
                          title=d["title"], dir=meta.parent))
    return tasks


def select(ids: list[str] | None) -> list[Task]:
    tasks = load_all()
    if not ids:
        return tasks
    out = []
    for want in ids:
        hit = [t for t in tasks if t.id == want or t.id.startswith(want + "-") or t.tier == want.upper()]
        if not hit:
            raise SystemExit(f"no task matches {want!r}")
        out += [t for t in hit if t not in out]
    return out
