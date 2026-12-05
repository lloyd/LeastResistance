M64 = (1 << 64) - 1
MAX_STACK = 1000
MAX_FRAMES = 256
POPS = {"pop": 1, "dup": 1, "neg": 1, "not": 1, "jz": 1, "jnz": 1, "store": 1, "print": 1,
        "swap": 2, "over": 2, "add": 2, "sub": 2, "mul": 2, "div": 2, "mod": 2, "eq": 2, "lt": 2, "gt": 2}
GROWS = {"push", "dup", "over", "load"}


def wrap(x):
    x &= M64
    return x - (1 << 64) if x >> 63 else x


def solve(inp: str) -> str:
    lines = inp.split("\n")
    n, limit = map(int, lines[0].split())
    prog = []
    for line in lines[1:1 + n]:
        p = line.split()
        prog.append((p[0], int(p[1]) if len(p) > 1 else 0))
    st, frames, out = [], [[0, [0] * 8]], []
    pc = steps = 0
    err = None
    while pc < n:
        op, arg = prog[pc]
        if steps == limit:
            err = "step limit exceeded"
        elif len(st) < POPS.get(op, 0):
            err = "stack underflow"
        elif op in ("div", "mod") and st[-1] == 0:
            err = "division by zero"
        elif op in GROWS and len(st) == MAX_STACK:
            err = "stack overflow"
        elif op == "call" and len(frames) == MAX_FRAMES:
            err = "call stack overflow"
        elif op == "ret" and len(frames) == 1:
            err = "call stack underflow"
        if err:
            break
        steps += 1
        pc += 1
        if op == "push":
            st.append(arg)
        elif op == "pop":
            st.pop()
        elif op == "dup":
            st.append(st[-1])
        elif op == "over":
            st.append(st[-2])
        elif op == "swap":
            st[-1], st[-2] = st[-2], st[-1]
        elif op in ("add", "sub", "mul", "div", "mod", "eq", "lt", "gt"):
            a = st.pop()
            b = st.pop()
            if op == "add":
                r = wrap(b + a)
            elif op == "sub":
                r = wrap(b - a)
            elif op == "mul":
                r = wrap(b * a)
            elif op in ("div", "mod"):
                q = abs(b) // abs(a)
                if (a < 0) != (b < 0):
                    q = -q
                r = wrap(q) if op == "div" else wrap(b - q * a)
            elif op == "eq":
                r = int(b == a)
            elif op == "lt":
                r = int(b < a)
            else:
                r = int(b > a)
            st.append(r)
        elif op == "neg":
            st[-1] = wrap(-st[-1])
        elif op == "not":
            st[-1] = int(st[-1] == 0)
        elif op == "jmp":
            pc = arg
        elif op == "jz":
            if st.pop() == 0:
                pc = arg
        elif op == "jnz":
            if st.pop() != 0:
                pc = arg
        elif op == "call":
            frames.append([pc, [0] * 8])
            pc = arg
        elif op == "ret":
            pc = frames.pop()[0]
        elif op == "load":
            st.append(frames[-1][1][arg])
        elif op == "store":
            frames[-1][1][arg] = st.pop()
        elif op == "print":
            out.append(str(st.pop()))
        else:
            break
    if err:
        out.append(f"error: {err} at {pc}")
    out.append(" ".join(["stack:"] + [str(x) for x in st]))
    return "".join(s + "\n" for s in out)


def asm(src, limit):
    """Assemble lines with `name:` labels and `@name` references."""
    labels, body = {}, []
    for tok in src:
        if tok.endswith(":"):
            labels[tok[:-1]] = len(body)
        else:
            body.append(tok)
    res = []
    for ins in body:
        p = ins.split()
        if len(p) > 1 and p[1].startswith("@"):
            p[1] = str(labels[p[1][1:]])
        res.append(" ".join(p))
    return f"{len(res)} {limit}\n" + "".join(r + "\n" for r in res)


def factorials(k, limit=100000):
    # Prints 1!, 2!, ..., k!, wrapping past 20!.
    return asm(["push 1", "store 0", "push 1", "store 1",
                "top:", "load 1", "push " + str(k), "gt", "jnz @end",
                "load 0", "load 1", "mul", "dup", "print", "store 0",
                "load 1", "push 1", "add", "store 1", "jmp @top", "end:", "load 0"], limit)


def fibs(k, limit=100000):
    return asm(["push 0", "push 1", "push " + str(k), "store 0",
                "top:", "load 0", "jz @end", "over", "print", "dup", "store 1", "add", "load 1", "swap",
                "load 0", "push 1", "sub", "store 0", "jmp @top", "end:", "halt"], limit)


def gcd(a, b, limit=100000):
    return asm(["push " + str(a), "push " + str(b),
                "top:", "dup", "jz @end", "dup", "store 0", "mod", "load 0", "swap", "jmp @top",
                "end:", "pop", "print"], limit)


