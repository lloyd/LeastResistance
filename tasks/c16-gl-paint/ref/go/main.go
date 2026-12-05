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

func points(n ...int64) []gridline.Point {
	pts := []gridline.Point{}
	for i := 0; i+1 < len(n); i += 2 {
		pts = append(pts, gridline.Point{X: n[i], Y: n[i+1]})
	}
	return pts
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
	head := strings.Fields(lines[0])
	m, layer := head[1], head[2]
	w, _ := strconv.ParseInt(head[3], 10, 64)
	h, _ := strconv.ParseInt(head[4], 10, 64)
	client := gridline.Connect()
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()

	has, err := client.@@gl_has_layer(«m, layer»)
	if errors.Is(err, gridline.ErrNotFound) {
		if err := client.@@gl_create_map(«m, w, h»); err != nil {
			panic(err)
		}
		fmt.Fprintln(out, "new map")
	} else if err != nil {
		panic(err)
	}
	if !has {
		if err := client.@@gl_add_layer(«m, layer, 0»); err != nil {
			panic(err)
		}
		fmt.Fprintln(out, "new layer")
	}

	var extent *gridline.Rect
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
		var v int64
		var err error
		switch f[0] {
		case "dot":
			v, err = client.@@gl_set(«m, layer, gridline.Point{X: n[0], Y: n[1]}, n[2]»)
			text = fmt.Sprintf("was %d", v)
		case "rect":
			r := gridline.Rect{X: min(n[0], n[2]), Y: min(n[1], n[3]), W: abs(n[2]-n[0]) + 1, H: abs(n[3]-n[1]) + 1}
			v, err = client.@@gl_fill_rect(«m, layer, r, n[4]»)
			text = fmt.Sprintf("changed %d", v)
		case "frame":
			pts := points(n[0], n[1], n[2], n[1], n[2], n[3], n[0], n[3], n[0], n[1])
			v, err = client.@@gl_fill_line(«m, layer, pts, n[4]»)
			text = fmt.Sprintf("changed %d", v)
		case "line":
			v, err = client.@@gl_fill_line(«m, layer, points(n[:len(n)-1]...), n[len(n)-1]»)
			text = fmt.Sprintf("changed %d", v)
		case "flood":
			v, err = client.@@gl_flood(«m, layer, gridline.Point{X: n[0], Y: n[1]}, n[2]»)
			text = fmt.Sprintf("changed %d", v)
		case "swap", "show":
			if extent == nil {
				r, err := client.@@gl_extent(«m»)
				if err != nil {
					panic(err)
				}
				extent = &r
			}
			text, err = swapOrShow(client, m, layer, *extent, f[0] == "show", n)
		default:
			continue
		}
		switch {
		case errors.Is(err, gridline.ErrOutOfBounds):
			text = "outside"
		case errors.Is(err, gridline.ErrLocked):
			text = "locked"
		case errors.Is(err, gridline.ErrInvalid):
			text = "invalid"
		case err != nil:
			panic(err)
		}
		fmt.Fprintln(out, text)
	}
}

// swapOrShow reads the whole layer, then prints it or writes it back with two values swapped.
func swapOrShow(client *gridline.Client, m, layer string, r gridline.Rect, show bool, n []int64) (string, error) {
	cells, err := client.@@gl_read_rect(«m, layer, r»)
	if err != nil {
		return "", err
	}
	if show {
		rows := []string{}
		for y := int64(0); y < r.H; y++ {
			row := []string{}
			for _, v := range cells[y*r.W : (y+1)*r.W] {
				row = append(row, strconv.FormatInt(v, 10))
			}
			rows = append(rows, strings.Join(row, " "))
		}
		return strings.Join(rows, "\n"), nil
	}
	for i, v := range cells {
		if v == n[0] {
			cells[i] = n[1]
		} else if v == n[1] {
			cells[i] = n[0]
		}
	}
	changed, err := client.@@gl_write_rect(«m, layer, r, cells»)
	return fmt.Sprintf("changed %d", changed), err
}
