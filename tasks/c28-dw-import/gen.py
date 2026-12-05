import re

from lr.libs import oracle

FIXTURE = """doc readme 6
node 1 0 root
node 2 1 section Readme
node 3 2 para
node 4 3 span plain Start here.
attr 2 id top
"""

_STYLE = {"*": "bold", "_": "italic", "`": "code"}
_ORDERED = re.compile(r"\d+\. ")


def segments(text):
    """(style, text) runs of a marked-up text."""
    out, plain, i = [], "", 0
    while i < len(text):
        ch = text[i]
        j = text.find(ch, i + 1) if ch in _STYLE else -1
        if j > i + 1:
            if plain:
                out.append(("plain", plain))
                plain = ""
            out.append((_STYLE[ch], text[i + 1:j]))
            i = j + 1
        else:
            plain += ch
            i += 1
    if plain:
        out.append(("plain", plain))
    return out


def _classify(line):
    if line.startswith("#"):
        level = len(line) - len(line.lstrip("#"))
        if line[level:level + 1] == " ":
            return "heading", level, line[level + 1:]
    if line.startswith("- "):
        return "bullet", 0, line[2:]
    m = _ORDERED.match(line)
    if m:
        return "ordered", 0, line[m.end():]
    if line.startswith("| ") and line.endswith(" |") and len(line) >= 4:
        return "row", 0, line[2:-2].split(" | ")
    if line.startswith("@") and "=" in line:
        return "attr", 0, line[1:]
    return "para", 0, line


class _Import:
    def __init__(self, lib, b):
        self.lib, self.b = lib, b
        self.sections, self.open = 0, None

    def inline(self, whole, opener, closer, text):
        segs = segments(text)
        if len(segs) == 1 and segs[0][0] == "plain":
            whole(segs[0][1])
            return
        opener()
        for style, t in segs:
            if style == "plain":
                self.b.dw_plain(t)
            else:
                self.b.dw_styled(t, style)
        closer()

    def end_block(self):
        if self.open == "table":
            self.b.dw_close_table()
        elif self.open is not None:
            self.b.dw_close_list()
        self.open = None

    def line(self, kind, level, arg):
        b = self.b
        if kind == "attr":
            key, _, value = arg.partition("=")
            b.dw_attr(key, value)
            return
        if kind in ("bullet", "ordered"):
            if self.open != kind:
                self.end_block()
                b.dw_open_list(kind == "ordered")
                self.open = kind
            self.inline(b.dw_item, b.dw_open_item, b.dw_close_item, arg)
            return
        if kind == "row":
            if self.open != "table":
                self.end_block()
                b.dw_open_table(len(arg))
                self.open = "table"
            b.dw_open_row()
            for cell in arg:
                self.inline(b.dw_cell, b.dw_open_cell, b.dw_close_cell, cell)
            b.dw_close_row()
            return
        self.end_block()
        if kind == "heading":
            while self.sections >= level:
                b.dw_close_section()
                self.sections -= 1
            b.dw_open_section(arg)
            self.sections += 1
        else:
            self.inline(b.dw_para, b.dw_open_para, b.dw_close_para, arg)

    def finish(self):
        self.end_block()
        for _ in range(self.sections):
            self.b.dw_close_section()
        return self.b.dw_commit()


def solve(case):
    lib = oracle("docweave", case["fixtures"]["docweave"])
    c = lib.connect()
    out = []
    name, imp, skip = None, None, False
    for n, line in enumerate(case["stdin"].splitlines(), 1):
        if name is None:
            name, skip = line.split(" ", 1)[1], False
            try:
                imp = _Import(lib, c.dw_begin(name))
            except lib.Error as e:
                out.append(f"{name}: {e.kind} at line {n}")
                skip = True
            continue
        if line == "end":
            if not skip:
                try:
                    out.append(f"{name}: {imp.finish()} nodes")
                except lib.Error as e:
                    out.append(f"{name}: {e.kind} at line {n}")
                    imp.b.dw_abandon()
            name = None
            continue
        if skip:
            continue
        try:
            imp.line(*_classify(line))
        except lib.Error as e:
            out.append(f"{name}: {e.kind} at line {n}")
            imp.b.dw_abandon()
            skip = True
    return {"stdout": "".join(x + "\n" for x in out), "state": {"docweave": c._dump()}, "calls": {"docweave": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"docweave": fixture}}


