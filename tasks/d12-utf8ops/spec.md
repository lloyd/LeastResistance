# UTF-8 text operations

Apply text operations to lines of UTF-8 text. Every operation works on Unicode code points, never on bytes, UTF-16 code units or grapheme clusters, except where it says bytes.

Unicode and text-segmentation libraries beyond the language's standard library are not allowed.

## Input

The input is UTF-8 and always valid UTF-8. It is split into lines at the byte `0x0A` (line feed, U+000A) and nowhere else: carriage return (U+000D), vertical tab, form feed, U+001C to U+001E, U+0085, U+2028, U+2029 and every other code point, U+0000 included, are ordinary characters inside a line. In particular a line may end with a carriage return just before its line feed, and that carriage return belongs to the text.

- Line 1: `n`, the number of commands, 1 ≤ n ≤ 5000.
- Then `n` command lines. A command line is a head, one TAB character (U+0009), and a text: the head is everything before the first TAB, the text everything after it (possibly empty, possibly containing further TABs). The head is an operation name, followed for some operations by integer arguments, separated by single spaces.

Texts may hold any code point except U+000A, including U+0000, combining marks, characters outside the Basic Multilingual Plane, U+FEFF and noncharacters. A command line is at most 600,000 bytes, and the input at most 4 MB.

## Operations

Below, the text is a sequence of code points `t[0], t[1], …, t[L−1]` of length `L`. Each command prints exactly one line: the result followed by a line feed. Results that are texts are printed as UTF-8, byte for byte, with every code point, U+0000 and U+000D included, written out as it is.

- **`len`**: three integers separated by single spaces: the number of bytes of the text in UTF-8, the number of code points `L`, and the number of UTF-16 code units (code points above U+FFFF count 2, the rest 1).
- **`rev`**: the code points in reverse order. Combining marks are code points like any other and are not kept with their base character.
- **`upper`**: the text with each of the 26 ASCII letters `a` to `z` replaced by `A` to `Z`. Every other code point is unchanged: `ß`, `é`, `ı`, `ſ` and every other non-ASCII character stay as they are.
- **`lower`**: the text with `A` to `Z` replaced by `a` to `z`, every other code point unchanged (so `Ä`, `Σ`, `İ` and the Kelvin sign U+212A stay as they are).
- **`sub i k`**: the code points `t[i]` to `t[i+k−1]`, cut short at the end of the text (empty when `i ≥ L` or `k = 0`). 0 ≤ i, k ≤ 10^6.
- **`trunc b`**: the longest prefix of the text whose UTF-8 encoding is at most `b` bytes. It never splits a code point: a code point that does not fit entirely is dropped with everything after it. 0 ≤ b ≤ 10^7.
- **`at i`**: `U+` followed by the code point `t[i]` in uppercase hexadecimal, padded with leading zeros to at least 4 digits (`U+0041`, `U+1F600`, `U+10FFFF`); or `none` if `i ≥ L`. 0 ≤ i ≤ 10^6.
- **`pad w`**: the text preceded by `w − L` full stops (`.`), or the text unchanged if `L ≥ w`. 0 ≤ w ≤ 10^6.
- **`find`**: the text holds a needle, a TAB and a haystack: the needle is everything before the first TAB of the text and the haystack everything after it. The needle is not empty and holds no TAB; the haystack holds no TAB. Print the code point index (from 0) in the haystack at which the needle first occurs as a contiguous run of code points, or `-1` if it does not occur. The needle is literal text: characters such as `%`, `.`, `(`, `[` and `*` have no special meaning.

## Output

One line per command, in order, as described above. A result may be empty, which prints an empty line.

## Examples

### Example 1

Input:
```
6
len	naïve café
rev	naïve café
upper	naïve café
sub 2 4	naïve café
at 2	naïve café
at 10	naïve café
```

Output:
```
12 10 10
éfac evïan
NAïVE CAFé
ïve 
U+00EF
none
```

### Example 2

Input:
```
8
len	Straße 😀!
lower	Straße ÄÖÜ KELVIN K
upper	Straße ſ ı
rev	ab😀cd
trunc 3	€uro
trunc 2	€uro
pad 8	😀😀
len	😀😀
```

Output:
```
13 9 10
straße ÄÖÜ kelvin K
STRAßE ſ ı
dc😀ba
€

......😀😀
8 2 4
```

### Example 3

Input:
```
9
find	%d	sum 100%d% of 100%
find	😀b	a😀a😀b
find	x	abc
sub 1 2	𝐀𝐁𝐂
len	é́
rev	AéB
pad 3	longer
upper	
len	
```

Output:
```
7
3
-1
𝐁𝐂
5 3 3
B́eA
longer

0 0 0
```
