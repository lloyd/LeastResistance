"""Which backend the tests use, and which languages they can exercise.

LR_TEST_BACKEND picks one. Otherwise the tests use docker when the runtime
answers and every image is built, and the host's toolchains when not. On the
host a language whose probe fails (a missing tool, or a same-named wrapper
that is not the tool) is skipped, never failed."""
import functools
import os
import subprocess
import unittest

from lr import langs
from lr.sandbox import image_id, runtime


def _docker_ready() -> bool:
    try:
        r = subprocess.run([runtime(), "version"], capture_output=True, timeout=20)
    except (OSError, subprocess.TimeoutExpired):
        return False
    return r.returncode == 0 and all(image_id(l) for l in langs.LANGS.values())


BACKEND = os.environ.get("LR_TEST_BACKEND") or ("docker" if _docker_ready() else "local")


@functools.cache
def usable(name: str) -> bool:
    if BACKEND == "docker":
        return True
    return subprocess.run(["sh", "-c", langs.get(name).probe], capture_output=True).returncode == 0


def needs(*names):
    missing = [n for n in names if not usable(n)]
    return unittest.skipIf(missing, f"local backend lacks the {', '.join(missing)} toolchain")
