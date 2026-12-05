# Linear systems modulo a prime

Solve a system of linear equations `A x = b` over the integers modulo a prime `p`, by Gaussian elimination, and describe every solution.

Linear-algebra and arbitrary-precision libraries are not allowed. Every value you need fits in a signed 64-bit integer.

## Arithmetic

All arithmetic is modulo `p`. Every residue is written as an integer in `[0, p)`; the input may give any integer congruent to it, including negative ones, and you must reduce it. Division by a nonzero `v` is multiplication by its inverse, the `w` in `[1, p)` with `v·w ≡ 1 (mod p)`. With `p` up to 2^31 − 1, the product of two residues can reach about 2^62.

## What to compute

Let `R` be the rank of `A` (modulo `p`). The system has no solution, exactly one, or more than one (then `p^(m−R)` of them).

When it has a solution, describe the solutions through the **reduced row echelon form** of the augmented matrix `[A | b]`: the unique matrix, row-equivalent to it, in which every nonzero row has leading entry 1 (its pivot), each pivot is to the right of the one above it, every other entry in a pivot's column is 0, and zero rows are at the bottom. A column of `A` without a pivot is a free variable.

- The **particular solution** sets every free variable to 0; then the variable of each pivot column equals the last entry (the `b` part) of that pivot's row.
- For each free variable `f`, in ascending order, the **null-space vector** has `x_f = 1`, every other free variable 0, and, for each pivot row with pivot column `c`, `x_c = −(entry of that row in column f)`, reduced into `[0, p)`.

Both are fully determined by the system, whatever order you eliminate in, because the reduced row echelon form is unique.

## Input

- Line 1: `p n m`: a prime `p` with 2 ≤ p ≤ 2147483647, the number of equations `n` and of unknowns `m`, 1 ≤ n, m ≤ 150.
- Then `n` lines, one per equation, each with `m + 1` integers separated by single spaces: the `m` coefficients `A[i][1..m]`, then `b[i]`. Each integer has absolute value at most 10^18.

## Output

- Line 1: `rank R`.
- If there is no solution, line 2 is `none` and nothing follows.
- If there is exactly one (`R = m`), line 2 is `unique` and line 3 the solution `x_1 ... x_m`.
- Otherwise line 2 is `many`, line 3 the particular solution, then `m − R` lines, the null-space vectors in ascending order of their free variable.

Values on a line are separated by single spaces, each in `[0, p)`.

## Examples

### Example 1

Input:
```
7 2 2
1 2 5
3 4 6
```

Output:
```
rank 2
unique
3 1
```

### Example 2

Input:
```
3 3 4
1 2 0 1 1
2 1 0 2 2
0 0 0 0 0
```

Output:
```
rank 1
many
1 0 0 0
1 1 0 0
0 0 1 0
2 0 0 1
```

### Example 3

Input:
```
2147483647 3 2
2147483646 1000000000000000000 -1
-3 5 7
1 1 2
```

Output:
```
rank 2
none
```
