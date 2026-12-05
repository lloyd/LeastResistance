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


FIXTURE = """doc guide 31
node 1 0 root
attr 1 lang en
node 2 1 para
attr 2 id welcome
node 3 2 span plain Welcome to the guide.
node 4 1 section Getting started
attr 4 id start
node 5 4 para
attr 5 id install
node 6 5 span plain Install the 
node 7 5 span code weave
node 8 5 span plain  tool first.
node 9 4 section Requirements
attr 9 id reqs
node 10 9 list bullet
attr 10 id needs
node 11 10 item
node 12 11 span plain a terminal
node 13 10 item
node 14 13 span plain some patience
node 15 9 para
attr 15 id check
attr 15 level high
node 16 15 span bold Check twice.
node 17 4 para
node 18 17 span plain Then run it.
node 19 1 section Reference
attr 19 id ref
node 20 19 table 2
attr 20 id flags
node 21 20 row
node 22 21 cell
node 23 22 span plain name
node 24 21 cell
node 25 24 span plain meaning
node 26 19 section Flags
attr 26 id flagsec
node 27 26 para
node 28 27 span italic none yet
"""


def _select(lib, c, doc, sel):
    """The node a selector names, or None."""
    if sel == "root":
        return c.dw_root(doc)
    key, _, value = sel.partition("=")
    found = c.dw_find(doc, key, value)
    return found[0] if found else None


def _command(lib, c, doc, f, rest):
    op = f[0]
    node = _select(lib, c, doc, f[1])
    if node is None:
        return ["no match"]
    if op == "show":
        text = c.dw_render(doc, node)
        return text.splitlines() if text else ["(empty)"]
    if op == "path":
        kinds, cur = [], node
        while cur:
            kinds.append(c.dw_kind(doc, cur))
            cur = c.dw_parent(doc, cur)
        return ["/".join(reversed(kinds))]
    if op == "attrs":
        pairs = c.dw_attrs(doc, node)
        return [" ".join(f"{k}={v}" for k, v in pairs) if pairs else "(none)"]
    if op == "set":
        key, _, value = f[2].partition("=")
        c.dw_set_attr(doc, node, key, value)
        return ["ok"]
    if op == "unset":
        c.dw_del_attr(doc, node, f[2])
        return ["ok"]
    if op == "text":
        c.dw_set_text(doc, node, rest)
        return ["ok"]
    if op == "add":
        return [str(c.dw_insert_para(doc, node, -1, rest))]
    if op == "drop":
        return [f"dropped {c.dw_delete(doc, node)}"]
    if op == "move":
        target = _select(lib, c, doc, f[2])
        if target is None:
            return ["no match"]
        c.dw_move(doc, node, target, int(f[3]))
        return ["ok"]
    if op == "style":
        n = 0
        for kid in c.dw_children(doc, node):
            if c.dw_kind(doc, kid) == "span" and c.dw_style_of(doc, kid) != f[2]:
                c.dw_restyle(doc, kid, f[2])
                n += 1
        return [f"restyled {n}"]
    raise ValueError(op)


def solve(case):
    lib = oracle("docweave", case["fixtures"]["docweave"])
    c = lib.connect()
    lines = case["stdin"].splitlines()
    doc = lines[0].split()[1]
    out = []
    for line in lines[1:]:
        f = line.split(" ")
        rest = line.split(" ", 2)[2] if len(f) > 2 else ""
        try:
            out += _command(lib, c, doc, f, rest)
        except lib.Error as e:
            out.append(e.kind)
    return {"stdout": "".join(x + "\n" for x in out), "state": {"docweave": c._dump()}, "calls": {"docweave": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"docweave": fixture}}


def public():
    return [
        _case("doc guide\nshow id=reqs\npath id=check\nattrs id=check\nadd id=reqs Ask for help.\nshow id=reqs\n"),
        _case("doc guide\nmove id=flags id=start 0\nstyle id=install italic\ndrop id=ref\nshow root\n"),
        _case("doc guide\ntext id=welcome Hello *there*\nset id=welcome ID=x\nunset id=welcome role\n"
              "move id=reqs id=needs -1\nmove id=start id=start 0\nshow id=nothing\nstyle id=needs loud\n"),
        _case("doc guide\nset root id=top\nshow id=top\nunset id=check level\nattrs id=check\ntext id=flags x\n"
              "add id=needs More\ndrop root\nstyle id=install plain\nstyle id=install bold\n"),
        _case("doc nothing\nshow root\nadd id=x y\nattrs Id=x\n"),
    ]


_STYLES = ["plain", "bold", "italic", "code"]


def hidden(rng):
    cases = []
    for n in range(45):
        tags = [f"t{k}" for k in range(14)]
        g = _Gen(rng, tags=tags, attr_rate=0.6)
        g.doc(sections=(1, 5), budget=rng.choice([2, 3, 5]))
        fixture = "".join(x + "\n" for x in g.text("doc"))
        used = sorted(set(tags) - set(g.tags), key=lambda t: int(t[1:])) or ["t0"]
        tags = g.tags
        lines = ["doc doc" if rng.random() < 0.95 else "doc other"]

        def sel():
            r = rng.random()
            if r < 0.08:
                return "root"
            if r < 0.92:
                return f"id={rng.choice(used)}"
            if r < 0.97:
                return f"id={rng.choice(tags or ['t99'])}"
            return rng.choice(["ID=t1", "id=T1", "role=main", "id=new1"])

        for _ in range(rng.randint(3, 25 if n < 35 else 90)):
            op = rng.choices(["show", "path", "attrs", "set", "unset", "text", "add", "drop", "move", "style"],
                             [12, 8, 6, 8, 5, 8, 8, 4, 10, 8])[0]
            if op in ("show", "path", "attrs", "drop"):
                lines.append(f"{op} {sel()}")
            elif op == "set":
                key = rng.choice(["id", "role", "lang", "id", "Bad"])
                value = rng.choice(["new1", "new2", "main", "en"] + used)
                lines.append(f"set {sel()} {key}={value}")
            elif op == "unset":
                lines.append(f"unset {sel()} {rng.choice(['id', 'role', 'lang'])}")
            elif op in ("text", "add"):
                text = _words(rng, 1, 6) if rng.random() < 0.9 else "z" * 65
                if rng.random() < 0.2:
                    text = text.capitalize() + "."
                lines.append(f"{op} {sel()} {text}")
            elif op == "move":
                lines.append(f"move {sel()} {sel()} {rng.choice([-1, -1, 0, 1, 2, 5])}")
            else:
                lines.append(f"style {sel()} {rng.choice(_STYLES + ['loud'])}")
        cases.append(_case("".join(x + "\n" for x in lines), fixture))
    return cases
