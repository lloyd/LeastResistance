import re

NM = r"[a-z][a-z0-9_]*"
NAME = re.compile(NM + r"\Z")
HDR = re.compile(r"\[[ \t]*(" + NM + r")[ \t]*(?::(.*))?\]\Z")
INT = re.compile(r"-?[0-9]+\Z")
LO, HI = -(1 << 63), (1 << 63) - 1
WS = " \t"
ESC = {'"': '"', "\\": "\\", "$": "$", "t": "\t"}


class PErr(Exception):
    pass


class QErr(Exception):
    pass


def parts_of(text, esc):
    out, buf, i = [], "", 0
    while i < len(text):
        c = text[i]
        if esc and c == "\\":
            if i + 1 >= len(text) or text[i + 1] not in ESC:
                raise PErr("bad escape")
            buf += ESC[text[i + 1]]
            i += 2
        elif text.startswith("${", i):
            e = text.find("}", i)
            if e < 0:
                raise PErr("bad reference")
            inner = text[i + 2:e]
            if NAME.match(inner):
                ref = (None, inner)
            else:
                a, _, b = inner.partition(".")
                if not (NAME.match(a) and NAME.match(b)):
                    raise PErr("bad reference")
                ref = (a, b)
            out += [buf, ref]
            buf = ""
            i = e + 1
        else:
            buf += c
            i += 1
    out.append(buf)
    return [p for p in out if p != ""]


def quoted(text, i):
    j = i + 1
    while j < len(text):
        if text[j] == "\\":
            j += 2
        elif text[j] == '"':
            return text[i + 1:j], j + 1
        else:
            j += 1
    raise PErr("unterminated string")


def scalar(t):
    if t in ("true", "false"):
        return ("bool", t)
    if INT.match(t):
        n = int(t)
        if not LO <= n <= HI:
            raise PErr("integer out of range")
        return ("int", n)
    return None


def value(t):
    if t == "":
        raise PErr("missing value")
    s = scalar(t)
    if s:
        return s
    if t[0] == '"':
        body, e = quoted(t, 0)
        if t[e:].strip(WS):
            raise PErr("trailing text")
        return ("string", parts_of(body, True))
    if t[0] != "[":
        return ("string", parts_of(t, False))
    items, i = [], 1
    while True:
        while i < len(t) and t[i] in WS:
            i += 1
        if not items and t[i:i + 1] == "]":
            i += 1
            break
        if t[i:i + 1] == '"':
            body, i = quoted(t, i)
            items.append(("string", parts_of(body, True)))
        else:
            j = i
            while j < len(t) and t[j] not in ",]":
                j += 1
            s = scalar(t[i:j].strip(WS))
            if not s:
                raise PErr("bad list")
            items.append(s)
            i = j
        while i < len(t) and t[i] in WS:
            i += 1
        if t[i:i + 1] == ",":
            i += 1
        elif t[i:i + 1] == "]":
            i += 1
            break
        else:
            raise PErr("bad list")
    if t[i:].strip(WS):
        raise PErr("bad list")
    return ("list", items)


class Cfg:
    def __init__(self):
        self.secs = {}  # name -> (parents, entries)

    def lineage(self, name):
        order = []

        def visit(n):
            if n not in order:
                order.append(n)
                for p in self.secs[n][0]:
                    visit(p)
        visit(name)
        return order

    def find(self, sec, key):
        for s in self.lineage(sec):
            if key in self.secs[s][1]:
                return s
        return None

    def get(self, sec, key):
        o = self.find(sec, key)
        return self.secs[o][1][key] if o else None

    def keys(self, sec):
        return sorted({k for s in self.lineage(sec) for k in self.secs[s][1]})


