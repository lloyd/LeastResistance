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

type session struct {
	client          *gridline.Client
	m, layer, trail string
	wall            int64
	extent          *gridline.Rect
}

func (s *session) command(f []string) (string, error) {
	n := make([]int64, len(f))
	for i := 1; i < len(f); i++ {
		n[i], _ = strconv.ParseInt(f[i], 10, 64)
	}
	c := s.client
	if f[0] == "trail" {
		if s.extent == nil {
			r, err := c.@@gl_extent(«s.m»)
			if err != nil {
				return "", err
			}
			s.extent = &r
		}
		bare, err := c.@@gl_count(«s.m, s.trail, *s.extent, 0»)
		return fmt.Sprintf("trail %d", s.extent.W*s.extent.H-bare), err
	}
	a := gridline.Point{X: n[1], Y: n[2]}
	b := gridline.Point{X: n[3], Y: n[4]}
	switch f[0] {
	case "dist":
		d := make([]int64, 0, 3)
		for _, k := range []string{"manhattan", "chebyshev", "euclid2"} {
			v, err := c.@@gl_distance(«a, b, k»)
			if err != nil {
				return "", err
			}
			d = append(d, v)
		}
		return fmt.Sprintf("manhattan %d chebyshev %d euclid2 %d", d[0], d[1], d[2]), nil
	case "steps":
		v, err := c.@@gl_steps(«s.m, s.layer, a, b, s.wall»)
		return strconv.FormatInt(v, 10), err
	case "look":
		p, err := c.@@gl_first_hit(«s.m, s.layer, a, b, s.wall»)
		if errors.Is(err, gridline.ErrNotFound) {
			return "clear", nil
		}
		return fmt.Sprintf("hit %d %d", p.X, p.Y), err
	case "walk":
		route, err := c.@@gl_route(«s.m, s.layer, a, b, s.wall»)
		if err != nil {
			return "", err
		}
		cost, err := c.@@gl_path_cost(«s.m, s.layer, route»)
		if err != nil {
			return "", err
		}
		head := fmt.Sprintf("steps %d cost %d", len(route)-1, cost)
		k, err := c.@@gl_fill_line(«s.m, s.trail, route, n[5]»)
		if errors.Is(err, gridline.ErrLocked) {
			return head + " locked", nil
		}
		return fmt.Sprintf("%s marked %d", head, k), err
	}
	return "", nil
}

// open reports whether the trail layer had to be added, and found false
// when the layer to read is missing.
func (s *session) open() (found, added bool, err error) {
	if ok, err := s.client.@@gl_has_layer(«s.m, s.layer»); err != nil || !ok {
		return false, false, err
	}
	if ok, err := s.client.@@gl_has_layer(«s.m, s.trail»); err != nil || ok {
		return true, false, err
	}
	return true, true, s.client.@@gl_add_layer(«s.m, s.trail, 0»)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
	head := strings.Fields(lines[0])
	wall, _ := strconv.ParseInt(head[3], 10, 64)
	s := &session{client: gridline.Connect(), m: head[1], layer: head[2], trail: head[4], wall: wall}
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	found, added, err := s.open()
	switch {
	case errors.Is(err, gridline.ErrNotFound):
		fmt.Fprintln(w, "no map")
		return
	case err != nil:
		panic(err)
	case !found:
		fmt.Fprintln(w, "no layer")
		return
	case added:
		fmt.Fprintln(w, "new trail")
	}
	for _, line := range lines[1:] {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		text, err := s.command(f)
		switch {
		case err == nil:
		case errors.Is(err, gridline.ErrOutOfBounds):
			text = "outside"
		case errors.Is(err, gridline.ErrUnreachable):
			text = "unreachable"
		case errors.Is(err, gridline.ErrInvalid):
			text = "invalid"
		default:
			panic(err)
		}
		fmt.Fprintln(w, text)
	}
}
