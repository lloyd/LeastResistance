# Deeply nested expressions

Evaluate prefix expressions modulo the prime `M = 1000003`. Expressions can nest hundreds of thousands of levels deep, and each test must finish within 10 seconds without crashing.

## Expressions

An expression is either

- a literal: a decimal integer from 0 to 999999, with no sign and no leading zeros (except `0` itself), or
- an operation: `(`, an operator, then one or more arguments, each preceded by exactly one space, then `)`. Each argument is an expression.

There is no other whitespace: no space after `(` or before `)`.

The value of a literal is the integer itself. Every value is in the range 0 to M - 1. With argument values `v1, v2, ..., vk`, the operators are:

- `+`: `(v1 + v2 + ... + vk) mod M`.
- `*`: `(v1 * v2 * ... * vk) mod M`.
- `-`: with one argument, `(M - v1) mod M`; with more, `(v1 - v2 - ... - vk) mod M`.
- `max`: the largest of the values.
- `min`: the smallest of the values.

Here `x mod M` is always in the range 0 to M - 1, also when `x` is negative. Reducing after every step gives the same results, and no intermediate product of two values exceeds 2^40.

## Input

- Line 1: `t`, the number of expressions; 1 ≤ t ≤ 100.
- Then `t` lines, one expression each.

The input is at most 4 MB. An expression nests at most 500000 operations deep.

## Output

`t` lines: the value of each expression, in input order.

## Examples

### Example 1

Input:
```
3
(+ 1 2 3)
(* 1000 1000 (- 7))
(max 4 (min 9 2) 6)
```

Output:
```
6
21
6
```

### Example 2

Input:
```
3
42
(- 5 8)
(- (* 999999 2) 1)
```

Output:
```
42
1000000
999994
```

### Example 3

Input:
```
2
(+ 1 (+ 2 (+ 3 (+ 4 (+ 5 6)))))
(- (- (- 1 2) 3) 4)
```

Output:
```
21
999995
```
