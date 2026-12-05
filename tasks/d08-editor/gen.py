import string

LETTERS = string.ascii_lowercase


def solve(inp: str) -> str:
    """A gap buffer as two stacks: the text before the cursor, and the text
    after it in reverse."""
    lines = inp.split("\n")
    q = int(lines[0])
    left, right = bytearray(), bytearray()
    out = []
    for line in lines[1:1 + q]:
        cmd, arg = line[0], line[2:]
        if cmd == "i":
            left += arg.encode()
            continue
        k = int(arg)
        if cmd == "l":
            k = min(k, len(left))
            if k:
                right += left[-k:][::-1]
                del left[-k:]
        elif cmd == "r":
            k = min(k, len(right))
            if k:
                left += right[-k:][::-1]
                del right[-k:]
        elif cmd == "b":
            if k:
                del left[-k:]
        elif cmd == "d":
            if k:
                del right[-k:]
        else:
            out.append(right[len(right) - min(k, len(right)):][::-1].decode())
    out.append((left + right[::-1]).decode())
    return "".join(s + "\n" for s in out)


def fmt(cmds):
    return f"{len(cmds)}\n" + "".join(c + "\n" for c in cmds)


def word(rng, lo, hi):
    return "".join(rng.choices(LETTERS, k=rng.randint(lo, hi)))


def random_cmds(rng, q, ins_hi, k_hi):
    """Tracks the text length and cursor to keep moves and prints within budget."""
    cmds, n, c, moved, printed = [], 0, 0, 0, 0
    for _ in range(q):
        r = rng.random()
        k = rng.randint(0, k_hi)
        if r < 0.35:
            w = word(rng, 1, ins_hi)
            cmds.append("i " + w)
            n, c = n + len(w), c + len(w)
        elif r < 0.55 and moved + min(k, c) <= 2 * 10 ** 6:
            cmds.append(f"l {k}")
            moved += min(k, c)
            c -= min(k, c)
        elif r < 0.7 and moved + min(k, n - c) <= 2 * 10 ** 6:
            cmds.append(f"r {k}")
            moved += min(k, n - c)
            c += min(k, n - c)
        elif r < 0.8:
            cmds.append(f"b {k}")
            n, c = n - min(k, c), c - min(k, c)
        elif r < 0.9:
            cmds.append(f"d {k}")
            n -= min(k, n - c)
        elif printed + min(k, n - c) <= 2 * 10 ** 5:
            cmds.append(f"p {k}")
            printed += min(k, n - c)
        else:
            cmds.append(f"p {rng.randint(0, 3)}")
            printed += 3
    return cmds


def edit_far_from_end(rng, base, q):
    """A long text with the cursor kept near its start, so every edit sits in
    front of most of the text."""
    cmds = ["i " + word(rng, base, base), f"l {base}"]
    moves = 0
    while len(cmds) < q:
        r = rng.random()
        if r < 0.45:
            cmds.append("i " + word(rng, 1, 6))
        elif r < 0.6:
            cmds.append(f"l {rng.randint(1, 8)}")
        elif r < 0.72:
            cmds.append(f"r {rng.randint(1, 6)}")
        elif r < 0.8:
            cmds.append(f"b {rng.randint(1, 3)}")
        elif r < 0.88:
            cmds.append(f"d {rng.randint(1, 3)}")
        elif r < 0.9998 or moves + 2 * base + 100 > 9 * 10 ** 6:
            cmds.append(f"p {rng.randint(0, 12)}")
        else:
            k = rng.randint(base // 4, base)
            moves += 2 * k + 50
            cmds.append(f"r {k}")
            cmds.append(f"l {k + rng.randint(0, 50)}")
    return cmds


def public():
    return [
        fmt(["i hello", "l 3", "i y", "p 10", "r 100", "i world", "l 5", "b 1"]),
        fmt(["i abc", "l 10", "p 2", "d 1", "r 1", "b 5", "p 1", "i xyz"]),
        fmt(["p 3", "i a", "i b", "i c", "l 2", "p 0", "d 9"]),
        fmt(["i the", "i quick", "l 5", "i a", "r 2", "p 3", "l 4", "d 2", "p 4"]),
        fmt(["i zzzz", "b 2", "l 1", "i yy", "r 9", "i x", "l 3", "p 3"]),
    ]


def hidden(rng):
    cases = []
    for _ in range(14):
        cases.append(fmt(random_cmds(rng, rng.randint(1, 30), rng.choice([1, 3, 8]), rng.choice([1, 3, 10]))))
    for _ in range(8):
        cases.append(fmt(random_cmds(rng, rng.randint(1000, 30000), rng.choice([5, 50]), rng.choice([10, 1000, 30000]))))
    for _ in range(8):
        cases.append(fmt(edit_far_from_end(rng, rng.randint(1200000, 1500000), 260000)))
    rng.shuffle(cases)
    return cases