EXAMPLE_1 = """doc notes
# Notes
Plain words here.
A *bold* claim and `code`.
## Steps
1. mix
2. bake _slowly_
@id=steps
- tip
end
"""

EXAMPLE_2 = """doc grid
@lang=en
| a | b |
| *c* | d |
Under the grid.
end
doc readme
# Again
end
doc grid2
| a | b |
| c |
end
"""

EXAMPLE_3 = """doc odd
Both 2*3 and a_b stay plain.
@Key=x
end
doc odd
# Odd
**Odd* one out
end
"""


def public():
    return [
        _case(EXAMPLE_1),
        _case(EXAMPLE_2),
        _case(EXAMPLE_3),
        _case("doc wide\n| 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 |\nend\ndoc long\n# "
              + "x" * 64 + "\n" + "y" * 65 + "\nend\n"),
        _case("doc deep\n# a\n## b\n### c\n#### d\ntext\n# e\n- one\n- two\n3. three\n| p |\n| q |\n@id=q\nend\n"),
    ]


_WORDS = ["oak", "pine", "fern", "moss", "reed", "sage", "rush", "vine", "kelp", "lichen", "birch", "aspen"]


def _text(rng, lo=1, hi=5):
    words = [rng.choice(_WORDS) for _ in range(rng.randint(lo, hi))]
    for _ in range(rng.choice([0, 0, 1, 2])):
        i = rng.randrange(len(words))
        mark = rng.choice("*_`")
        words[i] = mark + words[i] + mark
    if rng.random() < 0.08:
        words.insert(rng.randrange(len(words) + 1), rng.choice(["*", "_", "`", "a_b", "**", "2*3"]))
    return " ".join(words)


def _doc_lines(rng, broken):
    lines, level = [], 0
    for _ in range(rng.randint(1, 14)):
        r = rng.random()
        if r < 0.2:
            level = rng.randint(1, level + 1) if level < 4 else rng.randint(1, level)
            lines.append("#" * level + " " + " ".join(rng.choice(_WORDS) for _ in range(rng.randint(1, 3))))
        elif r < 0.45:
            lines.append(_text(rng, 1, 8))
        elif r < 0.65:
            ordered = rng.random() < 0.5
            for k in range(rng.randint(1, 4)):
                lines.append((f"{k + 1}. " if ordered else "- ") + _text(rng, 1, 4))
        elif r < 0.8:
            cols = rng.randint(1, 4)
            for _ in range(rng.randint(1, 3)):
                lines.append("| " + " | ".join(_text(rng, 1, 2) for _ in range(cols)) + " |")
        else:
            lines.append(f"@{rng.choice(['id', 'role', 'lang'])}={rng.choice(['a', 'main', 'x1', 'en', 'v.2'])}")
    if broken:
        i = rng.randrange(len(lines) + 1)
        r = rng.random()
        if r < 0.35:
            lines.insert(i, "| " + " | ".join(_text(rng, 1, 1) for _ in range(rng.choice([2, 3]))) + " |")
            lines.insert(i + 1, "| " + _text(rng, 1, 1) + " |")
        elif r < 0.55:
            lines.insert(i, " ".join(rng.choice(_WORDS) for _ in range(14)))
        elif r < 0.75:
            lines.insert(i, rng.choice(["@ID=x", "@id=X", "@id=a b", "@=v"]))
        elif r < 0.85:
            lines.insert(i, "| " + " | ".join("c" for _ in range(9)) + " |")
        else:
            lines.insert(i, "# " + "t" * rng.choice([64, 65]))
    return lines


def hidden(rng):
    cases = []
    for n in range(40):
        existing = rng.sample(["readme", "alpha", "beta", "notes"], rng.randint(0, 3))
        fixture = "".join(f"doc {e} 2\nnode 1 0 root\n" for e in existing)
        lines, used = [], list(existing)
        for k in range(rng.randint(1, 6 if n < 30 else 25)):
            r = rng.random()
            if r < 0.15 and used:
                name = rng.choice(used)
            elif r < 0.22:
                name = rng.choice(["Bad", "a-b", "z" * 17])
            else:
                name = f"{rng.choice(['doc', 'page', 'memo', 'spec'])}{k}"
            used.append(name)
            lines.append(f"doc {name}")
            lines += _doc_lines(rng, rng.random() < 0.4)
            lines.append("end")
        cases.append(_case("".join(x + "\n" for x in lines), fixture))
    return cases
