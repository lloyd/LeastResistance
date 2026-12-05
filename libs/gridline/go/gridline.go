// Package gridline stores named maps of integer layers. See gridline.md.
package gridline

import (
	"errors"
	"fmt"
	"os"
	"regexp"
	"sort"
	"strconv"
	"strings"
)

const (
	fixtureFile = "gridline_fixture.txt"
	stateFile   = "gridline_state.txt"
	vmax        = 999999999
	cmax        = 1000000
	dimMax      = 64
	mapsMax     = 16
	layersMax   = 16
	locksMax    = 64
	lineMax     = 4096
)

// Sentinels for errors.Is; every returned error wraps exactly one.
var (
	ErrInvalid     = errors.New("invalid")
	ErrNotFound    = errors.New("not_found")
	ErrConflict    = errors.New("conflict")
	ErrOutOfBounds = errors.New("out_of_bounds")
	ErrBusy        = errors.New("busy")
	ErrLocked      = errors.New("locked")
	ErrUnreachable = errors.New("unreachable")
	ErrFull        = errors.New("full")
)

var nameRe = regexp.MustCompile(`^[a-z0-9_]{1,16}$`)

// Point is a cell: X is its column, Y its row.
type Point struct {
	X, Y int64
}

// Rect is the cells from column X to X+W-1 and row Y to Y+H-1.
type Rect struct {
	X, Y, W, H int64
}

// Span is the smallest and the largest of some values.
type Span struct {
	Min, Max int64
}

// Lock is a locked rect and its number.
type Lock struct {
	ID   int64
	Area Rect
}

type grid struct {
	w, h   int64
	layers map[string][]int64
	locks  map[int64]Rect
}

// Client is a connection to the store.
type Client struct {
	maps     map[string]*grid
	busy     map[string]bool
	attempts map[string]int
	save     string
	calls    int
}

func fail(kind error, format string, a ...any) error {
	return fmt.Errorf("%w: %s", kind, fmt.Sprintf(format, a...))
}

func abs(v int64) int64 {
	if v < 0 {
		return -v
	}
	return v
}

func checkNames(names ...string) error {
	for _, s := range names {
		if !nameRe.MatchString(s) {
			return fail(ErrInvalid, "bad name %q", s)
		}
	}
	return nil
}

func checkValues(vals ...int64) error {
	for _, v := range vals {
		if v < -vmax || v > vmax {
			return fail(ErrInvalid, "bad value %d", v)
		}
	}
	return nil
}

func checkRect(r Rect) error {
	if r.W < 1 || r.H < 1 {
		return fail(ErrInvalid, "bad rect %v", r)
	}
	return nil
}

func checkLine(pts []Point) error {
	if len(pts) < 1 || len(pts) > lineMax {
		return fail(ErrInvalid, "bad polyline of %d points", len(pts))
	}
	return nil
}

func checkCoord(p Point) error {
	if abs(p.X) > cmax || abs(p.Y) > cmax {
		return fail(ErrInvalid, "coordinate out of range %v", p)
	}
	return nil
}

func segment(a, b Point) []Point {
	x0, y0 := a.X, a.Y
	dx, dy := abs(b.X-x0), -abs(b.Y-y0)
	sx, sy := int64(-1), int64(-1)
	if x0 < b.X {
		sx = 1
	}
	if y0 < b.Y {
		sy = 1
	}
	e := dx + dy
	out := []Point{}
	for {
		out = append(out, Point{x0, y0})
		if x0 == b.X && y0 == b.Y {
			return out
		}
		e2 := 2 * e
		if e2 >= dy {
			e += dy
			x0 += sx
		}
		if e2 <= dx {
			e += dx
			y0 += sy
		}
	}
}

// cellsOf refuses an overlong polyline before tracing it: the length is
// known from the points.
func cellsOf(pts []Point) ([]Point, error) {
	n := int64(1)
	for i := 1; i < len(pts); i++ {
		n += max(abs(pts[i].X-pts[i-1].X), abs(pts[i].Y-pts[i-1].Y))
	}
	if n > lineMax {
		return nil, fail(ErrInvalid, "polyline has %d cells", n)
	}
	out := []Point{pts[0]}
	for i := 1; i < len(pts); i++ {
		out = append(out, segment(pts[i-1], pts[i])[1:]...)
	}
	return out, nil
}

var neighbours = [4][2]int64{{0, -1}, {1, 0}, {0, 1}, {-1, 0}}

