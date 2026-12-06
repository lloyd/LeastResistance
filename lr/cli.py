import argparse
import re
import sys

from . import langs as L
from . import tasks as T


def _langs(arg):
    return [L.get(n) for n in arg.split(",")] if arg else list(L.LANGS.values())


def _tasks(arg):
    return T.select(arg.split(",") if arg else None)


def cmd_images(a):
    from .sandbox import build_images, load_images, save_images
    if a.load:
        load_images(a.load)
        return
    langs = _langs(a.langs)
    if not a.no_build:
        build_images(langs, quiet=a.quiet, network=a.network, proxy=a.proxy, registry=a.registry)
    if a.save:
        save_images(langs, a.save)


def _provider(a):
    from .providers import make, parse_opts
    return make(a.provider, a.model, a.effort, parse_opts(a.opt))


def cmd_doctor(a):
    from .doctor import doctor
    provider = _provider(a) if a.provider else None
    sys.exit(0 if doctor(_langs(a.langs), a.backend, provider) else 1)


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
    from .run import run
    from .tasks import PUBLIC_SEED, release_seed
    if release_seed() == PUBLIC_SEED and not a.public_seed:
        raise SystemExit("LR_SEED is not set, so hidden tests would come from the public seed and anyone could "
                         "regenerate them. Set LR_SEED to a private value, or pass --public-seed for an "
                         "unofficial run.")
    provider = _provider(a)
    if not a.skip_preflight:
        from .doctor import preflight
        preflight(_langs(a.langs), a.backend)
    run_id = a.run_id or re.sub(r"[^A-Za-z0-9._-]+", "_", f"{provider.name}-{provider.model}"
                                + (f"-{a.effort}" if a.effort else ""))
    rows = run(provider, _tasks(a.tasks), _langs(a.langs), a.trials, a.backend, run_id, a.jobs)
    print(f"{sum(r['pass'] for r in rows)}/{len(rows)} new trials passed; rows in out/runs/{run_id}/trials.jsonl")


def cmd_score(a):
    from .analysis import load_rows
    from .report import print_scores
    dropped = []
    rows = load_rows(a.runs, dropped)
    print_scores(rows, sorted({r["run"] for r in rows}), len(dropped))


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
    dropped = []
    rows = load_rows([a.run, *panel, *extra], dropped)
    print(write_report(rows, a.run, panel=panel, base=a.base, previous=a.previous,
                       dropped=sum(1 for r in dropped if r["run"] == a.run)))


def main(argv=None):
    p = argparse.ArgumentParser(prog="lr", description="LeastResistance benchmark")
    sub = p.add_subparsers(dest="cmd", required=True)

    def common(sp, backend=True):
        sp.add_argument("--tasks", help="comma-separated tiers (A) or prefixes of task ids (a01, c0, d16-x-camp)")
        sp.add_argument("--langs", help="comma-separated languages: " + ",".join(L.LANGS))
        if backend:
            sp.add_argument("--backend", choices=["docker", "local"], default="docker")
        sp.add_argument("--jobs", type=int, default=4)

    def provider_args(sp, default):
        sp.add_argument("--provider", default=default,
                        help="anthropic, reference, or a plug-in as module:Class or path/file.py:Class")
        sp.add_argument("--opt", action="append", metavar="KEY=VALUE",
                        help="provider option, repeatable (anthropic: platform, base_url, header, cert, key, ca, "
                             "region, project, token_count)")
        sp.add_argument("--model", help="model id; default depends on the provider")
        sp.add_argument("--effort", help="reasoning effort; default is the provider's own")

    sp = sub.add_parser("images", help="build the pinned language images, or save or load them")
    sp.add_argument("--langs")
    sp.add_argument("--quiet", action="store_true")
    sp.add_argument("--network", help="build network, e.g. host when the registry is only reachable that way")
    sp.add_argument("--proxy", action="store_true",
                    help="pass this shell's HTTP(S)_PROXY and NO_PROXY to the build; add --network host "
                         "when the proxy listens on loopback")
    sp.add_argument("--registry", help="registry mirror for the pinned base images (default docker.io)")
    sp.add_argument("--save", metavar="TARBALL", help="after building, write the images to one tarball")
    sp.add_argument("--no-build", action="store_true", help="with --save, save what is already built")
    sp.add_argument("--load", metavar="TARBALL", help="load images from a tarball instead of building")
    sp.set_defaults(fn=cmd_images)

    sp = sub.add_parser("doctor", help="check runtime, images, toolchains and (with --provider) the model")
    sp.add_argument("--langs")
    sp.add_argument("--backend", choices=["docker", "local"], default="docker")
    provider_args(sp, None)
    sp.set_defaults(fn=cmd_doctor)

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
    provider_args(sp, "anthropic")
    sp.add_argument("--trials", type=int, default=5)
    sp.add_argument("--skip-preflight", action="store_true", help="do not check each language's a01 reference first")
    sp.add_argument("--public-seed", action="store_true",
                    help="allow hidden tests from the public seed; the run is marked unofficial")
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
