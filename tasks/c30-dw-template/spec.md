# docweave: fill templates

Your workspace holds docweave, a document library, with its reference in
`docweave.md`. Write a program that makes new documents from template
documents and fills in their slots. Connect once and make every call through
the client: the tests check the library's final state, and a run may make at
most twice the calls a careful solution makes.

The store starts from `docweave_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

A sequence of jobs. Each starts with a line `use TEMPLATE as NEW`, holds
commands, and ends with a line `done`. Fields are separated by single spaces.

- `use TEMPLATE as NEW`: copy document TEMPLATE to a new document NEW with
  @@dw_copy. If the copy fails, print `NEW: KIND`, KIND being the failure's
  kind (`invalid`, `not_found`, `conflict`, ...), and skip the job up to and
  including its `done`. Otherwise the job's commands work on NEW.
- `fill SLOT TEXT`: find the nodes of NEW whose attribute `slot` is SLOT with
  @@dw_find and set the text of each, in document order, to TEXT (the rest of
  the line after SLOT and one space, taken literally) with @@dw_set_text.
  Print `SLOT: filled N`, N being how many were set.
- `rows SLOT`, then one or more lines, then `end`: add a table row for each
  line to the first node whose `slot` is SLOT. A line's cells are separated
  by ` | `.
- `items SLOT`, then one or more lines, then `end`: add a list item holding
  each line, as with `rows`.
- `done`: print `NEW: N nodes`, N being the size of NEW, then the rendering of
  NEW's root, line by line.

For `rows` and `items`, start one builder with @@dw_graft that appends to the
slot's node, add each row with @@dw_open_row, @@dw_cell for each cell and
@@dw_close_row, or each item with @@dw_item, then read @@dw_last_id and
commit. Print `SLOT: added N, last ID`, N being what the commit returns and
ID what @@dw_last_id gave.

If no node has the slot, print `SLOT: no match` and do nothing else for the
command. If a library call fails, print `SLOT: KIND` instead of the command's
output and go on with the next command: a `fill` keeps the nodes it already
set, and a `rows` or `items` abandons its builder, leaving NEW as it was.
Nothing is checked by your program: names, slots, texts and row shapes are
the library's to refuse.

## Examples

These use the store in `docweave_fixture.txt`.

Input:
```
use letter as hello
fill greeting Hi Ann,
fill body Thanks for the *quick* reply.
items points
first point
second point
end
fill sender Bo
done
```

Output:
```
greeting: filled 1
body: filled 1
points: added 4, last 29
sender: filled 1
hello: 14 nodes
Hi Ann,

Thanks for the *quick* reply.

- first point
- second point

Regards,

Bo
```

Input:
```
use report as q3
fill title Third quarter
fill date 2026-10-01
rows figures
bolts | 40 | fine
nuts | 7
end
rows figures
bolts | 40 | fine
nuts | 7 | low
end
done
```

Output:
```
title: filled 1
date: filled 2
figures: nesting
figures: added 14, last 55
q3: 32 nodes
# Third quarter

2026-10-01

## Figures

| *item* | *count* | *note* |
| bolts | 40 | fine |
| nuts | 7 | low |

## Summary

To be written.

2026-10-01
```

Input:
```
use missing as x
fill body never
done
use letter as memo
done
use letter as l2
fill nothing x
fill points x
rows body
a | b
end
items points
zzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzzz
end
fill greeting Hi
done
```

Output:
```
x: not_found
memo: conflict
nothing: no match
points: nesting
body: nesting
points: invalid
greeting: filled 1
l2: 10 nodes
Hi

Body goes here.

Regards,

_Your name_
```
