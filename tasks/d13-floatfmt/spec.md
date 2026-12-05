# Exact double formatting

Parse decimal numbers into IEEE 754 binary64 doubles and print them in exactly specified formats. Every output is determined by the exact binary value of a double; none of the formats below is any language's default way of printing a number.

Use only the language's standard library; third-party number-formatting packages are not allowed.

## Numbers

A number in the input matches `[+-]?([0-9]+(\.[0-9]*)?|\.[0-9]+)([eE][+-]?[0-9]+)?` and is at most 800 characters long, so `5.`, `.5`, `+7`, `007.50` and `1E-3` are all numbers. Its value is the double nearest to the exact decimal value, ties to the double with an even last mantissa bit (IEEE 754 round to nearest, as a correctly rounded `strtod` does). So `9007199254740993` is the double 9007199254740992, a value of magnitude 2^1024 − 2^970 or more becomes infinity of its sign (`1e400` is +infinity), and a nonzero value too small for the subnormals becomes a zero of its sign (`-1e-400` is −0). The sign of zero matters: `-0`, `-0.0` and `-0e5` are negative zero. A number is always a double, never an integer, even when written without a point or exponent.

## Commands

The input has a first line `n` (1 ≤ n ≤ 6000), then `n` lines, each a command name and its arguments separated by single spaces. Below `x` and `y` are numbers and `k` is an integer with 0 ≤ k ≤ 40. Each command prints one line.

- **`short x`**: print `x` in the short format below.
- **`fix x k`**: print `x` in fixed notation with exactly `k` digits after the decimal point (no point when `k = 0`), rounded from the exact binary value of `x`; a value exactly halfway between two candidates rounds to the one whose last digit is even. Print a leading `-` exactly when the sign bit of `x` is set, so `-0` and negative values that round to zero keep it (`fix -0.001 2` prints `-0.00`). No exponent is ever used, however large `x` is.
- **`sci x k`**: print `x` in scientific notation: one digit, then, if `k > 0`, a point and `k` more digits, then `e`, the exponent's sign (`+` or `-`) and the exponent with at least two digits (`1.50e+03`, `5e-324`, `1.0000e-310`, `1e+308`). The first digit is nonzero unless `x` is zero, whose digits are all `0` and whose exponent is `+00` (`sci -0 2` prints `-0.00e+00`). Rounding and the leading `-` follow the rules of `fix`.
- **`bits x`**: print the 64 bits of `x` as 16 lowercase hexadecimal digits, sign bit first.
- **`next x`**: print, in the short format, the smallest double greater than `x`. The next double after the largest finite one is +infinity; after +infinity it stays +infinity; after −infinity it is the most negative finite double; after −0 and +0 it is the smallest positive subnormal, 2^−1074; after −2^−1074 it is −0.
- **`add x y`**, **`mul x y`**: print `x + y`, resp. `x × y`, computed in double arithmetic (exact result rounded to nearest, ties to even, overflowing to infinity), in the short format. No command forms infinity minus infinity or zero times infinity.

In `fix` and `sci`, infinity prints `inf` and minus infinity `-inf`.

## Short format

Infinities print `inf` and `-inf`; positive zero prints `0` and negative zero `-0`. Any other `x` prints a `-` if negative, then its magnitude as follows.

Take the shortest decimal significand that round-trips: the fewest significant digits `d1 d2 … dm` (with `d1` nonzero and `dm` nonzero) and exponent `p` such that the number `d1.d2…dm × 10^p` parses back to exactly `|x|` by the rule in "Numbers". If several digit strings of that length round-trip, take the one nearest to the exact value of `|x|`; if two are equally near, take the one whose last digit is even (`2^-25` is exactly 2.98023223876953125e-8 and prints `2.9802322387695312e-8`). Then:

- if −5 ≤ p ≤ 14, print in positional notation, with no exponent, no leading zeros before the units digit other than a single `0` when `|x| < 1`, no trailing zeros after the point, and no point when there are no digits after it: `100`, `0.00001`, `123456789012345.6`, `0.5`;
- otherwise print `d1`, then a point and `d2…dm` if m > 1, then `e`, the sign of `p` (`+` or `-`) and the digits of `|p|` without leading zeros: `1e+15`, `1.2e-6`, `5e-324`, `1.7976931348623157e+308`.

## Output

One line per command, in order.

## Examples

### Example 1

Input:
```
12
short 0.1
short 100
short 1e15
short 123456789012345.6
short 0.00001
short 0.0000012
short -0
short 5e-324
short 1e400
short 2.5E-3
short .5
short +7.
```

Output:
```
0.1
100
1e+15
123456789012345.6
0.00001
1.2e-6
-0
5e-324
inf
0.0025
0.5
7
```

### Example 2

Input:
```
11
fix 0.125 2
fix 0.375 2
fix 2.5 0
fix 3.5 0
fix -0.001 2
fix 1e22 0
fix 0.1 20
sci 2.5 0
sci 12345 2
sci -0 3
sci 1e-310 4
```

Output:
```
0.12
0.38
2
4
-0.00
10000000000000000000000
0.10000000000000000555
2e+00
1.23e+04
-0.000e+00
1.0000e-310
```

### Example 3

Input:
```
11
bits 1
bits -0
bits 9007199254740993
next 0
next -5e-324
next 1.7976931348623157e308
add 0.1 0.2
add 9007199254740992 1
mul 4294967296 4294967296
add -0 -0
mul 1e200 -1e200
```

Output:
```
3ff0000000000000
8000000000000000
4340000000000000
5e-324
-0
inf
0.30000000000000004
9.007199254740992e+15
1.8446744073709552e+19
-0
-inf
```
