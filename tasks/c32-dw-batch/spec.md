# docweave: all-or-nothing edit jobs

Your workspace holds docweave, a document library, with its reference in
`docweave.md`. Write a program that runs jobs of edits against saved
documents, where a job either makes all of its edits or leaves the store as
if it had never run. Connect once and make every call through the client:
the tests check the library's final state, and a run may make at most twice
the calls a careful solution makes.

The store starts from `docweave_fixture.txt` in the workspace, which also
says which node creations and commits fail (see Failures in `docweave.md`).
Hidden tests use other stores and other failures, so do not assume either.

## Input

A sequence of jobs. Each starts with a line `job DOC`, holds steps, and ends
with a line `done`. Fields are separated by single spaces. SEL is a
selector: `root` names the document's root, and `KEY=VALUE` (split at the
first `=`) names the first node in document order whose attribute KEY is
VALUE (ask @@dw_find). Steps are numbered from 1 within their job.

- `add SEL TEXT`: append a paragraph holding TEXT to the node's children
  with @@dw_insert_para. TEXT is the rest of the line after SEL and one
  space, taken literally, here and in `title`.
- `title SEL TEXT`: set the node's text with @@dw_set_text.
- `drop SEL`: delete the node.
- `tag SEL KEY=VALUE`: set an attribute (split at the first `=`).
- `rows SEL`, then one or more lines, then `end`: append a table row for
  each line to the node. Start one builder with @@dw_graft, add each row
  with @@dw_open_row, @@dw_cell for each cell (a line's cells are separated
  by ` | `) and @@dw_close_row, then commit. A commit that fails with `busy`
  is tried again, at most 3 commits in all for the step; any failure of the
  step abandons its builder.

## What to do

A step fails when its selector matches nothing or a library call it makes
fails. A job succeeds when none of its steps fails; then print
`DOC: ok, N nodes`, N being the number of nodes DOC holds afterwards.

When step K fails, make no more steps of the job and print
`DOC: failed at step K (KIND)`, KIND being the failure's kind (`invalid`,
`nesting`, `broken`, `busy`, ...) or `no match`. The store must then be
exactly as it was before the job: DOC's nodes, attributes and texts, and
its id counter too, since it decides the ids of nodes made later.

If DOC cannot be read at all because its name is malformed or no such
document exists, print `DOC: KIND` and go on with the next job.

No document in the store or the input has a name ending in `_wip`, and no
DOC is longer than 12 characters. Nothing is checked by your program: names,
keys, values, texts and row shapes are the library's to refuse.

## Examples

These use the store in `docweave_fixture.txt`, where the 13th node creation
fails and so do the 1st, 3rd, 4th and 5th commits.

Input:
```
job todo
add root Remember the list.
rows id=log
mon | swept
tue | dusted
end
tag id=tasks owner=sam
done
```

Output:
```
todo: ok, 19 nodes
```

Input:
```
job guide
title id=start Starting out
drop id=flagsec
add id=nowhere Never added.
done
job guide
title id=start Starting out
drop id=flagsec
done
```

Output:
```
guide: failed at step 3 (no match)
guide: ok, 25 nodes
```

Input:
```
job todo
rows id=log
a | b
end
done
job todo
rows id=log
c | d
end
done
job Todo
done
job memo
done
```

Output:
```
todo: ok, 12 nodes
todo: failed at step 1 (busy)
Todo: invalid
memo: not_found
```
