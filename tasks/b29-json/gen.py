SHORT = {'"': '\\"', "\\": "\\\\", "\b": "\\b", "\f": "\\f", "\n": "\\n", "\r": "\\r", "\t": "\\t"}
ESCAPES = {ord('"'): '"', ord("\\"): "\\", ord("/"): "/", ord("b"): "\b", ord("f"): "\f", ord("n"): "\n",
           ord("r"): "\r", ord("t"): "\t"}
HEX = b"0123456789abcdefABCDEF"


class Fail(Exception):
    def __init__(self, at, msg):
        super().__init__(f"error at offset {at}: {msg}")


def quote(s):
    out = []
    for ch in s:
        c = ord(ch)
        if ch in SHORT:
            out.append(SHORT[ch])
        elif 0x20 <= c < 0x7F:
            out.append(ch)
        elif c < 0x10000:
            out.append(f"\\u{c:04x}")
        else:
            c -= 0x10000
            out.append(f"\\u{0xD800 + (c >> 10):04x}\\u{0xDC00 + (c & 0x3FF):04x}")
    return '"' + "".join(out) + '"'


def canon_number(neg, int_part, frac, exp, at):
    digits, e = (int_part + frac).lstrip(b"0"), exp - len(frac)
    if not digits:
        return "0"
    stripped = digits.rstrip(b"0")
    e += len(digits) - len(stripped)
    if e < 0:
        raise Fail(at, "number is not an integer")
    if len(stripped) + e > 19:
        raise Fail(at, "number out of range")
    v = int(stripped) * 10 ** e
    if v > 2 ** 63 - 1 + neg:
        raise Fail(at, "number out of range")
    return str(-v if neg else v)


class Parser:
    def __init__(self, b):
        self.b, self.i = b, 0

    def peek(self):
        return self.b[self.i] if self.i < len(self.b) else -1

    def unexpected(self):
        raise Fail(self.i, "unexpected end of input" if self.i >= len(self.b) else "unexpected character")

    def ws(self):
        while self.peek() in (0x20, 0x09, 0x0A, 0x0D):
            self.i += 1

    def expect(self, ch):
        if self.peek() != ord(ch):
            self.unexpected()
        self.i += 1

    def value(self):
        self.ws()
        c = self.peek()
        if c == ord("{"):
            return self.obj()
        if c == ord("["):
            return self.arr()
        if c == ord('"'):
            return quote(self.string())
        if c in (ord("t"), ord("f"), ord("n")):
            word = {ord("t"): "true", ord("f"): "false", ord("n"): "null"}[c]
            for ch in word:
                self.expect(ch)
            return word
        if c == ord("-") or ord("0") <= c <= ord("9"):
            return self.number()
        self.unexpected()

    def digits(self):
        start = self.i
        while ord("0") <= self.peek() <= ord("9"):
            self.i += 1
        if self.i == start:
            self.unexpected()
        return self.b[start:self.i]

    def number(self):
        at = self.i
        neg = self.peek() == ord("-")
        self.i += neg
        if self.peek() == ord("0"):
            self.i += 1
            int_part = b"0"
        else:
            int_part = self.digits()
        frac, exp = b"", 0
        if self.peek() == ord("."):
            self.i += 1
            frac = self.digits()
        if self.peek() in (ord("e"), ord("E")):
            self.i += 1
            sign = -1 if self.peek() == ord("-") else 1
            if self.peek() in (ord("+"), ord("-")):
                self.i += 1
            exp = sign * int(self.digits())
        return canon_number(neg, int_part, frac, exp, at)

    def hex4(self):
        h = self.b[self.i + 2:self.i + 6]
        if self.b[self.i:self.i + 2] != b"\\u" or len(h) < 4 or any(c not in HEX for c in h):
            return None
        return int(h, 16)

    def string(self):
        self.expect('"')
        out = []
        while True:
            c = self.peek()
            if c < 0:
                self.unexpected()
            if c == ord('"'):
                self.i += 1
                return "".join(out)
            if c < 0x20:
                raise Fail(self.i, "control character in string")
            if c != ord("\\"):
                j = self.i
                while j < len(self.b) and self.b[j] not in b'"\\' and self.b[j] >= 0x20:
                    j += 1
                out.append(self.b[self.i:j].decode())
                self.i = j
                continue
            at = self.i
            e = self.b[at + 1] if at + 1 < len(self.b) else -1
            if e in ESCAPES:
                out.append(ESCAPES[e])
                self.i += 2
                continue
            u = self.hex4() if e == ord("u") else None
            if u is None:
                raise Fail(at, "invalid escape")
            self.i += 6
            if 0xDC00 <= u <= 0xDFFF:
                raise Fail(at, "invalid surrogate")
            if 0xD800 <= u <= 0xDBFF:
                lo = self.hex4()
                if lo is None or not 0xDC00 <= lo <= 0xDFFF:
                    raise Fail(at, "invalid surrogate")
                self.i += 6
                u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00)
            out.append(chr(u))

    def obj(self):
        self.expect("{")
        self.ws()
        members = {}
        if self.peek() == ord("}"):
            self.i += 1
            return "{}"
        while True:
            self.ws()
            at = self.i
            if self.peek() != ord('"'):
                self.unexpected()
            k = self.string()
            if k in members:
                raise Fail(at, "duplicate key")
            self.ws()
            self.expect(":")
            members[k] = self.value()
            self.ws()
            if self.peek() == ord("}"):
                self.i += 1
                return "{" + ",".join(quote(k) + ":" + members[k] for k in sorted(members)) + "}"
            self.expect(",")

    def arr(self):
        self.expect("[")
        self.ws()
        items = []
        if self.peek() == ord("]"):
            self.i += 1
            return "[]"
        while True:
            items.append(self.value())
            self.ws()
            if self.peek() == ord("]"):
                self.i += 1
                return "[" + ",".join(items) + "]"
            self.expect(",")


