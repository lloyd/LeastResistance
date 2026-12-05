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

FIXTURE += """doc todo 9
node 1 0 root
node 2 1 list bullet
attr 2 id tasks
node 3 2 item
node 4 3 span plain buy milk
node 5 1 table 2
attr 5 id log
node 6 1 para
attr 6 id footer
node 8 6 span plain End of list.
snag 13
stall 1
stall 3
stall 4
stall 5
"""


class _Failed(Exception):
    def __init__(self, kind):
        self.kind = kind


def _select(lib, c, doc, sel):
    if sel == "root":
        return c.dw_root(doc)
    key, _, value = sel.partition("=")
    found = c.dw_find(doc, key, value)
    if not found:
        raise _Failed("no match")
    return found[0]


def _rows(lib, c, doc, node, lines):
    b = c.dw_graft(doc, node, -1)
    try:
        for line in lines:
            b.dw_open_row()
            for cell in line.split(" | "):
                b.dw_cell(cell)
            b.dw_close_row()
        for attempt in range(3):
            try:
                return b.dw_commit()
            except lib.Busy:
                if attempt == 2:
                    raise
    except lib.Error:
        b.dw_abandon()
        raise


def _step(lib, c, doc, line, block):
    f = line.split(" ")
    node = _select(lib, c, doc, f[1])
    rest = line.split(" ", 2)[2] if len(f) > 2 else ""
    if f[0] == "add":
        c.dw_insert_para(doc, node, -1, rest)
    elif f[0] == "rows":
        _rows(lib, c, doc, node, block)
    elif f[0] == "title":
        c.dw_set_text(doc, node, rest)
    elif f[0] == "drop":
        c.dw_delete(doc, node)
    else:
        key, _, value = rest.partition("=")
        c.dw_set_attr(doc, node, key, value)


def _job(lib, c, doc, steps):
    wip = doc + "_wip"
    try:
        c.dw_copy(doc, wip)
    except lib.Error as e:
        return f"{doc}: {e.kind}"
    for k, (line, block) in enumerate(steps, 1):
        try:
            _step(lib, c, wip, line, block)
        except (lib.Error, _Failed) as e:
            c.dw_drop(wip)
            return f"{doc}: failed at step {k} ({e.kind})"
    size = c.dw_size(wip)
    c.dw_drop(doc)
    c.dw_rename(wip, doc)
    return f"{doc}: ok, {size} nodes"


def solve(case):
    lib = oracle("docweave", case["fixtures"]["docweave"])
    c = lib.connect()
    out = []
    lines = case["stdin"].splitlines()
    i = 0
    while i < len(lines):
        doc, steps = lines[i].split(" ")[1], []
        i += 1
        while lines[i] != "done":
            line, block = lines[i], []
            i += 1
            if line.startswith("rows "):
                while lines[i] != "end":
                    block.append(lines[i])
                    i += 1
                i += 1
            steps.append((line, block))
        i += 1
        out.append(_job(lib, c, doc, steps))
    return {"stdout": "".join(x + "\n" for x in out), "state": {"docweave": c._dump()}, "calls": {"docweave": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"docweave": fixture}}


EXAMPLE_1 = """job todo
add root Remember the list.
rows id=log
mon | swept
tue | dusted
end
tag id=tasks owner=sam
done
"""

EXAMPLE_2 = """job guide
title id=start Starting out
drop id=flagsec
add id=nowhere Never added.
done
job guide
title id=start Starting out
drop id=flagsec
done
"""

EXAMPLE_3 = """job todo
rows id=log
a | b
end
done
job todo
rows id=log
c | d
end
done
job Todo
done
job memo
done
"""


def public():
    return [
        _case(EXAMPLE_1),
        _case(EXAMPLE_2),
        _case(EXAMPLE_3),
        _case("job todo\nrows id=log\na | b\nend\nrows id=log\nc | d\nend\nrows id=log\ne | f\nend\ndone\n"
              "job todo\ntag root lang=en\ndone\njob guide\ndrop root\ndone\njob guide\ntag id=check Level=x\ndone\n"),
        _case("job guide\ntitle id=needs x\ndone\njob todo\ndone\njob guide\nadd id=needs x\ndone\n"
              "job guide\nrows id=flags\nx | y\nend\nadd id=reqs Done.\ndone\n"),
    ]


def hidden(rng):
    cases = []
    for n in range(40):
        fixture, docs = [], {}
        for k in range(rng.randint(1, 3)):
            tags = [f"t{j}" for j in range(12)]
            g = _Gen(rng, tags=tags, attr_rate=0.6)
            g.doc(sections=(1, 4), budget=rng.choice([2, 3]))
            for node in g.nodes:
                if node[1] == "table" and not node[3] and g.tags and rng.random() < 0.8:
                    node[3].append(("id", g.tags.pop()))
            name = f"doc{k}"
            fixture += g.text(name)
            info = {}
            for parent, kind, extra, attrs in g.nodes:
                for key, value in attrs:
                    info.setdefault(f"{key}={value}", (kind, extra))
            docs[name] = info
        lines, grafts = [], 0
        for _ in range(rng.randint(1, 6 if n < 30 else 16)):
            r = rng.random()
            doc = rng.choice(list(docs))
            if r < 0.05:
                doc = rng.choice(["Doc0", "nosuch"])
            info = docs.get(doc, {})
            lines.append(f"job {doc}")
            for _ in range(rng.randint(0, 5)):
                op = rng.choices(["add", "rows", "title", "drop", "tag"], [4, 4, 3, 1, 3])[0]
                if op == "rows" and "table" not in {kind for kind, _ in info.values()} and rng.random() < 0.9:
                    op = "add"
                fits = {"add": ("section",), "rows": ("table",), "title": ("section", "para", "item", "cell"),
                        "drop": ("para", "list", "table", "section"), "tag": ()}[op]
                good = [s for s, (kind, _) in info.items() if kind in fits or not fits]
                r = rng.random()
                if r < 0.08:
                    sel = "root"
                elif r < 0.9 and good:
                    sel = rng.choice(good)
                elif r < 0.97 and info:
                    sel = rng.choice(list(info))
                else:
                    sel = rng.choice(["id=t40", "ID=t1", "id=T1"])
                kind, extra = info.get(sel, ("root", ""))
                if op == "rows":
                    lines.append(f"rows {sel}")
                    cols = int(extra) if kind == "table" else 2
                    for _ in range(rng.randint(1, 3)):
                        k = cols if rng.random() < 0.95 else rng.randint(1, 4)
                        lines.append(" | ".join(_words(rng, 1, 2) for _ in range(k)))
                    lines.append("end")
                    grafts += 1
                elif op == "drop":
                    lines.append(f"drop {sel}")
                elif op == "tag":
                    key = rng.choice(["role", "lang", "id"] if rng.random() < 0.95 else ["Role"])
                    lines.append(f"tag {sel} {key}={rng.choice(['main', 'en', 'x1'])}")
                else:
                    text = _words(rng, 1, 5).capitalize() if rng.random() < 0.96 else "u" * 65
                    lines.append(f"{op} {sel} {text}")
            lines.append("done")
        rate = rng.choice([0.0, 0.02, 0.04, 0.08])
        fixture += [f"snag {i}" for i in range(1, grafts * 16 + 2) if rng.random() < rate]
        rate = rng.choice([0.0, 0.3, 0.6, 0.85])
        fixture += [f"stall {i}" for i in range(1, grafts * 2 + 2) if rng.random() < rate]
        cases.append(_case("".join(x + "\n" for x in lines), "".join(x + "\n" for x in fixture)))
    return cases
