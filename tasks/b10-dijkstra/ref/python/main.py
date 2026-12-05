import heapq
import sys

MOD = 1_000_000_007
t = list(map(int, sys.stdin.buffer.read().split()))
n, m, s = t[0], t[1], t[2]
adj = [[] for _ in range(n + 1)]
for i in range(3, 3 + 3 * m, 3):
    adj[t[i]].append((t[i + 1], t[i + 2]))
INF = 1 << 62
dist = [INF] * (n + 1)
ways = [0] * (n + 1)
dist[s], ways[s] = 0, 1
heap = [(0, s)]
while heap:
    d, u = heapq.heappop(heap)
    if d > dist[u]:
        continue
    for v, w in adj[u]:
        if d + w < dist[v]:
            dist[v], ways[v] = d + w, ways[u]
            heapq.heappush(heap, (d + w, v))
        elif d + w == dist[v]:
            ways[v] = (ways[v] + ways[u]) % MOD
pred = [0] * (n + 1)
for u in range(n, 0, -1):
    for v, w in adj[u]:
        if dist[u] + w == dist[v]:
            pred[v] = u
out = []
for x in t[4 + 3 * m:]:
    if dist[x] == INF:
        out.append("unreachable")
        continue
    path = [x]
    while path[-1] != s:
        path.append(pred[path[-1]])
    out.append(f"{dist[x]} {ways[x]} " + " ".join(map(str, reversed(path))))
print("\n".join(out))