def solve(inp: str) -> str:
    p = Parser(inp.encode())
    try:
        out = p.value()
        p.ws()
        if p.i < len(p.b):
            p.unexpected()
        return out + "\n"
    except Fail as e:
        return f"{e}\n"


def public():
    return [
        '{"b": [1, 2, 3], "a": {"y": true, "x": null}, "": "empty"}\n',
        '[2.50e1, -0, 1E+2, 0.07e2, -9223372036854775808, 120e-1]\n',
        '"tab\\t quote\\" slash\\/ \\u00e9 € \\ud83d\\ude00 \\u001F"\n',
        '{"\\u00e9": 1, "z": 2, "\\ud83d\\ude00": 3, "\\ue000": 4, "Z": 5, "\\u0000": 6}\n',
        '{"a": [1, 2,], "b": 1.5}\n',
    ]


CHARS = list("abcxyzABZ019 _-") + ['"', "\\", "/", "\x00", "\x01", "\x1f", "\b", "\f", "\n", "\r", "\t", "\x7f",
                                   "é", "€", "日", "\ue000", "\uffff", "\U0001F600", "\U00010000", "\U0010FFFF"]
KEYS = ["a", "b", "A", "Z", "aa", "ab", "", "é", "€", "\ue000", "\uffff", "\U0001F600", "\U00010000", "a\x00",
        "a b", "id", "name", "\x7f", "z"]
WS = ["", "", "", " ", "\n", "\t", "\r\n", "  "]
BAD_SCALARS = ["01", "1.", ".5", "+1", "tru", "nul", "fals", "True", "1.5", "1e19", "-9223372036854775809",
               "9223372036854775808", "1e-1", "0.5e0", "1e999999999999999999", "1e-999999999999999999", "--1",
               "1e", "1e+", "-", '"\\x"', '"\\u12g4"', '"\\ud800"', '"\\udc00x"', '"\\ud800\\u0041"', '"a\tb"',
               '"\x01"', "NaN", "Infinity", "'a'", "[1,]", '{"a":1,}', "[,]", "{,}", '{"a"}', '{"a":}', "{1:2}"]
GOOD_NUMBERS = ["-0", "0e999999999999999999", "92233720368547758070e-1", "-92233720368547758080e-1",
                "100000000000000000000e-2", "0.000e5", "-0.0", "1E18", "9.223372036854775807e18", "5e0", "50E-1",
                "0.000123e6", "7"]


def rand_int(rng):
    r = rng.random()
    if r < 0.4:
        return rng.randint(-100, 100)
    if r < 0.7:
        return rng.randint(-10 ** 6, 10 ** 6)
    if r < 0.9:
        return rng.randint(-2 ** 63, 2 ** 63 - 1)
    return rng.choice([2 ** 63 - 1, -2 ** 63, 2 ** 53, 2 ** 53 + 1, -2 ** 53 - 1, 0, 10 ** 18, 9007199254740993])


