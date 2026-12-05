# gridline: walk routes and mark a trail

Your workspace holds gridline, a library of integer grids, with its reference
in `gridline.md`. Write a program that finds routes across one layer of a map
and marks the routes walked on a second layer, through the library. Connect
once and make every change through the client: the tests check the library's
final state, and a run may make at most twice the calls a careful solution
makes.

The store starts from `gridline_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

The first line is `map MAP LAYER WALL TRAIL`: the map, the layer to walk on,
the wall value (a cell is open if its value is below WALL) and the layer to
mark. Each later line is one command; all its arguments are decimal integers.
Pass them to the library as they are; it checks them.

- `steps X0 Y0 X1 Y1`: print the fewest steps from the first cell to the
  second, as @@gl_steps gives it.
- `walk X0 Y0 X1 Y1 V`: take the route @@gl_route gives from the first cell to
  the second, then print `steps S cost C marked K`: S is the number of steps
  in the route, C its cost on LAYER from @@gl_path_cost, and K what one
  @@gl_fill_line setting the route's cells to V on TRAIL changed. If that
  write fails because of a lock, print `steps S cost C locked` instead.
- `look X0 Y0 X1 Y1`: print `hit X Y` for the first cell after the start, on
  the line to the second point, whose value on LAYER is at least WALL, as
  @@gl_first_hit finds it, or `clear` if there is none.
- `dist X0 Y0 X1 Y1`: print `manhattan M chebyshev C euclid2 E`, the three
  distances between the points from @@gl_distance.
- `trail`: print `trail N`, the number of cells of TRAIL that are not 0,
  counting the zeros with one @@gl_count over the whole map.

## Output

Before the first command, check both layers with @@gl_has_layer. If the map
does not exist print only `no map`, and if LAYER does not exist print only
`no layer`; either way, stop there. If TRAIL does not exist, add it filled
with 0 and print `new trail`.

A command that fails prints one word for the library's error: `outside` for
`out_of_bounds`, `unreachable` for `unreachable`, `invalid` for `invalid`.

## Examples

These use the store in `gridline_fixture.txt`.

Input:
```
map maze floor 9 marks
steps 0 0 9 6
walk 0 0 9 6 1
look 0 0 9 6
look 9 6 0 0
trail
```

Output:
```
15
steps 15 cost 15 locked
hit 1 1
hit 8 5
trail 1
```

Input:
```
map maze floor 9 path
walk 2 2 6 4 5
walk 6 4 2 2 6
steps 0 0 3 0
steps 4 4 4 2
dist 0 0 -3 4
trail
```

Output:
```
new trail
steps 6 cost 6 marked 7
steps 6 cost 6 marked 7
unreachable
14
manhattan 7 chebyshev 4 euclid2 25
trail 7
```

Input:
```
map maze floor 4 marks
walk 0 4 4 4 2
walk 4 6 9 2 3
steps 1 1 1 1
look 0 0 10 0
dist 0 0 1000001 0
trail
```

Output:
```
steps 4 cost 8 marked 5
steps 9 cost 9 locked
unreachable
outside
invalid
trail 6
```
