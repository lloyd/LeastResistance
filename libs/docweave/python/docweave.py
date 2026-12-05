"""docweave: named documents built as trees of nodes. See docweave.md."""
import re

_FIXTURE = "docweave_fixture.txt"
_STATE = "docweave_state.txt"
_NAME = re.compile(r"[a-z0-9_]{1,16}")
_TEXT = re.compile(r"[ -~]{1,64}")
_KEY = re.compile(r"[a-z0-9_-]{1,16}")
_VALUE = re.compile(r"[a-z0-9_.:-]{1,32}")
_STYLES = ("plain", "bold", "italic", "code")
_MAX_ATTRS = 8
_BLOCKS = frozenset({"section", "para", "list", "table"})
_HOLDS = {
    "root": _BLOCKS,
    "section": _BLOCKS,
    "list": frozenset({"item"}),
    "table": frozenset({"row"}),
    "row": frozenset({"cell"}),
    "para": frozenset({"span"}),
    "item": frozenset({"span"}),
    "cell": frozenset({"span"}),
    "span": frozenset(),
}
_WRAP = {"plain": "", "bold": "*", "italic": "_", "code": "`"}


class Error(Exception):
    kind = "error"


class Invalid(Error):
    kind = "invalid"


class NotFound(Error):
    kind = "not_found"


class Conflict(Error):
    kind = "conflict"


class Nesting(Error):
    kind = "nesting"


class Broken(Error):
    kind = "broken"


class Busy(Error):
    kind = "busy"


class _Node:
    __slots__ = ("id", "parent", "kind", "text", "style", "ordered", "columns", "attrs", "kids")

    def __init__(self, id, parent, kind):
        self.id, self.parent, self.kind = id, parent, kind
        self.text, self.style, self.ordered, self.columns = "", "plain", False, 0
        self.attrs, self.kids = {}, []

    def copy(self):
        n = _Node(self.id, self.parent, self.kind)
        n.text, n.style, n.ordered, n.columns = self.text, self.style, self.ordered, self.columns
        n.attrs, n.kids = dict(self.attrs), list(self.kids)
        return n


class _Doc:
    def __init__(self, nxt):
        self.nodes, self.root, self.next = {}, 0, nxt

    def copy(self):
        d = _Doc(self.next)
        d.root = self.root
        d.nodes = {i: n.copy() for i, n in self.nodes.items()}
        return d

    def add(self, parent, kind, at=-1):
        n = _Node(self.next, parent, kind)
        self.next += 1
        self.nodes[n.id] = n
        if parent:
            kids = self.nodes[parent].kids
            if at < 0:
                kids.append(n.id)
            else:
                kids.insert(at, n.id)
        else:
            self.root = n.id
        return n

    def order(self, start=None):
        """(node, depth) pairs in document order."""
        out, stack = [], [(start or self.root, 0)]
        while stack:
            i, d = stack.pop()
            n = self.nodes[i]
            out.append((n, d))
            stack.extend((k, d + 1) for k in reversed(n.kids))
        return out

    def columns_of_row(self, row):
        return self.nodes[row.parent].columns


def _line(n):
    head = f"node {n.id} {n.parent} {n.kind}"
    if n.kind == "section":
        return f"{head} {n.text}"
    if n.kind == "span":
        return f"{head} {n.style} {n.text}"
    if n.kind == "list":
        return f"{head} {'ordered' if n.ordered else 'bullet'}"
    if n.kind == "table":
        return f"{head} {n.columns}"
    return head


def _parse(text):
    docs, snags, stalls, cur = {}, set(), set(), None
    for line in text.split("\n"):
        f = line.split(" ")
        if f[0] == "doc" and len(f) >= 3:
            cur = docs[f[1]] = _Doc(int(f[2]))
        elif f[0] == "node" and cur is not None and len(f) >= 4:
            p = line.split(" ", 4)
            n = _Node(int(p[1]), int(p[2]), p[3])
            rest = p[4] if len(p) > 4 else ""
            if n.kind == "section":
                n.text = rest
            elif n.kind == "span":
                n.style, _, n.text = rest.partition(" ")
            elif n.kind == "list":
                n.ordered = rest == "ordered"
            elif n.kind == "table":
                n.columns = int(rest)
            cur.nodes[n.id] = n
            if n.parent:
                cur.nodes[n.parent].kids.append(n.id)
            else:
                cur.root = n.id
        elif f[0] == "attr" and cur is not None and len(f) >= 4:
            cur.nodes[int(f[1])].attrs[f[2]] = f[3]
        elif f[0] == "snag" and len(f) >= 2:
            snags.add(int(f[1]))
        elif f[0] == "stall" and len(f) >= 2:
            stalls.add(int(f[1]))
    return docs, snags, stalls