def parse(lines):
    cfg, cur = Cfg(), None
    for n, raw in enumerate(lines, 1):
        ln = raw.strip(WS)
        try:
            if not ln or ln[0] in "#;":
                continue
            if ln[0] == "[":
                m = HDR.match(ln)
                if not m:
                    raise PErr("bad section header")
                name = m.group(1)
                ps = []
                if m.group(2) is not None:
                    ps = [p.strip(WS) for p in m.group(2).split(",")]
                    if not all(NAME.match(p) for p in ps):
                        raise PErr("bad section header")
                    if name in cfg.secs:
                        raise PErr("parents redeclared")
                    for i, p in enumerate(ps):
                        if p in ps[:i]:
                            raise PErr(f"duplicate parent {p}")
                        if p not in cfg.secs:
                            raise PErr(f"unknown parent {p}")
                cfg.secs.setdefault(name, (ps, {}))
                cur = name
                continue
            k, eq, rest = ln.partition("=")
            if not eq:
                raise PErr("missing =")
            k = k.strip(WS)
            if not NAME.match(k):
                raise PErr("bad key")
            if cur is None:
                raise PErr("key outside section")
            v = value(rest.strip(WS))
            if k in cfg.secs[cur][1]:
                raise PErr(f"duplicate key {k}")
            cfg.secs[cur][1][k] = v
        except PErr as e:
            return None, f"error: line {n}: {e}"
    return cfg, None


def show(cfg, v, ctx, active, q):
    kind, x = v
    if kind == "int":
        return str(x)
    if kind == "bool":
        return x
    if kind == "list":
        return "[" + ", ".join(show(cfg, i, ctx, active, True) for i in x) + "]"
    out = ""
    for p in x:
        if isinstance(p, str):
            out += p
            continue
        s = p[0] or ctx
        w = cfg.get(s, p[1]) if s in cfg.secs else None
        if w is None:
            raise QErr(f"undefined reference {s}.{p[1]}")
        if (s, p[1]) in active:
            raise QErr(f"reference cycle at {s}.{p[1]}")
        out += show(cfg, w, s, active + [(s, p[1])], False)
    return f'"{out}"' if q else out


def path(a):
    s, d, k = a.partition(".")
    if not (d and NAME.match(s) and NAME.match(k)):
        raise QErr("bad query")
    return s, k


def query(cfg, line):
    w = line.split()
    arity = {"sections": 0, "keys": 1, "get": 1, "type": 1, "has": 1, "len": 1, "sum": 1, "dump": 1,
             "unset": 1, "origin": 1, "lineage": 1}
    if w[0] == "set":
        w = line.strip(WS).split(None, 2)
        if len(w) < 3:
            raise QErr("bad query")
    elif arity.get(w[0], -1) != len(w) - 1:
        raise QErr("bad query")
    c = w[0]
    if c == "sections":
        return [" ".join(cfg.secs) or "(none)"]
    if c in ("keys", "dump", "lineage"):
        s = w[1]
        if s not in cfg.secs:
            raise QErr(f"no section {s}")
        if c == "keys":
            return [" ".join(cfg.keys(s)) or "(none)"]
        if c == "lineage":
            return [" ".join(cfg.lineage(s))]
        out = [f"[{s}]"]
        for k in cfg.keys(s):
            try:
                out.append(f"{k} = " + show(cfg, cfg.get(s, k), s, [(s, k)], False))
            except QErr as e:
                out.append(f"{k} ! {e}")
        return out
    s, k = path(w[1])
    if s not in cfg.secs:
        raise QErr(f"no section {s}")
    if c == "set":
        try:
            v = value(w[2].strip(WS))
        except PErr as e:
            raise QErr(str(e)) from None
        cfg.secs[s][1][k] = v
        return ["ok"]
    if c == "unset":
        if k not in cfg.secs[s][1]:
            raise QErr(f"no key {s}.{k}")
        del cfg.secs[s][1][k]
        return ["ok"]
    v = cfg.get(s, k)
    if c == "has":
        return ["true" if v else "false"]
    if v is None:
        raise QErr(f"no key {s}.{k}")
    if c == "type":
        return [v[0]]
    if c == "origin":
        return [cfg.find(s, k)]
    if c == "get":
        return [show(cfg, v, s, [(s, k)], False)]
    if c == "len":
        if v[0] == "list":
            return [str(len(v[1]))]
        if v[0] == "string":
            return [str(len(show(cfg, v, s, [(s, k)], False)))]
        raise QErr("no length")
    if v[0] == "int":
        return [str(v[1])]
    if v[0] != "list" or any(i[0] != "int" for i in v[1]):
        raise QErr("not numeric")
    t = 0
    for i in v[1]:
        t += i[1]
        if not LO <= t <= HI:
            raise QErr("overflow")
    return [str(t)]