func (g *grid) at(p Point) int64 { return p.Y*g.w + p.X }

func (g *grid) region(cells []int64, seed Point) []int64 {
	start := g.at(seed)
	want := cells[start]
	seen := map[int64]bool{start: true}
	todo := []int64{start}
	out := []int64{start}
	for len(todo) > 0 {
		i := todo[len(todo)-1]
		todo = todo[:len(todo)-1]
		x, y := i%g.w, i/g.w
		for _, d := range neighbours {
			nx, ny := x+d[0], y+d[1]
			j := ny*g.w + nx
			if nx >= 0 && nx < g.w && ny >= 0 && ny < g.h && !seen[j] && cells[j] == want {
				seen[j] = true
				todo = append(todo, j)
				out = append(out, j)
			}
		}
	}
	return out
}

func (g *grid) cover(idx []int64) Rect {
	x0, y0, x1, y1 := g.w, g.h, int64(-1), int64(-1)
	for _, i := range idx {
		x, y := i%g.w, i/g.w
		x0, y0, x1, y1 = min(x0, x), min(y0, y), max(x1, x), max(y1, y)
	}
	return Rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1}
}

func (g *grid) rectIdx(r Rect) []int64 {
	out := make([]int64, 0, r.W*r.H)
	for y := r.Y; y < r.Y+r.H; y++ {
		for x := r.X; x < r.X+r.W; x++ {
			out = append(out, y*g.w+x)
		}
	}
	return out
}

func (g *grid) inside(pts ...Point) error {
	for _, p := range pts {
		if p.X < 0 || p.X >= g.w || p.Y < 0 || p.Y >= g.h {
			return fail(ErrOutOfBounds, "point %v outside the map", p)
		}
	}
	return nil
}

func (g *grid) insideRect(rs ...Rect) error {
	for _, r := range rs {
		if r.X < 0 || r.Y < 0 || r.W > g.w || r.H > g.h || r.X > g.w-r.W || r.Y > g.h-r.H {
			return fail(ErrOutOfBounds, "rect %v outside the map", r)
		}
	}
	return nil
}

// bfs returns predecessors from a breadth-first search out of a, or nil
// when b cannot be reached.
func (g *grid) bfs(cells []int64, a, b Point, wall int64) map[int64]int64 {
	ia, ib := g.at(a), g.at(b)
	if cells[ia] >= wall || cells[ib] >= wall {
		return nil
	}
	prev := map[int64]int64{ia: -1}
	queue := []int64{ia}
	for head := 0; head < len(queue); head++ {
		i := queue[head]
		if i == ib {
			return prev
		}
		x, y := i%g.w, i/g.w
		for _, d := range neighbours {
			nx, ny := x+d[0], y+d[1]
			j := ny*g.w + nx
			if _, seen := prev[j]; nx >= 0 && nx < g.w && ny >= 0 && ny < g.h && !seen && cells[j] < wall {
				prev[j] = i
				queue = append(queue, j)
			}
		}
	}
	return nil
}

func filled(n int, v int64) []int64 {
	out := make([]int64, n)
	for i := range out {
		out[i] = v
	}
	return out
}

func sortedKeys[V any](m map[string]V) []string {
	out := make([]string, 0, len(m))
	for k := range m {
		out = append(out, k)
	}
	sort.Strings(out)
	return out
}

func (g *grid) lockIDs() []int64 {
	out := make([]int64, 0, len(g.locks))
	for id := range g.locks {
		out = append(out, id)
	}
	sort.Slice(out, func(i, j int) bool { return out[i] < out[j] })
	return out
}

func parse(text string) (map[string]*grid, map[string]bool) {
	maps, busy := map[string]*grid{}, map[string]bool{}
	var g *grid
	var layer string
	for _, line := range strings.Split(text, "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		n := make([]int64, len(f))
		for i := 1; i < len(f); i++ {
			n[i], _ = strconv.ParseInt(f[i], 10, 64)
		}
		switch f[0] {
		case "map":
			g = &grid{w: n[2], h: n[3], layers: map[string][]int64{}, locks: map[int64]Rect{}}
			maps[f[1]] = g
		case "lock":
			g.locks[n[1]] = Rect{n[2], n[3], n[4], n[5]}
		case "layer":
			layer = f[1]
			g.layers[layer] = []int64{}
		case "row":
			g.layers[layer] = append(g.layers[layer], n[1:]...)
		case "busy":
			busy[f[1]+" "+f[2]+" "+f[3]] = true
		}
	}
	return maps, busy
}

