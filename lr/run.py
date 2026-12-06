import hashlib
import json
import subprocess
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from .grade import BUILD_TIMEOUT, RUN_TIMEOUT
from .langs import LANGS, ROOT
from .prompt import output_budget
from .sandbox import BACKENDS, runtime_name, sweep_stale
from .tasks import OUT_DIR, seed_key
from .trial import run_trial
from .workspace import prepare

_lock = threading.Lock()


def _key(task, lang):
    return f"{task.id}/{lang.name}"


def _load(path: Path) -> dict:
    return json.loads(path.read_text()) if path.exists() else {}


def _save(path: Path, data: dict):
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(data, indent=1, sort_keys=True))
    tmp.replace(path)


def calibrate(tasks, langs, backend, jobs=4) -> dict:
    """Time each reference solution's build and hidden-test runs on this host:
    the denominator that makes tool time comparable across hosts and languages."""
    path = OUT_DIR / "calibration" / f"{backend}.json"

    def cell(t, l):
        with tempfile.TemporaryDirectory(prefix="lr-cal-") as tmp:
            prepare(Path(tmp), l, t, with_reference=True)
            with BACKENDS[backend](l, Path(tmp)) as sb:
                b = sb.exec(l.build, timeout=BUILD_TIMEOUT)
                secs = b.seconds + sum(sb.exec(l.run, stdin=c.input, timeout=RUN_TIMEOUT).seconds for c in t.hidden())
        with _lock:
            data = _load(path)
            data[_key(t, l)] = round(secs, 3)
            _save(path, data)
        print(f"calibrated {_key(t, l)}: {secs:.2f}s", flush=True)

    with ThreadPoolExecutor(jobs) as pool:
        list(pool.map(lambda c: cell(*c), [(t, l) for t in tasks for l in langs]))
    return _load(path)


def ref_tokens(provider, task, lang) -> int:
    """Reference size in the model's own tokens, cached per tokenizer."""
    src = task.reference_text(lang)
    sha = hashlib.sha256(src.encode()).hexdigest()[:16]
    name = provider.tokenizer.replace("/", "_").replace(":", "_")
    path = OUT_DIR / "reftokens" / f"{name}.json"
    with _lock:
        hit = _load(path).get(_key(task, lang))
    if hit and hit["sha"] == sha:
        return hit["tokens"]
    n = provider.count_tokens(src)
    with _lock:
        data = _load(path)
        data[_key(task, lang)] = {"sha": sha, "tokens": n}
        _save(path, data)
    return n


def _git_sha() -> str:
    r = subprocess.run(["git", "describe", "--always", "--dirty", "--abbrev=12"], cwd=ROOT,
                       capture_output=True, text=True)
    return r.stdout.strip() or "unknown"


def task_budget(provider, task) -> int:
    """The task's output budget, from its largest reference in any language,
    so every language of the task gets the same one."""
    return output_budget(max(ref_tokens(provider, task, lang) for lang in LANGS.values()))


def run(provider, tasks, langs, trials, backend, run_id, jobs=4):
    """Run every (task, language, trial) not already in the run's rows."""
    rundir = OUT_DIR / "runs" / run_id
    rows_path = rundir / "trials.jsonl"
    rundir.mkdir(parents=True, exist_ok=True)
    provenance = {"commit": _git_sha(), "seed_key": seed_key()}
    if backend == "docker":
        swept = sweep_stale()
        if swept:
            print(f"removed {swept} containers left by runs that were killed", flush=True)
    meta = {"run": run_id, "provider": provider.name, "provider_base": provider.base_name(),
            "model": provider.model, **provider.settings(), "backend": backend,
            "runtime": runtime_name() if backend == "docker" else "host",
            **provenance, "started": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}
    if not (rundir / "meta.json").exists():
        (rundir / "meta.json").write_text(json.dumps(meta, indent=1))
    done = set()
    if rows_path.exists():
        for line in rows_path.read_text().splitlines():
            r = json.loads(line)
            done.add((r["task"], r["lang"], r["trial"]))
    cal = _load(OUT_DIR / "calibration" / f"{backend}.json")
    todo = [(t, l, i) for t in tasks for l in langs for i in range(trials) if (t.id, l.name, i) not in done]
    print(f"run {run_id}: {len(todo)} trials to go ({len(done)} done)", flush=True)

    def one(t, l, i):
        row = run_trial(provider, t, l, backend, ref_tokens(provider, t, l), cal.get(_key(t, l)),
                        rundir / "transcripts" / f"{t.id}-{l.name}-{i}.json",
                        max_output=task_budget(provider, t), provenance=provenance)
        row = {"run": run_id, "trial": i, **row}
        with _lock:
            with rows_path.open("a") as f:
                f.write(json.dumps(row) + "\n")
        print(f"{t.id} {l.name} #{i}: {'PASS' if row['pass'] else 'fail'} ({row['ended']}, "
              f"{row['tool_calls']} calls, {row['tokens_output']} out)", flush=True)
        return row

    with ThreadPoolExecutor(jobs) as pool:
        return list(pool.map(lambda c: one(*c), todo))
