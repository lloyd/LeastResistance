import os
import subprocess
import sys
import tempfile
from pathlib import Path

from .sandbox import BACKENDS, HarnessError, image_id, runtime, user_args
from .tasks import load_all
from .verify import verify_cell


class Report:
    def __init__(self):
        self.failed = 0

    def ok(self, what, detail=""):
        print(f"  ✓ {what}" + (f": {detail}" if detail else ""), flush=True)

    def bad(self, what, detail, fix=""):
        self.failed += 1
        print(f"  ✗ {what}: {detail}" + (f"\n      fix: {fix}" if fix else ""), flush=True)


def check_runtime(rep: Report) -> bool:
    rt = runtime()
    r = subprocess.run([rt, "version", "--format", "{{.Server.Version}}" if rt == "docker" else "{{.Version}}"],
                       capture_output=True, text=True)
    if r.returncode:
        rep.bad(f"{rt} runtime", (r.stderr or r.stdout).strip()[:200] or "not answering",
                "start the daemon, or set LR_RUNTIME=podman")
        return False
    rep.ok(f"{rt} runtime", r.stdout.strip())
    return True


def check_container(rep: Report, lang) -> bool:
    """Image present; a container starts as this user, writes /work as this
    user, and has every tool the language needs."""
    if not image_id(lang):
        rep.bad(f"{lang.name} image", f"{lang.image} not found",
                "python3 -m lr images (or: python3 -m lr images --load <tarball>)")
        return False
    with tempfile.TemporaryDirectory(prefix="lr-doctor-") as tmp:
        try:
            with BACKENDS["docker"](lang, Path(tmp)) as sb:
                w = sb.exec("touch probe && id -u")
                p = sb.exec(lang.probe)
        except HarnessError as e:
            hint = "set LR_RUNTIME=podman" if "setresuid" in str(e) else ""
            rep.bad(f"{lang.name} container", str(e)[:300], hint)
            return False
        f = Path(tmp, "probe")
        if not w.ok or not f.exists():
            rep.bad(f"{lang.name} container", "cannot write the workspace: " + w.stderr.decode(errors="replace")[:200],
                    f"user args were {' '.join(user_args(runtime()))}")
            return False
        if f.stat().st_uid != os.getuid():
            rep.bad(f"{lang.name} container", f"workspace files belong to uid {f.stat().st_uid}, not {os.getuid()}",
                    "with rootless podman set LR_RUNTIME=podman")
            return False
        if not p.ok:
            rep.bad(f"{lang.name} toolchain", (p.stdout + p.stderr).decode(errors="replace").strip()[:200],
                    "rebuild the image")
            return False
    rep.ok(f"{lang.name} container", f"{lang.image} {image_id(lang)[:19]}")
    return True


def check_host_toolchain(rep: Report, lang) -> bool:
    p = subprocess.run(["sh", "-c", lang.probe], capture_output=True, text=True)
    if p.returncode:
        rep.bad(f"{lang.name} host toolchain", (p.stdout + p.stderr).strip()[:200] or f"`{lang.probe}` failed",
                "install the tools, or use --backend docker")
        return False
    rep.ok(f"{lang.name} host toolchain")
    return True


def check_reference(rep: Report, lang, backend) -> bool:
    task = load_all()[0]
    try:
        r = verify_cell(task, lang, backend)
    except HarnessError as e:
        r = {"ok": False, "why": str(e)}
    if r["ok"]:
        rep.ok(f"{lang.name} reference {task.id}", "lints, builds and passes")
    else:
        rep.bad(f"{lang.name} reference {task.id}", r["why"].strip()[:300])
    return r["ok"]


def check_provider(rep: Report, provider):
    try:
        rep.ok(f"{provider.name} model call", provider.check())
    except Exception as e:
        rep.bad(f"{provider.name} model call", f"{type(e).__name__}: {e}"[:300],
                "check credentials and --opt base_url / header / cert / platform")
        return
    try:
        n = provider.count_tokens("fn main() {}\n")
        mode = getattr(provider, "token_count", "")
        rep.ok("token counting", f"{n} tokens for a 13-byte program" + (f" ({mode})" if mode else ""))
    except Exception as e:
        rep.bad("token counting", f"{type(e).__name__}: {e}"[:300], "--opt token_count=probe")


def doctor(langs, backend, provider=None) -> bool:
    rep = Report()
    print("python")
    if sys.version_info < (3, 12):
        rep.bad("python", sys.version.split()[0], "Python 3.12 or later")
    else:
        rep.ok("python", sys.version.split()[0])
    print(f"backend {backend}")
    if backend == "docker" and not check_runtime(rep):
        langs = []
    for lang in langs:
        good = check_container(rep, lang) if backend == "docker" else check_host_toolchain(rep, lang)
        if good:
            check_reference(rep, lang, backend)
    if provider:
        print(f"provider {provider.name} {provider.model}")
        check_provider(rep, provider)
    print("all checks passed" if not rep.failed else f"{rep.failed} check(s) failed")
    return not rep.failed


def preflight(langs, backend):
    """Before a run: every language's a01 reference must pass in this backend,
    or every trial would fail for the harness's reasons."""
    bad = []
    for lang in langs:
        try:
            r = verify_cell(load_all()[0], lang, backend)
        except HarnessError as e:
            r = {"ok": False, "why": str(e)}
        if not r["ok"]:
            bad.append(f"{lang.name}: {r['why'].strip()[:300]}")
    if bad:
        raise SystemExit("preflight failed; nothing was run. Fix the environment "
                         "(python3 -m lr doctor) or pass --skip-preflight.\n  " + "\n  ".join(bad))
