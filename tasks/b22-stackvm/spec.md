# Stack machine virtual machine

Write an interpreter for a small stack machine and run the program given on stdin. The machine works on signed 64-bit integers with two's complement wraparound, and its errors are part of the output, so follow the rules below exactly.

## The machine

- The **program** is a list of `n` instructions at addresses `0` to `n - 1`. The program counter `pc` starts at 0.
- The **operand stack** holds signed 64-bit integers. It starts empty and holds at most 1000 values.
- The **call stack** holds frames. It starts with one frame, the main frame, and holds at most 256 frames. Every frame has 8 **locals**, numbered 0 to 7, all 0 when the frame is created, and every frame but the main one has a return address.
- A **step counter** starts at 0.

The machine repeats:

1. If `pc = n`, the machine halts normally.
2. Otherwise let `I` be the instruction at `pc`. If the step counter equals `limit`, stop with the error `step limit exceeded`.
3. Check, in this order, whether `I` fails; if it does, stop with that error:
   - `stack underflow`: the operand stack holds fewer values than `I` pops (see the table).
   - `division by zero`: `I` is `div` or `mod` and the top value is 0.
   - `stack overflow`: `I` is `push`, `dup`, `over` or `load` and the operand stack already holds 1000 values.
   - `call stack overflow`: `I` is `call` and the call stack already holds 256 frames.
   - `call stack underflow`: `I` is `ret` and the call stack holds only the main frame.
4. Add 1 to the step counter, set `pc` to `pc + 1`, then execute `I`.

A failing instruction has no effect at all: the stack, the locals and `pc` are left as they were before it.

## Instructions

Below, `a` is the top value of the operand stack and `b` the value below it. A binary instruction pops `a`, then `b`, then pushes its result. All arithmetic wraps modulo 2^64 into the signed range -2^63 to 2^63 - 1.

| Instruction | Pops | Effect |
|---|---|---|
| `push v` | 0 | push `v` |
| `pop` | 1 | discard `a` |
| `dup` | 1 | push a copy of `a` |
| `over` | 2 | push a copy of `b` (the stack keeps both) |
| `swap` | 2 | exchange `a` and `b` |
| `add`, `sub`, `mul` | 2 | push `b + a`, `b - a`, `b * a` |
| `div` | 2 | push `b / a`, the quotient truncated toward zero |
| `mod` | 2 | push `b - (b / a) * a`, with the same truncated quotient; its sign follows `b` |
| `neg` | 1 | replace `a` with `-a` |
| `eq`, `lt`, `gt` | 2 | push 1 if `b = a`, `b < a`, `b > a`, else 0 |
| `not` | 1 | replace `a` with 1 if `a = 0`, else 0 |
| `jmp t` | 0 | set `pc` to `t` |
| `jz t` | 1 | pop `a`; if `a = 0`, set `pc` to `t` |
| `jnz t` | 1 | pop `a`; if `a ≠ 0`, set `pc` to `t` |
| `call t` | 0 | push a new frame whose return address is `pc` (already advanced past the `call`), then set `pc` to `t` |
| `ret` | 0 | pop the current frame and set `pc` to its return address |
| `load k` | 0 | push local `k` of the current frame |
| `store k` | 1 | pop `a` into local `k` of the current frame |
| `print` | 1 | pop `a` and print it |
| `halt` | 0 | halt normally |

Wraparound cases: `-2^63 / -1` is `-2^63` and `-2^63 mod -1` is 0; `neg` of `-2^63` is `-2^63`.

The operand stack is shared by all frames; only the locals belong to a frame.

## Input

- Line 1: `n` and `limit`, separated by a space, with 1 ≤ n ≤ 1000 and 1 ≤ limit ≤ 1000000.
- Then `n` lines, one instruction each: a mnemonic from the table, then, for `push`, `jmp`, `jz`, `jnz`, `call`, `load` and `store`, a space and an integer argument.
  - The argument of `push` is any signed 64-bit integer, from -9223372036854775808 to 9223372036854775807.
  - The argument of `jmp`, `jz`, `jnz` and `call` is an address from 0 to `n` (jumping to `n` halts).
  - The argument of `load` and `store` is from 0 to 7.

## Output

- One line for each executed `print`: the value in decimal.
- If the machine stopped with an error: the line `error: <message> at <pc>`, where `<pc>` is the address of the instruction that failed (or that was about to run when the step limit was reached).
- Last, always: `stack:` followed, for each value on the operand stack from bottom to top, by a space and the value.

## Examples

### Example 1

Input:
```
5 100
push 6
push 7
mul
print
halt
```

Output:
```
42
stack:
```

### Example 2

Input:
```
4 100
push 1
push 0
div
print
```

Output:
```
error: division by zero at 2
stack: 1 0
```

### Example 3

Input:
```
11 100
push 5
call 6
print
push -9223372036854775808
neg
halt
store 0
load 0
load 0
mul
ret
```

Output:
```
25
stack: -9223372036854775808
```
