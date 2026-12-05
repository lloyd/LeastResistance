def solve(inp: str) -> str:
    lines = inp.split("\n")
    a, out = [], []
    for line in lines[1:1 + int(lines[0])]:
        op = line.split()
        if op[0] == "push":
            a.append(int(op[1]))
            i = len(a) - 1
            while i > 0 and a[(i - 1) // 2] > a[i]:
                p = (i - 1) // 2
                a[p], a[i] = a[i], a[p]
                i = p
        elif op[0] == "pop":
            if not a:
                out.append("empty")
                continue
            out.append(str(a[0]))
            last = a.pop()
            if a:
                a[0] = last
                i = 0
                while True:
                    c = 2 * i + 1
                    if c >= len(a):
                        break
                    if c + 1 < len(a) and a[c + 1] < a[c]:
                        c += 1
                    if a[c] < a[i]:
                        a[c], a[i] = a[i], a[c]
                        i = c
                    else:
                        break
        elif op[0] == "peek":
            out.append(str(a[0]) if a else "empty")
        elif op[0] == "size":
            out.append(str(len(a)))
        else:
            out.append(" ".join(["heap:"] + [str(x) for x in a]))
    return "".join(s + "\n" for s in out)


def fmt(ops):
    return f"{len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [fmt(["push 5", "push 3", "push 4", "dump", "pop", "dump"]), fmt(["pop", "peek", "size", "dump"]),
            fmt(["push 2", "push 2", "push 1", "push 2", "size", "pop", "peek", "dump"]),
            fmt(["push 9", "push 8", "push 7", "push 6", "push 5", "dump", "pop", "pop", "dump", "size"]),
            fmt(["push -1", "push 1", "push 0", "pop", "pop", "pop", "pop", "peek"])]


def hidden(rng):
    B = 10 ** 9
    cases = []
    for i in range(40):
        q = rng.choice([5, 20, 100, 1000]) if i < 36 else 200000
        lim = rng.choice([3, 50, B])
        push_bias = rng.choice([0.3, 0.5, 0.7])
        ops, size, dumped = [], 0, 0
        while len(ops) < q - 1:
            r = rng.random()
            if r < push_bias:
                ops.append(f"push {rng.randint(-lim, lim)}")
                size += 1
            elif r < push_bias + 0.25:
                ops.append("pop")
                size = max(0, size - 1)
            elif r < push_bias + 0.3:
                ops.append("peek")
            elif r < push_bias + 0.35:
                ops.append("size")
            elif dumped + size <= 200000 and (size <= 2000 or rng.random() < 0.01):
                ops.append("dump")
                dumped += size
        cases.append(fmt(ops + ["size"]))
    return cases