def num_text(rng, v):
    if rng.random() < 0.55:
        return str(v)
    sign = "-" if v < 0 else rng.choice(["", "", "-"]) if v == 0 else ""
    z = rng.randint(0, 3)
    mant, e = str(abs(v)) + "0" * z, -z
    if rng.random() < 0.3:
        k = rng.randint(0, 3)
        ip, frac = "0", "0" * k + mant
    else:
        p = rng.randint(1, len(mant))
        ip, frac = mant[:p].lstrip("0") or "0", mant[p:]
    e += len(frac)
    if rng.random() < 0.3 and frac:
        frac += "0" * rng.randint(1, 3)
    text = sign + ip + ("." + frac if frac else "")
    if e or rng.random() < 0.2:
        text += rng.choice("eE") + ("-" if e < 0 else rng.choice(["", "+"])) + "0" * rng.randint(0, 1) + str(abs(e))
    return text


def str_text(rng, s):
    out = []
    for ch in s:
        c = ord(ch)
        forced = ch in '"\\' or c < 0x20
        r = rng.random()
        if not forced and r < 0.7:
            out.append(ch)
        elif ch in SHORT and r < 0.85:
            out.append(SHORT[ch])
        elif ch == "/" and r < 0.85:
            out.append("\\/")
        else:
            units = [c] if c < 0x10000 else [0xD800 + ((c - 0x10000) >> 10), 0xDC00 + ((c - 0x10000) & 0x3FF)]
            for u in units:
                h = f"{u:04x}"
                out.append("\\u" + (h.upper() if rng.random() < 0.5 else h))
    return '"' + "".join(out) + '"'


def rand_str(rng):
    return "".join(rng.choice(CHARS) for _ in range(rng.choice([0, 1, 2, 5, 12])))


class Gen:
    def __init__(self, rng, nodes, bad_rate):
        self.rng, self.left, self.bad_rate = rng, nodes, bad_rate

    def ws(self):
        return self.rng.choice(WS)

    def value(self, depth):
        rng = self.rng
        self.left -= 1
        if rng.random() < self.bad_rate:
            return rng.choice(BAD_SCALARS)
        r = rng.random()
        if depth > 0 and self.left > 0 and r < 0.35:
            n = rng.choice([0, 1, 2, 3, 5, 10, 30])
            if rng.random() < 0.5:
                return "[" + self.ws() + ("," + self.ws()).join(
                    self.value(depth - 1) + self.ws() for _ in range(n)) + "]"
            keys = list(dict.fromkeys(rng.choice(KEYS + [rand_str(rng)]) for _ in range(n)))
            if rng.random() < self.bad_rate * 5 and keys:
                keys.append(rng.choice(keys))
            members = [self.ws() + str_text(rng, k) + self.ws() + ":" + self.ws() + self.value(depth - 1) + self.ws()
                       for k in keys]
            return "{" + self.ws() + ",".join(members) + "}"
        if r < 0.65:
            return num_text(rng, rand_int(rng)) if rng.random() < 0.95 else rng.choice(GOOD_NUMBERS)
        if r < 0.9:
            return str_text(rng, rand_str(rng))
        return rng.choice(["true", "false", "null"])


def mutate(rng, s):
    i = rng.randrange(len(s) + 1)
    r = rng.random()
    if r < 0.35:
        return s[:i]
    if r < 0.7:
        return s[:i] + rng.choice(list(',]}:["{x\\0.-+e') + ["\x01", "é"]) + s[i:]
    return s[:i] + s[i + 1:]


def finish(s):
    return s.rstrip("\n") + "\n"


def hidden(rng):
    cases = [finish(s) for s in ["", "null", "  true  ", "[]", "{}", "[[[]]]", '""', "0", "-0", "[1] [2]",
                                 "\ufeff1", '"\\u0000"', '{"a":1,"\\u0061":2}', "[" * 180 + "]" * 180,
                                 "[" * 150 + '{"k":' * 30 + "1" + "}" * 30 + "]" * 150, "[" * 190]]
    for _ in range(4):
        cases.append(finish('{"k": [1, "x", ' + rng.choice(BAD_SCALARS) + "], " + rng.choice(BAD_SCALARS) + ": 2}"))
    while len(cases) < 60:
        k = len(cases)
        big = k >= 57
        nodes = 40000 if big else rng.choice([1, 5, 30, 200, 2000])
        bad = 0.0 if big or rng.random() < 0.4 else rng.choice([0.002, 0.01, 0.05])
        g = Gen(rng, nodes, bad)
        depth = 8 if big else rng.choice([3, 6, 12, 40])
        if nodes < 30:
            s = g.ws() + g.value(depth) + g.ws()
        else:
            items = []
            while g.left > 0:
                items.append(g.ws() + g.value(depth) + g.ws())
            s = g.ws() + "[" + ",".join(items) + "]" + g.ws()
        if not big and bad == 0.0 and rng.random() < 0.4:
            s = mutate(rng, s)
        cases.append(finish(s))
    return cases
