import argparse
import sys

from . import langs as L
from . import tasks as T


def _langs(arg):
    return [L.get(n) for n in arg.split(",")] if arg else list(L.LANGS.values())


def _tasks(arg):
    return T.select(arg.split(",") if arg else None)


def cmd_images(a):
    from .sandbox import build_images
    build_images(_langs(a.langs), quiet=a.quiet)


def cmd_gen(a):
    for t in _tasks(a.tasks):
        h = t.hidden()
        print(f"{t.id}: {len(t.public())} public, {len(h)} hidden (seed {T.release_seed()!r})")


def cmd_verify(a):
    from .verify import verify
    sys.exit(0 if verify(_tasks(a.tasks), _langs(a.langs), a.backend, a.jobs) else 1)


def cmd_calibrate(a):
    from .run import calibrate
    calibrate(_tasks(a.tasks), _langs(a.langs), a.backend, a.jobs)


def cmd_run(a):
    from .providers import make
    from .run import run
    provider = make(a.provider, a.model, a.effort)
    run_id = a.run_id or f"{provider.name}-{provider.model}" + (f"-{a.effort}" if a.effort else "")
    rows = run(provider, _tasks(a.tasks), _langs(a.langs), a.trials, a.backend, run_id, a.jobs)
    print(f"{sum(r['pass'] for r in rows)}/{len(rows)} new trials passed; rows in out/runs/{run_id}/trials.jsonl")


def cmd_score(a):
    from .analysis import load_rows
    from .report import print_scores
    rows = load_rows(a.runs)
    print_scores(rows, sorted({r["run"] for r in rows}))


def cmd_compare(a):
    from .analysis import load_rows
    from .report import main_compare
    rows = load_rows(sorted({x.split(":")[0] for x in (a.a, a.b)}))
    main_compare(rows, a.a, a.b, a.versions)


def cmd_report(a):
    from .analysis import load_rows
    from .report import write_report
    panel = a.panel.split(",") if a.panel else []
    extra = [x for x in [a.base, a.previous] if x]
    rows = load_rows([a.run, *panel, *extra])
    print(write_report(rows, a.run, panel=panel, base=a.base, previous=a.previous))


def main(argv=None):
    p = argparse.ArgumentParser(prog="lr", description="LeastResistance benchmark")
    sub = p.add_subparsers(dest="cmd", required=True)

    def common(sp, backend=True):
        sp.add_argument("--tasks", help="comma-separated task ids, id prefixes (a01) or tiers (A)")
        sp.add_argument("--langs", help="comma-separated languages: " + ",".join(L.LANGS))
        if backend:
            sp.add_argument("--backend", choices=["docker", "local"], default="docker")
        sp.add_argument("--jobs", type=int, default=4)

    sp = sub.add_parser("images", help="build the pinned language images")
    sp.add_argument("--langs")
    sp.add_argument("--quiet", action="store_true")
    sp.set_defaults(fn=cmd_images)

    sp = sub.add_parser("gen", help="generate public and hidden tests")
    sp.add_argument("--tasks")
    sp.set_defaults(fn=cmd_gen)

    sp = sub.add_parser("verify", help="check every reference solution: lint clean, all tests pass")
    common(sp)
    sp.set_defaults(fn=cmd_verify)

    sp = sub.add_parser("calibrate", help="time reference solutions on this host")
    common(sp)
    sp.set_defaults(fn=cmd_calibrate)

    sp = sub.add_parser("run", help="run trials and append one row per trial")
    common(sp)
    sp.add_argument("--provider", choices=["anthropic", "reference"], default="anthropic")
    sp.add_argument("--model", help="model id; default depends on the provider")
    sp.add_argument("--effort", help="reasoning effort; default is the provider's own")
    sp.add_argument("--trials", type=int, default=5)
    sp.add_argument("--run-id", help="directory under out/runs; rerunning resumes it")
    sp.set_defaults(fn=cmd_run)

    sp = sub.add_parser("score", help="language scores, subtotals, resistance and cost for runs")
    sp.add_argument("runs", nargs="+", help="run ids, run directories or trials.jsonl files")
    sp.set_defaults(fn=cmd_score)

    sp = sub.add_parser("compare", help="paired comparison with a bootstrap interval")
    sp.add_argument("a", help="RUN:LANG, or with --versions the old RUN")
    sp.add_argument("b", help="RUN:LANG, or with --versions the new RUN")
    sp.add_argument("--versions", action="store_true", help="new minus old on every cell")
    sp.set_defaults(fn=cmd_compare)

    sp = sub.add_parser("report", help="write the Markdown report for a run to out/reports/")
    sp.add_argument("run")
    sp.add_argument("--panel", help="comma-separated reference-panel runs, for the nativeness index")
    sp.add_argument("--base", help="base-model run, for fine-tune questions")
    sp.add_argument("--previous", help="previous-version run")
    sp.set_defaults(fn=cmd_report)

    a = p.parse_args(argv)
    a.fn(a)
