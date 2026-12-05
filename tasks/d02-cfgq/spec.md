# Add section inheritance to a config query tool

Your workspace already holds a working program: a tool that reads an INI-style configuration and answers queries about it. Change it as described under **The change**. Everything the program does now and the change does not touch must keep working exactly as it does: hidden tests check old behaviour as well as new.

## What the program does now

stdin is split into lines at `\n`. The configuration runs up to the first line that is `%%` after trimming; the lines after it are queries. Without such a line there are no queries. In this spec, *whitespace* means spaces and tabs, and *trimming* removes it from both ends. A **name** is a lowercase letter followed by lowercase letters, digits and `_`.

### Configuration

Each line is trimmed, then:
- an empty line, or one starting with `#` or `;`, is skipped;
- a line starting with `[` is a **section header** `[NAME]`, with optional whitespace inside the brackets around the name, and nothing else; otherwise the error is `bad section header`. It makes `NAME` the current section, creating it if it does not exist yet; a section may be reopened by a later header;
- any other line is an **entry** `KEY = VALUE`. It is split at its first `=` (none: `missing =`); the trimmed text before it must be a name (`bad key`); there must be a current section (`key outside section`); the trimmed text after it is parsed as a value (errors below); and the current section must not hold `KEY` already (`duplicate key KEY`). These checks run in this order.

A **value** is, by its text `V`:
- empty: the error `missing value`;
- `true` or `false`: a **bool**;
- an optional `-` and digits: an **int**, which must fit in a signed 64-bit integer (`integer out of range`);
- starting with `"`: a **quoted string**. It ends at the next `"` that is not escaped; a `\` escapes the character after it (no closing quote: `unterminated string`). Anything but whitespace after the closing quote is `trailing text`. Inside, the escapes are `\"`, `\\`, `\$` (a `$` that never starts a reference) and `\t` (a tab); any other `\` is `bad escape`;
- starting with `[`: a **list**: `[`, then zero or more elements separated by commas, then `]`, with optional whitespace around elements; nothing but whitespace may follow the `]`. An element is a quoted string (as above, including its errors) or the trimmed text up to the next `,` or `]`, which must be a bool or an int. Anything else, including an empty element or a missing `]`, is `bad list`;
- anything else: a **bare string**, the text `V` itself. Backslashes are ordinary characters in a bare string.

In quoted and bare strings, `${NAME}` and `${SECTION.NAME}` are **references**: text that is replaced by another key's value when the string is expanded. A `${` without a later `}`, or with anything between the braces other than those two forms, is `bad reference`. A `$` not followed by `{` is an ordinary character. Within a quoted string, errors are found left to right.

On the first error the only output is `error: line <n>: <message>`, with lines numbered from 1, and no query runs.

### Expansion

Expanding a value gives text. An int gives its decimal form; a bool `true` or `false`; a list `[`, its elements' texts separated by `, `, then `]`, where a string element is shown inside double quotes (nothing inside is escaped); a string gives its text with each reference replaced. `${NAME}` refers to key `NAME` of the section that holds the string; `${S.NAME}` to key `NAME` of section `S`.

Expansion keeps a set of active keys. Expanding the value of key `K` of section `S` for a query starts with just `S.K` active. For a reference to key `J` of section `T`: if `T` does not exist or has no key `J`, the error is `undefined reference T.J`; else if `T.J` is active, `reference cycle at T.J`; else `T.J` becomes active while its value is expanded and stops being active after. The first error, in left-to-right order of expansion, ends the expansion.

### Queries

Each query line is trimmed and split into words at whitespace; empty lines are skipped. Each query prints one line (`dump` prints several). A query with an unknown command or the wrong number of words prints `error: bad query`. A `PATH` is `SECTION.KEY` (split at the first `.`, both parts names), else `error: bad query`. Then, if the section does not exist, `error: no section <S>`; then if the key is needed but missing, `error: no key <S>.<K>`. Errors while expanding print `error: <message>`.

| Query | Prints |
|---|---|
| `sections` | every section name, in order of first header, separated by spaces, or `(none)` |
| `keys S` | the section's keys in byte order, separated by spaces, or `(none)` |
| `get PATH` | the expanded value |
| `type PATH` | `int`, `bool`, `string` or `list` (nothing is expanded) |
| `has PATH` | `true` or `false` (no `no key` error) |
| `len PATH` | for a list, its number of elements; for a string, the number of characters of its expanded text; else `error: no length` |
| `sum PATH` | for an int, itself; for a list of ints only (the empty list sums to 0), the sum, or `error: overflow` if a running total leaves the signed 64-bit range; else `error: not numeric` |
| `dump S` | `[S]`, then for each key in byte order `K = <expanded value>`, or `K ! <message>` if its expansion fails |
| `set PATH VALUE` | `VALUE` is the rest of the line after the path's word, trimmed (at least one more word is needed, else `bad query`). It is parsed as a value (a parse error prints `error: <message>`) and stored as key `K` of section `S`, replacing any value there; prints `ok` |
| `unset PATH` | if `S` holds `K`, removes it and prints `ok`; else `error: no key S.K` |

## The change

1. **Parents.** A section header may name parents: `[NAME : P1, P2, ...]`, with optional whitespace around each name, the colon and the commas. A header that does not have this form is `bad section header`. Only the header that creates a section may name parents; if the section already exists the error is `parents redeclared`. Then each parent, left to right: one named earlier in the same list is `duplicate parent P`; one whose section does not exist yet (no header for it on an earlier line) is `unknown parent P`.
2. **Lineage.** The lineage of a section is the section itself, followed by the lineage of each parent in order, leaving out any section already listed. A key of section `S` is now looked up through `S`'s lineage: its value is the one held by the first section in the lineage that holds the key. Every lookup uses this: in queries (`has` and the `no key` errors included) and in references.
3. **Late binding.** `${NAME}` now refers to key `NAME` as looked up from the section the value is being expanded for, not the section that holds the string: the section of the query's `PATH` (or `dump`'s `S`), or, inside a reference `${T.J}`, the section `T`. Active keys are named by that section, so `T.J` means key `J` looked up from `T`.
4. **Inherited keys.** `keys S` and `dump S` list every key found in any section of `S`'s lineage, each once, in byte order.
5. **`set` and `unset` act on the section itself.** `set` stores into `S` and never into a parent; `unset` removes only a key `S` holds itself, and prints `error: no key S.K` when `K` is only inherited.
6. **New queries.** `origin PATH` prints the name of the section in `S`'s lineage whose value `K` gets (with the usual errors). `lineage S` prints `S`'s lineage, separated by spaces.

## Examples

### Example 1

Input:
```
[base]
host = localhost
port = 8080
url = "http://${host}:${port}/"
[prod : base]
host = example.com
%%
get prod.url
get base.url
origin prod.port
keys prod
```

Output:
```
http://example.com:8080/
http://localhost:8080/
base
host port url
```

### Example 2

Input:
```
[a]
x = 1
[b : a]
y = [1, "${x}", true]
[c : b, a]
x = 2
%%
lineage c
get c.y
sum b.y
unset c.y
dump c
```

Output:
```
c b a
[1, "2", true]
error: not numeric
error: no key c.y
[c]
x = 2
y = [1, "2", true]
```

### Example 3

Input:
```
[a]
v = 1
[b : a, a]
```

Output:
```
error: line 3: duplicate parent a
```