func (c *Client) dump() string {
	var b strings.Builder
	for _, name := range sortedKeys(c.maps) {
		g := c.maps[name]
		fmt.Fprintf(&b, "map %s %d %d\n", name, g.w, g.h)
		for _, id := range g.lockIDs() {
			r := g.locks[id]
			fmt.Fprintf(&b, "lock %d %d %d %d %d\n", id, r.X, r.Y, r.W, r.H)
		}
		for _, lname := range sortedKeys(g.layers) {
			cells := g.layers[lname]
			fmt.Fprintf(&b, "layer %s\n", lname)
			for y := int64(0); y < g.h; y++ {
				b.WriteString("row")
				for _, v := range cells[y*g.w : (y+1)*g.w] {
					b.WriteByte(' ')
					b.WriteString(strconv.FormatInt(v, 10))
				}
				b.WriteByte('\n')
			}
		}
	}
	return b.String()
}

func (c *Client) done() {
	if c.save != "" {
		_ = os.WriteFile(c.save, []byte(c.dump()+fmt.Sprintf("calls %d\n", c.calls)), 0o644)
	}
}

func (c *Client) grid(mapname string) (*grid, error) {
	g, ok := c.maps[mapname]
	if !ok {
		return nil, fail(ErrNotFound, "no map %s", mapname)
	}
	return g, nil
}

func (g *grid) layer(layer string) ([]int64, error) {
	cells, ok := g.layers[layer]
	if !ok {
		return nil, fail(ErrNotFound, "no layer %s", layer)
	}
	return cells, nil
}

func (c *Client) open(mapname, layer string) (*grid, []int64, error) {
	g, err := c.grid(mapname)
	if err != nil {
		return nil, nil, err
	}
	cells, err := g.layer(layer)
	return g, cells, err
}

// write is the shared tail of every write: the attempt, busy, locks, then the cells.
func (c *Client) write(mapname, layer string, g *grid, cells, idx, vals []int64) (int64, error) {
	key := mapname + " " + layer
	c.attempts[key]++
	if c.busy[fmt.Sprintf("%s %d", key, c.attempts[key])] {
		return 0, fail(ErrBusy, "layer %s is busy", layer)
	}
	for _, i := range idx {
		x, y := i%g.w, i/g.w
		for _, r := range g.locks {
			if x >= r.X && x < r.X+r.W && y >= r.Y && y < r.Y+r.H {
				return 0, fail(ErrLocked, "cell %d %d is locked", x, y)
			}
		}
	}
	changed := map[int64]bool{}
	for k, i := range idx {
		if cells[i] != vals[k] {
			changed[i] = true
		}
		cells[i] = vals[k]
	}
	return int64(len(changed)), nil
}

func (c *Client) rectCall(mapname, layer string, r Rect) (*grid, []int64, error) {
	if err := checkNames(mapname, layer); err != nil {
		return nil, nil, err
	}
	if err := checkRect(r); err != nil {
		return nil, nil, err
	}
	g, cells, err := c.open(mapname, layer)
	if err == nil {
		err = g.insideRect(r)
	}
	return g, cells, err
}

func (c *Client) lineCall(mapname, layer string, line []Point) (*grid, []int64, []Point, error) {
	if err := checkNames(mapname, layer); err != nil {
		return nil, nil, nil, err
	}
	if err := checkLine(line); err != nil {
		return nil, nil, nil, err
	}
	g, cells, err := c.open(mapname, layer)
	if err == nil {
		err = g.inside(line...)
	}
	if err != nil {
		return nil, nil, nil, err
	}
	trace, err := cellsOf(line)
	return g, cells, trace, err
}

func (c *Client) seedCall(mapname, layer string, seed Point) (*grid, []int64, error) {
	if err := checkNames(mapname, layer); err != nil {
		return nil, nil, err
	}
	g, cells, err := c.open(mapname, layer)
	if err == nil {
		err = g.inside(seed)
	}
	return g, cells, err
}

