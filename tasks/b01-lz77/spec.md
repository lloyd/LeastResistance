# LZ77 compression

Compress a text into LZ77 triples, or decompress a list of triples back into text. The match search is fully specified, so the token list is unique; follow it exactly.

Compression libraries (such as Python's `zlib` or Go's `compress/flate`) are not allowed.

## Tokens

A token is a triple `(offset, length, c)`: copy `length` characters starting `offset` characters back from the end of the output produced so far, one character at a time, then append the character `c`. A copy may overlap the characters it is producing: with output `ab`, the token `(2, 5, c)` appends `ababa` and then `c`, giving `abababac`. A token with `length = 0` has `offset = 0` and appends only `c`.

## Compression

The input gives the text `s` of length `n` (indexed from 0), the window size `W` and the maximum match length `M`. Start at `i = 0` and repeat while `i < n`:

1. Let `cap = min(M, n - 1 - i)`, so that a match always leaves at least one character for `c`.
2. A match of length `L` at position `j` means `max(0, i - W) ≤ j ≤ i - 1`, `0 ≤ L ≤ cap`, and `s[j + t] = s[i + t]` for every `0 ≤ t < L`. Note that `j + L` may exceed `i`: the match may run into the text being encoded.
3. Find the greatest `L` for which a match exists. If `L > 0`, choose the greatest `j` (the nearest position) among the matches of that length and emit `(i - j, L, s[i + L])`. If `L = 0`, emit `(0, 0, s[i])`.
4. Advance `i` by `L + 1`.

## Input

Line 1 is `compress W M` or `decompress`.

For `compress W M`, with 1 ≤ W ≤ 4096 and 1 ≤ M ≤ 255:
- Line 2: the text `s`, 1 to 50000 lowercase letters `a` to `z`.

For `decompress`:
- Line 2: `k`, the number of tokens, 1 ≤ k ≤ 50000.
- Then `k` lines `offset length c`, with 0 ≤ length ≤ 255, `offset = 0` when `length = 0`, 1 ≤ offset ≤ (output length so far) when `length > 0`, and `c` a lowercase letter. The tokens need not come from the compressor above, and the decompressed text has at most 1000000 characters.

## Output

For `compress`:
- Line 1: the number of tokens `k`.
- Then `k` lines `offset length c`, one per token in order.

For `decompress`: one line, the decompressed text.

## Examples

### Example 1

Input:
```
compress 6 4
aacaacabcabaaac
```

Output:
```
5
0 0 a
1 1 c
3 4 b
3 3 a
1 2 c
```

### Example 2

Input:
```
compress 16 255
abababababa
```

Output:
```
3
0 0 a
0 0 b
2 8 a
```

### Example 3

Input:
```
decompress
3
0 0 a
1 5 b
3 4 c
```

Output:
```
aaaaaabaabac
```
