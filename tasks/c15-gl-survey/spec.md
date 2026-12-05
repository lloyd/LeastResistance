# gridline: survey a layer

Your workspace holds gridline, a library of integer grids, with its reference
in `gridline.md`. Write a program that answers survey questions about one
layer of one map through the library. Connect once and read everything
through the client: the tests check the library's final state, and a run may
make at most twice the calls a careful solution makes.

The store starts from `gridline_fixture.txt` in the workspace. Hidden tests
use other stores, so do not assume its contents.

## Input

The first line is `survey MAP LAYER`. Each later line is one question; X, Y
and V are decimal integers, and a rect is given by two opposite corners
`X0 Y0 X1 Y1` in any order.

- `at X Y`: print the cell's value.
- `box X0 Y0 X1 Y1`: print `sum S min A max B` for the cells of the rect,
  using @@gl_sum and @@gl_extrema.
- `where V`: print the corners `X0 Y0 X1 Y1` (top left, then bottom right) of
  the smallest rect holding every cell whose value is V, as @@gl_bounds gives
  it, or `none` if no cell holds V.
- `region X Y`: print `N in X0 Y0 X1 Y1`: the size of the cell's region and
  the corners of the smallest rect holding it, from @@gl_region_size and
  @@gl_region_bounds.
- `sight X0 Y0 X1 Y1 V`: look along the line from the first point to the
  second; print `blocked at X Y` for the first cell after the start whose
  value is at least V, as @@gl_first_hit finds it, or `clear` if there is
  none.
- `cost X0 Y0 X1 Y1 ...`: one or more points; print the cost of the polyline
  through them in order, as @@gl_path_cost gives it.

## Output

Before the first question, check the layer with @@gl_has_layer. If the map
does not exist print only `no map`; if the layer does not exist print only
`no layer`. Either way, stop there.

Print one line per question. A question that fails because a point or rect is
not inside the map prints `outside`.

## Examples

These use the store in `gridline_fixture.txt`.

Input:
```
survey yard height
at 5 3
box 3 1 6 4
where 9
region 0 0
sight 0 3 11 3 6
cost 0 0 5 3 5 7
```

Output:
```
9
sum 90 min 3 max 9
5 3 5 3
43 in 0 0 11 7
blocked at 4 3
39
```

Input:
```
survey yard walls
sight 0 0 11 7 1
sight 11 7 0 0 1
region 2 2
where 2
where 3
at 12 0
box 11 7 0 0
```

Output:
```
blocked at 1 1
blocked at 8 5
66 in 0 0 11 7
9 7 10 7
none
outside
sum 32 min 0 max 2
```

Input:
```
survey pond depth
region 1 1
region 2 2
box 4 3 1 0
cost 0 0 4 0 4 3 0 3 0 0
sight 2 2 2 2 0
```

Output:
```
3 in 1 1 2 2
3 in 2 1 3 2
sum 61 min 0 max 7
56
clear
```