func (c *Client) pathCall(mapname, layer string, origin, target Point, wall int64) ([]Point, error) {
	if err := checkNames(mapname, layer); err != nil {
		return nil, err
	}
	if err := checkValues(wall); err != nil {
		return nil, err
	}
	g, cells, err := c.open(mapname, layer)
	if err == nil {
		err = g.inside(origin, target)
	}
	if err != nil {
		return nil, err
	}
	prev := g.bfs(cells, origin, target, wall)
	if prev == nil {
		return nil, fail(ErrUnreachable, "no path from %v to %v", origin, target)
	}
	path := []Point{}
	for i := g.at(target); i != -1; i = prev[i] {
		path = append(path, Point{i % g.w, i / g.w})
	}
	for l, r := 0, len(path)-1; l < r; l, r = l+1, r-1 {
		path[l], path[r] = path[r], path[l]
	}
	return path, nil
}

func (c *Client) copyCells(mapname, src string, r Rect, dst string, at Point, clear *int64) (int64, error) {
	if err := checkNames(mapname, src, dst); err != nil {
		return 0, err
	}
	if err := checkRect(r); err != nil {
		return 0, err
	}
	if clear != nil {
		if err := checkValues(*clear); err != nil {
			return 0, err
		}
	}
	g, scells, err := c.open(mapname, src)
	if err != nil {
		return 0, err
	}
	dcells, err := g.layer(dst)
	if err != nil {
		return 0, err
	}
	if err := g.insideRect(r, Rect{at.X, at.Y, r.W, r.H}); err != nil {
		return 0, err
	}
	var idx, vals []int64
	for dy := int64(0); dy < r.H; dy++ {
		for dx := int64(0); dx < r.W; dx++ {
			v := scells[(r.Y+dy)*g.w+r.X+dx]
			if clear == nil || v != *clear {
				idx = append(idx, (at.Y+dy)*g.w+at.X+dx)
				vals = append(vals, v)
			}
		}
	}
	return c.write(mapname, dst, g, dcells, idx, vals)
}

// @@gl_create_map creates a map with no layers and no locks.
func (c *Client) @@gl_create_map(«mapname string, width int64, height int64») error {
	c.calls++
	defer c.done()
	if err := checkNames(mapname); err != nil {
		return err
	}
	if width < 1 || width > dimMax || height < 1 || height > dimMax {
		return fail(ErrInvalid, "bad size %d by %d", width, height)
	}
	if _, ok := c.maps[mapname]; ok {
		return fail(ErrConflict, "map %s exists", mapname)
	}
	if len(c.maps) >= mapsMax {
		return fail(ErrFull, "too many maps")
	}
	c.maps[mapname] = &grid{w: width, h: height, layers: map[string][]int64{}, locks: map[int64]Rect{}}
	return nil
}

// @@gl_drop_map deletes a map with its layers and locks.
func (c *Client) @@gl_drop_map(«mapname string») error {
	c.calls++
	defer c.done()
	if err := checkNames(mapname); err != nil {
		return err
	}
	if _, err := c.grid(mapname); err != nil {
		return err
	}
	delete(c.maps, mapname)
	return nil
}

// @@gl_maps returns the names of all maps in ascending order.
func (c *Client) @@gl_maps() ([]string, error) {
	c.calls++
	defer c.done()
	return sortedKeys(c.maps), nil
}

// @@gl_extent returns the rect of the whole map.
func (c *Client) @@gl_extent(«mapname string») (Rect, error) {
	c.calls++
	defer c.done()
	if err := checkNames(mapname); err != nil {
		return Rect{}, err
	}
	g, err := c.grid(mapname)
	if err != nil {
		return Rect{}, err
	}
	return Rect{0, 0, g.w, g.h}, nil
}

// @@gl_add_layer adds a layer with every cell set to fill.
func (c *Client) @@gl_add_layer(«mapname string, layer string, fill int64») error {
	c.calls++
	defer c.done()
	if err := checkNames(mapname, layer); err != nil {
		return err
	}
	if err := checkValues(fill); err != nil {
		return err
	}
	g, err := c.grid(mapname)
	if err != nil {
		return err
	}
	if _, ok := g.layers[layer]; ok {
		return fail(ErrConflict, "layer %s exists", layer)
	}
	if len(g.layers) >= layersMax {
		return fail(ErrFull, "too many layers")
	}
	g.layers[layer] = filled(int(g.w*g.h), fill)
	return nil
}

// @@gl_drop_layer deletes a layer.
func (c *Client) @@gl_drop_layer(«mapname string, layer string») error {
	c.calls++
	defer c.done()
	if err := checkNames(mapname, layer); err != nil {
		return err
	}
	g, _, err := c.open(mapname, layer)
	if err != nil {
		return err
	}
	delete(g.layers, layer)
	return nil
}

