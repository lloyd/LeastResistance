# docweave: build documents through store failures

Your workspace holds docweave, a document library, with its reference in
`docweave.md`. Write a program that builds documents from short outlines on
a store that sometimes fails, trying again when the failure is the store's.
Connect once and make every call through the client: the tests check the
library's final state, and a run may make at most twice the calls a careful
solution makes.

The store starts from `docweave_fixture.txt` in the workspace, which also
says which node creations and commits fail (see Failures in `docweave.md`).
Hidden tests use other stores and other failures, so do not assume either.

## Input

One or more outlines, each a line `doc NAME` or `redo NAME`, its body lines,
and a line `end`. Each body line is one of:

- `# TITLE`: a section. It ends the open section, if any, and opens a new one
  in the document's root; sections do not nest.
- `- TEXT`: an item of a bullet list. Consecutive items form one list, in
  the open section if any, else in the root.
- `@KEY=VALUE`: an attribute (split at the first `=`) on the innermost open
  node: the open list, else the open section, else the root. A list stays
  open across `@` lines.
- Any other line: a paragraph holding TEXT as one plain span.

A list ends at any line that is neither an item nor an `@` line, and at
`end`, which also ends the open section.

## What to do

For `redo NAME`, first ask @@dw_exists whether NAME exists and, if it does,
drop it with @@dw_drop. If either call fails, print `NAME: KIND`, KIND being
the failure's kind, and go on with the next outline.

Then build the document with @@dw_build, whose plan adds the body: open and
close sections with @@dw_open_section and @@dw_close_section, lists with
@@dw_open_list and @@dw_close_list, add items with @@dw_item, paragraphs
with @@dw_para and attributes with @@dw_attr. One @@dw_build call is one
attempt.

- If the attempt succeeds, print `NAME: N nodes, attempt A`, N being what
  @@dw_build returns and A the attempt's number from 1.
- If it fails with `broken` or `busy`, try again with a new attempt, making
  at most 3 attempts for the outline; when the third fails that way too,
  print `NAME: gave up (KIND)`, KIND being the third failure's kind.
- If it fails any other way, print `NAME: KIND` and make no more attempts.

Nothing is checked by your program: names, texts, keys and values are the
library's to refuse.

## Examples

These use the store in `docweave_fixture.txt`, where the 3rd and 12th node
creations fail and so does the 2nd commit.

Input:
```
doc plan
# Goals
Ship it.
- fast
- safe
@owner=ann
end
```

Output:
```
plan: 8 nodes, attempt 2
```

Input:
```
doc tiny
Hello.
end
doc notes
Again.
end
redo notes
# Fresh
New words.
end
doc after
Done.
end
```

Output:
```
tiny: 2 nodes, attempt 1
notes: conflict
notes: 3 nodes, attempt 3
after: 2 nodes, attempt 1
```

Input:
```
doc bad
# Title
@Owner=x
end
redo Notes
x
end
doc odd
- yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy
end
doc ok
Fine.
end
```

Output:
```
bad: invalid
Notes: invalid
odd: invalid
ok: 2 nodes, attempt 2
```
