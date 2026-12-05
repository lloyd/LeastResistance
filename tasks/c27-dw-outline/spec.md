# docweave: outline documents

Your workspace holds docweave, a document library, with its reference in
`docweave.md`. Write a program that prints a numbered outline of documents
in the store. Connect once and make every call through the client: the tests
check the library's final state, and a run may make at most twice the calls a
careful solution makes.

The store starts from `docweave_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

Each line is a document name, or `*`, which stands for every document in the
store, in ascending name order. List them with @@dw_docs, at most 50 per
call, each call continuing after the last name of the one before.

## Output

For each document, in input order (a document named twice is printed twice),
print `NAME: N nodes`, where N counts every node of the document, root
included, then one line per section in document order:
`NUMBER TITLE (P)`.

- NUMBER is the section's position among its sibling sections, after the
  numbers of the sections it sits in, joined with `.`: the first top-level
  section is `1`, the second section inside it `1.2`.
- TITLE is the section's title exactly as stored, spaces included.
- P is the number of paragraphs directly in that section, not counting those
  in its subsections.

Read each document with @@dw_walk, at most 50 nodes per call, each call
continuing after the last node of the one before, and each title with
@@dw_text_of. Make no other reads.

If the walk fails because the name is malformed, print `NAME: invalid`; if
the document does not exist, print `NAME: not_found`.

## Examples

These use the store in `docweave_fixture.txt`.

Input:
```
guide
```

Output:
```
guide: 28 nodes
1 Getting started (2)
1.1 Requirements (1)
2 Reference (0)
2.1 Flags (1)
```

Input:
```
memo
void
notes
Memo
```

Output:
```
memo: 5 nodes
1 Plans (1)
2  Odd  spacing  (0)
void: 1 nodes
notes: not_found
Memo: invalid
```

Input:
```
void
guide
memo
guide
memo_2
this_name_is_too_long
```

Output:
```
void: 1 nodes
guide: 28 nodes
1 Getting started (2)
1.1 Requirements (1)
2 Reference (0)
2.1 Flags (1)
memo: 5 nodes
1 Plans (1)
2  Odd  spacing  (0)
guide: 28 nodes
1 Getting started (2)
1.1 Requirements (1)
2 Reference (0)
2.1 Flags (1)
memo_2: not_found
this_name_is_too_long: invalid
```