def _inline(doc, n):
    if n.kind == "span":
        w = _WRAP[n.style]
        return w + n.text + w
    return "".join(_inline(doc, doc.nodes[k]) for k in n.kids)


def _blocks(doc, n, depth):
    """The blocks of a node, each a list of lines; depth counts the sections above it."""
    if n.kind == "section":
        out = [["#" * (depth + 1) + " " + n.text]]
        for k in n.kids:
            out += _blocks(doc, doc.nodes[k], depth + 1)
        return out
    if n.kind == "root":
        out = []
        for k in n.kids:
            out += _blocks(doc, doc.nodes[k], depth)
        return out
    lines = _lines(doc, n) if n.kind != "para" else [_inline(doc, n)]
    return [lines] if n.kids else []


def _lines(doc, n):
    """The lines of a list, table, item or row."""
    if n.kind in ("list", "table"):
        return [_lines(doc, doc.nodes[k])[0] for k in n.kids]
    if n.kind == "item":
        lst = doc.nodes[n.parent]
        mark = f"{lst.kids.index(n.id) + 1}. " if lst.ordered else "- "
        return [mark + _inline(doc, n)]
    return ["|" + "".join(" " + _inline(doc, doc.nodes[k]) + " |" for k in n.kids)]


def _render(doc, n):
    if n.kind in ("root", "section", "para", "list", "table"):
        depth, p = 0, n.parent
        while p:
            depth += doc.nodes[p].kind == "section"
            p = doc.nodes[p].parent
        lines = []
        for b in _blocks(doc, n, depth):
            if lines:
                lines.append("")
            lines += b
    elif n.kind in ("item", "row"):
        lines = _lines(doc, n)
    else:
        lines = [_inline(doc, n)]
    return "".join(x + "\n" for x in lines)


def _check(ok, what):
    if not ok:
        raise Invalid(what)


def _name(s):
    _check(isinstance(s, str) and _NAME.fullmatch(s), f"bad document name {s!r}")


def _text(s):
    _check(isinstance(s, str) and _TEXT.fullmatch(s), f"bad text {s!r}")


def _key(s):
    _check(isinstance(s, str) and _KEY.fullmatch(s), f"bad key {s!r}")


def _value(s):
    _check(isinstance(s, str) and _VALUE.fullmatch(s), f"bad value {s!r}")


def _style(s):
    _check(s in _STYLES, f"bad style {s!r}")


def _is_int(v):
    return isinstance(v, int) and not isinstance(v, bool)


def _limit(v, hi):
    _check(_is_int(v) and 1 <= v <= hi, f"bad limit {v!r}")


def _set_attr(n, key, value):
    if key not in n.attrs and len(n.attrs) >= _MAX_ATTRS:
        raise Invalid(f"node {n.id} has {_MAX_ATTRS} attributes")
    n.attrs[key] = value


