import sys

d = sys.stdin.read().split()
n, xs = int(d[0]), list(map(int, d[1:]))
s = sum(xs)
r = (200 * abs(s) + n) // (2 * n)
sign = "-" if s < 0 and r else ""
print(f"sum {s}\nmin {min(xs)}\nmax {max(xs)}\nmean {sign}{r // 100}.{r % 100:02d}")
