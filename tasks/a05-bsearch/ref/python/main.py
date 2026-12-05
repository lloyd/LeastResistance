import sys

d = sys.stdin.buffer.read().split()
n = int(d[0])
a = list(map(int, d[1:n + 1]))


def bound(x, le):
    lo, hi = 0, n
    while lo < hi:
        mid = (lo + hi) // 2
        if a[mid] < x or (le and a[mid] == x):
            lo = mid + 1
        else:
            hi = mid
    return lo


print("\n".join(f"{bound(x, False)} {bound(x, True)}" for x in map(int, d[n + 2:])))
