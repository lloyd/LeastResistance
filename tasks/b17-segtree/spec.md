# Lazy segment tree with range add and range assign

Keep an array of integers under range updates and range queries with a segment tree with lazy propagation, so that every operation takes O(log n) time.

## Input

- Line 1: `n` and `q`, 1 ≤ n ≤ 50000 and 1 ≤ q ≤ 50000.
- Line 2: the `n` initial values `a[0]` to `a[n-1]`, separated by single spaces, each with absolute value at most 10^12.
- Then `q` lines, each an operation on the positions `l` to `r` inclusive, with 0 ≤ l ≤ r < n:
  - `add l r v`: add `v` to each of `a[l..r]`, with the absolute value of `v` at most 10^6.
  - `set l r v`: set each of `a[l..r]` to `v`, with the absolute value of `v` at most 10^12.
  - `sum l r`: print `a[l] + a[l+1] + ... + a[r]`.
  - `min l r`: print the smallest of `a[l..r]`.

Every value stays within 1.1 × 10^12 in absolute value, and every sum within 5.5 × 10^16, so both fit in a signed 64-bit integer, but sums can exceed 2^53.

## Output

One line for each `sum` and `min`, and at least one such operation is present.

## Examples

### Example 1

Input:
```
5 8
1 2 3 4 5
sum 0 4
min 1 3
add 1 3 10
sum 0 4
min 0 4
set 2 4 -1
sum 0 4
min 1 2
```

Output:
```
15
2
45
1
10
-1
```

### Example 2

Input:
```
7 8
0 0 0 0 0 0 0
set 0 6 4
add 2 5 -1
set 3 3 9
add 0 6 2
sum 0 6
min 0 6
sum 3 4
min 4 6
```

Output:
```
44
5
16
5
```

### Example 3

Input:
```
6 9
-3 8 -1 0 6 2
add 0 5 1
set 1 4 2
add 3 5 -5
min 0 5
sum 0 5
sum 2 2
set 0 5 0
sum 0 5
min 5 5
```

Output:
```
-3
-6
2
0
0
```
