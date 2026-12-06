from pathlib import Path

from .langs import Lang
from .tasks import Task


def prepare(ws: Path, lang: Lang, task: Task, with_reference=False):
    """Fill an empty workspace: the build manifest, the task's library files
    (tier C), the program a task asks the model to change (start/<lang>/) and,
    for verification, the reference solution."""
    ws.mkdir(parents=True, exist_ok=True)
    for rel, content in lang.manifest.items():
        (ws / rel).write_text(content)
    if task.libs:
        from .libs import install
        from .tasks import release_seed
        install(ws, list(task.libs), lang, release_seed(), task.default_fixtures())
    start = task.dir / "start" / lang.name
    if start.is_dir():
        for f in sorted(start.rglob("*")):
            rel = f.relative_to(start)
            # Tool caches left by running a linter in place are not part of the program.
            if f.is_file() and not any(part.startswith(".") or part == "__pycache__" for part in rel.parts):
                dst = ws / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                dst.write_text(task.render(f.read_text(), lang))
    if with_reference:
        dst = ws / lang.source
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_text(task.reference_text(lang))
