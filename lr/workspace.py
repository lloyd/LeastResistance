from pathlib import Path

from .langs import Lang
from .tasks import Task


def prepare(ws: Path, lang: Lang, task: Task, with_reference=False):
    """Fill an empty workspace: the build manifest, the task's library files
    (tier C) and, for verification, the reference solution."""
    ws.mkdir(parents=True, exist_ok=True)
    for rel, content in lang.manifest.items():
        (ws / rel).write_text(content)
    if task.libs:
        from .libs import install
        from .tasks import release_seed
        install(ws, list(task.libs), lang, release_seed(), task.default_fixtures())
    if with_reference:
        dst = ws / lang.source
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_text(task.reference_text(lang))
