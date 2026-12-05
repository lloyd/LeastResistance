package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/kvtape"
)

var (
	errMismatch = errors.New("mismatch")
	errAborted  = errors.New("aborted")
)

func kindOf(err error) string {
	for _, k := range []error{kvtape.ErrInvalid, kvtape.ErrNotFound, kvtape.ErrConflict, errMismatch, errAborted} {
		if errors.Is(err, k) {
			return k.Error()
		}
	}
	panic(err)
}

type group struct {
	client  *kvtape.Client
	marks   map[string]int64
	order   []string
	written int
}

func (g *group) mark(tapes ...string) error {
	for _, t := range tapes {
		if _, ok := g.marks[t]; ok {
			continue
		}
		m, err := g.client.@@mark(«t»)
		if err != nil {
			return err
		}
		g.marks[t] = m
		g.order = append(g.order, t)
	}
	return nil
}

func (g *group) apply(f []string) error {
	c := g.client
	switch f[0] {
	case "set", "del", "add":
		if err := g.mark(f[1]); err != nil {
			return err
		}
		var err error
		switch f[0] {
		case "set":
			v, _ := strconv.ParseInt(f[3], 10, 64)
			_, err = c.@@put(«f[1], f[2], v»)
		case "del":
			_, err = c.@@remove(«f[1], f[2]»)
		default:
			var v int64
			if v, err = c.@@get(«f[1], f[2]»); err == nil {
				d, _ := strconv.ParseInt(f[3], 10, 64)
				sum := v + d
				_, err = c.@@put(«f[1], f[2], sum»)
			}
		}
		if err != nil {
			return err
		}
		g.written++
	case "move":
		src, dst, key := f[1], f[2], f[3]
		if err := g.mark(src, dst); err != nil {
			return err
		}
		v, err := c.@@get(«src, key»)
		if err != nil {
			return err
		}
		if _, err := c.@@put(«dst, key, v»); err != nil {
			return err
		}
		g.written++
		if _, err := c.@@remove(«src, key»); err != nil {
			return err
		}
		g.written++
	case "expect":
		v, err := c.@@get(«f[1], f[2]»)
		if err != nil {
			return err
		}
		if want, _ := strconv.ParseInt(f[3], 10, 64); v != want {
			return errMismatch
		}
	case "abort":
		return errAborted
	}
	return nil
}

func runGroup(client *kvtape.Client, ops [][]string) string {
	g := &group{client: client, marks: map[string]int64{}}
	for n, f := range ops {
		if err := g.apply(f); err != nil {
			for _, t := range g.order {
				if err := client.@@rewind(«t, g.marks[t]»); err != nil {
					panic(err)
				}
			}
			return fmt.Sprintf("failed %d %s undone %d", n+1, kindOf(err), g.written)
		}
	}
	return fmt.Sprintf("ok %d", g.written)
}

func top(client *kvtape.Client, cmd, tape string) string {
	var text string
	var err error
	if cmd == "check" {
		var records, live int64
		if records, err = client.@@records(«tape»); err == nil {
			if live, err = client.@@size(«tape»); err == nil {
				text = fmt.Sprintf("%s records %d live %d", tape, records, live)
			}
		}
	} else {
		var dropped int64
		if dropped, err = client.@@compact(«tape»); err == nil {
			text = fmt.Sprintf("%s dropped %d", tape, dropped)
		}
	}
	switch {
	case err == nil:
		return text
	case errors.Is(err, kvtape.ErrNotFound):
		return tape + " missing"
	case errors.Is(err, kvtape.ErrInvalid):
		return tape + " invalid"
	}
	panic(err)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := kvtape.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	label, inGroup := "", false
	var ops [][]string
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		switch {
		case len(f) == 0:
		case inGroup && f[0] == "end":
			fmt.Fprintf(w, "%s %s\n", label, runGroup(client, ops))
			inGroup = false
		case inGroup:
			ops = append(ops, f)
		case f[0] == "begin":
			label, inGroup, ops = f[1], true, nil
		default:
			fmt.Fprintln(w, top(client, f[0], f[1]))
		}
	}
}
