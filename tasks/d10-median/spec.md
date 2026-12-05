# Running median

Keep a multiset of integers under additions and removals, and report its median whenever asked. Hidden tests run 500000 commands, and each must finish within 10 seconds.

## Commands

The multiset starts empty. With `m` values in it, sorted ascending as `v_1 ≤ v_2 ≤ ... ≤ v_m`, its median is `v_j` with `j = ceil(m / 2)`: the middle value when `m` is odd, the lower of the two middle values when `m` is even.

- **An integer `x`** (0 ≤ x ≤ 999999, decimal, no sign): add `x` to the multiset. Equal values may be added any number of times.
- **`-`:** remove one copy of the median.
- **`?`:** print the median.

`-` and `?` never come when the multiset is empty.

## Input

- Line 1: `q`, the number of commands; 1 ≤ q ≤ 500000.
- Then `q` lines, one command each.

## Output

One line for each `?` command, in order: the median at that moment.

## Examples

### Example 1

Input:
```
8
5
?
1
?
9
?
3
?
```

Output:
```
5
1
5
3
```

### Example 2

Input:
```
10
10
20
30
40
-
?
-
?
0
?
```

Output:
```
30
10
10
```

### Example 3

Input:
```
12
99999
0
50000
49999
50001
?
-
?
-
?
-
?
```

Output:
```
50000
49999
50001
0
```
