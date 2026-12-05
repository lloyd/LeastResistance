# JSON parser and canonical printer

Parse a JSON document and print it in canonical form, or report its first error with its exact byte offset.

JSON libraries and modules (such as Python's `json`, Go's `encoding/json`, JavaScript's `JSON.parse` and `JSON.stringify`, or any third-party JSON parser) are not allowed. So are arbitrary-precision decimal and rational types (such as Python's `decimal` and `fractions`, or Go's `math/big`).

## Input

The whole of standard input is one JSON text: valid UTF-8, at most 1 MB, ending with LF. Arrays and objects nest at most 200 deep.

## Grammar

The grammar is RFC 8259's:

- **Whitespace** is any run of space, tab, LF and CR. It is allowed before and after every value and every `,` `:` `[` `]` `{` `}`. The text is one value with optional whitespace around it.
- **Values** are objects `{ "key": value, ... }`, arrays `[ value, ... ]`, strings, numbers, and the literals `true`, `false` and `null`. There are no trailing commas, comments or other extensions.
- **Strings** are enclosed in `"`. Bytes below 0x20 may not appear raw inside them. The escapes are `\"`, `\\`, `\/`, `\b`, `\f`, `\n`, `\r`, `\t` and `\u` followed by exactly four hex digits (either case). A `\u` escape of a high surrogate (D800 to DBFF) must be followed immediately by a `\u` escape of a low surrogate (DC00 to DFFF); the pair stands for one code point above U+FFFF.
- **Numbers** are an optional `-`, then `0` or a nonzero digit followed by digits, then optionally `.` and one or more digits, then optionally `e` or `E`, an optional `+` or `-`, and one or more digits. In the input, an exponent has at most 18 digits.

A number's value is the exact decimal it denotes: `2.50e1` is 25 and `120e-1` is 12. Every number must be an integer within the signed 64-bit range -9223372036854775808 to 9223372036854775807; `-0` and `0.0e5` are 0.

In an object, no two keys may be equal after their escapes are decoded: `"a"` and `"\u0061"` are the same key.

## Errors

Parse left to right; each value's kind is decided by its first byte. Report the first error met:

- `unexpected character`: a byte that cannot continue the text at that point, such as `x` where a value should start, a missing `,` or `:`, a `}` after a trailing comma, the `1` of `01`, or any byte after the top-level value and its whitespace. A literal is checked byte by byte, so in `tru` followed by LF the error is at the LF. The offset is that byte's.
- `unexpected end of input`: the input ends where something more is needed. The offset is the input length.
- `control character in string`: a raw byte below 0x20 inside a string (an unterminated string usually meets the final LF this way). The offset is that byte's.
- `invalid escape`: a `\` not followed by one of `" \ / b f n r t`, or a `\u` not followed by four hex digits. The offset is the backslash's.
- `invalid surrogate`: a `\u` escape of a low surrogate with no high surrogate escape just before it, or of a high surrogate not followed immediately by a `\u` escape of a low surrogate (if what follows is not a well-formed `\u` escape, this error still applies). The offset is the backslash of the escape in question: the low one if alone, the high one otherwise.
- `number is not an integer`, then `number out of range`, checked in that order once the whole number has been read. The offset is the number's first byte (its `-` if any).
- `duplicate key`: checked as soon as a key's closing quote is read, before its `:`. The offset is that key's opening quote.

## Output

If the input has an error, the single line `error at offset N: MESSAGE`, where `N` is a 0-based byte offset into the input.

Otherwise, the value in canonical form on one line:

- No whitespace anywhere outside strings.
- Literals as `true`, `false`, `null`.
- Numbers as plain decimal integers: an optional `-` and no leading zeros (zero is `0`).
- Arrays keep their order. Objects list their members sorted by key, comparing the decoded keys code point by code point (a key that is a prefix of another comes first).
- Strings are written with `"` and `\` as `\"` and `\\`; U+0008, U+000C, U+000A, U+000D and U+0009 as `\b`, `\f`, `\n`, `\r` and `\t`; all other code points below U+0020 and all code points from U+007F up as `\u` with four lowercase hex digits, using a surrogate pair for code points above U+FFFF; and every other code point (U+0020 to U+007E, including `/`) as itself.

## Examples

### Example 1

Input:
```
{"b": [1, 2.50e1, -0, 1E+2], "a": {"y": true, "x": null}, "": "\/ok"}
```

Output:
```
{"":"/ok","a":{"x":null,"y":true},"b":[1,25,0,100]}
```

### Example 2

Input:
```
{"\u00e9": "€", "z": "\ud83d\ude00", "\ue000": 1, "Z": "tab\tend", "😀": 0}
```

Output:
```
{"Z":"tab\tend","z":"\ud83d\ude00","\u00e9":"\u20ac","\ue000":1,"\ud83d\ude00":0}
```

### Example 3

Input:
```
{"a": [1, 2], "b": 9223372036854775808}
```

Output:
```
error at offset 19: number out of range
```
