M = (1 << 64) - 1
JUMP = [0x180EC6D33CFD0ABA, 0xD5A61266F0C9392C, 0xA9582618E03FC9AA, 0x39ABDC4529B1661C]


def rotl(x, k):
    return ((x << k) | (x >> (64 - k))) & M


def signed(x):
    return x - (1 << 64) if x >> 63 else x


def fnv1a(data: bytes):
    h = 0xCBF29CE484222325
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & M
    return h


class Gen:
    def __init__(self, seed):
        self.seed(seed)

    def seed(self, x):
        self.s = []
        for _ in range(4):
            x = (x + 0x9E3779B97F4A7C15) & M
            z = x
            z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M
            z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M
            self.s.append(z ^ (z >> 31))

    def next(self):
        s = self.s
        r = (rotl((s[1] * 5) & M, 7) * 9) & M
        t = (s[1] << 17) & M
        s[2] ^= s[0]
        s[3] ^= s[1]
        s[1] ^= s[2]
        s[0] ^= s[3]
        s[2] ^= t
        s[3] = rotl(s[3], 45)
        return r

    def jump(self):
        acc = [0, 0, 0, 0]
        for word in JUMP:
            for b in range(64):
                if word >> b & 1:
                    acc = [a ^ x for a, x in zip(acc, self.s)]
                self.next()
        self.s = acc

    def range(self, lo, hi):
        span = (hi - lo + 1) & M
        if span == 0:
            return signed(self.next())
        m = self.next() * span
        if m & M < span:
            t = ((1 << 64) - span) % span
            while m & M < t:
                m = self.next() * span
        return signed((lo + (m >> 64)) & M)


def solve(inp: str) -> str:
    lines = inp.split("\n")
    g = Gen(int(lines[0]))
    out = []
    for line in lines[2:2 + int(lines[1])]:
        op, _, arg = line.partition(" ")
        if op == "next":
            out.append(" ".join(str(signed(g.next())) for _ in range(int(arg))))
        elif op == "hash":
            out.append(str(fnv1a(arg.encode())))
        elif op == "reseed":
            g.seed(fnv1a(arg.encode()))
        elif op == "jump":
            g.jump()
        elif op == "range":
            lo, hi = map(int, arg.split(" "))
            out.append(str(g.range(lo, hi)))
        else:
            a = list(range(int(arg)))
            for i in range(len(a) - 1, 0, -1):
                j = g.range(0, i)
                a[i], a[j] = a[j], a[i]
            out.append(" ".join(map(str, a)))
    return "".join(s + "\n" for s in out)


def fmt(seed, cmds):
    return f"{seed}\n{len(cmds)}\n" + "".join(c + "\n" for c in cmds)


EX1 = fmt(0, ["next 3", "range 1 6", "range 1 6", "range -9223372036854775808 9223372036854775807", "shuffle 10"])
EX2 = fmt(18446744073709551615, ["hash ", "hash a", "hash héllo wörld", "hash 😀", "reseed a", "next 2"])
EX3 = fmt(12345, ["jump", "next 1", "range -5 -1", "range 9223372036854775806 9223372036854775807",
                  "range -9223372036854775808 -9223372036854775807", "range 0 9223372036854775807",
                  "range -1 9223372036854775807"])


def public():
    return [
        EX1, EX2, EX3,
        fmt(9223372036854775808, ["next 4", "range 0 2", "range 0 2", "range 0 2", "shuffle 1", "shuffle 2",
                                  "jump", "jump", "next 1"]),
        fmt(42, ["hash %s.(x)", "reseed ", "next 1", "range -3 3", "range 10 10", "hash ÿ", "hash \U0010ffff",
                 "shuffle 20"]),
    ]


TEXT = ["a", "b", "z", " ", "%", "é", "ÿ", "€", "日", "😀", "\U0010ffff", "\r", "\x00", "\x7f", "\u0085", " ",
        "\t", "﻿"]


def text(rng):
    return "".join(rng.choice(TEXT) for _ in range(rng.choice([0, 1, 3, 10, 200])))


def bound(rng):
    r = rng.random()
    if r < 0.3:
        return rng.choice([-2 ** 63, -2 ** 63 + 1, 2 ** 63 - 1, 2 ** 63 - 2, 0, -1, 1, 2 ** 62, -2 ** 62, 2 ** 32, -2 ** 32])
    if r < 0.6:
        return rng.randint(-100, 100)
    return rng.randint(-2 ** 63, 2 ** 63 - 1)


def command(rng, big):
    r = rng.random()
    if r < 0.2:
        return f"next {rng.choice([1, 2, 5, 50])}"
    if r < 0.35:
        return "hash " + text(rng)
    if r < 0.42:
        return "reseed " + text(rng)
    if r < 0.45:
        return "jump"
    if r < 0.85:
        if rng.random() < 0.3:
            span = rng.choice([2, 3, 6, 2 ** 63 + rng.randint(1, 2 ** 62), 2 ** 64 - rng.randint(1, 3),
                               rng.randint(2 ** 63, 2 ** 64 - 1), 3 * 2 ** 62])
            lo = rng.randint(-2 ** 63, 2 ** 63 - span) if span <= 2 ** 64 - 1 and 2 ** 63 - span >= -2 ** 63 else -2 ** 63
            return f"range {lo} {lo + span - 1}"
        a, b = bound(rng), bound(rng)
        return f"range {min(a, b)} {max(a, b)}"
    return f"shuffle {rng.choice([1, 2, 3, 10, 100, big])}"


def hidden(rng):
    cases = []
    for i in range(40):
        seed = rng.choice([0, 1, 2 ** 64 - 1, 2 ** 63, rng.getrandbits(64), rng.getrandbits(64)])
        big = 30000 if i >= 36 else 1000
        n = rng.choice([5, 50, 300]) if i < 36 else 200
        cmds, total = [], 0
        for _ in range(n):
            c = command(rng, big)
            if c.startswith("shuffle"):
                if total + int(c.split(" ")[1]) > 200000:
                    c = "shuffle 1"
                total += int(c.split(" ")[1])
            cmds.append(c)
        if not any(c.split(" ")[0] in ("next", "hash", "range", "shuffle") for c in cmds):
            cmds.append("next 1")
        cases.append(fmt(seed, cmds))
    return cases
