# docweave: edit a document by attribute

Your workspace holds docweave, a document library, with its reference in
`docweave.md`. Write a program that runs an edit script against one saved
document, finding nodes by their attributes. Connect once and make every
call through the client: the tests check the library's final state, and a
run may make at most twice the calls a careful solution makes.

The store starts from `docweave_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

The first line is `doc NAME`. Each later line is a command; its fields are
separated by single spaces. SEL is a selector: `root` names the document's
root (ask @@dw_root), and `KEY=VALUE` (split at the first `=`) names the
first node in document order whose attribute KEY is VALUE (ask @@dw_find).

- `show SEL`: print the node's rendering, line by line; if it is empty,
  print `(empty)`.
- `path SEL`: print the kinds of the node's ancestors from the root down,
  then its own kind, joined by `/`, as in `root/section/para`. Climb with
  @@dw_parent and read each kind with @@dw_kind.
- `attrs SEL`: print the node's attributes as `KEY=VALUE` joined by single
  spaces, in ascending key order, or `(none)`.
- `set SEL KEY=VALUE`: set an attribute (split at the first `=`); print
  `ok`.
- `unset SEL KEY`: remove an attribute; print `ok`.
- `text SEL TEXT`: set the node's text with @@dw_set_text; print `ok`.
  TEXT is the rest of the line after SEL and one space, taken literally.
- `add SEL TEXT`: append a paragraph holding TEXT to the node's children;
  print the new paragraph's id.
- `drop SEL`: delete the node; print `dropped N`, N being how many nodes
  went.
- `move SEL SEL2 INDEX`: move the first node to position INDEX (an integer,
  -1 appends) among the second's children; print `ok`.
- `style SEL STYLE`: for each child of the node that is a span, in order,
  read its style and, if it differs from STYLE, restyle it; print
  `restyled N`, N being how many were restyled.

Resolve a command's selectors first, in order; if one matches nothing, print
`no match` and do nothing else for that command. If a library call fails,
print the failure's kind (`invalid`, `not_found`, `nesting`, ...) instead of
the command's output and go on with the next command; a `style` command stops
at its first failure. Use the library for every check: do not validate
names, keys, texts or styles yourself.

## Examples

These use the store in `docweave_fixture.txt`.

Input:
```
doc guide
show id=reqs
path id=check
attrs id=check
add id=reqs Ask for help.
show id=reqs
```

Output:
```
## Requirements

- a terminal
- some patience

*Check twice.*
root/section/section/para
id=check level=high
31
## Requirements

- a terminal
- some patience

*Check twice.*

Ask for help.
```

Input:
```
doc guide
move id=flags id=start 0
style id=install italic
drop id=ref
show root
```

Output:
```
ok
restyled 3
dropped 4
Welcome to the guide.

# Getting started

| name | meaning |

_Install the __weave__ tool first._

## Requirements

- a terminal
- some patience

*Check twice.*

Then run it.
```

Input:
```
doc guide
text id=welcome Hello *there*
set id=welcome ID=x
unset id=welcome role
move id=reqs id=needs -1
move id=start id=start 0
show id=nothing
style id=needs loud
```

Output:
```
ok
invalid
not_found
nesting
nesting
no match
restyled 0
```
