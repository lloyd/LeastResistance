import sys


def search(a, b, off):
    n, m = len(a), len(b)
    v = [0] * (2 * off + 1)
    trace = []
    for d in range(off):
        trace.append(v[:])
        for k in range(off - d, off + d + 1, 2):
            if k == off - d or (k != off + d and v[k - 1] < v[k + 1]):
                x = v[k + 1]
            else:
                x = v[k - 1] + 1
            y = x - k + off
            while x < n and y < m and a[x] == b[y]:
                x, y = x + 1, y + 1
            v[k] = x
            if x >= n and y >= m:
                return trace
    raise ValueError("edit distance out of range")


lines = sys.stdin.read().split("\n")
n = int(lines[0])
a = lines[1:1 + n]
m = int(lines[1 + n])
b = lines[2 + n:2 + n + m]
# V is stored shifted by off, so diagonal k lives at index k + off.
off = min(n + m, 1000) + 1
trace = search(a, b, off)
x, y, script = n, m, []
for d in range(len(trace) - 1, 0, -1):
    v, k = trace[d], x - y
    down = k == -d or (k != d and v[off + k - 1] < v[off + k + 1])
    pk = k + 1 if down else k - 1
    px = v[off + pk]
    py = px - pk
    while x > (px if down else px + 1):
        x -= 1
        script.append("= " + a[x])
    script.append("+ " + b[py] if down else "- " + a[px])
    x, y = px, py
script += ["= " + a[i] for i in range(x - 1, -1, -1)]
print(len(trace) - 1)
print("".join(s + "\n" for s in reversed(script)), end="")
