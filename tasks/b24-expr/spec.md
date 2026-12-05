# Integer expression evaluator

Evaluate arithmetic expressions over signed 64-bit integers, or report the first error in each with its exact position.

Expression evaluators and parsers from the language or its library (such as Python's `eval` or `ast`, Lua's `load`, JavaScript's `eval` or `Function`, or Go's `go/parser` and `go/constant`) are not allowed.

## Tokens

An expression is a line of printable ASCII characters and spaces. Spaces separate tokens and are otherwise ignored. Reading left to right, after skipping spaces, the next token is:

- a **number**: the longest run of the digits `0` to `9`, in decimal; leading zeros are allowed;
- an **operator**: one of the characters `+ - * / % ^ ( )`;
- an **invalid character**: any other single character;
- **end of input**, when only spaces (or nothing) remain.

The **column** of a token is the 1-based byte position of its first character in the line; the column of end of input is the line length plus 1.

## Grammar

```
expr    = term { ("+" | "-") term }
term    = unary { ("*" | "/" | "%") unary }
unary   = "-" unary | power
power   = primary [ "^" unary ]
primary = number | "(" expr ")"
```

A whole line must be one `expr` followed by end of input. So `+ - * / %` are left-associative, `^` is right-associative and binds tighter than unary minus (`-2^2` is -4, `2^3^2` is 512, `2^-1` is a valid expression), and there is no unary plus.

## Errors

Each line produces exactly one result: its value, or its first error. The line is parsed completely before anything is evaluated, so a syntax error always wins over an evaluation error.

**Syntax errors.** Parse with the grammar above, consuming tokens left to right. The error is at the first token that the grammar does not allow at that point (the grammar needs only the next token to decide every step), with the message `unexpected 'T'`, where `T` is the token's text (the full digit run for a number, the single character otherwise), or `unexpected end of input`. When a number is consumed as a `primary` and its value exceeds 9223372036854775807, the error is `number too large` at the number's column. This holds even after a minus sign: `-9223372036854775808` is an error.

**Evaluation errors.** If the line parses, evaluate it in this order: for a binary operator, evaluate the left operand completely, then the right operand, then apply the operator; for unary minus, evaluate the operand, then negate it. The first error met in this order is reported, at the column of the operator that raised it:

- `division by zero`: `/` or `%` with a right operand of 0.
- `negative exponent`: `^` with a negative right operand (this is checked before overflow, and also applies when the base is 0).
- `overflow`: the exact mathematical result of `+`, `-` (binary or unary), `*`, `/` or `^` is outside the signed 64-bit range -9223372036854775808 to 9223372036854775807.

## Semantics

- `a / b` is the exact quotient truncated toward zero: `7 / -2` is -3.
- `a % b` is `a - b * (a / b)` with that truncated quotient, so the result has the sign of `a` or is 0: `-7 % 2` is -1. `%` never overflows: `(-9223372036854775807 - 1) % -1` is 0.
- `a ^ b` is `a` raised to the power `b`, exactly; `x ^ 0` is 1 for every `x`, including 0. It is an overflow only when the exact final result is out of range: `(-2)^63` is -9223372036854775808, and `1^9223372036854775807` is 1.

## Input

- Line 1: `n`, 1 ≤ n ≤ 20000.
- Then `n` lines, each an expression of 0 to 200 bytes: printable ASCII characters (codes 33 to 126) and spaces. A line may be empty or contain only spaces.

## Output

One line per expression: its value in decimal (with a leading `-` if negative), or `error at C: M` where `C` is the column and `M` the message.

## Examples

### Example 1

Input:
```
6
1 + 2 * 3
-2^2
2^3^2
7 / -2
-7 % 2
-(3 - 10) * 2
```

Output:
```
7
-4
512
-3
-1
14
```

### Example 2

Input:
```
6
1 +
(1 + 2
2 * x
3 4
-9223372036854775808
4 % 0 * (99999999999999999999
```

Output:
```
error at 4: unexpected end of input
error at 7: unexpected end of input
error at 5: unexpected 'x'
error at 3: unexpected '4'
error at 2: number too large
error at 10: number too large
```

### Example 3

Input:
```
6
1/0 + 2^-1
9223372036854775807 + 1
(-9223372036854775807 - 1) / -1
(-2)^63
2^63
0^0
```

Output:
```
error at 2: division by zero
error at 21: overflow
error at 28: overflow
-9223372036854775808
error at 2: overflow
1
```
