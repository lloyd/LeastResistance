# Huffman coding

Encode a text with a Huffman code, or decode a bit string given the symbol frequencies. The tree is built by a fully specified rule, so the code table is unique; follow it exactly.

Compression libraries (such as Python's `zlib` or Go's `compress/flate`) are not allowed.

## The code

The symbols are the distinct bytes of the text, each with its frequency (number of occurrences). Let `m` be the number of distinct symbols.

- Every node has a weight and an id. The leaves are the symbols; sorted by byte value ascending, they get ids `0, 1, ..., m-1`, and a leaf's weight is its frequency.
- Node `p` is **smaller** than node `q` if `p`'s weight is less than `q`'s, or the weights are equal and `p`'s id is less than `q`'s.
- Start with the set of all leaves. While the set holds more than one node: remove the smallest node `x`, then remove the smallest remaining node `y`, and add a new internal node with left child `x`, right child `y`, weight `weight(x) + weight(y)`, and the next unused id (`m` for the first internal node, then `m + 1`, and so on).
- A symbol's code is the path from the root to its leaf: `0` for each step to a left child, `1` for each step to a right child.
- If `m = 1`, the single symbol's code is `0`.

The **encoding** of a text is the concatenation of its symbols' codes, in text order. A bit string is written in **hex** by appending `0` bits until its length is a multiple of 8, splitting it into bytes (the first bit is the most significant bit of the first byte) and writing each byte as two lowercase hex digits.

## Input

Line 1 is `encode` or `decode`.

For `encode`:
- Line 2: the text, 1 to 500000 bytes, each a printable ASCII character (byte values 32 to 126, so it may contain, start or end with spaces).

For `decode`:
- Line 2: `m`, 1 ≤ m ≤ 95.
- Then `m` lines `b f`: a byte value `b` (32 ≤ b ≤ 126) and its frequency `f` ≥ 1, in strictly increasing order of `b`.
- Next line: `L`, the number of bits, 1 ≤ L ≤ 4000000.
- Last line: the bit string in hex, as defined above.

The bit string is the encoding of a text whose symbol frequencies are exactly the given ones; the frequencies sum to at most 500000.

## Output

For `encode`:
- Line 1: `m`.
- Then `m` lines `b f c`, in increasing order of byte value: the byte value, its frequency, and its code as a string of `0` and `1` characters.
- Next line: the number of bits in the encoding.
- Last line: the encoding in hex.

For `decode`: one line, the decoded text.

## Examples

### Example 1

Input:
```
encode
abracadabra
```

Output:
```
5
97 5 0
98 2 110
99 1 100
100 1 101
114 2 111
23
6e8adc
```

### Example 2

Input:
```
encode
aaaa
```

Output:
```
1
97 4 0
4
00
```

### Example 3

Input:
```
decode
5
97 5
98 2
99 1
100 1
114 2
23
6e8adc
```

Output:
```
abracadabra
```
