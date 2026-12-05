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


FIXTURE = """doc letter 24
node 1 0 root
node 3 1 para
attr 3 slot greeting
node 4 3 span plain Dear reader,
node 6 1 para
attr 6 slot body
node 7 6 span plain Body goes here.
node 9 1 list bullet
attr 9 slot points
node 10 1 para
node 11 10 span plain Regards,
node 12 1 para
attr 12 slot sender
node 13 12 span italic Your name
doc memo 3
node 1 0 root
node 2 1 para
node 3 2 span plain Keep this.
doc report 40
node 1 0 root
node 2 1 section Title
attr 2 slot title
node 5 2 para
attr 5 slot date
node 6 5 span code date
node 8 2 section Figures
node 9 8 table 3
attr 9 slot figures
node 10 9 row
node 11 10 cell
node 12 11 span bold item
node 13 10 cell
node 14 13 span bold count
node 15 10 cell
node 16 15 span bold note
node 20 2 section Summary
node 21 20 para
attr 21 slot summary
node 22 21 span plain To be written.
node 30 2 para
attr 30 slot date
node 31 30 span plain Dated date.
"""


def _graft(lib, c, doc, slot, lines, rows):
    """Adds the lines into the slot's first node; returns the output line."""
    found = c.dw_find(doc, "slot", slot)
    if not found:
        return f"{slot}: no match"
    b = c.dw_graft(doc, found[0], -1)
    try:
        for line in lines:
            if rows:
                b.dw_open_row()
                for cell in line.split(" | "):
                    b.dw_cell(cell)
                b.dw_close_row()
            else:
                b.dw_item(line)
        last = b.dw_last_id()
        made = b.dw_commit()
    except lib.Error:
        b.dw_abandon()
        raise
    return f"{slot}: added {made}, last {last}"


def _fill(c, doc, slot, text):
    found = c.dw_find(doc, "slot", slot)
    if not found:
        return f"{slot}: no match"
    for node in found:
        c.dw_set_text(doc, node, text)
    return f"{slot}: filled {len(found)}"


def solve(case):
    lib = oracle("docweave", case["fixtures"]["docweave"])
    c = lib.connect()
    out = []
    lines = case["stdin"].splitlines()
    doc, live, i = None, False, 0
    while i < len(lines):
        f = lines[i].split(" ")
        i += 1
        block = []
        if f[0] in ("rows", "items"):
            while lines[i] != "end":
                block.append(lines[i])
                i += 1
            i += 1
        if f[0] == "use":
            doc, live = f[3], True
            try:
                c.dw_copy(f[1], doc)
            except lib.Error as e:
                out.append(f"{doc}: {e.kind}")
                live = False
            continue
        if not live:
            continue
        if f[0] == "done":
            out.append(f"{doc}: {c.dw_size(doc)} nodes")
            out += c.dw_render(doc, c.dw_root(doc)).splitlines()
            live = False
            continue
        slot = f[1]
        try:
            if f[0] == "fill":
                out.append(_fill(c, doc, slot, lines[i - 1].split(" ", 2)[2]))
            else:
                out.append(_graft(lib, c, doc, slot, block, f[0] == "rows"))
        except lib.Error as e:
            out.append(f"{slot}: {e.kind}")
    return {"stdout": "".join(x + "\n" for x in out), "state": {"docweave": c._dump()}, "calls": {"docweave": c._calls}}


def _case(stdin, fixture=FIXTURE):
    return {"stdin": stdin, "fixtures": {"docweave": fixture}}


EXAMPLE_1 = """use letter as hello
fill greeting Hi Ann,
fill body Thanks for the *quick* reply.
items points
first point
second point
end
fill sender Bo
done
"""

EXAMPLE_2 = """use report as q3
fill title Third quarter
fill date 2026-10-01
rows figures
bolts | 40 | fine
nuts | 7
end
rows figures
bolts | 40 | fine
nuts | 7 | low
end
done
"""

