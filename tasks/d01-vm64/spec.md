# Widen a bytecode machine to 64-bit words

Your workspace already holds a working program: an assembler and interpreter for a small stack machine whose words are signed 32-bit integers. Change it as described under **The change**. Everything the program does now and the change does not touch must keep working exactly as it does: hidden tests check old behaviour as well as new.

## What the program does now

The program reads an assembly source from stdin, assembles it and runs it.

### Source

The source is read line by line; lines are numbered from 1. On each line, everything from the first `;` is a comment and is removed. The rest is split into tokens at spaces and tabs.

- If the first token ends with `:`, it is a **label**: the text before the `:` must be a name, or the error is `bad label <token>`. The label's value is the address the next instruction will get. The remaining tokens, if any, are processed as below.
- A first token starting with `.` is a directive: `.const NAME VALUE` defines `NAME` as the value of the literal `VALUE`; `.data ADDR V1 V2 ...` stores the values of the operands `V1 V2 ...` in memory at `ADDR`, `ADDR + 1`, and so on, before the program starts.
- Otherwise the first token is an instruction mnemonic, followed by its operand for `push`, `jmp`, `jz`, `jnz`, `call`, `ld` and `st`, and by nothing for every other instruction. Instructions get addresses 0, 1, 2, ... in source order.

A **name** is a letter or `_` followed by letters, digits and `_`. Labels and constants share one namespace.

An **operand** is a literal or a name. A **literal** is one of:
- a decimal integer, an optional `-` and one or more digits; its value must be a word (from -2^31 to 2^31 - 1);
- `0x` and one or more hex digits (either case), a bit pattern: its value must be at most `0xFFFFFFFF` and is read as a 32-bit two's complement word, so `0xFFFFFFFF` is -1;
- a character literal: a quote, one character, a quote (`'A'` is 65).

### Assembly errors

Lines are checked in order and the first error stops assembly; only after every line passes are names resolved, in line order, and the first operand naming something undefined is the error `undefined name <name>`. Errors, checked in this order on each line:

| Error | When |
|---|---|
| `bad label <token>` | the first token ends with `:` but is not a name followed by `:` |
| `duplicate name <name>` | a label or `.const` defines a name already defined above |
| `unknown directive <token>` | a directive other than `.const` and `.data` |
| `missing operand`, `too many operands` | `.const` has fewer or more than 2 tokens after it; `.data` has fewer than 2 |
| `bad name <token>` | the name of a `.const` is not a name |
| `bad address` | the address of `.data` is not a decimal integer from 0 to 255 |
| `data out of range` | a `.data` block would run past address 255 |
| `unknown instruction <token>` | a mnemonic not in the instruction table |
| `too many operands` | an instruction line has more than 2 tokens |
| `missing operand`, `unexpected operand` | an instruction that takes an operand has none, or one that takes none has one |
| `operand out of range` | a decimal or hex literal outside the ranges above |
| `bad operand <token>` | a token that is neither a literal nor a name (`.const` values must be literals) |

On a `.const` line, `duplicate name` is checked after the operand checks; on a `.data` line, each value's `operand out of range` and `bad operand` come before `data out of range`. On an error the only output is `asm error at line <line>: <message>`.

### The machine

Memory has 256 words, addresses 0 to 255, all 0 before `.data` blocks are stored. The operand stack holds at most 256 words; the call stack holds at most 64 return addresses. The program counter `pc` starts at 0 and a step counter at 0. The machine repeats: if `pc` equals the number of instructions, it halts; otherwise let `I` be the instruction at `pc`. If `I` fails one of these checks, in this order, the machine stops with that error and `I` has no effect:

1. `step limit exceeded`: the step counter is 100000.
2. `stack underflow`: the stack holds fewer words than `I` pops (table below).
3. `division by zero`: `I` is `div` or `mod` and the top word is 0.
4. `bad address`: `I` is `load` or `store` and the top word, or `ld` or `st` and its operand, is not from 0 to 255.
5. `stack overflow`: `I` is `push`, `dup`, `over` or `ld` and the stack holds 256 words.
6. `bad jump`: `I` is `jmp` or `call`, or a `jz` or `jnz` that would jump, and its target is not from 0 to the number of instructions.
7. `call stack overflow`: `I` is `call` and the call stack holds 64 addresses.
8. `return without call`: `I` is `ret` and the call stack is empty.

