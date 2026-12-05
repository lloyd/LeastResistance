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

const tries = 3

var words = []struct {
	err  error
	word string
}{
	{gridline.ErrInvalid, "invalid"},
	{gridline.ErrNotFound, "not_found"},
	{gridline.ErrConflict, "conflict"},
	{gridline.ErrOutOfBounds, "outside"},
	{gridline.ErrBusy, "busy"},
	{gridline.ErrLocked, "locked"},
	{gridline.ErrUnreachable, "unreachable"},
	{gridline.ErrFull, "full"},
}

func word(err error) string {
	for _, e := range words {
		if errors.Is(err, e.err) {
			return e.word
		}
	}
	panic(err)
}

func abs(v int64) int64 {
	if v < 0 {
		return -v
	}
	return v
}

func rect(n []int64) gridline.Rect {
	return gridline.Rect{X: min(n[0], n[2]), Y: min(n[1], n[3]), W: abs(n[2]-n[0]) + 1, H: abs(n[3]-n[1]) + 1}
}

func must(err error) {
	if err != nil {
		panic(err)
	}
}

// apply makes one batch command as one write call and reports how many
// cells it changed.
func apply(c *gridline.Client, m, layer string, f []string) (int64, error) {
	n := make([]int64, len(f)-1)
	for i, s := range f[1:] {
		n[i], _ = strconv.ParseInt(s, 10, 64)
	}
	switch f[0] {
	case "set":
		was, err := c.@@gl_set(«m, layer, gridline.Point{X: n[0], Y: n[1]}, n[2]»)
		if was != n[2] && err == nil {
			return 1, nil
		}
		return 0, err
	case "fill":
		return c.@@gl_fill_rect(«m, layer, rect(n), n[4]»)
	case "flood":
		return c.@@gl_flood(«m, layer, gridline.Point{X: n[0], Y: n[1]}, n[2]»)
	case "recolor":
		return c.@@gl_replace(«m, layer, rect(n), n[4], n[5]»)
	case "bump":
		return c.@@gl_shift(«m, layer, rect(n), n[4]»)
	case "paste":
		return c.@@gl_copy_rect(«m, layer, rect(n), layer, gridline.Point{X: n[4], Y: n[5]}»)
	}
	var pts []gridline.Point
	for i := 0; i+1 < len(n); i += 2 {
		pts = append(pts, gridline.Point{X: n[i], Y: n[i+1]})
	}
	return c.@@gl_fill_line(«m, layer, pts, n[len(n)-1]»)
}

// runBatch applies every command or none and returns the line to print.
func runBatch(c *gridline.Client, m, layer string, body [][]string) string {
	scratch := layer + "_undo"
	err := c.@@gl_clone_layer(«m, layer, scratch»)
	if errors.Is(err, gridline.ErrNotFound) {
		return "no layer"
	}
	must(err)
	total := int64(0)
	for k, f := range body {
		var err error
		for t := 0; t < tries; t++ {
			var v int64
			if v, err = apply(c, m, layer, f); err == nil {
				total += v
			}
			if !errors.Is(err, gridline.ErrBusy) {
				break
			}
		}
		if err != nil {
			must(c.@@gl_drop_layer(«m, layer»))
			must(c.@@gl_rename_layer(«m, scratch, layer»))
			return fmt.Sprintf("undone at %d %s", k+1, word(err))
		}
	}
	must(c.@@gl_drop_layer(«m, scratch»))
	return fmt.Sprintf("done %d", total)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	var lines [][]string
	for _, line := range strings.Split(string(data), "\n") {
		if f := strings.Fields(line); len(f) > 0 {
			lines = append(lines, f)
		}
	}
	m := lines[0][1]
	c := gridline.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	extent, err := c.@@gl_extent(«m»)
	if errors.Is(err, gridline.ErrNotFound) {
		fmt.Fprintln(w, "no map")
		return
	}
	must(err)
	for i := 1; i < len(lines); {
		j := i + 1
		for lines[j][0] != "end" {
			j++
		}
		fmt.Fprintln(w, runBatch(c, m, lines[i][1], lines[i+1:j]))
		i = j + 1
	}
	names, err := c.@@gl_layers(«m»)
	must(err)
	for _, layer := range names {
		sum, err := c.@@gl_sum(«m, layer, extent»)
		must(err)
		fmt.Fprintf(w, "%s %d\n", layer, sum)
	}
}
