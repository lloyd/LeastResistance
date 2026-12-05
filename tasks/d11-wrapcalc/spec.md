# 64-bit word calculator

Evaluate programs for a stack calculator whose values are 64-bit words. Every operation is defined bit for bit below; implement each exactly as stated.

Big-integer and arbitrary-precision libraries are not allowed (such as Python's `decimal` or `fractions`, Go's `math/big`, or third-party crates and packages). JavaScript's built-in `BigInt` is allowed.

## Words

A word is a 64-bit pattern. Its unsigned value `u` is in 0 to 2^64 − 1; its signed value `s` is the two's complement reading, in −2^63 to 2^63 − 1 (`s = u` when `u < 2^63`, else `s = u − 2^64`). "The result is `x`" for an integer `x` means the word whose unsigned value is `x mod 2^64` (always a value from 0 to 2^64 − 1, so −1 gives the word with every bit set).

## Programs

Each program is one line of tokens separated by single spaces, run left to right on an empty stack. A literal pushes a word; an operation pops its operands and pushes its result.

**Literals.** A decimal literal is an optional `-` followed by digits, with a value from −2^63 to 2^64 − 1; it pushes the word `value mod 2^64` (so `18446744073709551615` and `-1` push the same word). A hex literal is `0x` followed by 1 to 16 lowercase hex digits and pushes that bit pattern (`0x8000000000000000` is the word with signed value −2^63).

**Stack operations.** `dup` pushes a copy of the top; `drop` removes the top; `swap` exchanges the top two; `over` pushes a copy of the second from the top.

**Unary operations** pop `a`. `neg`: the result is `−s(a)` (so the word for −2^63 stays itself). `not`: every bit of `a` flipped.

**Binary operations** pop `b` (the top), then `a`, and push one word. Write `s(a)`, `u(a)` for the signed and unsigned values, and `n = u(b) mod 64` (the low 6 bits of `b`) for shift counts.

| op | result |
|---|---|
| `add`, `sub`, `mul` | `s(a) + s(b)`, `s(a) − s(b)`, `s(a) × s(b)` (wrapping mod 2^64) |
| `div` | the quotient `q` of `s(a) / s(b)` truncated toward zero |
| `mod` | `s(a) − s(b) × q` with that truncated `q` (sign of `a`, or 0) |
| `fdiv` | `floor(s(a) / s(b))`, the quotient rounded toward negative infinity |
| `fmod` | `s(a) − s(b) × fdiv` (sign of `b`, or 0) |
| `udiv`, `umod` | `floor(u(a) / u(b))` and `u(a) mod u(b)`, unsigned |
| `and`, `or`, `xor` | bitwise |
| `shl` | `u(a) × 2^n` (bits shifted out of the top are lost) |
| `shr` | `floor(u(a) / 2^n)`, a logical shift: zeros come in from the top |
| `sar` | `floor(s(a) / 2^n)`, an arithmetic shift: copies of the sign bit come in |
| `rotl` | `a` rotated left by `n` bits: bits leaving the top re-enter at the bottom |
| `lt`, `ult` | 1 if `s(a) < s(b)`, resp. `u(a) < u(b)`, else 0 |
| `mulhu` | `floor(u(a) × u(b) / 2^64)`: the high 64 bits of the exact 128-bit unsigned product |
| `mulhs` | `floor(s(a) × s(b) / 2^64)`: the high 64 bits of the exact 128-bit signed product |
| `addv`, `subv`, `mulv` | 1 if the exact `s(a) + s(b)`, resp. `s(a) − s(b)`, `s(a) × s(b)`, lies outside −2^63 to 2^63 − 1, else 0 |

All quotients and products above are taken over the exact integers, then reduced mod 2^64 as stated in "Words". In particular `−2^63 div −1` and `−2^63 fdiv −1` give the word for −2^63, and `−2^63 mod −1` and `−2^63 fmod −1` give 0.

**Division by zero.** If `div`, `mod`, `fdiv`, `fmod`, `udiv` or `umod` finds `b` equal to 0, the program stops at once and its output line is `error`.

## Input

- Line 1: `n`, the number of programs, 1 ≤ n ≤ 5000.
- Then `n` lines, one program each, of at most 400 tokens.

Every program is well formed: an operation never finds too few words on the stack, and at the end the stack holds at least one word. Operation names and literals are spelled exactly as above.

## Output

One line per program, in order: `error`, or the word on top of the final stack as three fields separated by single spaces: its signed value in decimal, its unsigned value in decimal, and its bit pattern as exactly 16 lowercase hex digits.

## Examples

### Example 1

Input:
```
6
7 -2 div
7 -2 mod
7 -2 fdiv
7 -2 fmod
-7 2 udiv
1 0 umod 5 add
```

Output:
```
-3 18446744073709551613 fffffffffffffffd
1 1 0000000000000001
-4 18446744073709551612 fffffffffffffffc
-1 18446744073709551615 ffffffffffffffff
9223372036854775804 9223372036854775804 7ffffffffffffffc
error
```

### Example 2

Input:
```
7
9223372036854775807 1 add
-9223372036854775808 -1 div
-9223372036854775808 -1 mulv
18446744073709551615 dup ult
0xff 68 shl
-16 -2 sar
-16 2 shr
```

Output:
```
-9223372036854775808 9223372036854775808 8000000000000000
-9223372036854775808 9223372036854775808 8000000000000000
1 1 0000000000000001
0 0 0000000000000000
4080 4080 0000000000000ff0
-1 18446744073709551615 ffffffffffffffff
4611686018427387900 4611686018427387900 3ffffffffffffffc
```

### Example 3

Input:
```
5
0xffffffffffffffff 3 mulhu
-1 3 mulhs
3037000499 dup mulv 3037000500 dup mulv add
1 2 swap sub 10 over drop neg
0x8000000000000001 1 rotl not
```

Output:
```
2 2 0000000000000002
-1 18446744073709551615 ffffffffffffffff
1 1 0000000000000001
-10 18446744073709551606 fffffffffffffff6
-4 18446744073709551612 fffffffffffffffc
```