Otherwise the step counter goes up by 1, `pc` by 1, and `I` runs. Below, `a` is the top word and `b` the one under it; binary instructions pop `a`, then `b`, and push the result. Arithmetic wraps to a word (two's complement).

| Instruction | Pops | Effect |
|---|---|---|
| `push v` | 0 | push `v` |
| `pop` | 1 | discard `a` |
| `dup`, `over` | 1, 2 | push a copy of `a`, of `b` |
| `swap` | 2 | exchange `a` and `b` |
| `rot` | 3 | move the third word from the top to the top |
| `add`, `sub`, `mul` | 2 | `b + a`, `b - a`, `b * a` |
| `div`, `mod` | 2 | quotient truncated toward zero, and `b - q * a`; the most negative word divided by -1 is itself, remainder 0 |
| `neg`, `not` | 1 | replace `a` with `-a`, with its bitwise complement |
| `and`, `or`, `xor` | 2 | bitwise |
| `shl`, `shr`, `sar` | 2 | `b` shifted left, right with zeros, right with copies of the sign bit, by `a & 31` places |
| `eq`, `ne`, `lt`, `le` | 2 | 1 if `b = a`, `b ≠ a`, `b < a`, `b ≤ a`, else 0 |
| `ltu` | 2 | 1 if `b < a` with both read as unsigned bit patterns, else 0 |
| `jmp t`, `call t` | 0 | set `pc` to `t`; `call` first pushes `pc` (already past the `call`) on the call stack |
| `jz t`, `jnz t` | 1 | pop `a`; jump to `t` if `a = 0`, if `a ≠ 0` |
| `ret` | 0 | pop the call stack into `pc` |
| `load` | 1 | replace `a` with memory word `a` |
| `store` | 2 | memory word `a` becomes `b` |
| `ld k`, `st k` | 0, 1 | push memory word `k`; pop `a` into memory word `k` |
| `print` | 1 | pop `a`, print it in decimal |
| `printx` | 1 | pop `a`, print its bit pattern as 8 lowercase hex digits |
| `halt` | 0 | halt |

### Output

One line per `print` or `printx`; then, if the machine stopped with an error, `error: <message> at <pc>` with the address of the failing instruction; then `steps: <count>`; then `stack:` followed by a space and each word from bottom to top; then `memory:` followed by ` <addr>:<value>` (value in decimal) for each nonzero memory word in address order.

## The change

1. **Words become signed 64-bit integers**, everywhere: the stack, memory, operands, constants and arithmetic, which now wraps modulo 2^64. A decimal literal may be any value from -9223372036854775808 to 9223372036854775807; a hex literal may be up to `0xFFFFFFFFFFFFFFFF` and is read as a 64-bit two's complement word. Shift counts are `a & 63`. `printx` prints 16 hex digits.
2. **New instructions**, each popping 2 (or 1 for `printu`):

   | Instruction | Effect |
   |---|---|
   | `divu`, `modu` | quotient and remainder of `b` by `a`, both read as unsigned 64-bit numbers; the result's bit pattern is pushed |
   | `printu` | pop `a`, print it as an unsigned 64-bit number in decimal |
   | `addv`, `subv`, `mulv` | `b + a`, `b - a`, `b * a` like `add`, `sub`, `mul`, but fail with a new error when the exact result is not a signed 64-bit integer |

3. **New errors.** `divu` and `modu` fail with `division by zero` (check 3) when `a` is 0. `addv`, `subv` and `mulv` fail with `overflow`, a new check 9 after every other check.

## Examples

### Example 1

Input:
```
.const BIG 4000000000
push BIG
dup
mul
print
push 0x8000000000000000
printx
```

Output:
```
-2446744073709551616
8000000000000000
steps: 6
stack:
memory:
```

### Example 2

Input:
```
.data 3 -1 7
ld 3
ld 4
divu
printu
ld 3
printu
push 3037000500
dup
mulv
```

Output:
```
2635249153387078802
18446744073709551615
error: overflow at 8
steps: 8
stack: 3037000500 3037000500
memory: 3:-1 4:7
```

### Example 3

Input:
```
start: push 1
  push 40 ; shift distance
  shl
  call twice
  print
  halt
twice: dup
  add
  ret
  push 0x100000000 x
```

Output:
```
asm error at line 10: too many operands
```