class Builder:
    """Collects new nodes in a private copy of the document until committed."""

    def __init__(self, client, name, doc, base, at, fresh):
        self._c, self._name, self._doc = client, name, doc
        self._stack, self._at, self._fresh = [base], at, fresh
        self._closed = self._broken = False
        self._made = self._last = 0

    def _live(self):
        if self._closed:
            raise Invalid("builder is closed")
        if self._broken:
            raise Broken("builder is broken")

    def _top(self):
        return self._doc.nodes[self._stack[-1]]

    def _fits(self, kind):
        top = self._top()
        if kind not in _HOLDS[top.kind]:
            raise Nesting(f"a {kind} cannot go in a {top.kind}")
        if kind == "cell" and len(top.kids) >= self._doc.columns_of_row(top):
            raise Nesting("the row is full")

    def _make(self, kind):
        self._c._made += 1
        if self._c._made in self._c._snags:
            self._broken = True
            raise Broken("the store failed to create a node")
        at = -1
        if len(self._stack) == 1 and self._at >= 0:
            at = self._at
            self._at += 1
        n = self._doc.add(self._stack[-1], kind, at)
        self._made += 1
        self._last = n.id
        return n

    def _open(self, kind, text=None):
        def go():
            self._live()
            if text is not None:
                _text(text)
            self._fits(kind)
            n = self._make(kind)
            if text is not None:
                n.text = text
            self._stack.append(n.id)
            return self
        return self._c._run(go)

    def _close(self, kind):
        def go():
            self._live()
            top = self._top()
            if len(self._stack) == 1 or top.kind != kind:
                raise Nesting(f"the innermost open node is not a {kind}")
            if kind == "row" and len(top.kids) != self._doc.columns_of_row(top):
                raise Nesting("the row is not full")
            self._stack.pop()
            return self
        return self._c._run(go)

    def _span(self, text, style):
        n = self._make("span")
        n.text, n.style = text, style

    def _whole(self, kind, text):
        def go():
            self._live()
            _text(text)
            self._fits(kind)
            n = self._make(kind)
            self._stack.append(n.id)
            try:
                self._span(text, "plain")
            finally:
                self._stack.pop()
            return self
        return self._c._run(go)

    def _seal(self):
        self._live()
        if len(self._stack) > 1:
            raise Nesting("a node is still open")
        self._c._tried += 1
        if self._c._tried in self._c._stalls:
            raise Busy("the store is busy")
        self._c._docs[self._name] = self._doc
        self._discard()
        return self._made

    def _discard(self):
        self._closed = True
        self._c._locks.pop(self._name, None)

    def @@dw_commit(self):
        return self._c._run(self._seal)

    def @@dw_abandon(self):
        def go():
            if self._closed:
                raise Invalid("builder is closed")
            self._discard()
        return self._c._run(go)

    def @@dw_open_section(self, «title»):
        return self._open("section", title)

    def @@dw_close_section(self):
        return self._close("section")

    def @@dw_open_para(self):
        return self._open("para")

    def @@dw_close_para(self):
        return self._close("para")

    def @@dw_open_list(self, «ordered»):
        def go():
            self._live()
            _check(isinstance(ordered, bool), f"bad flag {ordered!r}")
            self._fits("list")
            n = self._make("list")
            n.ordered = ordered
            self._stack.append(n.id)
            return self
        return self._c._run(go)

    def @@dw_close_list(self):
        return self._close("list")

    def @@dw_open_item(self):
        return self._open("item")

    def @@dw_close_item(self):
        return self._close("item")

    def @@dw_open_table(self, «columns»):
        def go():
            self._live()
            _check(_is_int(columns) and 1 <= columns <= 8, f"bad column count {columns!r}")
            self._fits("table")
            n = self._make("table")
            n.columns = columns
            self._stack.append(n.id)
            return self
        return self._c._run(go)

    def @@dw_close_table(self):
        return self._close("table")

    def @@dw_open_row(self):
        return self._open("row")

    def @@dw_close_row(self):
        return self._close("row")

    def @@dw_open_cell(self):
        return self._open("cell")

    def @@dw_close_cell(self):
        return self._close("cell")

    def _add_span(self, text, style):
        def go():
            self._live()
            _text(text)
            _style(style)
            self._fits("span")
            self._span(text, style)
            return self
        return self._c._run(go)

    def @@dw_plain(self, «text»):
        return self._add_span(text, "plain")

    def @@dw_styled(self, «text, style»):
        return self._add_span(text, style)

    def @@dw_para(self, «text»):
        return self._whole("para", text)

    def @@dw_item(self, «text»):
        return self._whole("item", text)

    def @@dw_cell(self, «text»):
        return self._whole("cell", text)

    def @@dw_attr(self, «key, value»):
        def go():
            self._live()
            _key(key)
            _value(value)
            if len(self._stack) == 1 and not self._fresh:
                raise Nesting("the graft's base is not the builder's")
            _set_attr(self._top(), key, value)
            return self
        return self._c._run(go)

    def @@dw_last_id(self):
        def go():
            self._live()
            return self._last
        return self._c._run(go)


