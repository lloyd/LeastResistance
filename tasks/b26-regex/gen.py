import random

ALL = (1 << 26) - 1


class NFA:
    """Thompson NFA: node i has a character edge (mask[i] != 0) to out[i] and up to two epsilon edges."""

    def __init__(self, pat):
        self.mask, self.out, self.eps = [], [], []
        self.pat, self.pos = pat, 0
        self.start, self.accept = self.alt()

    def node(self, mask=0, out=-1):
        self.mask.append(mask)
        self.out.append(out)
        self.eps.append([])
        return len(self.mask) - 1

    def peek(self):
        return self.pat[self.pos] if self.pos < len(self.pat) else ""

    def alt(self):
        f = self.seq()
        while self.peek() == "|":
            self.pos += 1
            g = self.seq()
            s, e = self.node(), self.node()
            self.eps[s] += [f[0], g[0]]
            self.eps[f[1]].append(e)
            self.eps[g[1]].append(e)
            f = (s, e)
        return f

    def seq(self):
        n = self.node()
        f = (n, n)
        while self.peek() not in ("", "|", ")"):
            g = self.piece()
            self.eps[f[1]].append(g[0])
            f = (f[0], g[1])
        return f

    def piece(self):
        f = self.atom()
        q = self.peek()
        if q == "*":
            s, e = self.node(), self.node()
            self.eps[s] += [f[0], e]
            self.eps[f[1]] += [f[0], e]
            f = (s, e)
        elif q == "+":
            e = self.node()
            self.eps[f[1]] += [f[0], e]
            f = (f[0], e)
        elif q == "?":
            s = self.node()
            self.eps[s] += [f[0], f[1]]
            f = (s, f[1])
        else:
            return f
        self.pos += 1
        return f

    def atom(self):
        c = self.pat[self.pos]
        self.pos += 1
        if c == "(":
            f = self.alt()
            self.pos += 1
            return f
        if c == ".":
            m = ALL
        elif c == "[":
            neg = self.peek() == "^"
            self.pos += neg
            m = 0
            while self.peek() != "]":
                lo = hi = ord(self.pat[self.pos]) - 97
                self.pos += 1
                if self.peek() == "-":
                    hi = ord(self.pat[self.pos + 1]) - 97
                    self.pos += 2
                for k in range(lo, hi + 1):
                    m |= 1 << k
            self.pos += 1
            if neg:
                m = ALL & ~m
        else:
            m = 1 << (ord(c) - 97)
        e = self.node()
        return (self.node(m, e), e)

    def closure(self, states):
        seen, stack = set(states), list(states)
        while stack:
            for t in self.eps[stack.pop()]:
                if t not in seen:
                    seen.add(t)
                    stack.append(t)
        return seen

    def search(self, s):
        for i in range(len(s) + 1):
            cur = self.closure([self.start])
            best = i if self.accept in cur else -1
            for j in range(i, len(s)):
                bit = 1 << (ord(s[j]) - 97)
                cur = self.closure([self.out[t] for t in cur if self.mask[t] & bit])
                if not cur:
                    break
                if self.accept in cur:
                    best = j + 1
            if best >= 0:
                return f"{i} {best}"
        return "none"


def solve(inp: str) -> str:
    lines = inp.split("\n")
    q = int(lines[0])
    return "".join(NFA(lines[1 + 2 * k]).search(lines[2 + 2 * k]) + "\n" for k in range(q))


def fmt(pairs):
    return f"{len(pairs)}\n" + "".join(f"{p}\n{s}\n" for p, s in pairs)


def rand_regex(rng, alpha, depth):
    def atom(d):
        r = rng.random()
        if d > 0 and r < 0.25:
            return "(" + alt(d - 1) + ")"
        if r < 0.35:
            return "."
        if r < 0.5:
            items = []
            for _ in range(rng.randint(1, 3)):
                a = rng.choice(alpha)
                if rng.random() < 0.4:
                    b = chr(rng.randint(ord(a), min(ord(a) + 3, ord("z"))))
                    items.append(f"{a}-{b}")
                else:
                    items.append(a)
            return "[" + ("^" if rng.random() < 0.3 else "") + "".join(items) + "]"
        return rng.choice(alpha)

    def seq(d):
        out = ""
        for _ in range(rng.choice([0, 1, 2, 2, 3, 3, 4])):
            out += atom(d) + rng.choice(["", "", "", "", "*", "+", "?"])
        return out

    def alt(d):
        return "|".join(seq(d) for _ in range(rng.choice([1, 1, 1, 2, 3])))

    while True:
        p = alt(depth)
        if p and len(p) <= 100:
            return p


def rand_case(rng, q, maxlen, alpha_size):
    alpha = "abcdefghijklmnopqrstuvwxyz"[:alpha_size]
    pairs = []
    for _ in range(q):
        p = rand_regex(rng, alpha, rng.randint(0, 3))
        n = rng.randint(0, maxlen)
        pairs.append((p, "".join(rng.choice(alpha) for _ in range(n))))
    return fmt(pairs)


EVIL = ["(a*)*b", "(a|aa)*c", "(a+)+b", "((a+)+)+b", "(.*)*x", "(a|a)*b", "(()*)*b", "(a*)*(b|c)*d", "(a?)*a*z",
        "(.*a)" * 12]


def evil_case(rng, n):
    pairs = []
    for p in EVIL:
        pairs.append((p, "a" * n))
        pairs.append((p, "a" * (n // 2) + "b" + "a" * (n - n // 2 - 1)))
    k = 30
    pairs.append(("a?" * k + "a" * k, "a" * k))
    pairs.append(("a?" * k + "a" * k, "a" * (k - 1)))
    pairs.append(("a?" * k + "a" * k + "b", "a" * 2 * k))
    rng.shuffle(pairs)
    return fmt(pairs)


def public():
    return [
        fmt([("ab*c", "xxabbbcabc"), ("a|b", "zzz"), ("x*", "abc")]),
        fmt([("(a|ab)(c|bcd)", "abcd"), ("[^a-c]+", "abcxyzab"), ("a.c", "acabc")]),
        fmt([("(a*)*b", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), ("(a*)*b", "aaaaaaaaaaab"),
             ("()", ""), ("a|", "ba")]),
        fmt([("[a-z]+q?", "hello"), ("(ab|a)(bc|c)?", "abc"), ("((a|b)c)+", "xacbcbcc"),
             ("z+", "")]),
        evil_case(random.Random(7), 40),
    ]


def hidden(rng):
    cases = []
    for _ in range(20):
        cases.append(rand_case(rng, rng.choice([5, 20, 50]), rng.choice([0, 5, 20]), rng.choice([2, 3, 5])))
    for _ in range(14):
        cases.append(rand_case(rng, rng.choice([50, 200]), rng.choice([50, 300]), rng.choice([2, 3, 26])))
    for n in (30, 60, 200):
        cases.append(evil_case(rng, n))
    return cases
