import sys

M64 = (1 << 64) - 1


def positions(word, m, k):
    h1 = 0xCBF29CE484222325
    for b in word.encode():
        h1 = ((h1 ^ b) * 0x100000001B3) & M64
    z = (h1 + 0x9E3779B97F4A7C15) & M64
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & M64
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & M64
    h2 = z ^ (z >> 31) | 1
    return [((h1 + i * h2) & M64) % m for i in range(k)]


lines = sys.stdin.read().split("\n")
m, k, q = map(int, lines[0].split())
bits, ones, out = bytearray((m + 7) // 8), 0, []
for line in lines[1:q + 1]:
    op, _, word = line.partition(" ")
    if op == "add":
        new = 0
        for p in positions(word, m, k):
            if not bits[p >> 3] >> (p & 7) & 1:
                bits[p >> 3] |= 1 << (p & 7)
                new += 1
        ones += new
        out.append(str(new))
    elif op == "query":
        hit = all(bits[p >> 3] >> (p & 7) & 1 for p in positions(word, m, k))
        out.append("maybe" if hit else "no")
    elif op == "count":
        out.append(str(ones))
    else:
        out.append(bits.hex())
sys.stdout.write("".join(s + "\n" for s in out))
