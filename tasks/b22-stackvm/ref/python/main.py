import sys

POPS = {"pop": 1, "dup": 1, "neg": 1, "not": 1, "jz": 1, "jnz": 1, "store": 1, "print": 1,
        "swap": 2, "over": 2, "add": 2, "sub": 2, "mul": 2, "div": 2, "mod": 2, "eq": 2, "lt": 2, "gt": 2}


def wrap(x):
    return (x + (1 << 63)) % (1 << 64) - (1 << 63)


lines = sys.stdin.read().split("\n")
n, limit = map(int, lines[0].split())
prog = [(p[0], int(p[1]) if len(p) > 1 else 0) for p in (line.split() for line in lines[1:n + 1])]
st, frames, out = [], [(0, [0] * 8)], []
pc = steps = 0
while pc < n:
    op, arg = prog[pc]
    err = None
    if steps == limit:
        err = "step limit exceeded"
    elif len(st) < POPS.get(op, 0):
        err = "stack underflow"
    elif op in ("div", "mod") and st[-1] == 0:
        err = "division by zero"
    elif op in ("push", "dup", "over", "load") and len(st) == 1000:
        err = "stack overflow"
    elif op == "call" and len(frames) == 256:
        err = "call stack overflow"
    elif op == "ret" and len(frames) == 1:
        err = "call stack underflow"
    if err:
        out.append(f"error: {err} at {pc}")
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
        frames.append((pc, [0] * 8))
        pc = arg
    elif op == "ret":
        pc = frames.pop()[0]
    elif op == "load":
        st.append(frames[-1][1][arg])
    elif op == "store":
        frames[-1][1][arg] = st.pop()
    elif op == "print":
        out.append(str(st.pop()))
    elif op == "halt":
        break
    else:
        a, b = st.pop(), st.pop()
        if op in ("div", "mod"):
            q = abs(b) // abs(a) * (1 if (a < 0) == (b < 0) else -1)
            r = q if op == "div" else b - q * a
        else:
            r = {"add": b + a, "sub": b - a, "mul": b * a, "eq": b == a, "lt": b < a, "gt": b > a}[op]
        st.append(wrap(int(r)))
out.append(" ".join(["stack:", *map(str, st)]))
print("\n".join(out))