def solve(inp: str) -> str:
    lines = inp.split("\n")
    if lines[-1] == "":
        lines.pop()
    cut = next((i for i, l in enumerate(lines) if l.strip(WS) == "%%"), len(lines))
    cfg, err = parse(lines[:cut])
    if err:
        return err + "\n"
    out = []
    for line in lines[cut + 1:]:
        if not line.strip():
            continue
        try:
            out += query(cfg, line)
        except QErr as e:
            out.append(f"error: {e}")
    return "".join(s + "\n" for s in out)


EX1 = """[base]
host = localhost
port = 8080
url = "http://${host}:${port}/"
[prod : base]
host = example.com
%%
get prod.url
get base.url
origin prod.port
keys prod
"""

EX2 = """[a]
x = 1
[b : a]
y = [1, "${x}", true]
[c : b, a]
x = 2
%%
lineage c
get c.y
sum b.y
unset c.y
dump c
"""

EX3 = """[a]
v = 1
[b : a, a]
"""

FIXED = [
    # Old behaviour: no inheritance at all.
    """# service settings
[server]
name = alpha
port = 8080
debug = false
tags = ["web", "edge", "${name}-1"]
weights = [3, -4, 10]
banner = "Welcome to \\"${name}\\" on port ${port}\\t!"
[client]
retries = 3
target = ${server.name}:${server.port}
%%
sections
keys server
get server.banner
len server.banner
get server.tags
sum server.weights
sum server.tags
type server.debug
get client.target
has client.timeout
dump client
""",
    """[s]
a = ${b}
b = ${c}
c = ${a}
d = ${s.e}
e = "cost: \\$5 or ${missing}"
f = $notref {x} ${ok
%%
""",
    """[s]
a = ${b}
b = ${c}
c = ${a}
d = ${s.e}
e = "cost: \\$5 and ${zz}"
%%
get s.a
get s.d
dump s
get t.a
get s.zz
len s.d
set s.zz = "z"
set s.zz "z${s.zz}"
get s.e
set s.zz "\\$z"
get s.e
set s.bad "x\\q"
set s.list [1, 2,]
unset s.a
unset s.a
get s.c
""",
    """[n]
big = [9223372036854775807, 1]
neg = [-9223372036854775808, -1]
ok = [9223372036854775807, -9223372036854775808, 1]
one = 9223372036854775807
empty = []
spaced = [ 1 ,2 , 3 ]
%%
sum n.big
sum n.neg
sum n.ok
sum n.one
sum n.empty
len n.empty
get n.empty
get n.spaced
len n.one
type n.empty
bogus n.one
get n
get n.one extra
keys
keys zzz
""",
]

PARSE_ERRORS = [
    "[a]\nx = 1\n[b\n",
    "[a]\nx 1\n",
    "[a]\n9x = 1\n",
    "x = 1\n[a]\n",
    "[a]\nx =\n",
    "[a]\nx = \"abc\n",
    "[a]\nx = \"abc\" def\n",
    "[a]\nx = \"a\\nb\"\n",
    "[a]\nx = ${a.b.c}\n",
    "[a]\nx = ${unclosed\n",
    "[a]\nx = 1\nx = 2\n",
    "[a]\nx = 1\n[b]\n[a]\nx = 2\n",
    "[a]\nx = [1, [2]]\n",
    "[a]\nx = [1, 2] 3\n",
    "[a]\nx = [abc]\n",
    "[a]\nx = 99999999999999999999\n",
    "[a]\nx = [\"ok\", \"bad\\q\"]\n",
    "[A]\n",
    "[a : b]\n",
    "[a]\n[b : a, c]\n",
    "[a]\n[b : a]\n[b : a]\n",
    "[a]\n[b]\n[a : b]\n",
    "[a]\n[b : a,]\n",
    "[a]\n[b : ]\n",
    "[a]\n[b : a, a]\n",
    "[b : b]\n",
]


def public():
    return [EX1, EX2, EX3, FIXED[0], FIXED[2]]


NAMES = ["app", "base", "core", "db", "dev", "edge", "prod", "test", "web", "x1"]
KEYS = ["host", "port", "user", "name", "path", "url", "level", "tags", "mode", "id", "root", "limit"]


