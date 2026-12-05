package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/gridline"
)

func abs(v int64) int64 {
	if v < 0 {
		return -v
	}
	return v
}

// rect is the rect between two corners given in any order.
func rect(n []int64) gridline.Rect {
	return gridline.Rect{X: min(n[0], n[2]), Y: min(n[1], n[3]), W: abs(n[2]-n[0]) + 1, H: abs(n[3]-n[1]) + 1}
}

func corners(r gridline.Rect) string {
	return fmt.Sprintf("%d %d %d %d", r.X, r.Y, r.X+r.W-1, r.Y+r.H-1)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
	head := strings.Fields(lines[0])
	m, layer := head[1], head[2]
	client := gridline.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	has, err := client.@@gl_has_layer(«m, layer»)
	switch {
	case errors.Is(err, gridline.ErrNotFound):
		fmt.Fprintln(w, "no map")
		return
	case err != nil:
		panic(err)
	case !has:
		fmt.Fprintln(w, "no layer")
		return
	}

	for _, line := range lines[1:] {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		n := make([]int64, len(f)-1)
		for i, s := range f[1:] {
			n[i], _ = strconv.ParseInt(s, 10, 64)
		}
		var text string
		var err error
		switch f[0] {
		case "at":
			var v int64
			v, err = client.@@gl_get(«m, layer, gridline.Point{X: n[0], Y: n[1]}»)
			text = strconv.FormatInt(v, 10)
		case "box":
			r := rect(n)
			var s int64
			var span gridline.Span
			if s, err = client.@@gl_sum(«m, layer, r»); err == nil {
				span, err = client.@@gl_extrema(«m, layer, r»)
			}
			text = fmt.Sprintf("sum %d min %d max %d", s, span.Min, span.Max)
		case "where":
			var r gridline.Rect
			r, err = client.@@gl_bounds(«m, layer, n[0]»)
			text = corners(r)
			if errors.Is(err, gridline.ErrNotFound) {
				text, err = "none", nil
			}
		case "region":
			p := gridline.Point{X: n[0], Y: n[1]}
			var size int64
			var r gridline.Rect
			if size, err = client.@@gl_region_size(«m, layer, p»); err == nil {
				r, err = client.@@gl_region_bounds(«m, layer, p»)
			}
			text = fmt.Sprintf("%d in %s", size, corners(r))
		case "sight":
			a, b := gridline.Point{X: n[0], Y: n[1]}, gridline.Point{X: n[2], Y: n[3]}
			var p gridline.Point
			p, err = client.@@gl_first_hit(«m, layer, a, b, n[4]»)
			text = fmt.Sprintf("blocked at %d %d", p.X, p.Y)
			if errors.Is(err, gridline.ErrNotFound) {
				text, err = "clear", nil
			}
		case "cost":
			pts := []gridline.Point{}
			for i := 0; i+1 < len(n); i += 2 {
				pts = append(pts, gridline.Point{X: n[i], Y: n[i+1]})
			}
			var v int64
			v, err = client.@@gl_path_cost(«m, layer, pts»)
			text = strconv.FormatInt(v, 10)
		default:
			continue
		}
		switch {
		case errors.Is(err, gridline.ErrOutOfBounds):
			text = "outside"
		case err != nil:
			panic(err)
		}
		fmt.Fprintln(w, text)
	}
}
