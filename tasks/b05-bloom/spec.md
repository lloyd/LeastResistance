# Bloom filter

Implement a Bloom filter over words, with its `k` bit positions derived by double hashing, and drive it with a script of operations. The bit array is checked, so follow the hashing rules exactly.

Library hash functions and Bloom filters are not allowed (such as Go's `hash/fnv`, Python's `hash` or `hashlib`, or `std::hash`): compute the hashes below yourself.

## Hashing

All arithmetic is on unsigned 64-bit integers: `>>` is a logical shift, and `+` and `*` wrap modulo 2^64.

`fnv1a(w)` is the 64-bit FNV-1a hash of the bytes of the word `w`:

```
fnv1a(w):
  h = 0xCBF29CE484222325
  for each byte b of w, in order:
    h = ((h xor b) * 0x00000100000001B3) mod 2^64
  return h
```

`mix64(x)` is:

```
mix64(x):
  z = (x + 0x9E3779B97F4A7C15) mod 2^64
  z = ((z xor (z >> 30)) * 0xBF58476D1CE4E5B9) mod 2^64
  z = ((z xor (z >> 27)) * 0x94D049BB133111EB) mod 2^64
  return z xor (z >> 31)
```

The positions of word `w` in a filter of `m` bits with `k` hash functions are `g(0), g(1), ..., g(k-1)`, where `h1 = fnv1a(w)`, `h2 = mix64(h1) or 1` (bitwise or), and

```
g(i) = ((h1 + i * h2) mod 2^64) mod m
```

The remainder is taken of the full unsigned 64-bit value. Positions may repeat.

## The filter

The filter is an array of `m` bits, numbered 0 to `m - 1`, all initially 0.

- **`add w`:** for `i` from 0 to `k - 1`, set bit `g(i)`. Print how many bits changed from 0 to 1 (a position repeated within one word counts once).
- **`query w`:** print `maybe` if all of the word's `k` bits are 1, otherwise `no`.
- **`count`:** print the number of bits that are 1.
- **`dump`:** print the bit array as `ceil(m / 8)` bytes in lowercase hexadecimal, two digits per byte, byte 0 first, with no separators. Bit `j` is in byte `j div 8`, with value `2^(j mod 8)` in that byte; the unused high bits of the last byte are 0.

## Input

- Line 1: `m`, `k` and `q`, separated by spaces; 1 ≤ m ≤ 2^20, 1 ≤ k ≤ 20, 1 ≤ q ≤ 200000.
- Then `q` lines, one operation each, as above.

Words are 1 to 20 characters from `a` to `z` and `0` to `9`. The dump operations print at most 2000000 bits in total.

## Output

One line for each operation.

## Examples

### Example 1

Input:
```
16 2 5
add cat
dump
query cat
query dog
count
```

Output:
```
2
8040
maybe
no
2
```

### Example 2

Input:
```
13 3 6
add a
add b
add a
query c
dump
count
```

Output:
```
2
2
0
no
021c
4
```

### Example 3

Input:
```
64 3 7
add hello
add world
query hello
query word
query worlds
dump
count
```

Output:
```
3
2
maybe
no
no
0038000001000800
5
```
