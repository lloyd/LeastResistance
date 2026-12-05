import os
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


class DockerSandbox(Sandbox):
    """The benchmark environment: the language's pinned image, no network,
    4 vCPU and 8 GB, the workspace bind-mounted at /work."""

    backend = "docker"

    def start(self):
        self.name = f"lr-{self.lang.name}-{uuid.uuid4().hex[:12]}"
        envs = []
        for k, v in {"HOME": "/tmp", **self.lang.env}.items():
            envs += ["-e", f"{k}={v}"]
        argv = ["docker", "run", "-d", "--rm", "--name", self.name, "--network", "none",
                "--cpus", CPUS, "--memory", MEMORY, "--pids-limit", "1024",
                "--user", f"{os.getuid()}:{os.getgid()}",
                "-v", f"{self.workspace.resolve()}:/work", "-w", "/work", *envs,
                self.lang.image, "sleep", "infinity"]
        r = _run(argv, None, 60)
        if not r.ok:
            raise RuntimeError(f"docker run failed: {r.stderr.decode(errors='replace')}")

    def stop(self):
        subprocess.run(["docker", "rm", "-f", self.name], capture_output=True)
        super().stop()

    def exec(self, cmd, stdin=None, timeout=120, env=None):
        cmd = cmd.replace("{lr}", "/opt/lr")
        envs = []
        for k, v in (env or {}).items():
            envs += ["-e", f"{k}={v}"]
        argv = ["docker", "exec", "-i", *envs, self.name,
                "timeout", "-k", "2", str(timeout), "sh", "-c", cmd]
        return _run(argv, stdin, timeout)


BACKENDS = {"local": LocalSandbox, "docker": DockerSandbox}


def build_images(langs, quiet=False):
    """Build each language's image. The proxy CA, when one is configured, is
    passed as a build secret so it never lands in a layer."""
    ca = os.environ.get("SSL_CERT_FILE") or os.environ.get("REQUESTS_CA_BUNDLE")
    for lang in langs:
        argv = ["docker", "build", "-t", lang.image]
        if ca and Path(ca).exists():
            argv += ["--secret", f"id=ca,src={ca}"]
        if quiet:
            argv.append("-q")
        argv.append(str(lang.dockerfile_dir()))
        print(f"building {lang.image}", flush=True)
        subprocess.run(argv, check=True, cwd=ROOT)