EXAMPLE_3 = """use missing as x
fill body never
done
use letter as memo
done
use letter as l2
fill nothing x
fill points x
rows body
a | b
end
items points
""" + "z" * 65 + """
end
fill greeting Hi
done
"""


def public():
    return [
        _case(EXAMPLE_1),
        _case(EXAMPLE_2),
        _case(EXAMPLE_3),
        _case("use letter as Bad\ndone\nuse report as r\nrows figures\na | b | c | d\nend\nrows summary\nx\nend\n"
              "items title\nx\nend\nfill summary Done.\nfill Slot x\ndone\nuse r as r\ndone\nuse r as r2\n"
              "items points\nx\nend\ndone\n"),
        _case("use letter as a\nitems points\none\nend\nitems points\ntwo\nthree\nend\nfill points x\ndone\n"
              "use a as b\nfill sender Me\ndone\n"),
    ]


def _cells(rng, n):
    return " | ".join(_words(rng, 1, 2) for _ in range(n))


def hidden(rng):
    cases = []
    for n in range(40):
        slots = ["name", "date", "title", "body", "list", "grid", "note", "extra"]
        lines, fixture, kinds = [], [], {}
        templates = []
        for k in range(rng.randint(1, 3)):
            g = _Gen(rng, tags=slots + rng.sample(slots, 4), attr_rate=0.5, key="slot")
            g.doc(sections=(1, 3), budget=rng.choice([2, 3]))
            for node in g.nodes:
                if not node[3] and node[1] in ("table", "list", "para") and rng.random() < 0.5:
                    node[3].append(("slot", rng.choice(slots[:4] if node[1] == "para" else slots[4:])))
            name = f"tpl{k}"
            templates.append(name)
            fixture += g.text(name)
            info = {}
            for parent, kind, extra, attrs in g.nodes:
                for key, value in attrs:
                    info.setdefault(value, (kind, extra))
            kinds[name] = info
        existing = []
        for k in range(rng.randint(0, 2)):
            g = _Gen(rng, tags=[])
            g.doc(sections=(1, 2), budget=1)
            existing.append(f"old{k}")
            fixture += g.text(f"old{k}")
        made = []
        for k in range(rng.randint(1, 6 if n < 30 else 14)):
            r = rng.random()
            src = rng.choice(templates)
            if r < 0.06:
                src = "nosuch"
            elif r < 0.12 and made:
                src = rng.choice(made)
            dst = f"out{k}"
            r = rng.random()
            if r < 0.05:
                dst = "Out"
            elif r < 0.1 and existing + made:
                dst = rng.choice(existing + made)
            lines.append(f"use {src} as {dst}")
            made.append(dst)
            info = kinds.get(src, {})
            for _ in range(rng.randint(0, 8)):
                op = rng.choice(["fill", "fill", "rows", "items"])
                fits = {"fill": ("section", "para", "item", "cell", "span"), "rows": ("table",), "items": ("list",)}[op]
                good = [s for s, (kind, _) in info.items() if kind in fits]
                r = rng.random()
                if r < 0.75 and good:
                    slot = rng.choice(good)
                elif r < 0.92 and info:
                    slot = rng.choice(list(info))
                else:
                    slot = rng.choice(slots + ["Name"])
                kind, extra = info.get(slot, ("para", ""))
                if op == "fill":
                    text = _words(rng, 1, 5) if rng.random() < 0.9 else "q" * 65
                    lines.append(f"fill {slot} {text}")
                    continue
                rows = op == "rows"
                lines.append(f"{op} {slot}")
                cols = int(extra) if kind == "table" else rng.randint(1, 3)
                for _ in range(rng.randint(1, 4)):
                    if rows:
                        lines.append(_cells(rng, cols if rng.random() < 0.95 else rng.randint(1, 4)))
                    else:
                        lines.append(_words(rng, 1, 4) if rng.random() < 0.97 else "w" * 65)
                lines.append("end")
            lines.append("done")
        cases.append(_case("".join(x + "\n" for x in lines), "".join(x + "\n" for x in fixture)))
    return cases
