# Exact rational arithmetic

Evaluate a script of operations on exact fractions, using only 64-bit integer arithmetic.

Rational-number and arbitrary-precision libraries (such as Python's `fractions` and `decimal`, or Go's `math/big`) are not allowed. Every value the procedure below computes fits in a signed 64-bit integer; where a language's integers are unbounded (Python `int`, JavaScript `BigInt`), the program must not depend on values wider than that.

## Fractions

A fraction is written `n/d`: an optional `-`, decimal digits, `/`, an optional `-`, decimal digits. In the input, `n` and `d` are integers with absolute value at most 10^18 and `d` is never 0; the fraction need not be in lowest terms and `d` may be negative.

Before use, every input fraction is **reduced**: divide `n` and `d` by `gcd(|n|, |d|)`, then, if `d < 0`, negate both. (`gcd(0, x) = x`, so zero becomes `0/1`.) Below, `a/b` and `c/d` are the reduced operands, so `b > 0` and `d > 0`.

A result is printed reduced, as `n/d` with `d ≥ 1`, even when `d = 1` (so zero prints as `0/1`).

## Procedure

Results are computed as follows. The input guarantees that every intermediate value named here, and every result, has absolute value at most 2^63 − 1. Multiplying numerators and denominators across before reducing (`a·d`, `b·d`) can overflow 64 bits; this procedure does not.

- **add** `a/b + c/d`: let `g = gcd(b, d)` and `t = a·(d/g) + c·(b/g)` (both products and the sum are intermediates). Let `h = gcd(|t|, g)`. The result is `(t/h) / ((b/g)·(d/h))`, which is already reduced.
- **sub** `a/b − c/d`: add `a/b` and `(−c)/d`.
- **mul** `a/b · c/d`: let `g1 = gcd(|a|, d)` and `g2 = gcd(|c|, b)`. The result is `((a/g1)·(c/g2)) / ((b/g2)·(d/g1))`, already reduced.
- **div** `a/b ÷ c/d`: if `c = 0`, the result is the line `division by zero`. Otherwise multiply `a/b` by `d/c` written with a positive denominator: `(−d)/(−c)` if `c < 0`, else `d/c`.
- **cmp**: compute `a/b − c/d` as in sub and print `<`, `=` or `>` as its numerator is negative, zero or positive.
- **floor**: the greatest integer not above `a/b`.
- **cf**: the continued fraction of `a/b`: repeat { `q = floor(a/b)`, `r = a − q·b` (so `0 ≤ r < b`); record `q`; stop if `r = 0`; otherwise `a, b = b, r` }. Print `[q0]` if there is one term, else `[q0; q1, q2, ..., qk]` (`; ` after the first term, `, ` between the rest).

## Input

- Line 1: `q`, 1 ≤ q ≤ 40000.
- Then `q` lines, each an operation, its name and operands separated by single spaces:
  - `add x y`, `sub x y`, `mul x y`, `div x y`, `cmp x y`, where `x` and `y` are fractions.
  - `floor x`, `cf x`, where `x` is a fraction.

## Output

One line per operation: the reduced fraction `n/d`, `division by zero`, `<`, `=`, `>`, an integer (floor), or the continued fraction.

## Examples

### Example 1

Input:
```
5
add 1/2 1/3
sub 1/2 3/4
mul -2/3 9/4
div 1/2 0/7
cmp 2/4 -3/-6
```

Output:
```
5/6
-1/4
-3/2
division by zero
=
```

### Example 2

Input:
```
5
floor -7/2
floor 7/-2
cf 415/93
cf -415/93
cf 6/3
```

Output:
```
-4
-4
[4; 2, 6, 7]
[-5; 1, 1, 6, 7]
[2]
```

### Example 3

Input:
```
4
cmp 999999999999999999/700000000000000000 999999999999999997/500000000000000000
sub 999999999999999999/700000000000000000 999999999999999997/500000000000000000
mul 999999999999999999/1000000000 1000000000/999999999999999998
div -6/4 -3/8
```

Output:
```
<
-17857142857142857/31250000000000000
999999999999999999/999999999999999998
4/1
```
