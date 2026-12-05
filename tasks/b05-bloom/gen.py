import string

M64 = (1 << 64) - 1


def mix64(x):
    z = (x + 0x9E3779B97F4A7C15) & M64
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
    return z ^ (z >> 31)


def fnv1a(word):
    h = 0xCBF29CE484222325
    for b in word.encode():
        h = ((h ^ b) * 0x100000001B3) & M64
    return h


def positions(word, m, k):
    h1 = fnv1a(word)
    h2 = mix64(h1) | 1
    return [((h1 + i * h2) & M64) % m for i in range(k)]


def solve(inp: str) -> str:
    lines = inp.split("\n")
    m, k, q = map(int, lines[0].split())
    bits, ones, out = bytearray((m + 7) // 8), 0, []
    for line in lines[1:1 + q]:
        op = line.split()
        if op[0] == "add":
            new = 0
            for p in positions(op[1], m, k):
                if not bits[p >> 3] >> (p & 7) & 1:
                    bits[p >> 3] |= 1 << (p & 7)
                    new += 1
            ones += new
            out.append(str(new))
        elif op[0] == "query":
            hit = all(bits[p >> 3] >> (p & 7) & 1 for p in positions(op[1], m, k))
            out.append("maybe" if hit else "no")
        elif op[0] == "count":
            out.append(str(ones))
        else:
            out.append(bits.hex())
    return "".join(s + "\n" for s in out)


def fmt(m, k, ops):
    return f"{m} {k} {len(ops)}\n" + "".join(op + "\n" for op in ops)


def public():
    return [
        fmt(16, 2, ["add cat", "dump", "query cat", "query dog", "count"]),
        fmt(13, 3, ["add a", "add b", "add a", "query c", "dump", "count"]),
        fmt(1, 4, ["query x", "add x", "query y", "count", "dump"]),
        fmt(64, 3, ["add hello", "add world", "query hello", "query word", "query worlds", "dump", "count"]),
        fmt(1000003, 7, ["add 0", "add 9z", "query 0", "query zz", "count"]),
    ]


ALPHA = string.ascii_lowercase + string.digits


def hidden(rng):
    cases = []
    for i in range(40):
        if i < 37:
            q = rng.choice([10, 100, 1000, 5000])
            m = rng.choice([1, 7, 64, 100, 997, 4096, 50000, 999999])
            k = rng.randint(1, 20)
        else:
            q, m, k = 100000, rng.choice([1 << 20, 999983]), rng.randint(5, 10)
        vocab = list({"".join(rng.choices(ALPHA, k=rng.randint(1, 20))) for _ in range(rng.choice([5, 50, q]))})
        ops, dumped = [], 0
        while len(ops) < q - 1:
            r = rng.random()
            if r < 0.5:
                ops.append(f"add {rng.choice(vocab)}")
            elif r < 0.8:
                ops.append(f"query {rng.choice(vocab)}")
            elif r < 0.9:
                ops.append(f"query {''.join(rng.choices(ALPHA, k=rng.randint(1, 20)))}")
            elif r < 0.97:
                ops.append("count")
            elif dumped + m <= 2 * 10 ** 6 and (m <= 5000 or rng.random() < 0.001):
                ops.append("dump")
                dumped += m
        cases.append(fmt(m, k, ops + ["count"]))
    return cases
