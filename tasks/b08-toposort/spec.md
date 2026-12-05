# Topological sort with cycle report

Order the vertices of a directed graph so that every edge goes forward, choosing the smallest available vertex at each step. If the graph has a cycle, report one particular cycle, defined below.

Library graph or topological-sort routines (such as Python's `graphlib`) are not allowed.

## Input

- Line 1: `n m`, the number of vertices and edges, 1 ≤ n ≤ 100000, 0 ≤ m ≤ 150000. Vertices are numbered 1 to `n`.
- Then `m` lines `u v`, 1 ≤ u, v ≤ n: an edge from `u` to `v`, meaning `u` must come before `v`. Edges may repeat, and `u` may equal `v` (a self-loop).

## Algorithm

Kahn's algorithm. The in-degree of a vertex is the number of edges entering it, counting repeated edges and self-loops each time. Repeatedly remove the smallest-numbered vertex whose in-degree is 0, append it to the order, and decrease the in-degree of the head of each edge leaving it (once per edge). Stop when no vertex of in-degree 0 is left.

If every vertex was removed, the graph is acyclic. Otherwise let `R` be the set of vertices that were not removed. Every vertex in `R` has at least one edge entering it from a vertex in `R`. Find the cycle by walking backwards:

1. Let `x` be the smallest-numbered vertex in `R`.
2. Mark `x` visited. Move `x` to the smallest-numbered vertex `p` in `R` such that there is an edge from `p` to `x`.
3. If `x` is already visited, stop; otherwise go to step 2.

The vertices visited from the first visit of the final `x` onwards, up to the step that returned to it, form a cycle; the walk traversed it against the direction of its edges. Report the cycle in the direction of its edges, starting from its smallest-numbered vertex.

## Output

One line:

- If the graph is acyclic: `order` followed by the `n` vertices in the order removed, each preceded by a space.
- Otherwise: `cycle` followed by the cycle's vertices `c1 c2 ... ck`, each preceded by a space, where there is an edge from each `ci` to `ci+1` and from `ck` to `c1`, and `c1` is the smallest vertex of the cycle. A self-loop is a cycle of one vertex.

## Examples

### Example 1

Input:
```
5 5
1 2
2 3
3 4
4 2
3 5
```

Output:
```
cycle 2 3 4
```

### Example 2

Input:
```
7 7
1 2
2 1
3 4
4 5
5 3
5 6
6 7
```

Output:
```
cycle 1 2
```

### Example 3

Input:
```
6 6
6 1
5 1
4 2
3 2
6 3
6 3
```

Output:
```
order 4 5 6 1 3 2
```
