# gridline: layers, stamps and locks

Your workspace holds gridline, a library of integer grids, with its reference
in `gridline.md`. Write a program that manages the layers and locks of one
map through the library. Connect once and make every change through the
client: the tests check the library's final state, and a run may make at most
twice the calls a careful solution makes.

The store starts from `gridline_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

The first line is `map MAP`. Each later line is one command. L, M and N are
layer names, X, Y, V and ID are decimal integers, and a rect is given by two
opposite corners `X0 Y0 X1 Y1` in any order. Pass names and values to the
library as they are; it checks them.

- `new L V`: add layer L filled with V; print `ok`.
- `dup L M`: add layer M as a copy of L; print `ok`.
- `rename L M`: rename layer L to M; print `ok`.
- `drop L`: remove layer L; print `ok`.
- `layers`: print `layers` followed by the map's layer names in the order
  @@gl_layers gives them, each after one space.
- `stamp L X0 Y0 X1 Y1 M X Y`: stamp the rect of layer L onto layer M with its
  top left corner at (X, Y), treating 0 as clear; print `changed N`.
- `copy L X0 Y0 X1 Y1 M X Y`: copy the rect of layer L onto layer M with its
  top left corner at (X, Y); print `changed N`.
- `lock X0 Y0 X1 Y1`: lock the rect; print `lock ID`.
- `unlock ID`: remove the lock; print `ok`.
- `locks`: print one line `ID X0 Y0 X1 Y1` per lock (top left, then bottom
  right corner) in the order @@gl_locks gives them, then `locks K`, where K is
  how many there are.
- `flatten N L ...`: make a new layer N from one or more layers: add N as a
  copy of the first, then, for each other layer in the order given, stamp the
  whole of it onto N at (0, 0) with 0 as clear. Print `changed T`, the sum
  of the stamps' changed counts. If any step fails, remove N if it was added,
  so the map is as before, and print the failure.

## Output

Before the first command, read the map's extent with @@gl_extent; if the map
does not exist print only `no map` and stop.

A command that fails prints one word for the library's error: `missing` for
`not_found`, `exists` for `conflict`, `full` for `full`, `outside` for
`out_of_bounds`, `locked` for `locked`, `invalid` for `invalid`.

## Examples

These use the store in `gridline_fixture.txt`.

Input:
```
map atlas
layers
flatten view base roads trees
locks
unlock 3
unlock 1
flatten view base roads trees
layers
```

Output:
```
layers base roads trees
locked
1 0 0 1 1
3 6 4 7 5
locks 2
ok
ok
changed 18
layers base roads trees view
```

Input:
```
map atlas
new water 0
stamp roads 0 2 7 5 water 0 0
copy trees 7 5 4 3 water 4 3
lock 2 2 3 3
stamp base 2 2 5 3 water 2 2
locks
```

Output:
```
ok
locked
locked
lock 4
locked
1 0 0 1 1
3 6 4 7 5
4 2 2 3 3
locks 3
```

Input:
```
map atlas
dup base trees
dup base old
rename old Old
rename old roads
drop base
flatten view roads base
layers
```

Output:
```
exists
ok
invalid
exists
ok
missing
layers old roads trees
```
