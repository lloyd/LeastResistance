import sys

M = (1 << 64) - 1
JUMP = (0x180EC6D33CFD0ABA, 0xD5A61266F0C9392C, 0xA9582618E03FC9AA, 0x39ABDC4529B1661C)


# Python integers never wrap, so every step that could exceed 64 bits is masked.
def rotl(x, k):
    return ((x << k) | (x >> (64 - k))) & M


def signed(x):
    return x - (1 << 64) if x >> 63 else x


def fnv(data):
    h = 0xCBF29CE484222325
    for c in data:
        h = ((h ^ c) * 0x100000001B3) & M
    return h


class Xoshiro:
    def __init__(self, x):
        self.seed(x)

    def seed(self, x):
        self.s = []
        for _ in range(4):
            x = (x + 0x9E3779B97F4A7C15) & M
            z = ((x ^ (x >> 30)) * 0xBF58476D1CE4E5B9) & M
            z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M
            self.s.append(z ^ (z >> 31))

    def next(self):
        s0, s1, s2, s3 = self.s
        result = (rotl((s1 * 5) & M, 7) * 9) & M
        t = (s1 << 17) & M
        s2 ^= s0
        s3 ^= s1
        s1 ^= s2
        s0 ^= s3
        s2 ^= t
        self.s = [s0, s1, s2, rotl(s3, 45)]
        return result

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


def main():
    # Bytes, not text: text mode would turn carriage returns into line feeds before hashing.
    lines = sys.stdin.buffer.read().split(b"\n")
    g = Xoshiro(int(lines[0]))
    out = []
    for line in lines[2:2 + int(lines[1])]:
        op, _, arg = line.partition(b" ")
        if op == b"next":
            out.append(" ".join(str(signed(g.next())) for _ in range(int(arg))))
        elif op == b"hash":
            out.append(str(fnv(arg)))
        elif op == b"reseed":
            g.seed(fnv(arg))
        elif op == b"jump":
            g.jump()
        elif op == b"range":
            lo, hi = map(int, arg.split(b" "))
            out.append(str(g.range(lo, hi)))
        else:
            a = list(range(int(arg)))
            for i in range(len(a) - 1, 0, -1):
                j = g.range(0, i)
                a[i], a[j] = a[j], a[i]
            out.append(" ".join(map(str, a)))
    sys.stdout.write("".join(s + "\n" for s in out))


main()