class Client:
    def __init__(self, fixture, save):
        self._docs, self._snags, self._stalls = _parse(fixture)
        self._locks = {}
        self._made = self._tried = 0
        self._save_to = save
        self._calls = 0

    def _dump(self):
        out = []
        for name in sorted(self._docs):
            d = self._docs[name]
            out.append(f"doc {name} {d.next}")
            for n, _ in d.order():
                out.append(_line(n))
                out.extend(f"attr {n.id} {k} {v}" for k, v in sorted(n.attrs.items()))
        return "".join(line + "\n" for line in out)

    def _run(self, fn):
        self._calls += 1
        try:
            return fn()
        finally:
            if self._save_to:
                with open(self._save_to, "w") as f:
                    f.write(self._dump() + f"calls {self._calls}\n")

    def _doc(self, name):
        if name not in self._docs:
            raise NotFound(f"no document {name}")
        return self._docs[name]

    def _writable(self, name):
        if name in self._locks:
            raise Conflict(f"document {name} is locked")

    def _node(self, doc, node):
        if not _is_int(node) or node not in doc.nodes:
            raise NotFound(f"no node {node!r}")
        return doc.nodes[node]

    def _start(self, name):
        _name(name)
        if name in self._docs:
            raise Conflict(f"document {name} exists")
        self._writable(name)
        doc = _Doc(1)
        doc.add(0, "root")
        b = Builder(self, name, doc, doc.root, -1, True)
        self._locks[name] = b
        return b

    @staticmethod
    def _index(index, count):
        _check(_is_int(index) and -1 <= index <= count, f"bad index {index!r}")

    def @@dw_docs(self, «after, limit»):
        def go():
            _limit(limit, 50)
            return sorted(n for n in self._docs if n.encode() > after.encode())[:limit]
        return self._run(go)

    def @@dw_exists(self, «doc»):
        def go():
            _name(doc)
            return doc in self._docs
        return self._run(go)

    def @@dw_drop(self, «doc»):
        def go():
            _name(doc)
            self._doc(doc)
            self._writable(doc)
            del self._docs[doc]
        return self._run(go)

    def @@dw_copy(self, «src, dst»):
        def go():
            _name(src)
            _name(dst)
            d = self._doc(src)
            self._writable(dst)
            if dst in self._docs:
                raise Conflict(f"document {dst} exists")
            self._docs[dst] = d.copy()
        return self._run(go)

    def @@dw_rename(self, «src, dst»):
        def go():
            _name(src)
            _name(dst)
            d = self._doc(src)
            self._writable(src)
            self._writable(dst)
            if dst in self._docs:
                raise Conflict(f"document {dst} exists")
            del self._docs[src]
            self._docs[dst] = d
        return self._run(go)

    def @@dw_size(self, «doc»):
        def go():
            _name(doc)
            return len(self._doc(doc).nodes)
        return self._run(go)

    def @@dw_render(self, «doc, node»):
        def go():
            _name(doc)
            d = self._doc(doc)
            return _render(d, self._node(d, node))
        return self._run(go)

    def @@dw_begin(self, «doc»):
        return self._run(lambda: self._start(doc))

    def @@dw_graft(self, «doc, parent, index»):
        def go():
            _name(doc)
            d = self._doc(doc)
            self._writable(doc)
            p = self._node(d, parent)
            if p.kind == "span":
                raise Nesting("a span holds no nodes")
            self._index(index, len(p.kids))
            b = Builder(self, doc, d.copy(), parent, index, False)
            self._locks[doc] = b
            return b
        return self._run(go)

    def @@dw_build(self, «doc, plan»):
        def go():
            b = self._start(doc)
            try:
                plan(b)
                return b._seal()
            finally:
                if not b._closed:
                    b._discard()
        return self._run(go)

    def @@dw_root(self, «doc»):
        def go():
            _name(doc)
            return self._doc(doc).root
        return self._run(go)

    def _read(self, doc, node, fn):
        def go():
            _name(doc)
            d = self._doc(doc)
            return fn(d, self._node(d, node))
        return self._run(go)

    def @@dw_parent(self, «doc, node»):
        return self._read(doc, node, lambda d, n: n.parent)

    def @@dw_children(self, «doc, node»):
        return self._read(doc, node, lambda d, n: list(n.kids))

    def @@dw_kind(self, «doc, node»):
        return self._read(doc, node, lambda d, n: n.kind)

    def @@dw_text_of(self, «doc, node»):
        def fn(d, n):
            if n.kind not in ("section", "span"):
                raise Nesting(f"a {n.kind} has no text of its own")
            return n.text
        return self._read(doc, node, fn)

    def @@dw_style_of(self, «doc, node»):
        def fn(d, n):
            if n.kind != "span":
                raise Nesting(f"a {n.kind} has no style")
            return n.style
        return self._read(doc, node, fn)

    def @@dw_walk(self, «doc, after, limit»):
        def go():
            _name(doc)
            _limit(limit, 50)
            d = self._doc(doc)
            order = d.order()
            start = 0
            if after != 0:
                self._node(d, after)
                start = next(i for i, (n, _) in enumerate(order) if n.id == after) + 1
            return [(n.id, depth, n.kind) for n, depth in order[start:start + limit]]
        return self._run(go)

    def @@dw_find(self, «doc, key, value»):
        def go():
            _name(doc)
            _key(key)
            _value(value)
            return [n.id for n, _ in self._doc(doc).order() if n.attrs.get(key) == value]
        return self._run(go)

    def @@dw_get_attr(self, «doc, node, key»):
        def go():
            _name(doc)
            _key(key)
            d = self._doc(doc)
            n = self._node(d, node)
            if key not in n.attrs:
                raise NotFound(f"node {node} has no {key}")
            return n.attrs[key]
        return self._run(go)

    def @@dw_attrs(self, «doc, node»):
        return self._read(doc, node, lambda d, n: sorted(n.attrs.items()))

    def _edit(self, doc, node, fn, check=None):
        def go():
            _name(doc)
            if check:
                check()
            d = self._doc(doc)
            self._writable(doc)
            return fn(d, self._node(d, node))
        return self._run(go)

    def @@dw_set_attr(self, «doc, node, key, value»):
        def check():
            _key(key)
            _value(value)
        return self._edit(doc, node, lambda d, n: _set_attr(n, key, value), check)

    def @@dw_del_attr(self, «doc, node, key»):
        def fn(d, n):
            if key not in n.attrs:
                raise NotFound(f"node {node} has no {key}")
            del n.attrs[key]
        return self._edit(doc, node, fn, lambda: _key(key))

    def @@dw_set_text(self, «doc, node, text»):
        def fn(d, n):
            if n.kind in ("section", "span"):
                n.text = text
            elif n.kind in ("para", "item", "cell"):
                for k in n.kids:
                    del d.nodes[k]
                n.kids.clear()
                d.add(n.id, "span").text = text
            else:
                raise Nesting(f"a {n.kind} has no text")
        return self._edit(doc, node, fn, lambda: _text(text))

    def @@dw_restyle(self, «doc, node, style»):
        def fn(d, n):
            if n.kind != "span":
                raise Nesting(f"a {n.kind} has no style")
            n.style = style
        return self._edit(doc, node, fn, lambda: _style(style))

    def @@dw_insert_para(self, «doc, parent, index, text»):
        def fn(d, p):
            if "para" not in _HOLDS[p.kind]:
                raise Nesting(f"a {p.kind} cannot hold a para")
            self._index(index, len(p.kids))
            para = d.add(p.id, "para", index)
            d.add(para.id, "span").text = text
            return para.id
        return self._edit(doc, parent, fn, lambda: _text(text))

    def @@dw_delete(self, «doc, node»):
        def fn(d, n):
            if n.kind in ("root", "cell"):
                raise Nesting(f"a {n.kind} cannot be deleted")
            gone = d.order(n.id)
            d.nodes[n.parent].kids.remove(n.id)
            for m, _ in gone:
                del d.nodes[m.id]
            return len(gone)
        return self._edit(doc, node, fn)

    def @@dw_move(self, «doc, node, parent, index»):
        def go():
            _name(doc)
            d = self._doc(doc)
            self._writable(doc)
            n = self._node(d, node)
            p = self._node(d, parent)
            if n.kind in ("root", "cell"):
                raise Nesting(f"a {n.kind} cannot be moved")
            up = p.id
            while up:
                if up == n.id:
                    raise Nesting("cannot move a node into itself")
                up = d.nodes[up].parent
            if n.kind not in _HOLDS[p.kind]:
                raise Nesting(f"a {n.kind} cannot go in a {p.kind}")
            if n.kind == "row" and p.columns != d.columns_of_row(n):
                raise Nesting("the tables have different column counts")
            count = len(p.kids) - (n.id in p.kids)
            self._index(index, count)
            d.nodes[n.parent].kids.remove(n.id)
            if index < 0:
                p.kids.append(n.id)
            else:
                p.kids.insert(index, n.id)
            n.parent = p.id
        return self._run(go)


def connect():
    """Load the store. Not counted as a call."""
    if "_ORACLE_FIXTURE" in globals():
        return Client(globals()["_ORACLE_FIXTURE"], None)
    try:
        with open(_FIXTURE) as f:
            text = f.read()
    except FileNotFoundError:
        text = ""
    return Client(text, _STATE)
