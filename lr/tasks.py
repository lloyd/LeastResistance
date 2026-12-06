import hashlib
import importlib.util
import json
import os
import random
import re
import threading
from dataclasses import dataclass
from functools import cached_property
from pathlib import Path

from .langs import ROOT, Lang

TASKS_DIR = ROOT / "tasks"
OUT_DIR = Path(os.environ.get("LR_OUT", ROOT / "out"))
PUBLIC_CASES = 5
HIDDEN_MIN, HIDDEN_MAX = 30, 100
# Cells of one task run in parallel; one of them generates its hidden tests.
_GEN_LOCKS: dict = {}
_GEN_LOCKS_LOCK = threading.Lock()


def release_seed() -> str:
    """Published results use a private seed, so hidden tests from the public
    tree are not the ones that decide a release."""
    return os.environ.get("LR_SEED", PUBLIC_SEED)


PUBLIC_SEED = "dev"


def seed_key(seed: str | None = None) -> str:
    """Names a seed in rows without revealing it."""
    return hashlib.sha256((seed or release_seed()).encode()).hexdigest()[:12]


@dataclass(frozen=True)
class Case:
    input: bytes
    expected: bytes
    # Tier C: files written into the workspace before the run (fixtures), and
    # per library the state the run must leave and its call ceiling.
    files: tuple = ()
    state: tuple = ()


CEILING_FACTOR = 2


def _case(inp, out) -> Case:
    """A case from a generator's input and its oracle's answer. Tiers A and B
    use strings; tier C uses {"stdin", "fixtures"} and {"stdout", "state", "calls"}."""
    if isinstance(inp, str):
        return Case(inp.encode(), out.encode())
    from .libs import fixture_file
    files = tuple((fixture_file(lib), text.encode()) for lib, text in sorted(inp["fixtures"].items()))
    state = tuple((lib, dump.encode(), CEILING_FACTOR * max(1, out["calls"][lib]))
                  for lib, dump in sorted(out["state"].items()))
    return Case(inp["stdin"].encode(), out["stdout"].encode(), files, state)


@dataclass(frozen=True)
class Task:
    id: str
    tier: str
    family: str
    title: str
    dir: Path
    libs: tuple = ()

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

    def reference_text(self, lang: Lang, seed: str | None = None) -> str:
        return self.render(self.reference(lang).read_text(), lang, seed)

    def render(self, text: str, lang: Lang, seed: str | None = None) -> str:
        if not self.libs:
            return text
        from .libs import all_names, render
        return render(text, all_names(), lang.name, seed or release_seed())

    def default_fixtures(self) -> dict[str, str]:
        """Every public case shares one fixture per library: the one in the workspace."""
        if not self.libs:
            return {}
        fx = [i["fixtures"] for i in self.gen.public()]
        if any(f != fx[0] for f in fx):
            raise ValueError(f"{self.id}: public cases must share their fixtures")
        return fx[0]

    def examples(self) -> list[tuple[str, str]]:
        """The worked examples in spec.md, as (input, output) pairs."""
        pat = re.compile(r"Input:\n```\n(.*?)```\n+Output:\n```\n(.*?)```", re.S)
        return pat.findall(self.spec)

    def public(self) -> list[Case]:
        inputs = self.gen.public()
        if len(inputs) != PUBLIC_CASES:
            raise ValueError(f"{self.id}: {len(inputs)} public cases, want {PUBLIC_CASES}")
        return [_case(i, self.gen.solve(i)) for i in inputs]

    def hidden(self, seed: str | None = None) -> list[Case]:
        seed = seed or release_seed()
        src = (self.dir / "gen.py").read_bytes()
        if self.libs:
            from .libs import source_hash
            src += source_hash(self.libs)
        key = hashlib.sha256(src + seed.encode()).hexdigest()[:16]
        cache = OUT_DIR / "tests" / self.id / f"{key}.json"
        with _GEN_LOCKS_LOCK:
            lock = _GEN_LOCKS.setdefault(cache, threading.Lock())
        with lock:
            if cache.exists():
                data = json.loads(cache.read_text())
                return [_case(i, o) for i, o in data]
            rng = random.Random(f"{seed}:{self.id}")
            inputs = self.gen.hidden(rng)
            if not HIDDEN_MIN <= len(inputs) <= HIDDEN_MAX:
                raise ValueError(f"{self.id}: {len(inputs)} hidden cases, want {HIDDEN_MIN}-{HIDDEN_MAX}")
            data = [(i, self.gen.solve(i)) for i in inputs]
            cache.parent.mkdir(parents=True, exist_ok=True)
            # Another process may read the cache at any moment: it only ever sees a whole file.
            tmp = cache.with_suffix(f".{os.getpid()}.tmp")
            tmp.write_text(json.dumps(data))
            os.replace(tmp, cache)
        return [_case(i, o) for i, o in data]

    def prompt(self, lang: Lang | None = None) -> str:
        """The user message: the spec, then the public cases verbatim. Tier C
        specs name library functions as the language's port spells them."""
        spec = self.render(self.spec, lang) if lang else self.spec
        parts = [spec.rstrip(), "", "## Public test cases", ""]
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
                          title=d["title"], dir=meta.parent, libs=tuple(d.get("libs", ()))))
    return tasks


def select(ids: list[str] | None) -> list[Task]:
    tasks = load_all()
    if not ids:
        return tasks
    out = []
    for want in ids:
        hit = [t for t in tasks if t.tier == want.upper()] if len(want) == 1 else \
            [t for t in tasks if t.id.startswith(want)]
        if not hit:
            raise SystemExit(f"no task matches {want!r}")
        out += [t for t in hit if t not in out]
    return out
