MAX, MIN = 2 ** 63 - 1, -2 ** 63
OPS = "+-*/%^()"


class Fail(Exception):
    def __init__(self, col, msg):
        super().__init__(msg)
        self.col, self.msg = col, msg


class Parser:
    def __init__(self, s):
        self.s, self.i = s, 0
        self.advance()

    def advance(self):
        s, i = self.s, self.i
        while i < len(s) and s[i] == " ":
            i += 1
        self.start = i
        if i == len(s):
            self.kind, self.text = "end", ""
        elif s[i].isdigit():
            j = i
            while j < len(s) and s[j].isdigit():
                j += 1
            self.kind, self.text, i = "num", s[i:j], j - 1
        else:
            self.kind, self.text = ("op" if s[i] in OPS else "bad"), s[i]
        self.i = i + 1 if self.kind != "end" else i

    def unexpected(self):
        what = "end of input" if self.kind == "end" else f"'{self.text}'"
        raise Fail(self.start + 1, f"unexpected {what}")

    def is_op(self, chars):
        return self.kind == "op" and self.text in chars

    def expr(self):
        node = self.term()
        while self.is_op("+-"):
            op, col = self.text, self.start + 1
            self.advance()
            node = ("bin", op, col, node, self.term())
        return node

    def term(self):
        node = self.unary()
        while self.is_op("*/%"):
            op, col = self.text, self.start + 1
            self.advance()
            node = ("bin", op, col, node, self.unary())
        return node

    def unary(self):
        if self.is_op("-"):
            col = self.start + 1
            self.advance()
            return ("neg", col, self.unary())
        node = self.primary()
        if self.is_op("^"):
            col = self.start + 1
            self.advance()
            node = ("bin", "^", col, node, self.unary())
        return node

    def primary(self):
        if self.kind == "num":
            v = int(self.text)
            if v > MAX:
                raise Fail(self.start + 1, "number too large")
            self.advance()
            return ("num", v)
        if self.is_op("("):
            self.advance()
            node = self.expr()
            if not self.is_op(")"):
                self.unexpected()
            self.advance()
            return node
        self.unexpected()


def check(v, col):
    if not MIN <= v <= MAX:
        raise Fail(col, "overflow")
    return v


def power(b, e):
    if b in (0, 1) or e == 0:
        return b ** e
    if b == -1:
        return -1 if e % 2 else 1
    return b ** e if e < 64 else MAX + 1


def ev(node):
    if node[0] == "num":
        return node[1]
    if node[0] == "neg":
        return check(-ev(node[2]), node[1])
    _, op, col, l, r = node
    a, b = ev(l), ev(r)
    if op == "+":
        return check(a + b, col)
    if op == "-":
        return check(a - b, col)
    if op == "*":
        return check(a * b, col)
    if op == "^":
        if b < 0:
            raise Fail(col, "negative exponent")
        return check(power(a, b), col)
    if b == 0:
        raise Fail(col, "division by zero")
    q = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)
    return check(q, col) if op == "/" else a - b * q


def evaluate(s):
    try:
        p = Parser(s)
        node = p.expr()
        if p.kind != "end":
            p.unexpected()
        return str(ev(node))
    except Fail as f:
        return f"error at {f.col}: {f.msg}"


def solve(inp: str) -> str:
    lines = inp.split("\n")
    return "".join(evaluate(s) + "\n" for s in lines[1:1 + int(lines[0])])


def fmt(exprs):
    for e in exprs:
        assert len(e) <= 200 and "\n" not in e
    return f"{len(exprs)}\n" + "".join(e + "\n" for e in exprs)


def public():
    return [
        fmt(["1 + 2 * 3", "(1 + 2) * 3", "-2^2", "2^3^2", "7 / -2", "-7 % 2"]),
        fmt(["1 +", "(1 + 2", "1 + 2)", "2 * x", "", "3 4"]),
        fmt(["1 / 0", "9223372036854775807 + 1", "-9223372036854775808", "-9223372036854775807 - 1",
             "(-9223372036854775807 - 1) / -1", "(-9223372036854775807 - 1) % -1"]),
        fmt(["2^63", "(-2)^63", "2^-1", "0^0", "1^9223372036854775807", "(-1)^9223372036854775807"]),
        fmt(["1/0 + 2^-1", "(1/0) + )", "--5", "- - -5", "4 % 0 * 99999999999999999999", "10 - 3 - 2"]),
    ]


