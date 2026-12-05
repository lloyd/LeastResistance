# Dijkstra shortest paths with path reconstruction

Find shortest paths from one source in a directed graph with positive edge weights: for each query vertex, print its distance, the number of shortest paths to it, and one particular shortest path, chosen by the rule below.

Library graph or shortest-path routines are not allowed. Library priority queues and sorting are allowed.

## Input

- Line 1: `n m s`: the number of vertices and edges and the source, 1 ≤ n ≤ 200000, 0 ≤ m ≤ 200000, 1 ≤ s ≤ n. Vertices are numbered 1 to `n`.
- Then `m` lines `u v w`: an edge from `u` to `v` with weight `w`, 1 ≤ u, v ≤ n, 1 ≤ w ≤ 10^9. Edges may repeat, and `u` may equal `v`.
- Then a line `q`, 1 ≤ q ≤ 100000, and `q` lines each holding a query vertex `t`, 1 ≤ t ≤ n.

## Definitions

- `dist(v)` is the least total weight of a path from `s` to `v`; `dist(s) = 0`.
- The number of shortest paths to `v` counts distinct sequences of edges from `s` to `v` with total weight `dist(v)`. Repeated edges are distinct edges, so two parallel edges of equal weight give two paths. The path of no edges counts as the one shortest path from `s` to `s`. Print the count modulo 1000000007.
- The chosen path to `v` is built backwards from `v`: while the current vertex `x` is not `s`, step to the smallest-numbered vertex `u` that has an edge `u → x` of some weight `w` with `dist(u) + w = dist(x)`. Then reverse the vertices visited, so the path starts at `s` and ends at `v`. The chosen path to `s` is the single vertex `s`.

## Output

One line per query, in input order:

- If `t` cannot be reached from `s`: `unreachable`.
- Otherwise `dist(t)`, the number of shortest paths to `t` modulo 1000000007, then the vertices of the chosen path from `s` to `t`, all separated by single spaces.

The printed paths have at most 1000000 vertices in total.

## Examples

### Example 1

Input:
```
6 7 6
6 5 2
6 4 1
4 5 1
5 1 1
4 2 2
2 1 1
3 1 7
3
1
2
3
```

Output:
```
3 2 6 4 5 1
3 1 6 4 2
unreachable
```

### Example 2

Input:
```
5 5 2
2 1 5
2 3 2
3 1 3
1 4 1
5 2 1
4
1
4
5
3
```

Output:
```
5 2 2 1
6 2 2 1 4
unreachable
2 1 2 3
```

### Example 3

Input:
```
3 4 1
1 2 1000000000
1 2 1000000000
2 3 1000000000
2 2 1
2
3
2
```

Output:
```
2000000000 2 1 2 3
1000000000 2 1 2
```