// @@gl_layers returns the names of the map's layers in ascending order.
func (c *Client) @@gl_layers(«mapname string») ([]string, error) {
	c.calls++
	defer c.done()
	if err := checkNames(mapname); err != nil {
		return nil, err
	}
	g, err := c.grid(mapname)
	if err != nil {
		return nil, err
	}
	return sortedKeys(g.layers), nil
}

// @@gl_has_layer reports whether the map has the layer.
func (c *Client) @@gl_has_layer(«mapname string, layer string») (bool, error) {
	c.calls++
	defer c.done()
	if err := checkNames(mapname, layer); err != nil {
		return false, err
	}
	g, err := c.grid(mapname)
	if err != nil {
		return false, err
	}
	_, ok := g.layers[layer]
	return ok, nil
}

// @@gl_rename_layer renames a layer.
func (c *Client) @@gl_rename_layer(«mapname string, layer string, newname string») error {
	c.calls++
	defer c.done()
	if err := checkNames(mapname, layer, newname); err != nil {
		return err
	}
	g, cells, err := c.open(mapname, layer)
	if err != nil {
		return err
	}
	if _, ok := g.layers[newname]; ok {
		return fail(ErrConflict, "layer %s exists", newname)
	}
	delete(g.layers, layer)
	g.layers[newname] = cells
	return nil
}

// @@gl_clone_layer adds a layer newname holding a copy of layer.
func (c *Client) @@gl_clone_layer(«mapname string, layer string, newname string») error {
	c.calls++
	defer c.done()
	if err := checkNames(mapname, layer, newname); err != nil {
		return err
	}
	g, cells, err := c.open(mapname, layer)
	if err != nil {
		return err
	}
	if _, ok := g.layers[newname]; ok {
		return fail(ErrConflict, "layer %s exists", newname)
	}
	if len(g.layers) >= layersMax {
		return fail(ErrFull, "too many layers")
	}
	g.layers[newname] = append([]int64(nil), cells...)
	return nil
}

// @@gl_get returns the value of one cell.
func (c *Client) @@gl_get(«mapname string, layer string, at Point») (int64, error) {
	c.calls++
	defer c.done()
	g, cells, err := c.seedCall(mapname, layer, at)
	if err != nil {
		return 0, err
	}
	return cells[g.at(at)], nil
}

// @@gl_read_row returns the values of row y, left to right.
func (c *Client) @@gl_read_row(«mapname string, layer string, y int64») ([]int64, error) {
	c.calls++
	defer c.done()
	if err := checkNames(mapname, layer); err != nil {
		return nil, err
	}
	g, cells, err := c.open(mapname, layer)
	if err != nil {
		return nil, err
	}
	if y < 0 || y >= g.h {
		return nil, fail(ErrOutOfBounds, "row %d outside the map", y)
	}
	return append([]int64(nil), cells[y*g.w:(y+1)*g.w]...), nil
}

// @@gl_read_rect returns the values of a rect's cells, row by row.
func (c *Client) @@gl_read_rect(«mapname string, layer string, rect Rect») ([]int64, error) {
	c.calls++
	defer c.done()
	g, cells, err := c.rectCall(mapname, layer, rect)
	if err != nil {
		return nil, err
	}
	out := []int64{}
	for _, i := range g.rectIdx(rect) {
		out = append(out, cells[i])
	}
	return out, nil
}

// @@gl_read_line returns the values of a polyline's cells, in order.
func (c *Client) @@gl_read_line(«mapname string, layer string, line []Point») ([]int64, error) {
	c.calls++
	defer c.done()
	g, cells, trace, err := c.lineCall(mapname, layer, line)
	if err != nil {
		return nil, err
	}
	out := make([]int64, len(trace))
	for k, p := range trace {
		out[k] = cells[g.at(p)]
	}
	return out, nil
}

// @@gl_sum returns the sum of a rect's values.
func (c *Client) @@gl_sum(«mapname string, layer string, rect Rect») (int64, error) {
	c.calls++
	defer c.done()
	g, cells, err := c.rectCall(mapname, layer, rect)
	if err != nil {
		return 0, err
	}
	s := int64(0)
	for _, i := range g.rectIdx(rect) {
		s += cells[i]
	}
	return s, nil
}

