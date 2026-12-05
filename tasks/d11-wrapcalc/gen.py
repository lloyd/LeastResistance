M1 = (1 << 64) - 1
MIN = 1 << 63
BINARY = ["add", "sub", "mul", "div", "mod", "fdiv", "fmod", "udiv", "umod", "and", "or", "xor",
          "shl", "shr", "sar", "rotl", "lt", "ult", "mulhu", "mulhs", "addv", "subv", "mulv"]
UNARY = ["neg", "not"]


def signed(x):
    return x - (1 << 64) if x >> 63 else x


def tdiv(a, b):
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


def binary(op, a, b):
    """a and b are words in 0..2^64-1; returns a word, or None on division by zero."""
    sa, sb, n = signed(a), signed(b), b & 63
    if op in ("div", "mod", "fdiv", "fmod", "udiv", "umod") and b == 0:
        return None
    r = {
        "add": lambda: a + b,
        "sub": lambda: a - b,
        "mul": lambda: a * b,
        "div": lambda: tdiv(sa, sb),
        "mod": lambda: sa - sb * tdiv(sa, sb),
        "fdiv": lambda: sa // sb,
        "fmod": lambda: sa % sb,
        "udiv": lambda: a // b,
        "umod": lambda: a % b,
        "and": lambda: a & b,
        "or": lambda: a | b,
        "xor": lambda: a ^ b,
        "shl": lambda: a << n,
        "shr": lambda: a >> n,
        "sar": lambda: sa >> n,
        "rotl": lambda: (a << n) | (a >> (64 - n)),
        "lt": lambda: int(sa < sb),
        "ult": lambda: int(a < b),
        "mulhu": lambda: (a * b) >> 64,
        "mulhs": lambda: (sa * sb) >> 64,
        "addv": lambda: int(signed((sa + sb) & M1) != sa + sb),
        "subv": lambda: int(signed((sa - sb) & M1) != sa - sb),
        "mulv": lambda: int(signed((sa * sb) & M1) != sa * sb),
    }[op]()
    return r & M1


def literal(tok):
    if tok.startswith("0x"):
        return int(tok[2:], 16)
    return int(tok) & M1


def run(line):
    st = []
    for tok in line.split(" "):
        if tok in UNARY:
            a = st.pop()
            st.append((-a if tok == "neg" else ~a) & M1)
        elif tok == "dup":
            st.append(st[-1])
        elif tok == "swap":
            st[-1], st[-2] = st[-2], st[-1]
        elif tok == "over":
            st.append(st[-2])
        elif tok == "drop":
            st.pop()
        elif tok in BINARY:
            b, a = st.pop(), st.pop()
            r = binary(tok, a, b)
            if r is None:
                return "error"
            st.append(r)
        else:
            st.append(literal(tok))
    v = st[-1]
    return f"{signed(v)} {v} {v:016x}"


def solve(inp: str) -> str:
    lines = inp.split("\n")
    return "".join(run(line) + "\n" for line in lines[1:1 + int(lines[0])])


def fmt(progs):
    return f"{len(progs)}\n" + "".join(p + "\n" for p in progs)


EX1 = ["7 -2 div", "7 -2 mod", "7 -2 fdiv", "7 -2 fmod", "-7 2 udiv", "1 0 umod 5 add"]
EX2 = ["9223372036854775807 1 add", "-9223372036854775808 -1 div", "-9223372036854775808 -1 mulv",
       "18446744073709551615 dup ult", "0xff 68 shl", "-16 -2 sar", "-16 2 shr"]
EX3 = ["0xffffffffffffffff 3 mulhu", "-1 3 mulhs", "3037000499 dup mulv 3037000500 dup mulv add",
       "1 2 swap sub 10 over drop neg", "0x8000000000000001 1 rotl not"]


