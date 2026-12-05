# gridline: all-or-nothing batches

Your workspace holds gridline, a library of integer grids, with its reference
in `gridline.md`. Write a program that applies batches of writes to the
layers of one map through the library, so that each batch takes effect
entirely or not at all. Connect once and make every change through the
client: the tests check the library's final state, and a run may make at
most twice the calls a careful solution makes.

The store starts from `gridline_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents. Layer names in the store
have at most 8 characters and no `_`.

## Input

The first line is `map MAP`. Then come batches: a line `begin L`, where L is
a layer name, zero or more commands, and a line `end`. In the commands X, Y
and V are decimal integers, and a rect is given by two opposite corners
`X0 Y0 X1 Y1` in any order. Pass values to the library as they are; it checks
them.

- `set X Y V`: set the cell to V. It counts 1 change if the cell held another
  value, else 0.
- `fill X0 Y0 X1 Y1 V`: fill the rect with V.
- `flood X Y V`: set the cell's region to V.
- `recolor X0 Y0 X1 Y1 A B`: set the rect's cells that hold A to B.
- `bump X0 Y0 X1 Y1 V`: add V to every cell of the rect.
- `paste X0 Y0 X1 Y1 X Y`: copy the rect within the layer so its top left
  corner is at (X, Y).
- `line X0 Y0 X1 Y1 ... V`: one or more points, then a value; set the cells
  of the polyline through the points to V.

Each command is one write call on L. A write that fails with `busy` is made
again at once, up to 3 tries in all.

## Output

Before the first batch, read the map's extent with @@gl_extent; if the map
does not exist print only `no map` and stop.

To run a batch, first add layer `L_undo` (L followed by `_undo`) as a copy of
L with @@gl_clone_layer; if L does not exist, print `no layer` and go on to
the next batch. Then make the commands in order. If they all succeed, drop
`L_undo` and print `done N`, where N is the sum of their changes. If one
fails (with `busy` on its third try, or any other error), make no more
writes in the batch: drop L, rename `L_undo` to L, and print
`undone at K WORD`, where K is the failing command's place in the batch,
counting from 1, and WORD is `outside` for `out_of_bounds` and otherwise the
error's name (`busy`, `locked`, `invalid`). Change no cells but by the
batch's commands.

After the last batch print one line `L S` per layer of the map, in the order
@@gl_layers gives them, where S is the sum of the layer's cells from one
@@gl_sum over the whole map.

## Examples

These use the store in `gridline_fixture.txt`.

Input:
```
map farm
begin crops
fill 1 1 3 2 4
set 0 0 4
set 0 0 4
end
begin water
flood 0 0 1
end
begin water
line 0 0 7 0 7 5 2
end
```

Output:
```
done 7
undone at 1 locked
done 13
crops 51
water 89
```

Input:
```
map farm
begin crops
set 7 0 5
set 7 1 5
flood 7 2 6
end
begin crops
set 7 0 5
paste 1 1 3 2 4 3
end
```

Output:
```
done 33
undone at 2 busy
crops 225
water 90
```

Input:
```
map farm
begin water
bump 0 0 7 4 1
recolor 0 0 7 5 9 0
end
begin hay
set 0 0 1
end
begin crops
paste 0 0 2 1 6 5
end
begin crops
end
```

Output:
```
done 42
no layer
undone at 1 outside
done 0
crops 29
water 112
```