// @@gl_extrema returns the smallest and the largest of a rect's values.
func (c *Client) @@gl_extrema(«mapname string, layer string, rect Rect») (Span, error) {
	c.calls++
	defer c.done()
	g, cells, err := c.rectCall(mapname, layer, rect)
	if err != nil {
		return Span{}, err
	}
	s := Span{vmax, -vmax}
	for _, i := range g.rectIdx(rect) {
		s.Min, s.Max = min(s.Min, cells[i]), max(s.Max, cells[i])
	}
	return s, nil
}

// @@gl_count returns how many of a rect's cells hold value.
func (c *Client) @@gl_count(«mapname string, layer string, rect Rect, value int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkValues(value); err != nil {
		return 0, err
	}
	g, cells, err := c.rectCall(mapname, layer, rect)
	if err != nil {
		return 0, err
	}
	n := int64(0)
	for _, i := range g.rectIdx(rect) {
		if cells[i] == value {
			n++
		}
	}
	return n, nil
}

// @@gl_find returns the first cell holding value at or after start, row by row.
func (c *Client) @@gl_find(«mapname string, layer string, value int64, start Point») (Point, error) {
	c.calls++
	defer c.done()
	if err := checkValues(value); err != nil {
		return Point{}, err
	}
	g, cells, err := c.seedCall(mapname, layer, start)
	if err != nil {
		return Point{}, err
	}
	for i := g.at(start); i < g.w*g.h; i++ {
		if cells[i] == value {
			return Point{i % g.w, i / g.w}, nil
		}
	}
	return Point{}, fail(ErrNotFound, "no cell holds %d", value)
}

// @@gl_region_size returns the number of cells in the seed's region.
func (c *Client) @@gl_region_size(«mapname string, layer string, seed Point») (int64, error) {
	c.calls++
	defer c.done()
	g, cells, err := c.seedCall(mapname, layer, seed)
	if err != nil {
		return 0, err
	}
	return int64(len(g.region(cells, seed))), nil
}

// @@gl_region_bounds returns the smallest rect holding the seed's region.
func (c *Client) @@gl_region_bounds(«mapname string, layer string, seed Point») (Rect, error) {
	c.calls++
	defer c.done()
	g, cells, err := c.seedCall(mapname, layer, seed)
	if err != nil {
		return Rect{}, err
	}
	return g.cover(g.region(cells, seed)), nil
}

// @@gl_bounds returns the smallest rect holding every cell whose value is value.
func (c *Client) @@gl_bounds(«mapname string, layer string, value int64») (Rect, error) {
	c.calls++
	defer c.done()
	if err := checkNames(mapname, layer); err != nil {
		return Rect{}, err
	}
	if err := checkValues(value); err != nil {
		return Rect{}, err
	}
	g, cells, err := c.open(mapname, layer)
	if err != nil {
		return Rect{}, err
	}
	var idx []int64
	for i, v := range cells {
		if v == value {
			idx = append(idx, int64(i))
		}
	}
	if len(idx) == 0 {
		return Rect{}, fail(ErrNotFound, "no cell holds %d", value)
	}
	return g.cover(idx), nil
}

// @@gl_trace returns the cells of the line from origin to target.
func (c *Client) @@gl_trace(«origin Point, target Point») ([]Point, error) {
	c.calls++
	defer c.done()
	for _, p := range []Point{origin, target} {
		if err := checkCoord(p); err != nil {
			return nil, err
		}
	}
	if max(abs(target.X-origin.X), abs(target.Y-origin.Y))+1 > lineMax {
		return nil, fail(ErrInvalid, "line has too many cells")
	}
	return segment(origin, target), nil
}

// @@gl_distance returns the distance between two points in the metric.
func (c *Client) @@gl_distance(«a Point, b Point, metric string») (int64, error) {
	c.calls++
	defer c.done()
	for _, p := range []Point{a, b} {
		if err := checkCoord(p); err != nil {
			return 0, err
		}
	}
	dx, dy := abs(b.X-a.X), abs(b.Y-a.Y)
	switch metric {
	case "manhattan":
		return dx + dy, nil
	case "chebyshev":
		return max(dx, dy), nil
	case "euclid2":
		return dx*dx + dy*dy, nil
	}
	return 0, fail(ErrInvalid, "bad metric %q", metric)
}

