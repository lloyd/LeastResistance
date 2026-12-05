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

var kinds = []error{docweave.ErrInvalid, docweave.ErrNotFound, docweave.ErrConflict, docweave.ErrNesting, docweave.ErrBroken, docweave.ErrBusy}

func kindOf(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k) {
			return k.Error()
		}
	}
	panic(err)
}

func fillRows(b *docweave.Builder, lines []string, rows bool) error {
	for _, line := range lines {
		if !rows {
			if err := b.@@dw_item(«line»); err != nil {
				return err
			}
			continue
		}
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
	return nil
}

func add(c *docweave.Client, doc, slot string, lines []string, rows bool) (string, error) {
	found, err := c.@@dw_find(«doc, "slot", slot»)
	if err != nil {
		return "", err
	}
	if len(found) == 0 {
		return slot + ": no match", nil
	}
	parent := found[0]
	b, err := c.@@dw_graft(«doc, parent, -1»)
	if err != nil {
		return "", err
	}
	var last, made int64
	err = fillRows(b, lines, rows)
	if err == nil {
		last, err = b.@@dw_last_id()
	}
	if err == nil {
		made, err = b.@@dw_commit()
	}
	if err != nil {
		if aerr := b.@@dw_abandon(); aerr != nil {
			panic(aerr)
		}
		return "", err
	}
	return fmt.Sprintf("%s: added %d, last %d", slot, made, last), nil
}

func fill(c *docweave.Client, doc, slot, text string) (string, error) {
	found, err := c.@@dw_find(«doc, "slot", slot»)
	if err != nil {
		return "", err
	}
	if len(found) == 0 {
		return slot + ": no match", nil
	}
	for _, node := range found {
		if err := c.@@dw_set_text(«doc, node, text»); err != nil {
			return "", err
		}
	}
	return fmt.Sprintf("%s: filled %d", slot, len(found)), nil
}

func finish(c *docweave.Client, doc string, w io.Writer) {
	size, err := c.@@dw_size(«doc»)
	if err != nil {
		panic(err)
	}
	root, err := c.@@dw_root(«doc»)
	if err != nil {
		panic(err)
	}
	text, err := c.@@dw_render(«doc, root»)
	if err != nil {
		panic(err)
	}
	fmt.Fprintf(w, "%s: %d nodes\n%s", doc, size, text)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimSuffix(string(data), "\n"), "\n")
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	c := docweave.Connect()
	doc, live := "", false
	for i := 0; i < len(lines); {
		line := lines[i]
		f := strings.Split(line, " ")
		i++
		var block []string
		if f[0] == "rows" || f[0] == "items" {
			for lines[i] != "end" {
				block = append(block, lines[i])
				i++
			}
			i++
		}
		switch {
		case f[0] == "use":
			doc, live = f[3], true
			if err := c.@@dw_copy(«f[1], doc»); err != nil {
				fmt.Fprintf(w, "%s: %s\n", doc, kindOf(err))
				live = false
			}
		case !live:
		case f[0] == "done":
			finish(c, doc, w)
			live = false
		default:
			slot := f[1]
			var res string
			var err error
			if f[0] == "fill" {
				res, err = fill(c, doc, slot, strings.Join(f[2:], " "))
			} else {
				res, err = add(c, doc, slot, block, f[0] == "rows")
			}
			if err != nil {
				res = slot + ": " + kindOf(err)
			}
			fmt.Fprintln(w, res)
		}
	}
}
