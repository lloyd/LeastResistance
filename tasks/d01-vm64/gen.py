import re

M64 = (1 << 64) - 1
WMIN, WMAX = -(1 << 63), (1 << 63) - 1
NAME = re.compile(r"[A-Za-z_][A-Za-z0-9_]*\Z")
DEC = re.compile(r"-?[0-9]+\Z")
HEX = re.compile(r"0x[0-9A-Fa-f]+\Z")
POPS = {"push": 0, "pop": 1, "dup": 1, "swap": 2, "over": 2, "rot": 3, "neg": 1, "not": 1,
        "jmp": 0, "jz": 1, "jnz": 1, "call": 0, "ret": 0, "load": 1, "store": 2, "ld": 0, "st": 1,
        "print": 1, "printx": 1, "printu": 1, "halt": 0}
BINARY = ["add", "sub", "mul", "div", "mod", "and", "or", "xor", "shl", "shr", "sar", "eq", "ne", "lt", "le",
          "ltu", "divu", "modu", "addv", "subv", "mulv"]
POPS.update({b: 2 for b in BINARY})
WITH_ARG = {"push", "jmp", "jz", "jnz", "call", "ld", "st"}
GROWS = {"push", "dup", "over", "ld"}
CHECKED = {"addv": lambda b, a: b + a, "subv": lambda b, a: b - a, "mulv": lambda b, a: b * a}


def w(x):
    x &= M64
    return x - (1 << 64) if x >> 63 else x


def tdiv(b, a):
    q = abs(b) // abs(a)
    return -q if (a < 0) != (b < 0) else q


class Err(Exception):
    pass


def literal(t):
    if DEC.match(t):
        v = int(t)
        if not WMIN <= v <= WMAX:
            raise Err("operand out of range")
        return v
    if HEX.match(t):
        v = int(t[2:], 16)
        if v > M64:
            raise Err("operand out of range")
        return w(v)
    if len(t) == 3 and t[0] == t[2] == "'":
        return ord(t[1])
    return None


def operand(t, ln):
    v = literal(t)
    if v is not None:
        return [v, None, ln]
    if NAME.match(t):
        return [0, t, ln]
    raise Err(f"bad operand {t}")


def assemble(src):
    code, data, names = [], [], {}

    def define(n, v):
        if n in names:
            raise Err(f"duplicate name {n}")
        names[n] = v

    for ln, text in enumerate(src.split("\n"), 1):
        try:
            tk = text.split(";", 1)[0].split()
            if tk and tk[0].endswith(":"):
                if not NAME.match(tk[0][:-1]):
                    raise Err(f"bad label {tk[0]}")
                define(tk[0][:-1], len(code))
                tk = tk[1:]
            if not tk:
                continue
            if tk[0] == ".const":
                if len(tk) != 3:
                    raise Err("missing operand" if len(tk) < 3 else "too many operands")
                if not NAME.match(tk[1]):
                    raise Err(f"bad name {tk[1]}")
                v = literal(tk[2])
                if v is None:
                    raise Err(f"bad operand {tk[2]}")
                define(tk[1], v)
            elif tk[0] == ".data":
                if len(tk) < 3:
                    raise Err("missing operand")
                if not DEC.match(tk[1]) or not 0 <= int(tk[1]) < 256:
                    raise Err("bad address")
                vals = [operand(t, ln) for t in tk[2:]]
                if int(tk[1]) + len(vals) > 256:
                    raise Err("data out of range")
                data.append((int(tk[1]), vals))
            elif tk[0].startswith("."):
                raise Err(f"unknown directive {tk[0]}")
            else:
                op = tk[0]
                if op not in POPS:
                    raise Err(f"unknown instruction {op}")
                if len(tk) > 2:
                    raise Err("too many operands")
                if op in WITH_ARG and len(tk) < 2:
                    raise Err("missing operand")
                if op not in WITH_ARG and len(tk) > 1:
                    raise Err("unexpected operand")
                code.append([op, operand(tk[1], ln) if op in WITH_ARG else None])
        except Err as e:
            return None, f"asm error at line {ln}: {e}"
    pend = sorted([c[1] for c in code if c[1]] + [v for _, vs in data for v in vs], key=lambda o: o[2])
    for o in pend:
        if o[1] is not None:
            if o[1] not in names:
                return None, f"asm error at line {o[2]}: undefined name {o[1]}"
            o[0] = names[o[1]]
    return (code, data), None


