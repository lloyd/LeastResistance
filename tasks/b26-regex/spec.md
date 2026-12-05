# Regular expression matching by NFA simulation

Write a regular expression matcher and answer a list of queries, each a pattern and a string: find the leftmost-longest substring of the string that the pattern matches.

Regular expression libraries and built-in pattern matchers (such as Python's `re`, Go's `regexp`, Rust's `regex`, `std::regex`, POSIX `regcomp`, JavaScript's `RegExp` and regex literals, and Lua patterns in `string.find`, `string.match`, `string.gmatch` and `string.gsub`) are not allowed.

Some patterns make a backtracking matcher take exponential time, such as `(a*)*b` against a long run of `a`. Compile each pattern to a nondeterministic finite automaton (for example by Thompson's construction) and simulate it on sets of states.

## Patterns

Patterns are built from these elements, listed from the tightest binding to the loosest:

- **Atoms:**
  - a lowercase letter `a` to `z`, which matches itself;
  - `.`, which matches any one letter;
  - a class `[...]`: one or more items, each a letter `x` or a range `x-y` with `x ≤ y`, matching any one letter that is an item or lies in a range (inclusive). If the first character after `[` is `^`, the class matches any one letter that the rest of the class does not match. The characters `]`, `^` and `-` never appear as items.
  - a group `(r)`, where `r` is any pattern, possibly empty: `()` matches the empty string.
- **Quantifiers**, written after an atom: `*` (zero or more), `+` (one or more), `?` (zero or one). An atom has at most one quantifier.
- **Concatenation:** a sequence of zero or more quantified atoms, matching each in turn.
- **Alternation:** `r|s`, matching what `r` or `s` matches. Either side may be empty, matching the empty string: `a|` matches `a` or the empty string.

Every pattern is well formed by this grammar:

```
pattern := branch ('|' branch)*
branch  := piece*
piece   := atom ('*' | '+' | '?')?
atom    := letter | '.' | '[' '^'? item+ ']' | '(' pattern ')'
item    := letter | letter '-' letter
```

## Matching

For a pattern `p` and a string `s` of length `n`, a match is a pair `(i, j)` with `0 ≤ i ≤ j ≤ n` such that `p` matches the substring `s[i..j)` (from position `i` included to `j` excluded) as a whole. The answer is the match with the smallest `i`, and among those, the largest `j`. Empty matches count: `x*` matches `(0, 0)` in `abc`.

## Input

- Line 1: `q`, the number of queries, 1 ≤ q ≤ 200.
- Then two lines per query: the pattern, then the string.
  - A pattern has 1 to 100 characters, and its groups are nested at most 10 deep.
  - A string has 0 to 300 lowercase letters. An empty string is an empty line.

## Output

One line per query: `i j` for the leftmost-longest match, or `none` if there is no match.

## Examples

### Example 1

Input:
```
3
ab*c
xxabbbcabc
a|b
zzz
x*
abc
```

Output:
```
2 7
none
0 0
```

### Example 2

Input:
```
3
(a|ab)(c|bcd)
abcd
[^a-c]+
abcxyzab
a.c
acabc
```

Output:
```
0 4
3 6
2 5
```

### Example 3

Input:
```
4
(a*)*b
aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
(a*)*b
aaaaaaaaaaab
()

a|
ba
```

Output:
```
none
0 12
0 0
0 0
```
