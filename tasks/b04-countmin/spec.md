# Count-min sketch

Implement a count-min sketch over 64-bit integer keys, in plain or conservative-update mode, and drive it with a script of operations. The counter matrix is checked, so follow the hashing rules exactly.

Library hash functions, random number generators and sketches are not allowed (such as Python's `hash` or `random`, `std::hash`, or Go's `hash/maphash` or `math/rand`): compute the hashes below yourself.

## Hashing

All arithmetic is on unsigned 64-bit integers: `>>` is a logical shift, and `+` and `*` wrap modulo 2^64.

```
mix64(x):
  z = (x + 0x9E3779B97F4A7C15) mod 2^64
  z = ((z xor (z >> 30)) * 0xBF58476D1CE4E5B9) mod 2^64
  z = ((z xor (z >> 27)) * 0x94D049BB133111EB) mod 2^64
  return z xor (z >> 31)
```

The sketch has `d` rows of `w` counters. Row `j` (from 0) has the seed `s(j) = mix64((seed + j * 0x9E3779B97F4A7C15) mod 2^64)`, where `seed` is given in the input. (These are the first `d` outputs of SplitMix64 started from `seed`.)

The column of key `x` in row `j` is `col(j, x) = mix64(x xor s(j)) mod w`, the remainder of the full unsigned 64-bit value.

## The sketch

All counters start at 0. Write `C[j][c]` for the counter in row `j`, column `c`, and let `e(x)` be the minimum over all rows `j` of `C[j][col(j, x)]`.

- **`add x c`:** in `plain` mode, add `c` to `C[j][col(j, x)]` in every row `j`. In `conservative` mode, compute `e(x)` first, then in every row `j` set `C[j][col(j, x)]` to the larger of its current value and `e(x) + c`. Prints nothing.
- **`est x`:** print `e(x)`.
- **`dump`:** print `d` lines, row 0 first; each line holds the row's `w` counters, column 0 first, separated by single spaces.

## Input

- Line 1: `d`, `w`, `seed`, the mode (`plain` or `conservative`) and `q`, separated by spaces; 1 ≤ d ≤ 10, 1 ≤ w ≤ 100000, d × w ≤ 400000, 0 ≤ seed ≤ 18446744073709551615 (2^64 − 1), 1 ≤ q ≤ 200000.
- Then `q` lines, one operation each, as above.

Keys `x` are integers from 0 to 10^18. In `add`, 1 ≤ c ≤ 10^16, and the counts `c` of all `add` operations sum to at most 4 × 10^18. The dump operations print at most 400000 counters in total, and at least one operation prints something.

## Output

The lines printed by the operations, in order.

## Examples

### Example 1

Input:
```
2 3 0 plain 10
add 1 3
add 2 4
add 3 1
add 4 2
est 1
est 2
est 3
est 4
est 5
dump
```

Output:
```
4
4
3
2
3
0 7 3
4 2 4
```

### Example 2

Input:
```
2 3 0 conservative 10
add 1 3
add 2 4
add 3 1
add 4 2
est 1
est 2
est 3
est 4
est 5
dump
```

Output:
```
3
4
2
2
2
0 4 2
4 2 3
```

### Example 3

Input:
```
3 1 18446744073709551615 plain 4
add 0 1000000000000
add 7 9007199254740993
est 5
dump
```

Output:
```
9008199254740993
9008199254740993
9008199254740993
9008199254740993
```
