import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from .grade import grade_workspace
from .sandbox import BACKENDS
from .workspace import prepare


def verify_cell(task, lang, backend):
    """Lint the reference solution and grade it on public and hidden cases."""
    if not task.reference(lang).exists():
        return {"task": task.id, "lang": lang.name, "ok": False, "why": "no reference solution"}
    cases = task.public() + task.hidden()
    with tempfile.TemporaryDirectory(prefix="lr-verify-") as tmp:
        ws = Path(tmp)
        prepare(ws, lang, task, with_reference=True)
        with BACKENDS[backend](lang, ws) as sb:
            lint = sb.exec(lang.lint, timeout=120)
        g = grade_workspace(ws, lang, cases, backend, stop_on_fail=True)
    why = []
    if (task.dir / "start" / lang.name).is_dir():
        # A task that hands the model a program to change must not already be solved by it.
        with tempfile.TemporaryDirectory(prefix="lr-verify-start-") as tmp:
            prepare(Path(tmp), lang, task)
            start = grade_workspace(Path(tmp), lang, cases, backend, stop_on_fail=True)
        if start.ok:
            why.append("start: the starting program already passes every case")
        elif not start.built:
            why.append("start: the starting program does not build: " + start.build_log.strip()[-800:])
    if lint.timed_out:
        why.append("lint: timed out after 120 s")
    elif not lint.ok:
        why.append("lint: " + (lint.stdout + lint.stderr).decode(errors="replace").strip()[-1500:])
    if not g.built:
        why.append("build: " + g.build_log.strip())
    elif not g.ok:
        f = g.failures[0]
        why.append(f"case {f['case']} failed (exit {f['exit']}{', timeout' if f['timed_out'] else ''}) "
                   + f["stderr"].strip()[-800:])
    return {"task": task.id, "lang": lang.name, "ok": not why, "why": "\n".join(why)}


def verify(tasks, langs, backend, jobs=4):
    cells = [(t, l) for t in tasks for l in langs]
    with ThreadPoolExecutor(jobs) as pool:
        results = list(pool.map(lambda c: verify_cell(*c, backend), cells))
    bad = 0
    for r in results:
        if not r["ok"]:
            bad += 1
            print(f"FAIL {r['task']} {r['lang']}\n  " + r["why"].replace("\n", "\n  "))
    print(f"{len(results) - bad}/{len(results)} reference cells pass and lint clean ({backend})")
    return bad == 0