def public():
    return [
        fmt(EX1),
        fmt(EX2),
        fmt(EX3),
        fmt(["-9223372036854775808 -1 mod", "-9223372036854775808 -1 fmod", "-9223372036854775808 neg",
             "-1 -9223372036854775808 lt", "-1 -9223372036854775808 ult", "5 -3 fmod -5 3 fmod add"]),
        fmt(["0x7fffffffffffffff 0x7fffffffffffffff mulhs", "4611686018427387904 2 mulv",
             "4611686018427387904 -2 mulv", "-9223372036854775808 1 subv", "1 64 shl 1 -1 shl or"]),
    ]


EDGE = [0, 1, 2, 3, 7, 63, 64, 65, 127, 255, 3037000499, 3037000500, 4294967295, 4294967296,
        (1 << 62), MIN - 1, MIN, MIN + 1, M1, M1 - 1, (1 << 32) + 1, 10 ** 18, 10 ** 19]


def word(rng):
    r = rng.random()
    if r < 0.35:
        v = rng.choice(EDGE)
        v = rng.choice([v, -v & M1, (v + rng.randint(-2, 2)) & M1])
    elif r < 0.6:
        v = rng.randint(-1000, 1000) & M1
    elif r < 0.8:
        v = rng.getrandbits(rng.choice([8, 16, 31, 32, 33, 62, 63, 64]))
        if rng.random() < 0.5:
            v = -v & M1
    else:
        v = rng.getrandbits(64)
    return v


def spell(rng, v):
    """A literal for word v in one of the forms the input allows."""
    r = rng.random()
    if r < 0.2:
        return "0x" + format(v, "x" if rng.random() < 0.7 else "016x")
    if v >> 63 and r < 0.45:
        return str(v)
    return str(signed(v))


def expr(rng, depth):
    if depth == 0 or rng.random() < 0.25:
        return [spell(rng, word(rng))]
    if rng.random() < 0.12:
        return expr(rng, depth - 1) + [rng.choice(UNARY)]
    op = rng.choice(BINARY)
    a, b = expr(rng, depth - 1), expr(rng, depth - 1)
    if op in ("div", "mod", "fdiv", "fmod", "udiv", "umod") and rng.random() < 0.85:
        b = [spell(rng, rng.choice([1, M1, 2, M1 - 1, 3, M1 - 2, 7, MIN, MIN - 1, 10, (-10) & M1,
                                     rng.getrandbits(64), rng.getrandbits(20) + 1, (-rng.getrandbits(20) - 1) & M1]))]
    elif op in ("shl", "shr", "sar", "rotl") and rng.random() < 0.8:
        b = [spell(rng, rng.choice([0, 1, 31, 32, 63, 64, 65, 127, 128, M1, (-60) & M1, rng.getrandbits(64),
                                    rng.randint(0, 200)]))]
    out = a + b + [op]
    if rng.random() < 0.1:
        out = a + b + ["swap", op]
    elif rng.random() < 0.05:
        out = a + b + ["over", "drop", op]
    elif rng.random() < 0.05:
        out = a + ["dup", "drop"] + b + [op]
    return out


def focused(rng):
    """One operation on two edge operands: the cases where languages disagree."""
    op = rng.choice(BINARY)
    a, b = word(rng), word(rng)
    if rng.random() < 0.3:
        a, b = rng.choice([(MIN, M1), (MIN, 1), (M1, MIN), (MIN, MIN), (MIN - 1, MIN - 1), (3037000500, 3037000500),
                           (3037000500, (-3037000500) & M1), ((-3037000499) & M1, (-3037000499) & M1),
                           (1 << 62, 2), (1 << 62, M1 - 1), ((-(1 << 62)) & M1, 2), (MIN, 0), (0, MIN)])
    return " ".join([spell(rng, a), spell(rng, b), op])


def hidden(rng):
    cases = []
    for i in range(48):
        if i < 40:
            n = rng.choice([5, 30, 200, 1000])
            depth = rng.choice([1, 2, 3, 5])
        else:
            n, depth = 4000, rng.choice([4, 6])
        progs = []
        for _ in range(n):
            progs.append(focused(rng) if rng.random() < 0.4 else " ".join(expr(rng, depth)))
        cases.append(fmt(progs))
    return cases
