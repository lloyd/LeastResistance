import random

from lr.libs import oracle

_WORDS = ["alpha", "brook", "cinder", "delta", "ember", "fable", "grove", "harbor", "isle", "juniper",
          "kestrel", "lantern", "meadow", "nectar", "orbit", "pebble", "quartz", "ridge", "summit", "thistle"]
_TAGS = ["intro", "body", "notes", "faq", "usage", "setup", "limits", "credits", "changes", "terms"]


def _words(rng, lo, hi):
    return " ".join(rng.choice(_WORDS) for _ in range(rng.randint(lo, hi)))


def _title(rng):
    return _words(rng, 1, 3).capitalize()


class _Gen:
    """A random document in fixture form: ids are a shuffled range with gaps,
    as edits leave them, and lines come in document order."""

    def __init__(self, rng, tags=_TAGS, attr_rate=0.3, key="id"):
        self.rng, self.tags, self.attr_rate, self.key = rng, list(tags), attr_rate, key
        self.nodes = []

    def node(self, parent, kind, extra=""):
        self.nodes.append([parent, kind, extra, []])
        return len(self.nodes) - 1

    def attr(self, i, k, v):
        self.nodes[i][3].append((k, v))

    def maybe_tag(self, i):
        if self.tags and self.rng.random() < self.attr_rate:
            self.attr(i, self.key, self.tags.pop(self.rng.randrange(len(self.tags))))

    def spans(self, parent, plain_only=False):
        rng = self.rng
        for j in range(rng.choice([1, 1, 1, 2, 3])):
            style = "plain" if plain_only or j % 2 == 0 else rng.choice(["bold", "italic", "code"])
            text = _words(rng, 1, 4)
            if style == "plain" and j > 0:
                text = " " + text
            if style == "plain" and rng.random() < 0.3:
                text += " "
            self.node(parent, "span", f"{style} {text}")

    def block(self, parent, depth, budget):
        rng = self.rng
        r = rng.random()
        if r < 0.45:
            p = self.node(parent, "para")
            self.spans(p)
        elif r < 0.65:
            lst = self.node(parent, "list", rng.choice(["ordered", "bullet"]))
            for _ in range(rng.randint(0, 4)):
                self.spans(self.node(lst, "item"), plain_only=rng.random() < 0.5)
            p = lst
        elif r < 0.8:
            cols = rng.randint(1, 4)
            p = self.node(parent, "table", str(cols))
            for _ in range(rng.randint(0, 3)):
                row = self.node(p, "row")
                for _ in range(cols):
                    cell = self.node(row, "cell")
                    if rng.random() < 0.85:
                        self.spans(cell, plain_only=True)
        else:
            p = self.section(parent, depth + 1, budget // 2)
        self.maybe_tag(p)
        return p

    def section(self, parent, depth, budget):
        s = self.node(parent, "section", _title(self.rng))
        if depth < 4:
            for _ in range(self.rng.randint(0, max(0, budget))):
                self.block(s, depth, budget - 1)
        return s

    def doc(self, sections=(1, 4), budget=4):
        root = self.node(None, "root")
        if self.rng.random() < 0.4:
            self.block(root, 0, 1)
        for _ in range(self.rng.randint(*sections)):
            self.maybe_tag(self.section(root, 1, budget))
        return root

    def text(self, name):
        rng = self.rng
        ids = list(range(1, len(self.nodes) + rng.randint(0, 12) + 1))
        rng.shuffle(ids)
        ids = ids[:len(self.nodes)]
        if rng.random() < 0.3:
            ids = sorted(ids)
        nxt = max(ids) + 1 + rng.randint(0, 5)
        out = [f"doc {name} {nxt}"]
        for i, (parent, kind, extra, attrs) in enumerate(self.nodes):
            pid = 0 if parent is None else ids[parent]
            out.append(f"node {ids[i]} {pid} {kind}" + (f" {extra}" if extra else ""))
            out.extend(f"attr {ids[i]} {k} {v}" for k, v in sorted(attrs))
        return out


FIXTURE = """doc notes 4
node 1 0 root
node 2 1 para
node 3 2 span plain Already here.
snag 3
snag 12
stall 2
"""


class _Plan:
    """Fills a builder from one document's body lines."""

    def __init__(self, body):
        self.body = body

    def __call__(self, b):
        section = listing = False
        for line in self.body:
            if line.startswith("- "):
                if not listing:
                    b.dw_open_list(False)
                    listing = True
                b.dw_item(line[2:])
                continue
            if line.startswith("@") and "=" in line:
                key, _, value = line[1:].partition("=")
                b.dw_attr(key, value)
                continue
            if listing:
                b.dw_close_list()
                listing = False
            if line.startswith("# "):
                if section:
                    b.dw_close_section()
                b.dw_open_section(line[2:])
                section = True
            else:
                b.dw_para(line)
        if listing:
            b.dw_close_list()
        if section:
            b.dw_close_section()


def _make(lib, c, name, body):
    """Builds one document, trying again after store failures."""
    for attempt in range(1, 4):
        try:
            made = c.dw_build(name, _Plan(body))
            return f"{name}: {made} nodes, attempt {attempt}"
        except (lib.Broken, lib.Busy) as e:
            last = e.kind
        except lib.Error as e:
            return f"{name}: {e.kind}"
    return f"{name}: gave up ({last})"


def solve(case):
    lib = oracle("docweave", case["fixtures"]["docweave"])
    c = lib.connect()
    out = []
    head, body = None, []
    for line in case["stdin"].splitlines():
        if head is None:
            head, body = line.split(" "), []
        elif line != "end":
            body.append(line)
        else:
            op, name = head
            head = None
            if op == "redo":
                try:
                    if c.dw_exists(name):
                        c.dw_drop(name)
                except lib.Error as e:
                    out.append(f"{name}: {e.kind}")
                    continue
            out.append(_make(lib, c, name, body))
    return {"stdout": "".join(x + "\n" for x in out), "state": {"docweave": c._dump()}, "calls": {"docweave": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"docweave": fixture}}


EXAMPLE_1 = """doc plan
# Goals
Ship it.
- fast
- safe
@owner=ann
end
"""

EXAMPLE_2 = """doc tiny
Hello.
end
doc notes
Again.
end
redo notes
# Fresh
New words.
end
doc after
Done.
end
"""

EXAMPLE_3 = """doc bad
# Title
@Owner=x
end
redo Notes
x
end
doc odd
- """ + "y" * 65 + """
end
doc ok
Fine.
end
"""


def public():
    return [
        _case(EXAMPLE_1),
        _case(EXAMPLE_2),
        _case(EXAMPLE_3),
        _case("doc a\nOne.\nend\ndoc b\nTwo.\nend\nredo a\n# A\nend\ndoc c\nThree.\nend\n"),
        _case("redo notes\n# S\n- x\n- y\nPara.\n# T\n@k=v\n- z\nend\nredo notes\nend\ndoc notes\nend\n"),
    ]


def _body(rng):
    out = []
    for _ in range(rng.randint(0, 9)):
        r = rng.random()
        if r < 0.2:
            out.append("# " + _title(rng))
        elif r < 0.5:
            out.append("- " + _words(rng, 1, 3))
        elif r < 0.6:
            key = rng.choice(["id", "owner", "tag", "Id"] if rng.random() < 0.1 else ["id", "owner", "tag"])
            out.append(f"@{key}={rng.choice(['a', 'b1', 'x.y'])}")
        elif rng.random() < 0.97:
            out.append(_words(rng, 1, 5).capitalize() + ".")
        else:
            out.append("v" * 65)
    return out


def hidden(rng):
    cases = []
    for n in range(40):
        fixture, names = [], []
        for k in range(rng.randint(0, 3)):
            g = _Gen(rng, tags=[])
            g.doc(sections=(0, 2), budget=1)
            names.append(f"doc{k}")
            fixture += g.text(f"doc{k}")
        lines, nodes, builds = [], 0, 0
        for k in range(rng.randint(1, 8 if n < 30 else 25)):
            r = rng.random()
            name = rng.choice(names) if names and r < 0.3 else f"doc{len(names) + k}"
            if r > 0.96:
                name = rng.choice(["Doc", "a" * 17])
            names.append(name)
            body = _body(rng)
            lines.append(f"{rng.choice(['doc', 'redo', 'redo'] if r < 0.3 else ['doc', 'doc', 'redo'])} {name}")
            lines += body + ["end"]
            nodes += sum(2 if not x.startswith(("@", "# ")) else 1 for x in body) + 1
            builds += 1
        rate = rng.choice([0.0, 0.02, 0.05, 0.1])
        fixture += [f"snag {i}" for i in range(1, int(nodes * 1.6) + 2) if rng.random() < rate]
        rate = rng.choice([0.0, 0.1, 0.3, 0.5])
        fixture += [f"stall {i}" for i in range(1, builds * 2 + 2) if rng.random() < rate]
        cases.append(_case("".join(x + "\n" for x in lines), "".join(x + "\n" for x in fixture)))
    return cases