def recfib(k, limit=1000000):
    # fib(n) by naive recursion: the argument and result travel on the operand stack.
    return asm(["push " + str(k), "call @fib", "print", "halt",
                "fib:", "store 0", "load 0", "push 2", "lt", "jz @rec", "load 0", "ret",
                "rec:", "load 0", "push 1", "sub", "call @fib",
                "load 0", "push 2", "sub", "call @fib", "add", "ret"], limit)


def deep(k, limit=100000):
    # Recurses k levels, printing on the way down: overflows the call stack when k is large.
    return asm(["push " + str(k), "call @f", "print", "halt",
                "f:", "dup", "print", "dup", "jz @base", "push 1", "sub", "call @f", "push 1", "add", "ret",
                "base:", "ret"], limit)


def collatz(k, limit=100000):
    return asm(["push " + str(k), "push 0", "store 1",
                "top:", "dup", "push 1", "eq", "jnz @end",
                "load 1", "push 1", "add", "store 1",
                "dup", "push 2", "mod", "jz @even", "push 3", "mul", "push 1", "add", "jmp @top",
                "even:", "push 2", "div", "jmp @top",
                "end:", "load 1", "print"], limit)


def divs(pairs):
    src = []
    for a, b in pairs:
        src += [f"push {a}", f"push {b}", "div", "print", f"push {a}", f"push {b}", "mod", "print"]
    return asm(src, 10000)


def pusher(limit=100000):
    return asm(["top:", "push 7", "jmp @top"], limit)


def spin(limit):
    return asm(["push 0", "top:", "push 1", "add", "jmp @top"], limit)


ARITH = ["add", "sub", "mul", "div", "mod", "eq", "lt", "gt", "neg", "not", "dup", "over", "swap", "pop"]
BIG = [0, 1, -1, 2, 3, 7, 10, -10, 255, 1 << 31, -(1 << 31), 1 << 53, (1 << 53) + 1, (1 << 62),
       (1 << 63) - 1, -(1 << 63), 3037000499, 3037000500, 9007199254740993]


def rand_value(rng):
    r = rng.random()
    if r < 0.5:
        return rng.randint(-20, 20)
    if r < 0.75:
        return rng.choice(BIG)
    return rng.randint(-(1 << 63), (1 << 63) - 1)


def rand_straight(rng, length):
    src, depth = [], 0
    for _ in range(length):
        if depth < 2 or rng.random() < 0.35:
            src.append(f"push {rand_value(rng)}")
            depth += 1
        else:
            op = rng.choice(ARITH + ["print", "store", "load"])
            if op in ("div", "mod") and rng.random() < 0.6:
                op = "add"
            if op == "store":
                op = f"store {rng.randint(0, 7)}"
                depth -= 1
            elif op == "load":
                op = f"load {rng.randint(0, 7)}"
                depth += 1
            elif op in ("print", "pop"):
                depth -= 1
            elif op in ("dup", "over"):
                depth += 1
            elif op not in ("neg", "not", "swap"):
                depth -= 1
            src.append(op)
    return f"{len(src)} 100000\n" + "".join(s + "\n" for s in src)


def rand_wild(rng, length):
    ops = ARITH + ["print", "store", "load", "push", "push", "push", "jmp", "jz", "jnz", "call", "ret", "halt"]
    src = [f"push {rand_value(rng)}" for _ in range(rng.randint(2, 8))]
    while len(src) < length:
        op = rng.choice(ops)
        if op == "push":
            op += f" {rand_value(rng)}"
        elif op in ("store", "load"):
            op += f" {rng.randint(0, 7)}"
        elif op in ("jmp", "jz", "jnz", "call"):
            op += f" {rng.randint(0, length)}"
        src.append(op)
    return f"{len(src)} {rng.choice([50, 1000, 100000])}\n" + "".join(s + "\n" for s in src)


def public():
    return [
        "5 100\npush 6\npush 7\nmul\nprint\nhalt\n",
        "4 100\npush 1\npush 0\ndiv\nprint\n",
        factorials(22),
        recfib(10),
        "3 10\npush 1\njmp 0\npop\n",
    ]


def hidden(rng):
    cases = [
        factorials(25), fibs(95), gcd(1071, 462), gcd(-48, 18), gcd(0, 0),
        divs([(7, 2), (-7, 2), (7, -2), (-7, -2), (-(1 << 63), -1), (-(1 << 63), 1), (5, 0)]),
        divs([((1 << 63) - 1, -1), (-(1 << 63), 2), (9007199254740993, 2), (-9, 4)]),
        deep(100), deep(300), "2 10\nret\nprint\n", "1 10\npop\n", "2 10\npush 1\nswap\n",
        pusher(), spin(5), "1 1\nhalt\n", "2 1\npush 3\nprint\n", collatz(27), collatz(97, 1000),
        recfib(rng.randint(15, 18)), recfib(22, 1000000), recfib(25, 1000000), spin(1000000),
    ]
    for _ in range(14):
        cases.append(rand_straight(rng, rng.choice([5, 20, 60, 200])))
    for _ in range(14):
        cases.append(rand_wild(rng, rng.choice([5, 20, 60, 300])))
    return cases
