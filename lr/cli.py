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

    a = p.parse_args(argv)
    a.fn(a)
