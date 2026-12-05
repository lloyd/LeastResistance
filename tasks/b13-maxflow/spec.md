# Maximum flow and minimum cut

Compute a maximum flow from a source to a sink in a directed graph with integer capacities, and the canonical minimum cut it determines. Dinic's algorithm is fast enough; simpler augmenting-path methods may not be.

Library flow or graph routines are not allowed.

## Input

- Line 1: `n m s t`: the number of vertices and edges, the source and the sink, 2 ≤ n ≤ 25000, 0 ≤ m ≤ 80000, 1 ≤ s, t ≤ n, s ≠ t. Vertices are numbered 1 to `n`.
- Then `m` lines `u v c`: edge number `i` (counting from 1 in input order) goes from `u` to `v` with capacity `c`, 1 ≤ u, v ≤ n, 1 ≤ c ≤ 10^9. Edges may repeat, edges in both directions between two vertices are separate edges, and `u` may equal `v`.

## Definitions

A flow assigns each edge an amount between 0 and its capacity such that at every vertex other than `s` and `t` the amount entering equals the amount leaving. Its value is the amount leaving `s` minus the amount entering `s`.

Given a maximum flow, the residual graph has an arc `u → v` for each edge `u → v` carrying less than its capacity, and an arc `v → u` for each edge `u → v` carrying more than 0. The source side `S` is the set of vertices reachable from `s` along residual arcs, including `s`. It is the same for every maximum flow, and it never contains `t`.

## Output

- Line 1: `flow` and the value of a maximum flow.
- Line 2: `side` followed by the vertices of `S` in ascending order, each preceded by a space.
- Line 3: `cut` followed by the numbers of the edges going from a vertex in `S` to a vertex not in `S`, in ascending order, each preceded by a space. Their capacities add up to the flow value.

## Examples

### Example 1

Input:
```
4 5 1 4
1 2 3
1 3 2
2 3 1
2 4 2
3 4 3
```

Output:
```
flow 5
side 1
cut 1 2
```

### Example 2

Input:
```
4 6 4 1
4 2 7
4 3 7
2 1 3
3 1 3
2 3 1
2 2 9
```

Output:
```
flow 6
side 2 3 4
cut 3 4
```

### Example 3

Input:
```
5 7 1 5
1 2 1
2 3 1
3 4 1
4 5 1
1 3 1
3 5 1
2 1 4
```

Output:
```
flow 2
side 1
cut 1 5
```
