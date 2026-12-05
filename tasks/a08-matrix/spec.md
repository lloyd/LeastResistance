# Matrix rotation and spiral traversal

Rotate a matrix by quarter turns, then walk the result in a spiral.

## Input

- Line 1: `R C k`: the number of rows and columns, 1 ≤ R, C ≤ 300, and the number of clockwise quarter turns, 0 ≤ k ≤ 10^9.
- Then `R` lines of `C` integers separated by single spaces, each with absolute value at most 10^9.

## Output

- The matrix after `k` clockwise quarter turns: one line per row, values separated by single spaces. A quarter turn of an R by C matrix gives a C by R matrix.
- Then one line: every value of the rotated matrix in clockwise spiral order, separated by single spaces. The spiral starts at the top-left value and moves right along the top row, then down the right column, left along the bottom row, up the left column, and continues inward the same way.

## Examples

### Example 1

Input:
```
2 3 1
1 2 3
4 5 6
```

Output:
```
4 1
5 2
6 3
4 1 2 3 6 5
```

### Example 2

Input:
```
3 3 0
1 2 3
4 5 6
7 8 9
```

Output:
```
1 2 3
4 5 6
7 8 9
1 2 3 6 9 8 7 4 5
```

### Example 3

Input:
```
1 4 6
1 2 3 4
```

Output:
```
4 3 2 1
4 3 2 1
```
