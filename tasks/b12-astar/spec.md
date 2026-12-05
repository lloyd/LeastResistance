# A* search on a weighted grid

Find a cheapest path across a grid with A* search. The number of nodes expanded and the exact path are checked, so follow the algorithm exactly.

## Input

- Line 1: `R C`, 1 ≤ R, C ≤ 501.
- Then `R` lines of `C` characters each. Rows are numbered 0 to `R - 1` from the top and columns 0 to `C - 1` from the left. Each character is:
  - `#`: a wall, which cannot be entered;
  - `.`: open ground, costing 1 to enter;
  - a digit `1` to `9`: open ground costing that digit to enter;
  - `S`: the start, costing 1 to enter;
  - `G`: the goal, costing 1 to enter.

There is exactly one `S` and exactly one `G`.

## Algorithm

From a cell you may move up, down, left or right to a cell inside the grid that is not a wall; the move costs the entered cell's cost. The heuristic of a cell `(r, c)` is the Manhattan distance to the goal, `h = |r - gr| + |c - gc|`.

Each cell has a cost so far `g`, initially unknown (infinite), and a parent, initially none. Set `g(S) = 0` and put `S` in the open set. A cell's key is the tuple `(g + h, h, r, c)`, compared lexicographically. Then repeat:

1. If the open set is empty, stop: the goal is unreachable.
2. Remove the cell `x` with the smallest key from the open set. This is one expansion. Mark `x` closed.
3. If `x` is the goal, stop.
4. For each neighbour `y` of `x` that is not closed: if `g(x) + cost(y) < g(y)`, strictly, set `g(y) = g(x) + cost(y)`, set the parent of `y` to `x`, and put `y` in the open set (if it is already there, its key decreases).

## Output

If the goal was reached, three lines:

- `cost` and `g(G)`.
- `expanded` and the number of expansions, counting the start and the goal.
- `path` followed by a space and the moves from `S` to `G` along the parents, one letter per move: `U` (row − 1), `D` (row + 1), `L` (column − 1), `R` (column + 1).

Otherwise two lines: `unreachable`, then `expanded` and the number of expansions.

## Examples

### Example 1

Input:
```
3 3
S..
.#.
..G
```

Output:
```
cost 4
expanded 5
path RRDD
```

### Example 2

Input:
```
3 5
S1111
9#9#1
9...G
```

Output:
```
cost 6
expanded 7
path RRRRDD
```

### Example 3

Input:
```
4 4
....
.S#.
.##G
....
```

Output:
```
cost 5
expanded 6
path URRDD
```
