import heapq
import sys

t = list(map(int, sys.stdin.buffer.read().split()))
n, m = t[0], t[1]
adj = [[] for _ in range(n + 1)]
for i in range(2, 2 + 2 * m, 2):
    adj[t[i]].append(t[i + 1])
index = [0] * (n + 1)
low = [0] * (n + 1)
comp = [0] * (n + 1)
onstack = [False] * (n + 1)
stack, members, counter = [], [[]], 0
for root in range(1, n + 1):
    if index[root]:
        continue
    # Iterative Tarjan: a deep graph would overflow the interpreter's stack.
    work = [(root, 0)]
    while work:
        v, i = work.pop()
        if i == 0:
            counter += 1
            index[v] = low[v] = counter
            stack.append(v)
            onstack[v] = True
        else:
            low[v] = min(low[v], low[adj[v][i - 1]])
        while i < len(adj[v]):
            w = adj[v][i]
            if not index[w]:
                work += [(v, i + 1), (w, 0)]
                break
            if onstack[w]:
                low[v] = min(low[v], index[w])
            i += 1
        else:
            if low[v] == index[v]:
                group = []
                while not group or group[-1] != v:
                    group.append(stack.pop())
                    onstack[group[-1]] = False
                    comp[group[-1]] = len(members)
                members.append(sorted(group))
k = len(members) - 1
pairs = {(comp[u], comp[v]) for u in range(1, n + 1) for v in adj[u] if comp[u] != comp[v]}
deg = [0] * (k + 1)
out = [[] for _ in range(k + 1)]
for a, b in pairs:
    deg[b] += 1
    out[a].append(b)
heap = [(members[c][0], c) for c in range(1, k + 1) if deg[c] == 0]
heapq.heapify(heap)
lines = [f"{k} {len(pairs)}"]
while heap:
    _, c = heapq.heappop(heap)
    lines.append(" ".join(map(str, members[c])))
    for d in out[c]:
        deg[d] -= 1
        if deg[d] == 0:
            heapq.heappush(heap, (members[d][0], d))
print("\n".join(lines))
