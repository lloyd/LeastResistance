# Strongly connected components and condensation

Find the strongly connected components of a directed graph and list them in a canonical topological order of the condensation.

Library graph routines are not allowed. Library priority queues, hash sets and sorting are allowed.

## Input

- Line 1: `n m`, 1 ≤ n ≤ 100000, 0 ≤ m ≤ 150000. Vertices are numbered 1 to `n`.
- Then `m` lines `u v`, 1 ≤ u, v ≤ n: an edge from `u` to `v`. Edges may repeat, and `u` may equal `v`.

## Definitions

Two vertices are in the same strongly connected component (SCC) when each can reach the other. Every vertex is in exactly one SCC. The condensation has one node per SCC and an edge from SCC `A` to SCC `B`, `A ≠ B`, when some input edge goes from a vertex of `A` to a vertex of `B`; it is acyclic. The key of an SCC is its smallest vertex.

Order the SCCs by repeatedly taking, among the SCCs not yet taken whose condensation predecessors have all been taken, the one with the smallest key.

## Output

- Line 1: `k e`: the number of SCCs and the number of edges of the condensation (each ordered pair `A → B` counted once, however many input edges join them).
- Then `k` lines, one per SCC in the order above: its vertices in ascending order, separated by single spaces.

## Examples

### Example 1

Input:
```
5 6
1 2
2 1
3 4
4 5
5 3
2 3
```

Output:
```
2 1
1 2
3 4 5
```

### Example 2

Input:
```
6 7
6 5
5 6
6 1
2 1
3 3
4 2
4 2
```

Output:
```
5 3
3
4
2
5 6
1
```

### Example 3

Input:
```
8 11
8 1
1 7
7 8
2 3
3 2
4 2
5 4
6 5
3 6
7 4
1 5
```

Output:
```
2 1
1 7 8
2 3 4 5 6
```
