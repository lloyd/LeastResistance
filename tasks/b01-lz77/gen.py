def compress(s, w, mx):
    n, i, out = len(s), 0, []
    while i < n:
        cap = min(mx, n - 1 - i)
        best, off = 0, 0
        for j in range(i - 1, max(0, i - w) - 1, -1):
            k = 0
            while k < cap and s[j + k] == s[i + k]:
                k += 1
            if k > best:
                best, off = k, i - j
                if best == cap:
                    break
        out.append((off, best, s[i + best]))
        i += best + 1
    return out


def decompress(tokens):
    out = []
    for off, ln, c in tokens:
        for _ in range(ln):
            out.append(out[-off])
        out.append(c)
    return "".join(out)


def solve(inp: str) -> str:
    lines = inp.split("\n")
    head = lines[0].split()
    if head[0] == "compress":
        toks = compress(lines[1], int(head[1]), int(head[2]))
        assert decompress(toks) == lines[1]
        return f"{len(toks)}\n" + "".join(f"{o} {n} {c}\n" for o, n, c in toks)
    k = int(lines[1])
    toks = [(int(o), int(n), c) for o, n, c in (lines[2 + i].split() for i in range(k))]
    return decompress(toks) + "\n"


def comp(s, w, mx):
    return f"compress {w} {mx}\n{s}\n"


def dec(tokens):
    return "decompress\n" + f"{len(tokens)}\n" + "".join(f"{o} {n} {c}\n" for o, n, c in tokens)


def text_of(rng, n):
    kind = rng.randrange(5)
    if kind == 0:
        return "".join(rng.choice("abcdefghijklmnopqrstuvwxyz"[:rng.randint(1, 26)]) for _ in range(n))
    if kind == 1:
        p = "".join(rng.choice("abc") for _ in range(rng.randint(1, 12)))
        return (p * n)[:n]
    if kind == 2:
        words = ["".join(rng.choice("abcdef") for _ in range(rng.randint(2, 9))) for _ in range(rng.randint(2, 40))]
        s = ""
        while len(s) < n:
            s += rng.choice(words)
        return s[:n]
    if kind == 3:
        return "".join(rng.choice("ab") for _ in range(n))
    s = list(("abcab" * n)[:n])
    for _ in range(n // 50 + 1):
        s[rng.randrange(n)] = rng.choice("xyz")
    return "".join(s)


def random_tokens(rng, k, total_cap):
    toks, size = [], 0
    for _ in range(k):
        if size and rng.random() < 0.8:
            off = rng.randint(1, size) if rng.random() < 0.5 else rng.randint(1, min(size, 4))
            ln = rng.randint(1, 255)
        else:
            off, ln = 0, 0
        if size + ln + 1 > total_cap:
            break
        toks.append((off, ln, rng.choice("abcdefghijklmnopqrstuvwxyz")))
        size += ln + 1
    return toks


def public():
    return [comp("aacaacabcabaaac", 6, 4), comp("abababababa", 16, 255), comp("z", 1, 1),
            dec([(0, 0, "a"), (1, 5, "b"), (3, 4, "c")]), comp("abcabcabcx", 3, 2)]


def hidden(rng):
    N = 50000
    cases = [comp("a" * N, 4096, 255),
             comp("".join(rng.choice("ab") for _ in range(N)), 4096, 255),
             comp("".join(rng.choice("abcdefghijklmnopqrstuvwxyz") for _ in range(N)), 4096, 255),
             dec(random_tokens(rng, 50000, 1000000))]
    for i in range(40):
        n = rng.choice([1, 2, 5, 20, 100, 1000, 5000])
        s = text_of(rng, n)
        w, mx = rng.choice([1, 2, 7, 64, 1024, 4096]), rng.choice([1, 3, 15, 255])
        if i % 4 == 3:
            cases.append(dec(compress(s, w, mx)) if i % 8 == 3 else dec(random_tokens(rng, n, 1000000)))
        else:
            cases.append(comp(s, w, mx))
    return cases
