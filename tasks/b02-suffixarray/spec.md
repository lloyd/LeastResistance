# Suffix array and LCP array

Build the suffix array of a string and its longest-common-prefix array, and count the string's distinct substrings.

The suffix of `s` at position `i` is `s[i..n-1]`. Suffixes are compared lexicographically by byte value; a suffix that is a proper prefix of another is smaller.

- The **suffix array** `sa` lists the positions `0..n-1` so that the suffixes at `sa[0], sa[1], ..., sa[n-1]` are in increasing order.
- The **LCP array** `lcp` has `lcp[0] = 0` and, for `1 ≤ i < n`, `lcp[i]` is the length of the longest common prefix of the suffixes at `sa[i-1]` and `sa[i]`.
- The number of **distinct substrings** (non-empty) of `s` is `n(n+1)/2` minus the sum of `lcp`.

Inputs include long strings with very long repeats, such as `aaa...a` with n = 200000, so sorting the suffixes by direct comparison is too slow in most languages and risky in all; an `O(n log^2 n)` or faster construction is the intended one. Library suffix arrays and suffix structures (such as Go's `index/suffixarray`) are not allowed.

## Input

- Line 1: `n`, 1 ≤ n ≤ 200000.
- Line 2: the string `s` of `n` lowercase letters `a` to `z`.

## Output

- Line 1: the number of distinct substrings of `s`.
- Line 2: `sa[0] ... sa[n-1]`, separated by single spaces.
- Line 3: `lcp[0] ... lcp[n-1]`, separated by single spaces.

## Examples

### Example 1

Input:
```
6
banana
```

Output:
```
15
5 3 1 0 4 2
0 1 3 0 0 2
```

### Example 2

Input:
```
4
aaaa
```

Output:
```
4
3 2 1 0
0 1 2 3
```

### Example 3

Input:
```
11
mississippi
```

Output:
```
53
10 7 4 1 0 9 8 6 3 5 2
0 1 1 4 0 0 1 0 2 1 3
```
