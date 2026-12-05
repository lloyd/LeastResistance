package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strings"

	"lr/docweave"
)

var (
	errNoMatch = errors.New("no match")
	kinds      = []error{docweave.ErrInvalid, docweave.ErrNotFound, docweave.ErrConflict, docweave.ErrNesting, docweave.ErrBroken, docweave.ErrBusy, errNoMatch}
)

func kindOf(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k) {
			return k.Error()
		}
	}
	panic(err)
}

type step struct {
	line  string
	block []string
}

func selectNode(c *docweave.Client, doc, sel string) (int64, error) {
	if sel == "root" {
		return c.@@dw_root(«doc»)
	}
	key, value, _ := strings.Cut(sel, "=")
	found, err := c.@@dw_find(«doc, key, value»)
	if err != nil {
		return 0, err
	}
	if len(found) == 0 {
		return 0, errNoMatch
	}
	return found[0], nil
}

func fillRows(b *docweave.Builder, lines []string) error {
	for _, line := range lines {
		if err := b.@@dw_open_row(); err != nil {
			return err
		}
		for _, cell := range strings.Split(line, " | ") {
			if err := b.@@dw_cell(«cell»); err != nil {
				return err
			}
		}
		if err := b.@@dw_close_row(); err != nil {
			return err
		}
	}
	var err error
	for attempt := 0; attempt < 3; attempt++ {
		if _, err = b.@@dw_commit(); !errors.Is(err, docweave.ErrBusy) {
			break
		}
	}
	return err
}

func addRows(c *docweave.Client, doc string, node int64, lines []string) error {
	b, err := c.@@dw_graft(«doc, node, -1»)
	if err != nil {
		return err
	}
	if err := fillRows(b, lines); err != nil {
		if aerr := b.@@dw_abandon(); aerr != nil {
			panic(aerr)
		}
		return err
	}
	return nil
}

func run(c *docweave.Client, doc string, s step) error {
	f := strings.SplitN(s.line, " ", 3)
	node, err := selectNode(c, doc, f[1])
	if err != nil {
		return err
	}
	rest := ""
	if len(f) > 2 {
		rest = f[2]
	}
	switch f[0] {
	case "add":
		_, err = c.@@dw_insert_para(«doc, node, -1, rest»)
	case "rows":
		err = addRows(c, doc, node, s.block)
	case "title":
		err = c.@@dw_set_text(«doc, node, rest»)
	case "drop":
		_, err = c.@@dw_delete(«doc, node»)
	default:
		key, value, _ := strings.Cut(rest, "=")
		err = c.@@dw_set_attr(«doc, node, key, value»)
	}
	return err
}

// job edits a copy, so a failed job only has to throw the copy away and the
// original keeps its id counter untouched.
func job(c *docweave.Client, doc string, steps []step) string {
	wip := doc + "_wip"
	if err := c.@@dw_copy(«doc, wip»); err != nil {
		return doc + ": " + kindOf(err)
	}
	for k, s := range steps {
		if err := run(c, wip, s); err != nil {
			if derr := c.@@dw_drop(«wip»); derr != nil {
				panic(derr)
			}
			return fmt.Sprintf("%s: failed at step %d (%s)", doc, k+1, kindOf(err))
		}
	}
	size, err := c.@@dw_size(«wip»)
	if err == nil {
		err = c.@@dw_drop(«doc»)
	}
	if err == nil {
		err = c.@@dw_rename(«wip, doc»)
	}
	if err != nil {
		panic(err)
	}
	return fmt.Sprintf("%s: ok, %d nodes", doc, size)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimSuffix(string(data), "\n"), "\n")
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	c := docweave.Connect()
	for i := 0; i < len(lines); {
		doc := strings.TrimPrefix(lines[i], "job ")
		i++
		var steps []step
		for lines[i] != "done" {
			s := step{line: lines[i]}
			i++
			if strings.HasPrefix(s.line, "rows ") {
				for lines[i] != "end" {
					s.block = append(s.block, lines[i])
					i++
				}
				i++
			}
			steps = append(steps, s)
		}
		i++
		fmt.Fprintln(w, job(c, doc, steps))
	}
}
