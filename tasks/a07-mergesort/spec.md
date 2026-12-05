# Merge sort counting inversions

Sort a list with a merge sort you write yourself, counting inversions as you merge.

Library sorting (such as `sort`, `sorted`, `qsort`, `std::sort`, `slices.Sort`, `Array.prototype.sort` or `table.sort`) is not allowed.

## Input

- Line 1: `n`, 1 ≤ n ≤ 100000.
- Line 2: `n` integers separated by single spaces, each with absolute value at most 10^9.

## Output

- Line 1: the number of inversions: pairs of positions `i < j` with `a[i] > a[j]`.
- Line 2: the integers in ascending order, separated by single spaces.

## Examples

### Example 1

Input:
```
5
3 1 2 5 4
```

Output:
```
3
1 2 3 4 5
```

### Example 2

Input:
```
3
2 2 2
```

Output:
```
0
2 2 2
```

### Example 3

Input:
```
4
4 3 2 1
```

Output:
```
6
1 2 3 4
```
