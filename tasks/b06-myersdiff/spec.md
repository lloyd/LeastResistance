# Myers diff

Compute a shortest edit script between two sequences of lines with Myers' `O(ND)` greedy algorithm. Many shortest scripts usually exist; the one to print is the one this exact algorithm finds, so follow it exactly.

Library diff and sequence-matching tools (such as Python's `difflib`) are not allowed.

## The algorithm

Let `a` have `n` lines and `b` have `m` lines, indexed from 0. A point `(x, y)` means the first `x` lines of `a` and the first `y` lines of `b` are consumed; diagonal `k` holds the points with `x - y = k`. From `(x, y)` there are three moves: **right** to `(x + 1, y)` deletes `a[x]`; **down** to `(x, y + 1)` inserts `b[y]`; and, when `a[x] = b[y]`, **diagonal** to `(x + 1, y + 1)` keeps the common line. The edit distance `D` is the least number of right and down moves on a path from `(0, 0)` to `(n, m)`.

The search keeps an array `V` indexed by diagonal (negative indices included), where `V[k]` is the furthest `x` reached on diagonal `k`:

```
V[1] = 0
for d = 0, 1, 2, ...:
    for k = -d, -d + 2, ..., d - 2, d:
        if k == -d or (k != d and V[k - 1] < V[k + 1]):
            x = V[k + 1]          # down move from the end point on diagonal k + 1
        else:
            x = V[k - 1] + 1      # right move from the end point on diagonal k - 1
        y = x - k
        while x < n and y < m and a[x] == b[y]:
            x = x + 1
            y = y + 1
        V[k] = x
        if x >= n and y >= m:
            D = d, and the search stops
```

Every end point of round `d` on diagonal `k` comes from an end point of round `d - 1` (diagonal `k + 1` or `k - 1`, whichever the rule above chose) followed by one down or right move and then the diagonal moves of the `while` loop; in round 0 there is no down or right move, only diagonal moves from `(0, 0)`. Starting from `(n, m)`, the end point of round `D`, follow these links back to `(0, 0)`. The edit script is that path, from `(0, 0)` to `(n, m)`, one entry per move.

## Input

- Line 1: `n`, 0 ≤ n ≤ 50000.
- Then `n` lines: the lines of `a`.
- Next line: `m`, 0 ≤ m ≤ 50000.
- Then `m` lines: the lines of `b`.

Every line of `a` and `b` is 1 to 10 lowercase letters. The edit distance is at most 1000.

## Output

- Line 1: `D`.
- Then one line per move of the edit script, in order: `= ` followed by the line for a diagonal move, `- ` followed by `a[x]` for a right move, `+ ` followed by `b[y]` for a down move.

## Examples

### Example 1

Input:
```
7
a
b
c
a
b
b
a
6
c
b
a
b
a
c
```

Output:
```
5
- a
- b
= c
+ b
= a
= b
- b
= a
+ c
```

### Example 2

Input:
```
4
a
b
a
b
4
b
a
b
a
```

Output:
```
2
- a
= b
= a
= b
+ a
```

### Example 3

Input:
```
0
2
x
y
```

Output:
```
2
+ x
+ y
```
