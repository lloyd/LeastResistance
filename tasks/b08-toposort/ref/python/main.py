import heapq
import sys

t = list(map(int, sys.stdin.buffer.read().split()))
n, m = t[0], t[1]
succ = [[] for _ in range(n + 1)]
pred = [[] for _ in range(n + 1)]
deg = [0] * (n + 1)
for i in range(2, 2 + 2 * m, 2):
    u, v = t[i], t[i + 1]
    succ[u].append(v)
    pred[v].append(u)
    deg[v] += 1
# Ascending, so already a valid heap.
heap = [v for v in range(1, n + 1) if deg[v] == 0]
order = []
while heap:
    u = heapq.heappop(heap)
    order.append(u)
    for v in succ[u]:
        deg[v] -= 1
        if deg[v] == 0:
            heapq.heappush(heap, v)
if len(order) == n:
    print("order", *order)
    sys.exit()
left = [True] * (n + 1)
for u in order:
    left[u] = False
x = left.index(True, 1)
seen, walk = {}, []
while x not in seen:
    seen[x] = len(walk)
    walk.append(x)
    x = min(p for p in pred[x] if left[p])
cyc = walk[seen[x]:][::-1]
k = cyc.index(min(cyc))
print("cycle", *cyc[k:], *cyc[:k])
