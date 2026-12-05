# Union-find and Kruskal minimum spanning forest

Build a minimum spanning forest of an undirected graph with Kruskal's algorithm over a union-find structure you write yourself. The union-find parent array is checked after the run, so follow the algorithm exactly.

Library union-find, disjoint-set or graph routines are not allowed. Library sorting is allowed.

## Input

- Line 1: `n m`, 1 ≤ n ≤ 100000, 0 ≤ m ≤ 100000. Vertices are numbered 1 to `n`.
- Then `m` lines `u v w`: edge number `i` (counting from 1 in input order) joins `u` and `v` with weight `w`, 1 ≤ u, v ≤ n, the absolute value of `w` at most 10^9. Edges may repeat, and `u` may equal `v`.

## Union-find

Arrays `parent` and `size` indexed by vertex; initially `parent[v] = v` and `size[v] = 1` for every vertex.

- **find(x):** follow `parent` from `x` until reaching the root `r`, the vertex with `parent[r] = r`. Then walk from `x` to `r` again, setting `parent` of every vertex on the way (including `x`, excluding `r`) to `r`. Return `r`.
- **union of roots `a` and `b`:** the root with the larger `size` becomes the parent; if the sizes are equal, the smaller-numbered root becomes the parent. Set the other root's `parent` to it and add the other root's `size` to its `size`.

## Algorithm

Sort the edges by weight ascending, breaking ties by edge number ascending. Process every edge in that order, even after the forest is complete: compute `a = find(u)`, then `b = find(v)`. If `a ≠ b`, take the edge: union `a` and `b`, add `w` to the total weight and record the edge number. If `a = b`, skip the edge.

## Output

- Line 1: `weight` and the total weight of the taken edges.
- Line 2: `components` and the number of connected components, `n` minus the number of taken edges.
- Line 3: `edges` followed by the numbers of the taken edges in the order taken, each preceded by a space.
- Line 4: `parent` followed by `parent[1]` to `parent[n]` after all edges are processed, each preceded by a space.

## Examples

### Example 1

Input:
```
4 5
1 2 3
2 3 1
3 4 2
4 1 4
1 3 2
```

Output:
```
weight 5
components 1
edges 2 3 5
parent 2 2 2 2
```

### Example 2

Input:
```
6 7
5 6 1
3 4 1
1 2 1
2 4 1
6 1 1
1 1 -5
2 3 0
```

Output:
```
weight 4
components 1
edges 7 1 2 3 5
parent 2 2 2 2 2 5
```

### Example 3

Input:
```
5 3
1 2 7
3 4 -2
4 3 -2
```

Output:
```
weight 5
components 3
edges 2 1
parent 1 1 3 3 5
```