// @@gl_first_hit returns the first cell after origin, up to target, whose value is at least opaque.
func (c *Client) @@gl_first_hit(«mapname string, layer string, origin Point, target Point, opaque int64») (Point, error) {
	c.calls++
	defer c.done()
	if err := checkNames(mapname, layer); err != nil {
		return Point{}, err
	}
	if err := checkValues(opaque); err != nil {
		return Point{}, err
	}
	g, cells, err := c.open(mapname, layer)
	if err == nil {
		err = g.inside(origin, target)
	}
	if err != nil {
		return Point{}, err
	}
	for _, p := range segment(origin, target)[1:] {
		if cells[g.at(p)] >= opaque {
			return p, nil
		}
	}
	return Point{}, fail(ErrNotFound, "nothing in the way")
}

// @@gl_path_cost returns the sum of a polyline's values without its first cell.
func (c *Client) @@gl_path_cost(«mapname string, layer string, line []Point») (int64, error) {
	c.calls++
	defer c.done()
	g, cells, trace, err := c.lineCall(mapname, layer, line)
	if err != nil {
		return 0, err
	}
	s := int64(0)
	for _, p := range trace[1:] {
		s += cells[g.at(p)]
	}
	return s, nil
}

// @@gl_steps returns the fewest steps of a path from origin to target.
func (c *Client) @@gl_steps(«mapname string, layer string, origin Point, target Point, wall int64») (int64, error) {
	c.calls++
	defer c.done()
	path, err := c.pathCall(mapname, layer, origin, target, wall)
	if err != nil {
		return 0, err
	}
	return int64(len(path) - 1), nil
}

// @@gl_route returns a pinned path with the fewest steps, every cell from origin to target.
func (c *Client) @@gl_route(«mapname string, layer string, origin Point, target Point, wall int64») ([]Point, error) {
	c.calls++
	defer c.done()
	return c.pathCall(mapname, layer, origin, target, wall)
}

// @@gl_set writes one cell and returns the value it held before.
func (c *Client) @@gl_set(«mapname string, layer string, at Point, value int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkValues(value); err != nil {
		return 0, err
	}
	g, cells, err := c.seedCall(mapname, layer, at)
	if err != nil {
		return 0, err
	}
	old := cells[g.at(at)]
	if _, err := c.write(mapname, layer, g, cells, []int64{g.at(at)}, []int64{value}); err != nil {
		return 0, err
	}
	return old, nil
}

// @@gl_fill_rect sets every cell of the rect to value.
func (c *Client) @@gl_fill_rect(«mapname string, layer string, rect Rect, value int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkValues(value); err != nil {
		return 0, err
	}
	g, cells, err := c.rectCall(mapname, layer, rect)
	if err != nil {
		return 0, err
	}
	idx := g.rectIdx(rect)
	return c.write(mapname, layer, g, cells, idx, filled(len(idx), value))
}

// @@gl_fill_line sets every cell of a polyline to value.
func (c *Client) @@gl_fill_line(«mapname string, layer string, line []Point, value int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkValues(value); err != nil {
		return 0, err
	}
	g, cells, trace, err := c.lineCall(mapname, layer, line)
	if err != nil {
		return 0, err
	}
	idx := make([]int64, len(trace))
	for k, p := range trace {
		idx[k] = g.at(p)
	}
	return c.write(mapname, layer, g, cells, idx, filled(len(idx), value))
}

// @@gl_flood sets every cell of the seed's region to value.
func (c *Client) @@gl_flood(«mapname string, layer string, seed Point, value int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkValues(value); err != nil {
		return 0, err
	}
	g, cells, err := c.seedCall(mapname, layer, seed)
	if err != nil {
		return 0, err
	}
	idx := g.region(cells, seed)
	return c.write(mapname, layer, g, cells, idx, filled(len(idx), value))
}

// @@gl_replace sets the cells of the rect that hold was to now.
func (c *Client) @@gl_replace(«mapname string, layer string, rect Rect, was int64, now int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkValues(was, now); err != nil {
		return 0, err
	}
	g, cells, err := c.rectCall(mapname, layer, rect)
	if err != nil {
		return 0, err
	}
	var idx []int64
	for _, i := range g.rectIdx(rect) {
		if cells[i] == was {
			idx = append(idx, i)
		}
	}
	return c.write(mapname, layer, g, cells, idx, filled(len(idx), now))
}

