package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/docweave"
)

var kinds = []error{docweave.ErrInvalid, docweave.ErrNotFound, docweave.ErrConflict, docweave.ErrNesting, docweave.ErrBroken, docweave.ErrBusy}

var errNoMatch = errors.New("no match")

type editor struct {
	client *docweave.Client
	doc    string
}

func (e *editor) sel(s string) (int64, error) {
	doc := e.doc
	if s == "root" {
		return e.client.@@dw_root(«doc»)
	}
	key, value, _ := strings.Cut(s, "=")
	found, err := e.client.@@dw_find(«doc, key, value»)
	if err != nil {
		return 0, err
	}
	if len(found) == 0 {
		return 0, errNoMatch
	}
	return found[0], nil
}

func (e *editor) run(line string) ([]string, error) {
	c, doc := e.client, e.doc
	f := strings.Split(line, " ")
	node, err := e.sel(f[1])
	if err != nil {
		return nil, err
	}
	rest := ""
	if len(f) > 2 {
		rest = strings.SplitN(line, " ", 3)[2]
	}
	switch f[0] {
	case "show":
		text, err := c.@@dw_render(«doc, node»)
		if text == "" {
			return []string{"(empty)"}, err
		}
		return strings.Split(strings.TrimSuffix(text, "\n"), "\n"), err
	case "path":
		kinds := []string{}
		for cur := node; cur != 0; {
			kind, err := c.@@dw_kind(«doc, cur»)
			if err != nil {
				return nil, err
			}
			kinds = append([]string{kind}, kinds...)
			if cur, err = c.@@dw_parent(«doc, cur»); err != nil {
				return nil, err
			}
		}
		return []string{strings.Join(kinds, "/")}, nil
	case "attrs":
		attrs, err := c.@@dw_attrs(«doc, node»)
		if len(attrs) == 0 {
			return []string{"(none)"}, err
		}
		parts := []string{}
		for _, a := range attrs {
			parts = append(parts, a.Key+"="+a.Value)
		}
		return []string{strings.Join(parts, " ")}, err
	case "set":
		key, value, _ := strings.Cut(f[2], "=")
		return []string{"ok"}, c.@@dw_set_attr(«doc, node, key, value»)
	case "unset":
		return []string{"ok"}, c.@@dw_del_attr(«doc, node, f[2]»)
	case "text":
		return []string{"ok"}, c.@@dw_set_text(«doc, node, rest»)
	case "add":
		id, err := c.@@dw_insert_para(«doc, node, -1, rest»)
		return []string{strconv.FormatInt(id, 10)}, err
	case "drop":
		n, err := c.@@dw_delete(«doc, node»)
		return []string{fmt.Sprintf("dropped %d", n)}, err
	case "move":
		target, err := e.sel(f[2])
		if err != nil {
			return nil, err
		}
		index, _ := strconv.ParseInt(f[3], 10, 64)
		return []string{"ok"}, c.@@dw_move(«doc, node, target, index»)
	}
	style := f[2]
	kids, err := c.@@dw_children(«doc, node»)
	if err != nil {
		return nil, err
	}
	n := 0
	for _, kid := range kids {
		kind, err := c.@@dw_kind(«doc, kid»)
		if err != nil {
			return nil, err
		}
		if kind != "span" {
			continue
		}
		cur, err := c.@@dw_style_of(«doc, kid»)
		if err != nil {
			return nil, err
		}
		if cur != style {
			if err := c.@@dw_restyle(«doc, kid, style»); err != nil {
				return nil, err
			}
			n++
		}
	}
	return []string{fmt.Sprintf("restyled %d", n)}, nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimSuffix(string(data), "\n"), "\n")
	e := &editor{client: docweave.Connect(), doc: strings.Fields(lines[0])[1]}
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range lines[1:] {
		out, err := e.run(line)
		if errors.Is(err, errNoMatch) {
			out, err = []string{"no match"}, nil
		}
		if err != nil {
			out = nil
			for _, k := range kinds {
				if errors.Is(err, k) {
					out = []string{k.Error()}
				}
			}
			if out == nil {
				panic(err)
			}
		}
		for _, l := range out {
			fmt.Fprintln(w, l)
		}
	}
}
