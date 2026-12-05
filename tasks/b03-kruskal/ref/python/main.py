import sys

t = list(map(int, sys.stdin.buffer.read().split()))
n, m = t[0], t[1]
edges = sorted((t[4 + 3 * i], i + 1, t[2 + 3 * i], t[3 + 3 * i]) for i in range(m))
parent = list(range(n + 1))
size = [1] * (n + 1)


def find(x):
    r = x
    while parent[r] != r:
        r = parent[r]
    while parent[x] != r:
        parent[x], x = r, parent[x]
    return r


total, chosen = 0, []
for w, i, u, v in edges:
    a, b = find(u), find(v)
    if a == b:
        continue
    if size[a] < size[b] or (size[a] == size[b] and a > b):
        a, b = b, a
    parent[b] = a
    size[a] += size[b]
    total += w
    chosen.append(i)
print("weight", total)
print("components", n - len(chosen))
print("edges", *chosen)
print("parent", *parent[1:])
