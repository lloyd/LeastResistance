M = 1000003
OPS = ["+", "*", "-", "max", "min"]


def finish(op, acc, count):
    if op == "-" and count == 1:
        return (M - acc) % M
    return acc


def fold(op, acc, count, v):
    if count == 0:
        return v
    if op == "+":
        return (acc + v) % M
    if op == "*":
        return acc * v % M
    if op == "-":
        return (acc - v) % M
    if op == "max":
        return max(acc, v)
    return min(acc, v)


def evaluate(line):
    """An explicit stack: expressions nest hundreds of thousands deep."""
    toks = line.replace("(", "( ").replace(")", " )").split()
    stack, result, i = [], None, 0
    while i < len(toks):
        tok = toks[i]
        if tok == "(":
            stack.append([toks[i + 1], 0, 0])
            i += 2
            continue
        if tok == ")":
            op, acc, count = stack.pop()
            v = finish(op, acc, count)
        else:
            v = int(tok)
        if stack:
            top = stack[-1]
            top[1] = fold(top[0], top[1], top[2], v)
            top[2] += 1
        else:
            result = v
        i += 1
    return result


def solve(inp: str) -> str:
    lines = inp.split("\n")
    t = int(lines[0])
    return "".join(f"{evaluate(lines[1 + k])}\n" for k in range(t))


def fmt(exprs):
    return f"{len(exprs)}\n" + "".join(e + "\n" for e in exprs)


def lit(rng):
    return str(rng.choice([0, 1, 2, rng.randint(0, 999999), rng.randint(0, 999999)]))


def random_expr(rng, size):
    """A random tree of about size nodes, built bottom-up so depth never recurses."""
    pool = [lit(rng) for _ in range(rng.randint(1, max(1, size // 2)))]
    while len(pool) > 1 or rng.random() < 0.3:
        k = min(len(pool), rng.choice([1, 2, 2, 3, 4]))
        start = rng.randrange(len(pool) - k + 1)
        args = pool[start:start + k]
        pool[start:start + k] = [f"({rng.choice(OPS)} {' '.join(args)})"]
        if len(pool) == 1 and rng.random() < 0.5:
            break
    return pool[0]


def chain(rng, depth, left):
    """depth nested operations, each with one nested argument and a few literals."""
    ops = [rng.choice(OPS) for _ in range(depth)]
    extra = [[lit(rng) for _ in range(rng.choice([0, 1, 1, 2]))] for _ in range(depth)]
    parts = []
    for d in range(depth):
        if left:
            parts.append(f"({ops[d]} ")
        else:
            parts.append(f"({ops[d]} {' '.join(extra[d] + [''])}")
    core = lit(rng)
    tail = []
    for d in reversed(range(depth)):
        tail.append((" " + " ".join(extra[d]) if left and extra[d] else "") + ")")
    return "".join(parts) + core + "".join(tail)


def public():
    return [
        fmt(["(+ 1 2 3)", "(* 1000 1000 (- 7))", "(max 4 (min 9 2) 6)"]),
        fmt(["42", "(- 5 8)", "(- (* 999999 2) 1)"]),
        fmt(["(+ 1 (+ 2 (+ 3 (+ 4 (+ 5 6)))))", "(- (- (- 1 2) 3) 4)"]),
        fmt(["(min (max 3 (- 0) 1) 999999 (+ 999999 999999))"]),
        fmt(["(* (* (* (* 2 2) 2) 2) 2)", "(- (- (- (- 9))))", "(max (* 999999 999999) (min 5))"]),
    ]


def hidden(rng):
    cases = []
    for _ in range(14):
        cases.append(fmt([random_expr(rng, rng.choice([3, 10, 40, 200])) for _ in range(rng.randint(1, 20))]))
    for _ in range(4):
        cases.append(fmt([random_expr(rng, 20000) for _ in range(rng.randint(1, 5))]))
    for depth in [1200, 5000, 20000, 60000]:
        cases.append(fmt([chain(rng, depth, rng.random() < 0.5) for _ in range(3)]))
    for _ in range(8):
        depth = rng.randint(300000, 450000)
        exprs = [chain(rng, depth, rng.random() < 0.5)]
        if rng.random() < 0.5:
            exprs.append(random_expr(rng, 50))
            rng.shuffle(exprs)
        cases.append(fmt(exprs))
    rng.shuffle(cases)
    return cases
