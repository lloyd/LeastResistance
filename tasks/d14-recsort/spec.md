# Stable multi-key record sort

Sort records by a list of keys. Records that compare equal under every key keep their input order (the sort is stable). Every comparison is defined exactly below; none of them is locale-aware.

## Input

- Line 1: `n`, the number of records, 1 ≤ n ≤ 30000.
- Line 2: the key list: 1 to 4 keys separated by commas, most significant first. A key is a column number (from 1), a type letter, and optionally `-` for descending order: `2n-` sorts by column 2 as integers, largest first.
- Then `n` record lines, each holding the same number `m` (1 ≤ m ≤ 6) of fields separated by `|`.

The input is UTF-8. Lines are separated by line feeds; fields never contain `|`, a carriage return, a line feed or U+0000, and may be empty (a record with one empty field is an empty line).

## Key types

To compare two records by a key, compare their fields in the key's column:

- **`s`**: bytewise: the UTF-8 encodings are compared byte by byte as unsigned values, and a proper prefix sorts before the longer string. (This is the same as comparing code point by code point. It is not UTF-16 order: U+1F600 sorts after U+FF5E.)
- **`i`**: like `s`, after replacing each of `A` to `Z` by `a` to `z` in both fields. No other character changes: `É`, `ß` and the Kelvin sign U+212A compare by their own bytes.
- **`n`**: the fields are decimal integers (an optional `-` and digits, no leading zeros) from −2^63 to 2^63 − 1, compared by exact value: `9007199254740993` is greater than `9007199254740992`.
- **`f`**: the fields are decimal numbers matching `[+-]?([0-9]+(\.[0-9]*)?|\.[0-9]+)([eE][+-]?[0-9]+)?`, and records compare by the binary64 doubles the fields round to: the double nearest the exact decimal value, ties to even, overflowing to infinity of the same sign and underflowing to a zero of the same sign. So `100`, `1e2` and `100.0` are equal, `-0` equals `0`, `9007199254740993` equals `9007199254740992` (both round to 2^53), and `1e400` is +infinity, greater than every finite value.
- **`l`**: the number of Unicode code points in the field, compared as integers (`é` written as `e` plus U+0301 has length 2; `😀` has length 1).

A key ending in `-` reverses its order. Two records are ordered by the first key under which they differ; if they are equal under every key, the one that came first in the input comes first.

`n` keys only name columns that hold integers as described, and `f` keys only columns that hold numbers as described.

## Output

The `n` record lines in sorted order, each exactly as it appeared in the input.

## Examples

### Example 1

Input:
```
6
2n,1s
pear|10
apple|9
Fig|10
fig|-3
apple|10
Apple|9
```

Output:
```
fig|-3
Apple|9
apple|9
Fig|10
apple|10
pear|10
```

### Example 2

Input:
```
7
1i-,2l
b|ééé
B|xy
a|😀
A|ab
b|z
a|é
ß|1
```

Output:
```
ß|1
b|z
B|xy
b|ééé
a|😀
A|ab
a|é
```

### Example 3

Input:
```
7
2f,3n-
r1|1e2|9223372036854775807
r2|100|9223372036854775806
r3|-0|-9223372036854775808
r4|0.0|-9223372036854775808
r5|9007199254740993|1
r6|9007199254740992|2
r7|-1e400|0
```

Output:
```
r7|-1e400|0
r3|-0|-9223372036854775808
r4|0.0|-9223372036854775808
r1|1e2|9223372036854775807
r2|100|9223372036854775806
r6|9007199254740992|2
r5|9007199254740993|1
```
