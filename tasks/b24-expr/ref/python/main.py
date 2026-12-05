import sys

LO, HI = -(1 << 63), (1 << 63) - 1


class SyntaxFail(Exception):
    pass


class Calc:
    """Evaluates while parsing: post-order evaluation is the order in which
    the recursive descent finishes each node. The first evaluation error is
    kept, but parsing goes on because a later syntax error wins over it."""

    def __init__(self, s):
        self.s, self.i, self.err = s, 0, None
        self.advance()

    def advance(self):
        s, i = self.s, self.i
        while i < len(s) and s[i] == " ":
            i += 1
        j = min(i + 1, len(s))
        if i < len(s) and s[i].isdigit():
            while j < len(s) and s[j].isdigit():
                j += 1
        self.col, self.tok, self.i = i + 1, s[i:j], j

    def at(self, ops):
        return len(self.tok) == 1 and self.tok in ops

    def unexpected(self):
        raise SyntaxFail(f"error at {self.col}: unexpected " + (f"'{self.tok}'" if self.tok else "end of input"))

    def bad(self, col, msg):
        if self.err is None:
            self.err = f"error at {col}: {msg}"
        return 0

    def fit(self, v, col):
        return v if LO <= v <= HI else self.bad(col, "overflow")

    def expr(self):
        a = self.term()
        while self.at("+-"):
            op, col = self.tok, self.col
            self.advance()
            b = self.term()
            a = self.fit(a + b if op == "+" else a - b, col)
        return a

    def term(self):
        a = self.unary()
        while self.at("*/%"):
            op, col = self.tok, self.col
            self.advance()
            b = self.unary()
            if op == "*":
                a = self.fit(a * b, col)
            elif b == 0:
                a = self.bad(col, "division by zero")
            else:
                q = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)
                a = self.fit(q, col) if op == "/" else a - b * q
        return a

    def unary(self):
        if self.at("-"):
            col = self.col
            self.advance()
            return self.fit(-self.unary(), col)
        a = self.primary()
        if self.at("^"):
            col = self.col
            self.advance()
            b = self.unary()
            if b < 0:
                return self.bad(col, "negative exponent")
            if a in (-1, 0, 1) or b < 64:
                return self.fit(a ** (b if a not in (-1, 1) else b % 2), col)
            return self.bad(col, "overflow")
        return a

    def primary(self):
        if self.tok[:1].isdigit():
            v = int(self.tok)
            if v > HI:
                raise SyntaxFail(f"error at {self.col}: number too large")
            self.advance()
            return v
        if not self.at("("):
            self.unexpected()
        self.advance()
        v = self.expr()
        if not self.at(")"):
            self.unexpected()
        self.advance()
        return v


def evaluate(s):
    try:
        c = Calc(s)
        v = c.expr()
        if c.tok:
            c.unexpected()
        return c.err or str(v)
    except SyntaxFail as e:
        return str(e)


lines = sys.stdin.read().split("\n")
print("\n".join(evaluate(s) for s in lines[1:int(lines[0]) + 1]))
