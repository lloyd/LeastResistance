import heapq
import sys

lines = sys.stdin.read().split("\n")
rows, cols = map(int, lines[0].split())
grid = "".join(lines[1:1 + rows])
start, goal = grid.index("S"), grid.index("G")
gr, gc = divmod(goal, cols)
cost = [0 if ch == "#" else int(ch) if ch.isdigit() else 1 for ch in grid]
INF = 1 << 62
g = [INF] * len(grid)
parent = [-1] * len(grid)
closed = [False] * len(grid)
g[start] = 0
h0 = abs(start // cols - gr) + abs(start % cols - gc)
heap = [(h0, h0, start)]
expanded = 0
while heap:
    f, h, x = heapq.heappop(heap)
    if closed[x] or f - h != g[x]:
        continue
    closed[x] = True
    expanded += 1
    if x == goal:
        break
    r, c = divmod(x, cols)
    for y, ok in ((x - cols, r > 0), (x + cols, r + 1 < rows), (x - 1, c > 0), (x + 1, c + 1 < cols)):
        if ok and cost[y] and not closed[y] and g[x] + cost[y] < g[y]:
            g[y] = g[x] + cost[y]
            parent[y] = x
            nh = abs(y // cols - gr) + abs(y % cols - gc)
            heapq.heappush(heap, (g[y] + nh, nh, y))
if not closed[goal]:
    print(f"unreachable\nexpanded {expanded}")
    sys.exit()
moves, y = [], goal
while y != start:
    d = y - parent[y]
    moves.append("U" if d == -cols else "D" if d == cols else "L" if d == -1 else "R")
    y = parent[y]
print(f"cost {g[goal]}\nexpanded {expanded}\npath {''.join(reversed(moves))}")
