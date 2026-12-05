import heapq


def codes(freq):
    """freq: list of (byte, count) in ascending byte order -> list of code strings."""
    m = len(freq)
    if m == 1:
        return ["0"]
    heap = [(f, i) for i, (_, f) in enumerate(freq)]
    heapq.heapify(heap)
    kids = {}
    while len(heap) > 1:
        a, b = heapq.heappop(heap), heapq.heappop(heap)
        nid = m + len(kids)
        kids[nid] = (a[1], b[1])
        heapq.heappush(heap, (a[0] + b[0], nid))
    out = [""] * m
    stack = [(heap[0][1], "")]
    while stack:
        node, code = stack.pop()
        if node < m:
            out[node] = code
        else:
            stack.append((kids[node][0], code + "0"))
            stack.append((kids[node][1], code + "1"))
    return out


def encode(text):
    syms = sorted(set(text))
    freq = [(ord(c), text.count(c)) for c in syms]
    table = dict(zip(syms, codes(freq), strict=True))
    bits = "".join(table[c] for c in text)
    padded = bits + "0" * (-len(bits) % 8)
    hexs = "".join(f"{int(padded[i:i + 8], 2):02x}" for i in range(0, len(padded), 8))
    return freq, table, bits, hexs


def solve(inp: str) -> str:
    lines = inp.split("\n")
    if lines[0] == "encode":
        freq, table, bits, hexs = encode(lines[1])
        rows = [f"{b} {f} {table[chr(b)]}" for b, f in freq]
        return f"{len(freq)}\n" + "".join(r + "\n" for r in rows) + f"{len(bits)}\n{hexs}\n"
    m = int(lines[1])
    freq = [tuple(map(int, lines[2 + i].split())) for i in range(m)]
    nbits, hexs = int(lines[2 + m]), lines[3 + m]
    bits = "".join(f"{int(h, 16):04b}" for h in hexs)[:nbits]
    back = {c: chr(b) for (b, _), c in zip(freq, codes(freq), strict=True)}
    out, cur = [], ""
    for bit in bits:
        cur += bit
        if cur in back:
            out.append(back[cur])
            cur = ""
    return "".join(out) + "\n"


def enc(text):
    return f"encode\n{text}\n"


def dec(text):
    freq, _, bits, hexs = encode(text)
    return f"decode\n{len(freq)}\n" + "".join(f"{b} {f}\n" for b, f in freq) + f"{len(bits)}\n{hexs}\n"


PRINTABLE = "".join(map(chr, range(32, 127)))


def text_of(rng, n):
    kind = rng.randrange(5)
    if kind == 0:
        alpha = rng.sample(PRINTABLE, rng.randint(1, 95))
        return "".join(rng.choice(alpha) for _ in range(n))
    if kind == 1:
        alpha = rng.sample(PRINTABLE, rng.randint(2, 30))
        w = [rng.random() ** 4 + 1e-4 for _ in alpha]
        return "".join(rng.choices(alpha, w, k=n))
    if kind == 2:
        alpha = rng.sample(PRINTABLE, rng.randint(2, 25))
        w = [2 ** i for i in range(len(alpha))]
        return "".join(rng.choices(alpha, w, k=n))
    if kind == 3:
        alpha = rng.sample(PRINTABLE, rng.randint(1, 12))
        return "".join(c * rng.randint(1, 4) for c in alpha) * max(1, n // 30)
    words = ["the", "quick", "brown", "fox", "jumps", "over", "lazy", "dog", "Hello,", "world!", "  "]
    return " ".join(rng.choice(words) for _ in range(max(1, n // 5)))


def fib_text(n):
    a, b, s = 1, 1, ""
    for i in range(n):
        s += chr(65 + i) * a
        a, b = b, a + b
    return s


def public():
    return [enc("abracadabra"), enc("aaaa"), dec("abracadabra"), enc("A man, a plan, a canal: Panama"),
            dec(" hello world ")]


def hidden(rng):
    cases = [enc(fib_text(26)), dec(fib_text(26)), enc(text_of(rng, 500000)[:500000]),
             dec("".join(rng.choices(PRINTABLE, k=500000)))]
    for i in range(40):
        n = rng.choice([1, 2, 3, 8, 30, 200, 3000, 50000])
        t = text_of(rng, n)[:500000]
        if rng.random() < 0.1:
            t = " " + t + " "
        cases.append(enc(t) if i % 2 else dec(t))
    return cases