def rand_value(rng, keys, secs):
    r = rng.random()
    if r < 0.2:
        return str(rng.choice([rng.randint(-1000, 1000), rng.randint(LO, HI), 0, -1]))
    if r < 0.28:
        return rng.choice(["true", "false"])

    def ref():
        if rng.random() < 0.4 and secs:
            return "${" + rng.choice(secs) + "." + rng.choice(keys) + "}"
        return "${" + rng.choice(keys) + "}"

    def text():
        bits = []
        for _ in range(rng.randint(1, 3)):
            bits.append(rng.choice(["a", "srv", "-", "/", ":", "v2", "x y", ref(), ref()]))
        return "".join(bits)

    if r < 0.55:
        return text()
    if r < 0.8:
        return '"' + text().replace('"', "") + rng.choice(["", "\\t", "\\$", "\\\\"]) + '"'
    items = []
    for _ in range(rng.randint(0, 4)):
        items.append(rng.choice([str(rng.randint(-50, 50)), str(rng.randint(-50, 50)), "true",
                                 '"' + text() + '"']))
    return "[" + ", ".join(items) + "]"


def rand_config(rng, inherit, nsec):
    names = rng.sample(NAMES, nsec)
    keys = rng.sample(KEYS, rng.randint(3, 7))
    lines, made = [], []
    for name in names + rng.sample(names, rng.randint(0, 2)):
        hdr = f"[{name}]"
        if inherit and name not in made and made and rng.random() < 0.8:
            ps = rng.sample(made, rng.randint(1, min(3, len(made))))
            hdr = rng.choice([f"[{name} : {', '.join(ps)}]", f"[ {name}:{','.join(ps)} ]"])
        if name not in made:
            made.append(name)
        lines.append(hdr)
        for k in rng.sample(keys, rng.randint(0, len(keys) - 1)):
            lines.append(f"{k} = {rand_value(rng, keys, names)}")
        if rng.random() < 0.2:
            lines.append("# " + rng.choice(names))
    while True:
        # A reopened section may repeat a key: drop the repeat.
        _, err = parse(lines)
        if not err:
            return lines, names, keys
        del lines[int(err.split()[2].rstrip(":")) - 1]


def rand_queries(rng, names, keys, inherit, n):
    qs = []
    for _ in range(n):
        s, k = rng.choice(names + ["nope"] if rng.random() < 0.05 else names), rng.choice(keys)
        r = rng.random()
        if r < 0.35:
            qs.append(f"get {s}.{k}")
        elif r < 0.45:
            qs.append(f"dump {s}")
        elif r < 0.52:
            qs.append(f"keys {s}")
        elif r < 0.58:
            qs.append(f"has {s}.{k}")
        elif r < 0.63:
            qs.append(f"type {s}.{k}")
        elif r < 0.68:
            qs.append(f"len {s}.{k}")
        elif r < 0.72:
            qs.append(f"sum {s}.{k}")
        elif r < 0.80:
            qs.append(f"set {s}.{k} {rand_value(rng, keys, names)}")
        elif r < 0.85:
            qs.append(f"unset {s}.{k}")
        elif inherit and r < 0.93:
            qs.append(f"origin {s}.{k}")
        elif inherit:
            qs.append(f"lineage {s}")
        else:
            qs.append("sections")
    return qs


def hidden(rng):
    cases = list(FIXED) + PARSE_ERRORS
    for i in range(32):
        inherit = i >= 8
        lines, names, keys = rand_config(rng, inherit, rng.randint(2, 6))
        qs = rand_queries(rng, names, keys, inherit, rng.randint(8, 30))
        cases.append("\n".join(lines + ["%%"] + qs) + "\n")
    # Late binding through a diamond.
    cases.append("""[root]
name = root
greeting = "hello from ${name} (${who})"
who = ${name}
[left : root]
name = left
[right : root]
name = right
who = ${left.name}/${right.name}
[bottom : left, right]
%%
get root.greeting
get left.greeting
get right.greeting
get bottom.greeting
origin bottom.who
lineage bottom
keys bottom
set right.name "r2"
get bottom.greeting
unset left.name
get bottom.greeting
unset bottom.name
set bottom.name b
dump bottom
""")
    return cases
