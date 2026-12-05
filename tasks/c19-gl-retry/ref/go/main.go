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
	{gridline.ErrNotFound, "missing"},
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

// writer runs writes, trying each again at once while it is busy, and
// counts the calls.
type writer struct {
	client      *gridline.Client
	calls, busy int
}

func (w *writer) write(f func() (int64, error)) (int64, error) {
	for n := 1; ; n++ {
		w.calls++
		v, err := f()
		if !errors.Is(err, gridline.ErrBusy) {
			return v, err
		}
		w.busy++
		if n == tries {
			return v, err
		}
	}
}

func (w *writer) command(m string, f []string) (string, error) {
	c := w.client
	layer := f[1]
	var n []int64
	for _, s := range f[2:] {
		if v, err := strconv.ParseInt(s, 10, 64); err == nil {
			n = append(n, v)
		}
	}
	var changed int64
	var err error
	switch f[0] {
	case "set":
		p := gridline.Point{X: n[0], Y: n[1]}
		was, err := w.write(func() (int64, error) { return c.@@gl_set(«m, layer, p, n[2]») })
		return fmt.Sprintf("was %d", was), err
	case "move":
		return w.move(m, layer, rect(n[:4]), gridline.Point{X: n[4], Y: n[5]})
	case "fill":
		changed, err = w.write(func() (int64, error) { return c.@@gl_fill_rect(«m, layer, rect(n[:4]), n[4]») })
	case "flood":
		p := gridline.Point{X: n[0], Y: n[1]}
		changed, err = w.write(func() (int64, error) { return c.@@gl_flood(«m, layer, p, n[2]») })
	case "recolor":
		changed, err = w.write(func() (int64, error) { return c.@@gl_replace(«m, layer, rect(n[:4]), n[4], n[5]») })
	case "bump":
		changed, err = w.write(func() (int64, error) { return c.@@gl_shift(«m, layer, rect(n[:4]), n[4]») })
	case "copy":
		at := gridline.Point{X: n[4], Y: n[5]}
		changed, err = w.write(func() (int64, error) { return c.@@gl_copy_rect(«m, layer, rect(n[:4]), f[6], at») })
	default:
		return "", nil
	}
	return fmt.Sprintf("changed %d", changed), err
}

func (w *writer) move(m, layer string, src gridline.Rect, at gridline.Point) (string, error) {
	c := w.client
	vals, err := c.@@gl_read_rect(«m, layer, src»)
	if err != nil {
		return "", err
	}
	moved, err := w.write(func() (int64, error) { return c.@@gl_copy_rect(«m, layer, src, layer, at») })
	if err != nil {
		return "", err
	}
	left := make([]int64, 0, len(vals))
	for y := src.Y; y < src.Y+src.H; y++ {
		for x := src.X; x < src.X+src.W; x++ {
			if at.X <= x && x < at.X+src.W && at.Y <= y && y < at.Y+src.H {
				left = append(left, vals[(y-at.Y)*src.W+x-at.X])
			} else {
				left = append(left, 0)
			}
		}
	}
	k, err := w.write(func() (int64, error) { return c.@@gl_write_rect(«m, layer, src, left») })
	if err != nil {
		return fmt.Sprintf("moved %d then %s", moved, word(err)), nil
	}
	return fmt.Sprintf("moved %d cleared %d", moved, k), nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
	m := strings.Fields(lines[0])[1]
	w := &writer{client: gridline.Connect()}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	for _, line := range lines[1:] {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		text, err := w.command(m, f)
		if err != nil {
			text = word(err)
		}
		fmt.Fprintln(out, text)
	}
	fmt.Fprintf(out, "attempts %d busy %d\n", w.calls, w.busy)
}