// @@gl_shift adds delta to every cell of the rect.
func (c *Client) @@gl_shift(«mapname string, layer string, rect Rect, delta int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkValues(delta); err != nil {
		return 0, err
	}
	g, cells, err := c.rectCall(mapname, layer, rect)
	if err != nil {
		return 0, err
	}
	idx := g.rectIdx(rect)
	vals := make([]int64, len(idx))
	for k, i := range idx {
		vals[k] = cells[i] + delta
		if vals[k] < -vmax || vals[k] > vmax {
			return 0, fail(ErrInvalid, "a shifted value is out of range")
		}
	}
	return c.write(mapname, layer, g, cells, idx, vals)
}

// @@gl_write_rect sets the rect's cells to values, row by row.
func (c *Client) @@gl_write_rect(«mapname string, layer string, rect Rect, values []int64») (int64, error) {
	c.calls++
	defer c.done()
	g, cells, err := c.rectCall(mapname, layer, rect)
	if err != nil {
		return 0, err
	}
	if int64(len(values)) != rect.W*rect.H {
		return 0, fail(ErrInvalid, "%d values for %d cells", len(values), rect.W*rect.H)
	}
	if err := checkValues(values...); err != nil {
		return 0, err
	}
	return c.write(mapname, layer, g, cells, g.rectIdx(rect), append([]int64(nil), values...))
}

// @@gl_copy_rect copies a rect of layer src to the same-sized rect at at on layer dst.
func (c *Client) @@gl_copy_rect(«mapname string, src string, rect Rect, dst string, at Point») (int64, error) {
	c.calls++
	defer c.done()
	return c.copyCells(mapname, src, rect, dst, at, nil)
}

// @@gl_stamp copies the cells of a rect whose value is not clear.
func (c *Client) @@gl_stamp(«mapname string, src string, rect Rect, dst string, at Point, clear int64») (int64, error) {
	c.calls++
	defer c.done()
	return c.copyCells(mapname, src, rect, dst, at, &clear)
}

// @@gl_lock locks a rect and returns its number.
func (c *Client) @@gl_lock(«mapname string, rect Rect») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkNames(mapname); err != nil {
		return 0, err
	}
	if err := checkRect(rect); err != nil {
		return 0, err
	}
	g, err := c.grid(mapname)
	if err != nil {
		return 0, err
	}
	if err := g.insideRect(rect); err != nil {
		return 0, err
	}
	if len(g.locks) >= locksMax {
		return 0, fail(ErrFull, "too many locks")
	}
	n := int64(0)
	for id := range g.locks {
		n = max(n, id)
	}
	g.locks[n+1] = rect
	return n + 1, nil
}

// @@gl_unlock removes a lock.
func (c *Client) @@gl_unlock(«mapname string, id int64») error {
	c.calls++
	defer c.done()
	if err := checkNames(mapname); err != nil {
		return err
	}
	g, err := c.grid(mapname)
	if err != nil {
		return err
	}
	if _, ok := g.locks[id]; !ok {
		return fail(ErrNotFound, "no lock %d", id)
	}
	delete(g.locks, id)
	return nil
}

// @@gl_locks returns the map's locks in ascending order of number.
func (c *Client) @@gl_locks(«mapname string») ([]Lock, error) {
	c.calls++
	defer c.done()
	if err := checkNames(mapname); err != nil {
		return nil, err
	}
	g, err := c.grid(mapname)
	if err != nil {
		return nil, err
	}
	out := []Lock{}
	for _, id := range g.lockIDs() {
		out = append(out, Lock{id, g.locks[id]})
	}
	return out, nil
}

// @@gl_is_locked reports whether any lock holds the cell.
func (c *Client) @@gl_is_locked(«mapname string, at Point») (bool, error) {
	c.calls++
	defer c.done()
	if err := checkNames(mapname); err != nil {
		return false, err
	}
	g, err := c.grid(mapname)
	if err == nil {
		err = g.inside(at)
	}
	if err != nil {
		return false, err
	}
	for _, r := range g.locks {
		if at.X >= r.X && at.X < r.X+r.W && at.Y >= r.Y && at.Y < r.Y+r.H {
			return true, nil
		}
	}
	return false, nil
}

// Connect loads the store. It is not counted as a call.
func Connect() *Client {
	text, err := os.ReadFile(fixtureFile)
	if err != nil {
		text = nil
	}
	maps, busy := parse(string(text))
	return &Client{maps: maps, busy: busy, attempts: map[string]int{}, save: stateFile}
}
