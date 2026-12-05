# docweave: import marked-up text

Your workspace holds docweave, a document library, with its reference in
`docweave.md`. Write a program that turns lightly marked-up text into new
documents with docweave builders. Connect once and make every call through
the client: the tests check the library's final state, and a run may make at
most twice the calls a careful solution makes.

The store starts from `docweave_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

One or more documents, each a line `doc NAME`, its body lines, and a line
`end`. Each body line is one of:

- `#` repeated K times (K from 1 to 6), a space and a title: a section at
  level K. It closes any open list or table and every open section at level
  K or deeper, then opens the new section inside the remaining ones. K is
  never more than one deeper than the innermost open section.
- `- TEXT`: an item of a bullet list.
- One or more digits, `. ` and TEXT: an item of an ordered list; the digits
  do not matter.
- `| TEXT | TEXT | ... |`: a table row. The cells are what lies between the
  leading `| ` and the trailing ` |`, split at each ` | `. A table's column
  count is the number of cells in its first row.
- `@KEY=VALUE`: an attribute (split at the first `=`) on the innermost open
  node: the open list or table, else the innermost open section, else the
  document's root.
- Any other line: a paragraph of TEXT.

Consecutive items of one kind form one list; consecutive rows form one
table. A list or table stays open across `@` lines and ends at any other
line that is not one of its items or rows, and at `end`, which also closes
every section and commits the document.

TEXT is marked up with `*bold*`, `_italic_` and `` `code` ``. Scan it from
the left. At a `*`, `_` or `` ` ``, look only at the very next occurrence of
the same character: if there is one and at least one character lies between
the two, they enclose a styled span holding the text between them, taken
literally, and scanning resumes after the closing one. Otherwise (no later
occurrence, or the next one directly follows) the marker is plain text and
scanning goes on with the character after it, so in `**a*` the first `*` is
plain and `*a*` is bold. Any other marker character is plain text. Each maximal stretch of
plain text is one plain span. Add a paragraph, item or cell that comes out as
a single plain span with @@dw_para, @@dw_item or @@dw_cell; open and close
the others and add their spans one by one.

Nothing is checked by your program: names, texts, keys, values and table
shapes are the library's to refuse.

## Output

For each document, one line:

- `NAME: N nodes` when it was committed, N being what the commit returns;
- `NAME: KIND at line L` when a library call fails, KIND being the failure's
  kind (`invalid`, `conflict`, `nesting`, ...) and L the number of the input
  line being handled, counting from 1 over the whole input (the `doc` line
  for a failing begin, the `end` line for a failing commit). Abandon the
  document's builder, if any, and skip its remaining lines.

## Examples

These use the store in `docweave_fixture.txt`.

Input:
```
doc notes
# Notes
Plain words here.
A *bold* claim and `code`.
## Steps
1. mix
2. bake _slowly_
@id=steps
- tip
end
```

Output:
```
notes: 19 nodes
```

Input:
```
doc grid
@lang=en
| a | b |
| *c* | d |
Under the grid.
end
doc readme
# Again
end
doc grid2
| a | b |
| c |
end
```

Output:
```
grid: 13 nodes
readme: conflict at line 7
grid2: nesting at line 12
```

Input:
```
doc odd
Both 2*3 and a_b stay plain.
@Key=x
end
doc odd
# Odd
**Odd* one out
end
```

Output:
```
odd: invalid at line 3
odd: 5 nodes
```
