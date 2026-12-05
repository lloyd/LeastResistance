"""Tier C libraries: templates rendered per release.

A template marks every library function as @@name, with name in snake_case.
Rendering gives it the release's name for that function in the language's
own case. Inside the parentheses that follow a marker, «a, b, c» marks the
function's logical parameters; rendering permutes them with a permutation
fixed by the release seed and the function, so definitions, call sites and
the API reference all agree. Receivers, handles and out-parameters stay
outside «» and keep their place."""
import hashlib
import importlib.util
import json
import random
import re
import sys
from functools import cache
from pathlib import Path

from .langs import ROOT, Lang

LIBS_DIR = ROOT / "libs"
_MARK = re.compile(r"@@([a-z][a-z0-9_]*)")

# Where each language's port goes in the workspace, from the port's file name.
_PLACE = {"rust": "src/{f}", "go": "{lib}/{f}"}


def lib_names() -> list[str]:
    return sorted(p.parent.name for p in LIBS_DIR.glob("*/names.json"))


@cache
def _alternatives(lib: str) -> dict:
    return json.loads((LIBS_DIR / lib / "names.json").read_text())


@cache
def release_names(lib: str, seed: str) -> dict[str, str]:
    """Canonical function name to this release's name. Each library lists
    alternatives per function; the seed picks one, never a repeat."""
    out, used = {}, set()
    for name, alts in sorted(_alternatives(lib).items()):
        rng = random.Random(f"{seed}:{lib}:name:{name}")
        options = alts[:]
        rng.shuffle(options)
        pick = next((a for a in options if a not in used), None)
        if pick is None:
            raise ValueError(f"{lib}: no unused alternative for {name}")
        used.add(pick)
        out[name] = pick
    return out


def _permutation(lib, seed, name, n):
    p = list(range(n))
    random.Random(f"{seed}:{lib}:args:{name}:{n}").shuffle(p)
    return p


def case_for(lang: Lang | str, snake: str) -> str:
    lang = lang if isinstance(lang, str) else lang.name
    words = snake.split("_")
    if lang == "go":
        return "".join(w.capitalize() for w in words)
    if lang == "javascript":
        return words[0] + "".join(w.capitalize() for w in words[1:])
    return snake


def _split_top(s: str) -> list[str]:
    parts, depth, cur, quote = [], 0, [], None
    for ch in s:
        if quote:
            cur.append(ch)
            if ch == quote:
                quote = None
            continue
        if ch in "\"`":
            quote = ch
        elif ch in "([{<":
            depth += 1
        elif ch in ")]}>" and not (ch == ">" and cur and cur[-1] in "-="):
            depth -= 1
        elif ch == "," and depth == 0:
            parts.append("".join(cur))
            cur = []
            continue
        cur.append(ch)
    parts.append("".join(cur))
    return parts


def render(text: str, lib_of: dict[str, str], lang: str, seed: str | None) -> str:
    """Render markers. lib_of maps canonical function names to their library
    (names are unique across libraries); seed None keeps canonical names and
    order, as the oracle uses them."""
    names = {} if seed is None else {n: release_names(lib, seed)[n] for n, lib in lib_of.items()}
    out, i = [], 0
    while True:
        m = _MARK.search(text, i)
        if not m:
            out.append(text[i:])
            break
        name = m.group(1)
        if name not in lib_of:
            raise ValueError(f"@@{name} is in no library")
        out.append(text[i:m.start()])
        out.append(case_for(lang, names.get(name, name)))
        i = m.end()
        if text.startswith("(", i):
            j, depth = i, 0
            while True:
                c = text[j]
                depth += c == "("
                depth -= c == ")"
                j += 1
                if depth == 0:
                    break
            inner = render(text[i + 1:j - 1], lib_of, lang, seed)
            g = re.search(r"«(.*?)»", inner, re.S)
            if g:
                args = _split_top(g.group(1))
                if seed is not None:
                    perm = _permutation(lib_of[name], seed, name, len(args))
                    stripped = [a.strip() for a in args]
                    args = [stripped[k] for k in perm]
                    body = ", ".join(args)
                else:
                    body = g.group(1)
                inner = inner[:g.start()] + body + inner[g.end():]
            out.append("(" + inner + ")")
            i = j
    return "".join(out)


def name_index(libs) -> dict[str, str]:
    idx = {}
    for lib in libs:
        for n in _alternatives(lib):
            if n in idx:
                raise ValueError(f"@@{n} is in both {idx[n]} and {lib}")
            idx[n] = lib
    return idx


@cache
def all_names() -> dict[str, str]:
    return name_index(lib_names())


def port_files(lib: str, lang: Lang) -> list[Path]:
    d = LIBS_DIR / lib / lang.name
    return sorted(p for p in d.iterdir() if p.is_file()) if d.is_dir() else []


def install(ws: Path, libs: list[str], lang: Lang, seed: str, fixtures: dict[str, str]):
    """Put each library's port, its API reference and a fixture into a
    workspace, rendered for the release."""
    idx = all_names()
    shape = (LIBS_DIR / "_shape" / f"{lang.name}.md").read_text()
    for lib in libs:
        for f in port_files(lib, lang):
            rel = _PLACE.get(lang.name, "{f}").format(f=f.name, lib=lib)
            dst = ws / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_text(render(f.read_text(), idx, lang.name, seed))
        api = render((LIBS_DIR / lib / "API.md").read_text(), idx, lang.name, seed)
        (ws / f"{lib}.md").write_text(api.rstrip() + "\n\n" + shape.replace("{lib}", lib).replace("{LIB}", lib.upper()).rstrip() + "\n")
        (ws / fixture_file(lib)).write_text(fixtures.get(lib, ""))


def fixture_file(lib):
    return f"{lib}_fixture.txt"


def state_file(lib):
    return f"{lib}_state.txt"


def source_hash(libs) -> bytes:
    h = hashlib.sha256()
    for lib in sorted(libs):
        for p in sorted((LIBS_DIR / lib).rglob("*")):
            if p.is_file():
                h.update(p.name.encode() + p.read_bytes())
    return h.digest()


def oracle(lib: str, fixture: str):
    """A fresh copy of the Python port with canonical names and parameter
    order, loaded from fixture text and writing no files. The task's oracle
    drives it; ._dump() and ._calls give the state it must end in."""
    src = render((LIBS_DIR / lib / "python" / f"{lib}.py").read_text(), all_names(), "python", None)
    name = f"lr_oracle_{lib}_{id(fixture)}"
    spec = importlib.util.spec_from_loader(name, loader=None)
    mod = importlib.util.module_from_spec(spec)
    mod.__dict__["_ORACLE_FIXTURE"] = fixture
    sys.modules[name] = mod
    try:
        exec(compile(src, f"<oracle {lib}>", "exec"), mod.__dict__)
    finally:
        sys.modules.pop(name, None)
    return mod
