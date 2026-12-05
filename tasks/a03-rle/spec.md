# Run-length encoding and decoding

Encode strings with run-length encoding and decode encoded strings back.

## Input

- Line 1: `q`, the number of operations, 1 ≤ q ≤ 1000.
- Then `q` lines, each one of:
  - `E s`: encode `s`, a string of 1 to 1000 ASCII letters (`A`-`Z`, `a`-`z`).
  - `D t`: decode `t`, a valid encoding.

Encoding replaces each maximal run of one letter with the run's length in decimal, then the letter: `aaab` encodes as `3a1b`. Letters are case-sensitive.

A valid encoding is one or more groups, each a positive decimal count with no leading zeros followed by one letter. Neighbouring groups may repeat a letter, so `2a3a` is valid and decodes to `aaaaa`. A decoded string is at most 100000 letters long.

## Output

One line per operation: the encoded or decoded string.

## Examples

### Example 1

Input:
```
2
E aaab
D 3a1b
```

Output:
```
3a1b
aaab
```

### Example 2

Input:
```
3
E aAaa
D 2a3a
D 12Z
```

Output:
```
1a1A2a
aaaaa
ZZZZZZZZZZZZ
```

### Example 3

Input:
```
1
E x
```

Output:
```
1x
```
