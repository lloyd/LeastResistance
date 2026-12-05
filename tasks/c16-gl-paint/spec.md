# gridline: paint a canvas

Your workspace holds gridline, a library of integer grids, with its reference
in `gridline.md`. Write a program that paints one layer of a map through the
library. Connect once and make every change through the client: the tests
check the library's final state, and a run may make at most twice the calls a
careful solution makes.

The store starts from `gridline_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

The first line is `canvas MAP LAYER W H`. Each later line is one command; all
arguments are decimal integers, and a rect is given by two opposite corners
`X0 Y0 X1 Y1` in any order. Pass values to the library as they are; it checks
them.

- `dot X Y V`: set the cell to V; print `was P`, its value before.
- `rect X0 Y0 X1 Y1 V`: fill the rect with V.
- `frame X0 Y0 X1 Y1 V`: set the cells of the rect's outline to V, as one
  @@gl_fill_line over the closed polyline (X0,Y0), (X1,Y0), (X1,Y1), (X0,Y1),
  (X0,Y0).
- `line X0 Y0 X1 Y1 ... V`: one or more points, then a value; set the cells
  of the polyline through the points to V.
- `flood X Y V`: set the cell's region to V.
- `swap A B`: exchange values A and B everywhere in the layer: read the whole
  layer with one @@gl_read_rect and write it back with one @@gl_write_rect
  over the whole map.
- `show`: print the layer, one line per row from the top, values separated by
  single spaces, read with one @@gl_read_rect.

`rect`, `frame`, `line`, `flood` and `swap` each make one write and print
`changed N`, the number of cells whose value changed.

## Output

Before the first command, check the layer with @@gl_has_layer. If the map
does not exist, create it W wide and H high and print `new map`. If the layer
does not exist, add it filled with 0 and print `new layer`.

A command that fails prints one word for the library's error: `outside` for
`out_of_bounds`, `locked` for `locked`, `invalid` for `invalid`.

## Examples

These use the store in `gridline_fixture.txt`.

Input:
```
canvas wall paint 1 1
flood 2 2 7
frame 1 1 3 3 4
swap 4 2
dot 0 0 9
show
```

Output:
```
changed 1
changed 8
locked
was 0
9 0 0 0 0 0 0 5 5 5
0 4 4 4 0 0 0 5 5 5
0 4 7 4 0 0 0 0 0 0
0 4 4 4 0 0 2 2 2 0
0 0 0 0 0 0 2 0 2 0
0 0 0 0 0 0 2 2 2 0
```

Input:
```
canvas board ink 6 4
line 0 0 5 3 0 3 8
rect 4 0 2 1 6
flood 5 3 1
show
swap 0 1
show
```

Output:
```
new map
new layer
changed 11
changed 6
changed 8
8 0 6 6 6 0
0 8 6 6 6 0
0 0 0 1 1 0
1 1 1 1 1 1
changed 16
8 1 6 6 6 1
1 8 6 6 6 1
1 1 1 0 0 1
0 0 0 0 0 0
```

Input:
```
canvas wall paint 1 1
rect 6 0 8 1 9
dot 10 2 1
dot 9 5 1000000000
frame 0 0 9 5 1
swap 5 0
line 4 2 4 2 6
```

Output:
```
locked
outside
invalid
locked
locked
changed 1
```
