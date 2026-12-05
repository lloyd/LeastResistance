# gridline: retry busy writes

Your workspace holds gridline, a library of integer grids, with its reference
in `gridline.md`. Write a program that applies a script of writes to the
layers of one map through the library, trying again when a layer is busy.
Connect once and make every change through the client: the tests check the
library's final state, and a run may make at most twice the calls a careful
solution makes.

The store starts from `gridline_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

The first line is `map MAP`. Each later line is one command on layer L; M is
another layer name, X, Y and V are decimal integers, and a rect is given by
two opposite corners `X0 Y0 X1 Y1` in any order. Pass names and values to the
library as they are; it checks them.

- `set L X Y V`: set the cell to V; print `was P`, its value before.
- `fill L X0 Y0 X1 Y1 V`: fill the rect with V.
- `flood L X Y V`: set the cell's region to V.
- `recolor L X0 Y0 X1 Y1 A B`: set the rect's cells that hold A to B.
- `bump L X0 Y0 X1 Y1 V`: add V to every cell of the rect.
- `copy L X0 Y0 X1 Y1 M X Y`: copy the rect of L onto layer M with its top
  left corner at (X, Y).
- `move L X0 Y0 X1 Y1 X Y`: move the rect's contents within L so its top left
  corner is at (X, Y). Read the rect with one @@gl_read_rect, copy it to
  (X, Y) on L with one @@gl_copy_rect, then write the source rect with one
  @@gl_write_rect: each of its cells that the copy covered keeps the value
  the copy gave it, and every other cell becomes 0. Print `moved C cleared K`,
  where C and K are what the copy and the last write changed. If the copy
  fails, print the failure; if only the last write fails, print
  `moved C then WORD`, where WORD is the failure.

`fill`, `flood`, `recolor`, `bump` and `copy` print `changed N`, the number
of cells whose value changed.

## Output

Every write is one call, except that a write that fails with `busy` is made
again at once, up to 3 tries in all; if the third try is busy too, the
command fails with `busy`. Reads are made once.

A command that fails prints one word for the library's error: `missing` for
`not_found`, `outside` for `out_of_bounds`, and otherwise the error's name
(`busy`, `locked`, `invalid`).

After the last command print `attempts A busy B`: A is the number of write
calls made, tries included, and B how many of them failed with `busy`.

## Examples

These use the store in `gridline_fixture.txt`.

Input:
```
map shop
set floor 0 0 7
fill floor 1 1 2 2 4
flood floor 7 0 9
recolor tiles 0 0 7 4 5 8
```

Output:
```
was 1
changed 4
busy
changed 8
attempts 8 busy 5
```

Input:
```
map shop
move tiles 1 1 3 3 2 1
bump floor 0 4 7 4 -1
set floor 9 0 1
set floor 0 0 1
copy floor 0 0 1 1 tiles 0 3
```

Output:
```
moved 5 cleared 3
locked
outside
was 1
changed 4
attempts 9 busy 3
```

Input:
```
map shop
fill tiles 0 0 1 1 2
set rugs 0 0 1
move floor 5 1 6 2 6 0
fill floor 7 4 7 4 3
bump floor 0 0 0 0 999999999
set tiles 0 4 3
```

Output:
```
changed 4
missing
moved 3 cleared 3
busy
invalid
was 0
attempts 12 busy 6
```
