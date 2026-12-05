import os
import re
import shutil
import subprocess
import tempfile
import time
import uuid
from dataclasses import dataclass
from pathlib import Path

from .langs import LANGS_DIR, ROOT, Lang

# Caps what one command may return. Hidden-test outputs are far smaller; a
# runaway print loop must not exhaust the harness's memory.
MAX_CAPTURE = 8 * 1024 * 1024
CPUS = "4"
MEMORY = "8g"


@dataclass
class Result:
    stdout: bytes
    stderr: bytes
    exit_code: int
    timed_out: bool
    seconds: float

    @property
    def ok(self) -> bool:
        return self.exit_code == 0 and not self.timed_out


def _run(argv, stdin, timeout, cwd=None, env=None) -> Result:
    start = time.monotonic()
    try:
        p = subprocess.run(argv, input=stdin or b"", capture_output=True, cwd=cwd, env=env,
                           timeout=timeout + 15)
        code, out, err = p.returncode, p.stdout, p.stderr
    except subprocess.TimeoutExpired as e:
        code, out, err = 124, e.stdout or b"", e.stderr or b""
    seconds = time.monotonic() - start
    return Result(out[:MAX_CAPTURE], err[:MAX_CAPTURE], code, code == 124, seconds)


class Sandbox:
    """A workspace plus a place to run the language's commands in it."""

    backend = "abstract"

    def __init__(self, lang: Lang, workspace: Path | None = None):
        self.lang = lang
        self._own_ws = workspace is None
        self.workspace = Path(workspace or tempfile.mkdtemp(prefix=f"lr-{lang.name}-"))
        self.workspace.mkdir(parents=True, exist_ok=True)

    def __enter__(self):
        self.start()
        return self

    def __exit__(self, *exc):
        self.stop()

    def start(self):
        pass

    def stop(self):
        if self._own_ws:
            shutil.rmtree(self.workspace, ignore_errors=True)

    def exec(self, cmd: str, stdin: bytes | None = None, timeout: float = 120,
             env: dict | None = None) -> Result:
        raise NotImplementedError

    def path(self, rel: str) -> Path:
        p = (self.workspace / rel).resolve()
        if p != self.workspace.resolve() and self.workspace.resolve() not in p.parents:
            raise ValueError(f"path escapes the workspace: {rel}")
        return p


class LocalSandbox(Sandbox):
    """Host toolchains, for development. Not the benchmark environment: no
    network isolation, no pinned versions, no resource limits."""

    backend = "local"

    def exec(self, cmd, stdin=None, timeout=120, env=None):
        cmd = cmd.replace("{lr}", str(LANGS_DIR / self.lang.name))
        full_env = {**os.environ, **self.lang.env, **(env or {})}
        argv = ["timeout", "-k", "2", str(timeout), "sh", "-c", cmd]
        return _run(argv, stdin, timeout, cwd=self.workspace, env=full_env)


def runtime() -> str:
    """The container runtime: docker (default) or podman, from LR_RUNTIME."""
    rt = os.environ.get("LR_RUNTIME", "docker")
    if rt not in ("docker", "podman"):
        raise SystemExit(f"LR_RUNTIME must be docker or podman, not {rt!r}")
    return rt


_RUNTIME_NAMES: dict = {}


def runtime_name() -> str:
    """What the runtime really is. A podman installed under the name docker
    answers to docker but says podman in its version."""
    rt = runtime()
    if rt not in _RUNTIME_NAMES:
        try:
            r = subprocess.run([rt, "--version"], capture_output=True, text=True, timeout=30)
            out = (r.stdout + r.stderr).lower()
        except (OSError, subprocess.TimeoutExpired):
            out = ""
        _RUNTIME_NAMES[rt] = "podman" if "podman" in out else rt
    return _RUNTIME_NAMES[rt]


def user_args(rt: str) -> list[str]:
    # Files written in /work must belong to the invoking user. Rootless podman
    # cannot switch to an arbitrary uid, but keep-id maps the user through.
    if rt == "podman":
        return ["--userns=keep-id"]
    return ["--user", f"{os.getuid()}:{os.getgid()}"]


