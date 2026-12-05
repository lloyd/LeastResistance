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

var words = []struct {
	err  error
	word string
}{
	{gridline.ErrNotFound, "missing"},
	{gridline.ErrConflict, "exists"},
	{gridline.ErrFull, "full"},
	{gridline.ErrOutOfBounds, "outside"},
	{gridline.ErrLocked, "locked"},
	{gridline.ErrInvalid, "invalid"},
}

func abs(v int64) int64 {
	if v < 0 {
		return -v
	}
	return v
}

func num(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func rect(x0, y0, x1, y1 int64) gridline.Rect {
	return gridline.Rect{X: min(x0, x1), Y: min(y0, y1), W: abs(x1-x0) + 1, H: abs(y1-y0) + 1}
}

// flatten makes layer target from the first source with the others stamped
// on it in order, and leaves no new layer when a step fails.
func flatten(client *gridline.Client, m string, extent gridline.Rect, target string, sources []string) (int64, error) {
	if err := client.@@gl_clone_layer(«m, sources[0], target»); err != nil {
		return 0, err
	}
	total := int64(0)
	for _, src := range sources[1:] {
		n, err := client.@@gl_stamp(«m, src, extent, target, gridline.Point{}, 0»)
		if err != nil {
			if derr := client.@@gl_drop_layer(«m, target»); derr != nil {
				return 0, derr
			}
			return 0, err
		}
		total += n
	}
	return total, nil
}

func command(client *gridline.Client, m string, extent gridline.Rect, f []string) (string, error) {
	switch f[0] {
	case "new":
		return "ok", client.@@gl_add_layer(«m, f[1], num(f[2])»)
	case "dup":
		return "ok", client.@@gl_clone_layer(«m, f[1], f[2]»)
	case "rename":
		return "ok", client.@@gl_rename_layer(«m, f[1], f[2]»)
	case "drop":
		return "ok", client.@@gl_drop_layer(«m, f[1]»)
	case "layers":
		names, err := client.@@gl_layers(«m»)
		return strings.Join(append([]string{"layers"}, names...), " "), err
	case "stamp", "copy":
		r := rect(num(f[2]), num(f[3]), num(f[4]), num(f[5]))
		at := gridline.Point{X: num(f[7]), Y: num(f[8])}
		var n int64
		var err error
		if f[0] == "stamp" {
			n, err = client.@@gl_stamp(«m, f[1], r, f[6], at, 0»)
		} else {
			n, err = client.@@gl_copy_rect(«m, f[1], r, f[6], at»)
		}
		return fmt.Sprintf("changed %d", n), err
	case "lock":
		id, err := client.@@gl_lock(«m, rect(num(f[1]), num(f[2]), num(f[3]), num(f[4]))»)
		return fmt.Sprintf("lock %d", id), err
	case "unlock":
		return "ok", client.@@gl_unlock(«m, num(f[1])»)
	case "locks":
		held, err := client.@@gl_locks(«m»)
		var b strings.Builder
		for _, l := range held {
			fmt.Fprintf(&b, "%d %d %d %d %d\n", l.ID, l.Area.X, l.Area.Y, l.Area.X+l.Area.W-1, l.Area.Y+l.Area.H-1)
		}
		fmt.Fprintf(&b, "locks %d", len(held))
		return b.String(), err
	case "flatten":
		n, err := flatten(client, m, extent, f[1], f[2:])
		return fmt.Sprintf("changed %d", n), err
	}
	return "", nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
	m := strings.Fields(lines[0])[1]
	client := gridline.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	extent, err := client.@@gl_extent(«m»)
	if errors.Is(err, gridline.ErrNotFound) {
		fmt.Fprintln(w, "no map")
		return
	} else if err != nil {
		panic(err)
	}
	for _, line := range lines[1:] {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		text, err := command(client, m, extent, f)
		if err != nil {
			text = ""
			for _, e := range words {
				if errors.Is(err, e.err) {
					text = e.word
					break
				}
			}
			if text == "" {
				panic(err)
			}
		}
		fmt.Fprintln(w, text)
	}
}
