import sys


def fib(n, p):
    if n == 0:
        return 0, 1
    a, b = fib(n >> 1, p)
    c = a * (2 * b - a) % p
    d = (a * a + b * b) % p
    return (d, (c + d) % p) if n & 1 else (c, d)


d = sys.stdin.read().split()
print("\n".join(str(fib(int(n), int(p))[0]) for n, p in zip(d[1::2], d[2::2], strict=True)))
