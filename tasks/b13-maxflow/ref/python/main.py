import sys
from collections import deque

t = list(map(int, sys.stdin.buffer.read().split()))
n, m, s, sink = t[:4]
head = [-1] * (n + 1)
to, cap, nxt = [], [], []
for i in range(4, 4 + 3 * m, 3):
    u, v, c = t[i], t[i + 1], t[i + 2]
    for a, b, k in ((u, v, c), (v, u, 0)):
        to.append(b)
        cap.append(k)
        nxt.append(head[a])
        head[a] = len(to) - 1


def levels():
    level = [-1] * (n + 1)
    level[s] = 0
    q = deque([s])
    while q:
        u = q.popleft()
        e = head[u]
        while e != -1:
            if cap[e] and level[to[e]] < 0:
                level[to[e]] = level[u] + 1
                q.append(to[e])
            e = nxt[e]
    return level


flow = 0
while (level := levels())[sink] >= 0:
    it = head[:]
    while True:
        path, u = [], s
        while u != sink:
            e = it[u]
            while e != -1 and not (cap[e] and level[to[e]] == level[u] + 1):
                e = nxt[e]
            it[u] = e
            if e != -1:
                path.append(e)
                u = to[e]
            elif path:
                level[u] = -1
                u = to[path.pop() ^ 1]
            else:
                break
        if u != sink:
            break
        f = min(cap[e] for e in path)
        for e in path:
            cap[e] -= f
            cap[e ^ 1] += f
        flow += f
level = levels()
print("flow", flow)
print("side", *(v for v in range(1, n + 1) if level[v] >= 0))
print("cut", *((i - 1) // 3 for i in range(4, 4 + 3 * m, 3) if level[t[i]] >= 0 > level[t[i + 1]]))