class DockerSandbox(Sandbox):
    """The benchmark environment: the language's pinned image, no network,
    4 vCPU and 8 GB, the workspace bind-mounted at /work. Runs on docker or
    rootless podman (LR_RUNTIME=podman)."""

    backend = "docker"

    def start(self):
        self.rt = runtime()
        self.name = f"lr-{self.lang.name}-{uuid.uuid4().hex[:12]}"
        envs = []
        for k, v in {"HOME": "/tmp", **self.lang.env}.items():
            envs += ["-e", f"{k}={v}"]
        argv = [self.rt, "run", "-d", "--rm", "--name", self.name, "--network", "none",
                "--cpus", CPUS, "--memory", MEMORY, "--pids-limit", "1024", *user_args(self.rt),
                "-v", f"{self.workspace.resolve()}:/work", "-w", "/work", *envs,
                self.lang.image, "sleep", "infinity"]
        r = _run(argv, None, 60)
        if not r.ok:
            raise HarnessError(f"{self.rt} run failed: {r.stderr.decode(errors='replace').strip()}")

    def stop(self):
        subprocess.run([self.rt, "rm", "-f", self.name], capture_output=True)
        super().stop()

    def exec(self, cmd, stdin=None, timeout=120, env=None):
        cmd = cmd.replace("{lr}", "/opt/lr")
        envs = []
        for k, v in (env or {}).items():
            envs += ["-e", f"{k}={v}"]
        argv = [self.rt, "exec", "-i", *envs, self.name,
                "timeout", "-k", "2", str(timeout), "sh", "-c", cmd]
        return _run(argv, stdin, timeout)


BACKENDS = {"local": LocalSandbox, "docker": DockerSandbox}


class HarnessError(RuntimeError):
    """The environment failed, not the program: a missing tool or a dead
    container. Never scored as a model failure."""


_MISSING = re.compile(rb"(?:^|\n)(?:[^\s:]*sh: (?:line )?(?:\d+: )?)?([^\s:]+): (?:\d+: )?(?:not found|command not found)")


def harness_fault(r: Result) -> str | None:
    """Why a toolchain command failed for reasons outside the program, if it did."""
    err = r.stderr
    if b"Error response from daemon" in err or b"OCI runtime" in err or b"no such container" in err.lower():
        return err.decode(errors="replace").strip()[:300]
    if r.exit_code in (126, 127):
        for m in _MISSING.finditer(err):
            tool = m.group(1).decode(errors="replace")
            # ./main or ./target/... missing means the program was never built.
            if not tool.startswith("./"):
                return f"{tool}: not found"
    return None


def image_id(lang) -> str | None:
    r = subprocess.run([runtime(), "image", "inspect", "--format", "{{.Id}}", lang.image],
                       capture_output=True, text=True)
    return r.stdout.strip() or None


def build_images(langs, quiet=False, network=None, proxy=False, registry=None):
    """Build each language's image. The proxy CA, when one is configured, is
    passed as a build secret so it never lands in a layer. With proxy=True the
    host's proxy variables are passed as build arguments; behind a proxy that
    listens on the host's loopback, add network="host"."""
    rt = runtime()
    ca = os.environ.get("SSL_CERT_FILE") or os.environ.get("REQUESTS_CA_BUNDLE")
    for lang in langs:
        argv = [rt, "build", "-t", lang.image]
        if ca and Path(ca).exists():
            argv += ["--secret", f"id=ca,src={ca}"]
        if network:
            argv += ["--network", network]
        if registry:
            argv += ["--build-arg", f"REGISTRY={registry}"]
        if proxy:
            for k in ("HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy", "NO_PROXY", "no_proxy"):
                if os.environ.get(k):
                    argv += ["--build-arg", f"{k}={os.environ[k]}"]
        if quiet:
            argv.append("-q")
        argv.append(str(lang.dockerfile_dir()))
        print(f"building {lang.image}", flush=True)
        subprocess.run(argv, check=True, cwd=ROOT)


def save_images(langs, path: Path):
    """One tarball of every image, for hosts that cannot build them."""
    subprocess.run([runtime(), "save", "-o", str(path), *[l.image for l in langs]], check=True)


def load_images(path: Path):
    subprocess.run([runtime(), "load", "-i", str(path)], check=True)
