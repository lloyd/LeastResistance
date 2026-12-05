# Binary search: lower and upper bounds

For each query, find where it would go in a sorted list.

Write the binary search yourself. Library binary searches (such as Python's `bisect`, Go's `sort.Search`, C++'s `std::lower_bound` or Rust's `partition_point`) are not allowed.

## Input

- Line 1: `n`, 1 ≤ n ≤ 100000.
- Line 2: `n` integers in non-decreasing order, separated by single spaces, each with absolute value at most 10^9. Values may repeat.
- Line 3: `q`, 1 ≤ q ≤ 100000.
- Then `q` lines, each one integer `x` with absolute value at most 10^9.

## Output

One line per query: `L U`, where `L` is the number of list elements less than `x` and `U` is the number of list elements less than or equal to `x`.

## Examples

### Example 1

Input:
```
5
1 3 3 3 7
3
3
0
8
```

Output:
```
1 4
0 0
5 5
```

### Example 2

Input:
```
1
-4
2
-4
-5
```

Output:
```
0 1
0 0
```

### Example 3

Input:
```
4
2 2 2 2
2
2
3
```

Output:
```
0 4
4 4
```
