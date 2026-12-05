# Bit-exact PRNG toolkit

Drive a xoshiro256** generator seeded by SplitMix64, hash text with 64-bit FNV-1a, draw unbiased integers in a range with Lemire's method and shuffle lists with Fisher–Yates, all bit for bit as specified below.

Library random number generators, hash functions and big-integer types are not allowed (such as Python's `random` and `hashlib`, Go's `math/rand` and `hash/fnv`, Rust crates, or C++'s `<random>`): implement the algorithms below. Native 128-bit integer types (`u128` in Rust, `unsigned __int128` in C and C++), Go's `math/bits` and JavaScript's built-in `BigInt` are allowed.

## Arithmetic

All values are 64-bit words. Unless a step says otherwise, words are unsigned (0 to 2^64 − 1), `+` and `*` wrap modulo 2^64, `>>` is a logical shift (zeros enter from the top), `<<` drops bits shifted out of the top, `xor` and `and` are bitwise, and `rotl(x, k) = (x << k) xor (x >> (64 − k))` for 1 ≤ k ≤ 63.

## The generator

The state is four words `s0, s1, s2, s3`.

```
seed(x):                       # x is a word
  repeat 4 times, filling s0, s1, s2, s3 in that order:
    x = x + 0x9E3779B97F4A7C15
    z = x
    z = (z xor (z >> 30)) * 0xBF58476D1CE4E5B9
    z = (z xor (z >> 27)) * 0x94D049BB133111EB
    next state word = z xor (z >> 31)

next():
  result = rotl(s1 * 5, 7) * 9
  t = s1 << 17
  s2 = s2 xor s0
  s3 = s3 xor s1
  s1 = s1 xor s2
  s0 = s0 xor s3
  s2 = s2 xor t
  s3 = rotl(s3, 45)
  return result

jump():
  a0 = a1 = a2 = a3 = 0
  for J in 0x180EC6D33CFD0ABA, 0xD5A61266F0C9392C, 0xA9582618E03FC9AA, 0x39ABDC4529B1661C:
    for b = 0 to 63:
      if bit b of J is 1 (bit 0 is the least significant):
        a0 = a0 xor s0;  a1 = a1 xor s1;  a2 = a2 xor s2;  a3 = a3 xor s3
      next()                   # its result is discarded
  s0, s1, s2, s3 = a0, a1, a2, a3
```

## Hashing

`fnv(text)` is FNV-1a over the bytes of the text's UTF-8 encoding:

```
h = 0xCBF29CE484222325
for each byte c of the text, in order:
  h = (h xor c) * 0x00000100000001B3
return h
```

## Ranges

`range(lo, hi)` takes signed integers with −2^63 ≤ lo ≤ hi ≤ 2^63 − 1 and returns a signed integer in `[lo, hi]`. A signed integer `v` and the word `v mod 2^64` stand for each other (two's complement). Write `mul(x, y)` for the exact 128-bit product of words `x` and `y`, `high(m)` for its upper 64 bits and `low(m)` for its lower 64 bits.

```
span = (hi − lo + 1) mod 2^64          # as a word; 0 means the full 2^64 range
if span == 0: return next(), read as signed
m = mul(next(), span)
if low(m) < span:                      # unsigned comparison
  t = (2^64 − span) mod span           # unsigned remainder
  while low(m) < t:                    # unsigned comparison
    m = mul(next(), span)
return (lo + high(m)) mod 2^64, read as signed
```

## Input

- Line 1: the seed, a decimal integer from 0 to 2^64 − 1 (18446744073709551615). The generator starts as `seed(seed)`.
- Line 2: `n`, the number of commands, 1 ≤ n ≤ 400.
- Then `n` commands, one per line. The input is UTF-8, split into lines at line feeds (U+000A) only.

## Commands

- **`next k`** (1 ≤ k ≤ 100): call `next()` `k` times and print the results on one line, separated by single spaces, each as a signed decimal integer (the word read in two's complement).
- **`hash T`**: print `fnv(T)` as an unsigned decimal integer. `T` is everything after `hash` and one space up to the line feed: it may be empty and may contain spaces, tabs, carriage returns, U+0000 and any other code point except U+000A. The generator is not used.
- **`reseed T`**: with `T` as for `hash`, set the state to `seed(fnv(T))`. Prints nothing.
- **`jump`**: call `jump()`. Prints nothing.
- **`range lo hi`**: print `range(lo, hi)` in decimal.
- **`shuffle k`** (1 ≤ k ≤ 30000): start from the list `0, 1, …, k − 1`; for `i` from `k − 1` down to 1, let `j = range(0, i)` and swap the elements at positions `i` and `j` (from 0). Print the list on one line, separated by single spaces.

The shuffles of one input hold at most 200000 elements in total.

## Output

The lines printed by the commands, in order.

## Examples

### Example 1

Input:
```
0
5
next 3
range 1 6
range 1 6
range -9223372036854775808 9223372036854775807
shuffle 10
```

Output:
```
-7355399402456485196 -4652746763540216534 1900383378846508768
3
5
-4640532413560118
2 3 1 8 5 0 7 6 9 4
```

### Example 2

Input:
```
18446744073709551615
6
hash 
hash a
hash héllo wörld
hash 😀
reseed a
next 2
```

Output:
```
14695981039346656037
12638187200555641996
1261653000850579490
18374412943757542024
3404488847138682350 3527465782193883825
```

### Example 3

Input:
```
12345
7
jump
next 1
range -5 -1
range 9223372036854775806 9223372036854775807
range -9223372036854775808 -9223372036854775807
range 0 9223372036854775807
range -1 9223372036854775807
```

Output:
```
4527653816107373798
-4
9223372036854775806
-9223372036854775807
2263576816697158031
8643754143287246255
```
