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


GUIDE = """doc guide 31
node 1 0 root
node 2 1 para
node 3 2 span plain Welcome to the guide.
node 4 1 section Getting started
attr 4 id start
node 5 4 para
node 6 5 span plain Install the 
node 7 5 span code weave
node 8 5 span plain  tool first.
node 9 4 section Requirements
node 10 9 list bullet
node 11 10 item
node 12 11 span plain a terminal
node 13 10 item
node 14 13 span plain some patience
node 15 9 para
node 16 15 span bold Check twice.
node 17 4 para
node 18 17 span plain Then run it.
node 19 1 section Reference
attr 19 id ref
node 20 19 table 2
node 21 20 row
node 22 21 cell
node 23 22 span plain name
node 24 21 cell
node 25 24 span plain meaning
node 26 19 section Flags
node 27 26 para
node 28 27 span italic none yet
doc memo 7
node 1 0 root
node 3 1 section Plans
node 4 3 para
node 5 4 span plain Ship it.
node 6 1 section  Odd  spacing 
doc void 2
node 1 0 root
"""


def _atlas():
    g = _Gen(random.Random("c27-atlas"))
    g.doc(sections=(5, 6), budget=6)
    return "".join(x + "\n" for x in g.text("atlas"))


FIXTURE = GUIDE + _atlas()


def _walk(c, name):
    steps, after = [], 0
    while True:
        page = c.dw_walk(name, after, 50)
        steps += page
        if len(page) < 50:
            return steps
        after = page[-1][0]


def solve(case):
    lib = oracle("docweave", case["fixtures"]["docweave"])
    c = lib.connect()
    out = []
    names = []
    for line in case["stdin"].splitlines():
        if line == "*":
            after = ""
            while True:
                page = c.dw_docs(after, 50)
                names += page
                if len(page) < 50:
                    break
                after = page[-1]
        else:
            names.append(line)
    for name in names:
        try:
            steps = _walk(c, name)
        except lib.Invalid:
            out.append(f"{name}: invalid")
            continue
        except lib.NotFound:
            out.append(f"{name}: not_found")
            continue
        out.append(f"{name}: {len(steps)} nodes")
        nums, last, rows = [], {}, []
        for node, depth, kind in steps:
            last[depth] = (node, kind)
            if kind == "section":
                del nums[depth:]
                if len(nums) == depth:
                    nums[-1] += 1
                else:
                    nums.append(1)
                rows.append([".".join(map(str, nums)), c.dw_text_of(name, node), 0, node])
            elif kind == "para" and last[depth - 1][1] == "section":
                parent = last[depth - 1][0]
                next(r for r in rows if r[3] == parent)[2] += 1
        out += [f"{n} {t} ({p})" for n, t, p, _ in rows]
    return {"stdout": "".join(x + "\n" for x in out), "state": {"docweave": c._dump()}, "calls": {"docweave": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"docweave": fixture}}


def public():
    return [
        _case("guide\n"),
        _case("memo\nvoid\nnotes\nMemo\n"),
        _case("*\n"),
        _case("atlas\nguide\n"),
        _case("void\nguide\nmemo\nguide\nmemo_2\nthis_name_is_too_long\n"),
    ]


def hidden(rng):
    cases = []
    for n in range(40):
        names = rng.sample(["alpha", "beta", "gamma", "delta", "omega", "notes", "spec", "draft_2", "log"],
                           rng.randint(1, 6))
        fx = []
        for name in names:
            g = _Gen(rng)
            g.doc(sections=(0, 7), budget=rng.choice([1, 2, 4, 6, 8] if n < 30 else [8, 10]))
            fx += g.text(name)
        lines = []
        for _ in range(rng.randint(1, 8)):
            r = rng.random()
            if r < 0.1:
                lines.append("*")
            elif r < 0.75:
                lines.append(rng.choice(names))
            elif r < 0.9:
                lines.append(rng.choice(["missing", "zeta", "alpha", "notes2"]))
            else:
                lines.append(rng.choice(["Alpha", "a.b", "x" * 17, "-"]))
        cases.append(_case("".join(x + "\n" for x in lines), "".join(x + "\n" for x in fx)))
    return cases
