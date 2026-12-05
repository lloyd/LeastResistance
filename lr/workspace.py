import shutil
from pathlib import Path

from .langs import Lang
from .tasks import Task


def prepare(ws: Path, lang: Lang, task: Task, with_reference=False):
    """Fill an empty workspace: the build manifest, the task's library files
    (tier C) and, for verification, the reference solution."""
    ws.mkdir(parents=True, exist_ok=True)
    for rel, content in lang.manifest.items():
        (ws / rel).write_text(content)
    lib = task.dir / "lib" / lang.name
    if lib.is_dir():
        shutil.copytree(lib, ws, dirs_exist_ok=True)
    if with_reference:
        dst = ws / lang.source
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(task.reference(lang), dst)