EDGE = ["9223372036854775807", "9223372036854775808", "4611686018427387904", "3037000499", "3037000500",
        "2147483648", "4294967296", "9007199254740993", "0", "1", "2", "10", "000000000000000000000000017",
        "1000000000000000000", "10000000000000000000", "18446744073709551616"]


def rand_num(rng):
    r = rng.random()
    if r < 0.15:
        return rng.choice(EDGE)
    if r < 0.6:
        return str(rng.randint(0, 9))
    if r < 0.8:
        return str(rng.randint(0, 1000))
    if r < 0.95:
        return str(rng.randint(0, 10 ** rng.randint(4, 18)))
    return "0" * rng.randint(1, 3) + str(rng.randint(0, 99))


def rand_expr(rng, depth):
    """A syntactically valid expression as a token list."""
    if depth <= 0 or rng.random() < 0.25:
        return [rand_num(rng)]
    r = rng.random()
    if r < 0.12:
        return ["-"] + rand_atom(rng, depth - 1)
    if r < 0.25:
        return ["("] + rand_expr(rng, depth - 1) + [")"]
    if r < 0.35:
        base = rand_atom(rng, depth - 1)
        exp = [str(rng.choice([0, 1, 2, 3, 5, 7, 10, 31, 32, 62, 63, 64, 100]))]
        if rng.random() < 0.15:
            exp = ["-"] + exp
        return base + ["^"] + exp
    op = rng.choice("+-*/%" + "+-*")
    return rand_expr(rng, depth - 1) + [op] + rand_expr(rng, depth - 1)


def rand_atom(rng, depth):
    t = rand_expr(rng, depth)
    if len(t) == 1 or t[0] == "(" and rng.random() < 0.5:
        return t
    return ["("] + t + [")"]


def render(rng, toks):
    sp = rng.choice([0.0, 0.3, 1.0])
    out = " " * rng.choice([0, 0, 0, 1, 3])
    for t in toks:
        out += t + (" " * rng.randint(1, 2) if rng.random() < sp else "")
    return out


def mutate(rng, s):
    if not s:
        return rng.choice("1-(")
    i = rng.randrange(len(s) + 1)
    r = rng.random()
    if r < 0.3:
        return s[:i] + s[i + 1:]
    if r < 0.5:
        return s[:i]
    if r < 0.75:
        return s[:i] + rng.choice("()()+-*/^%  x.#a'=$~") + s[i:]
    return s[:i] + rng.choice(["(", ")", "--", "^-", " 12 ", "()"]) + s[i:]


def line(rng, depth):
    while True:
        s = render(rng, rand_expr(rng, rng.randint(0, depth)))
        if rng.random() < 0.3:
            s = mutate(rng, s)
            if rng.random() < 0.3:
                s = mutate(rng, s)
        if len(s) <= 200:
            return s


def hidden(rng):
    cases = []
    for k in range(40):
        n = rng.choice([1, 5, 20, 100, 500, 2000]) if k < 37 else 20000
        depth = rng.choice([2, 4, 6, 8])
        exprs = [line(rng, depth) for _ in range(n)]
        if k % 5 == 0:
            deep = rng.randint(30, 66)
            exprs.append("(" * deep + "-" * rng.randint(0, 30) + "2" + ")" * deep + "^" + "-" * rng.randint(0, 1) + "3")
            exprs.append("-" * rng.randint(50, 181) + "9223372036854775807")
            exprs.append("2" + "^2" * 99)
        rng.shuffle(exprs)
        if not exprs[-1]:
            exprs[-1] = " "
        cases.append(fmt(exprs))
    return cases