def run(code, data):
    mem = [0] * 256
    for addr, vals in data:
        for i, v in enumerate(vals):
            mem[addr + i] = v[0]
    st, calls, out = [], [], []
    pc = steps = 0
    n = len(code)
    while pc < n:
        op, arg = code[pc]
        k = arg[0] if arg else 0
        err = None
        if steps == 100000:
            err = "step limit exceeded"
        elif len(st) < POPS[op]:
            err = "stack underflow"
        elif op in ("div", "mod", "divu", "modu") and st[-1] == 0:
            err = "division by zero"
        elif (op in ("load", "store") and not 0 <= st[-1] < 256) or (op in ("ld", "st") and not 0 <= k < 256):
            err = "bad address"
        elif op in GROWS and len(st) == 256:
            err = "stack overflow"
        elif (op in ("jmp", "call") or (op == "jz" and st[-1] == 0) or (op == "jnz" and st[-1] != 0)) \
                and not 0 <= k <= n:
            err = "bad jump"
        elif op == "call" and len(calls) == 64:
            err = "call stack overflow"
        elif op == "ret" and not calls:
            err = "return without call"
        elif op in CHECKED and not WMIN <= CHECKED[op](st[-2], st[-1]) <= WMAX:
            err = "overflow"
        if err:
            out.append(f"error: {err} at {pc}")
            break
        steps += 1
        pc += 1
        if op in BINARY:
            a = st.pop()
            b = st.pop()
            ua, ub, sh = a & M64, b & M64, a & 63
            st.append(w({
                "add": lambda: b + a, "sub": lambda: b - a, "mul": lambda: b * a, "addv": lambda: b + a,
                "subv": lambda: b - a, "mulv": lambda: b * a, "div": lambda: tdiv(b, a),
                "mod": lambda: b - tdiv(b, a) * a, "and": lambda: b & a, "or": lambda: b | a,
                "xor": lambda: b ^ a, "shl": lambda: b << sh, "shr": lambda: ub >> sh, "sar": lambda: b >> sh,
                "eq": lambda: b == a, "ne": lambda: b != a, "lt": lambda: b < a, "le": lambda: b <= a,
                "ltu": lambda: ub < ua, "divu": lambda: ub // ua, "modu": lambda: ub % ua}[op]()))
        elif op == "push":
            st.append(k)
        elif op == "pop":
            st.pop()
        elif op == "dup":
            st.append(st[-1])
        elif op == "swap":
            st[-1], st[-2] = st[-2], st[-1]
        elif op == "over":
            st.append(st[-2])
        elif op == "rot":
            st.append(st.pop(-3))
        elif op == "neg":
            st[-1] = w(-st[-1])
        elif op == "not":
            st[-1] = ~st[-1]
        elif op == "jmp":
            pc = k
        elif op == "jz":
            if st.pop() == 0:
                pc = k
        elif op == "jnz":
            if st.pop() != 0:
                pc = k
        elif op == "call":
            calls.append(pc)
            pc = k
        elif op == "ret":
            pc = calls.pop()
        elif op == "load":
            st[-1] = mem[st[-1]]
        elif op == "store":
            ad = st.pop()
            mem[ad] = st.pop()
        elif op == "ld":
            st.append(mem[k])
        elif op == "st":
            mem[k] = st.pop()
        elif op == "print":
            out.append(str(st.pop()))
        elif op == "printx":
            out.append(format(st.pop() & M64, "016x"))
        elif op == "printu":
            out.append(str(st.pop() & M64))
        elif op == "halt":
            pc = n
    out.append(" ".join(["steps:", str(steps)]))
    out.append(" ".join(["stack:"] + [str(v) for v in st]))
    out.append(" ".join(["memory:"] + [f"{i}:{v}" for i, v in enumerate(mem) if v]))
    return out


def solve(inp: str) -> str:
    prog, err = assemble(inp)
    out = [err] if err else run(*prog)
    return "".join(s + "\n" for s in out)


EX1 = """.const BIG 4000000000
push BIG
dup
mul
print
push 0x8000000000000000
printx
"""

EX2 = """.data 3 -1 7
ld 3
ld 4
divu
printu
ld 3
printu
push 3037000500
dup
mulv
"""

EX3 = """start: push 1
  push 40 ; shift distance
  shl
  call twice
  print
  halt
twice: dup
  add
  ret
  push 0x100000000 x
"""

# FNV-1a over the bytes at memory 0..len-1: 64-bit multiply wraps on every step.
FNV = """.const LEN {n}
.const PRIME 1099511628211
.data 0 {bytes}
  push 0xcbf29ce484222325
  st 200
  push 0
  st 201
loop: ld 201
  push LEN
  lt
  jz done
  ld 200
  ld 201
  load
  xor
  push PRIME
  mul
  st 200
  ld 201
  push 1
  add
  st 201
  jmp loop
done: ld 200
  dup
  printx
  printu
"""

# xorshift64: the shifts by 13, 7 and 17 only match when words are 64 bits.
XORSHIFT = """.const SEED {seed}
  push SEED
  push {k}
  st 10
again: dup
  dup
  push 13
  shl
  xor
  dup
  push 7
  shr
  xor
  dup
  push 17
  shl
  xor
  dup
  printx
  ld 10
  push 1
  sub
  dup
  st 10
  jnz again
  dup
  push {d}
  modu
  printu
"""

# Factorials with checked multiply: stops with overflow at 21!.
FACT = """  push 1
  push 1
  st 5
next: ld 5
  mulv
  dup
  print
  ld 5
  push 1
  add
  dup
  st 5
  push {k}
  le
  jnz next
"""

# Factorials with plain multiply, wrapping.
FACTW = FACT.replace("mulv", "mul")

# Sum of a series with addv: overflows only for large terms.
SUMV = """.const STEP {step}
  push {start}
loop: push STEP
  addv
  dup
  print
  jmp loop
"""

# Small, 32-bit safe loop: Collatz steps, stored to memory.
COLLATZ = """  push {k}
  push 0
  st 7
top: dup
  push 1
  eq
  jnz end
  ld 7
  push 1
  add
  st 7
  dup
  push 2
  mod
  jz even
  push 3
  mul
  push 1
  add
  jmp top
even: push 2
  div
  jmp top
end: ld 7
  print
"""

# Recursive sum 1..k through call/ret, with a deep call stack for large k.
RECSUM = """  push {k}
  call sum
  print
  halt
sum: dup
  jz base
  dup
  push 1
  sub
  call sum
  add
  ret
base: ret
"""

ARITH = ["add", "sub", "mul", "div", "mod", "and", "or", "xor", "shl", "shr", "sar", "eq", "ne", "lt", "le", "ltu",
         "neg", "not", "dup", "over", "swap", "rot", "pop"]
NEW = ["divu", "modu", "addv", "subv", "mulv"]
BIG = [0, 1, -1, 2, 7, -7, 31, 32, 33, 63, 64, 65, 255, (1 << 31) - 1, -(1 << 31), 1 << 31, 1 << 32,
       (1 << 32) + 1, 3037000499, 3037000500, 4294967295, 1 << 62, WMAX, WMIN, 9007199254740993, -9007199254740993]


def value_token(rng, v):
    r = rng.random()
    if r < 0.2:
        return "0x" + format(v & M64, "x")
    if r < 0.25:
        return "0x" + format(v & M64, "016X")
    return str(v)


def rand_value(rng, wide):
    r = rng.random()
    if not wide or r < 0.3:
        return rng.randint(-50, 50)
    if r < 0.65:
        return rng.choice(BIG)
    return rng.randint(WMIN, WMAX)


def straight(rng, length, wide, ops):
    src, depth = [], 0
    for _ in range(length):
        if depth < 2 or rng.random() < 0.3:
            src.append(f"push {value_token(rng, rand_value(rng, wide))}")
            depth += 1
            continue
        op = rng.choice(ops)
        src.append(op)
        depth += {"dup": 1, "over": 1, "swap": 0, "rot": 0, "neg": 0, "not": 0, "pop": -1}.get(op, -1)
        if rng.random() < 0.25:
            src.append(rng.choice(["print", "printx", "printu"] if wide else ["print", "printx"]))
            depth -= 1
        depth = max(depth, 0)
    src.append("print")
    return "".join(s + "\n" for s in src)


def small_ops(rng, length):
    """Only 32-bit-safe values and operations whose results agree at both widths."""
    src = []
    for _ in range(length):
        a, b = rng.randint(-1000, 1000), rng.randint(-1000, 1000)
        op = rng.choice(["add", "sub", "mul", "div", "mod", "and", "or", "xor", "eq", "ne", "lt", "le", "sar"])
        if op in ("div", "mod") and rng.random() < 0.15:
            b = 0
        if op == "sar":
            b = rng.randint(0, 20)
        src += [f"push {a}", f"push {b}", op, "print"]
    return "".join(s + "\n" for s in src)


ASM_ERRORS = [
    "push 5\npush 9223372036854775808\nprint\n",
    "push -9223372036854775809\n",
    "push 0x1FFFFFFFFFFFFFFFF\n",
    "push 0x00000000000000000000ff\nprint\n",
    "push 99999999999999999999999999\n",
    ".const X 0x10000000000000000\n",
    "push 1\nfoo bar\n",
    "x: push 1\nx: push 2\n",
    "push 1\npop 2\n",
    "jmp\n",
    "push 1 2\n",
    ".data 300 1\n",
    ".data 250 1 2 3 4 5 6 7\n",
    ".data 0 1 2 3\n.data 1 nowhere\npush 1\n",
    ".const 9x 5\n",
    ".const A B\n",
    ".const A 1 2\n",
    ".bss 1\n",
    "1bad: push 1\n",
    "push -0x5\n",
    "push 'ab'\n",
    "push ''';\n",
    "call missing\nhalt\n",
    "  push 'A'\n  printx\n.const A 1\n.const A 2\n",
]


def public():
    return [EX1, EX2, EX3, FNV.format(n=5, bytes="104 101 108 108 111"),
            COLLATZ.format(k=27)]


def hidden(rng):
    cases = []
    for _ in range(6):
        n = rng.randint(1, 30)
        cases.append(FNV.format(n=n, bytes=" ".join(str(rng.randint(32, 126)) for _ in range(n))))
    for _ in range(4):
        cases.append(XORSHIFT.format(seed=value_token(rng, rng.randint(1, WMAX)), k=rng.randint(1, 12),
                                     d=rng.choice([3, 10, 1000003, 1 << 40, -1, -3])))
    cases.append(FACT.format(k=rng.randint(22, 30)))
    cases.append(FACT.format(k=rng.randint(5, 12)))
    cases.append(FACTW.format(k=rng.randint(13, 25)))
    for _ in range(3):
        cases.append(SUMV.format(step=rng.choice([1 << 61, 3 << 60, -(1 << 62) - 1, 2000000000000000000]),
                                 start=rng.choice([0, 1, -5, WMIN + 1])))
    for _ in range(9):
        cases.append(straight(rng, rng.randint(10, 60), True, ARITH + NEW))
    for _ in range(3):
        cases.append(straight(rng, rng.randint(10, 40), True, ARITH))
    for _ in range(4):
        cases.append(small_ops(rng, rng.randint(5, 25)))
    for _ in range(3):
        cases.append(COLLATZ.format(k=rng.randint(2, 100000)))
    cases.append(RECSUM.format(k=rng.randint(10, 60)))
    cases.append(RECSUM.format(k=rng.randint(65, 200)))
    cases.append("loop: push 1\n  jmp loop\n")
    cases.append("loop: jmp loop\n")
    cases.append("push 1\npush 0\ndiv\n")
    cases.append(f"push {rng.choice([WMIN, -(1 << 31)])}\npush -1\ndiv\nprint\npush {WMIN}\npush -1\nmod\nprint\n")
    cases.append(f"push {WMIN}\nneg\nprint\npush {WMIN}\npush -1\nmulv\n")
    cases.append(f"push {WMIN}\npush 1\nsubv\n")
    cases.append(f"push 5\npush 0\nmodu\n")
    cases.append("push 300\nload\n")
    cases.append("push 7\npush 255\nstore\nld 255\nprint\nst 256\n")
    cases.append("push 3\njz 99\npush 0\njz 99\n")
    cases.append("ret\n")
    cases.append(".data 10 'h' 'i' 0x7fffffffffffffff -9223372036854775808\nld 13\nld 12\naddv\nprint\n")
    cases += rng.sample(ASM_ERRORS, 14)
    return cases
