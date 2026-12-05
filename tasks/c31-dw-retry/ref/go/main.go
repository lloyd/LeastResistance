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

// steps adds the body's lines; it returns the first failure.
func steps(b *docweave.Builder, body []string) error {
	section, listing := false, false
	for _, line := range body {
		var err error
		key, value, hasEq := strings.Cut(line[min(1, len(line)):], "=")
		switch {
		case strings.HasPrefix(line, "- "):
			if !listing {
				if err = b.@@dw_open_list(«false»); err != nil {
					return err
				}
				listing = true
			}
			text := line[2:]
			err = b.@@dw_item(«text»)
		case strings.HasPrefix(line, "@") && hasEq:
			err = b.@@dw_attr(«key, value»)
		default:
			if listing {
				if err = b.@@dw_close_list(); err != nil {
					return err
				}
				listing = false
			}
			if strings.HasPrefix(line, "# ") {
				if section {
					if err = b.@@dw_close_section(); err != nil {
						return err
					}
				}
				title := line[2:]
				err = b.@@dw_open_section(«title»)
				section = true
			} else {
				err = b.@@dw_para(«line»)
			}
		}
		if err != nil {
			return err
		}
	}
	if listing {
		if err := b.@@dw_close_list(); err != nil {
			return err
		}
	}
	if section {
		return b.@@dw_close_section()
	}
	return nil
}

func buildDoc(c *docweave.Client, name string, body []string) string {
	last := ""
	for attempt := 1; attempt <= 3; attempt++ {
		made, err := c.@@dw_build(«name, func(b *docweave.Builder) error { return steps(b, body) }»)
		if err == nil {
			return fmt.Sprintf("%s: %d nodes, attempt %d", name, made, attempt)
		}
		last = kindOf(err)
		if last != "broken" && last != "busy" {
			return name + ": " + last
		}
	}
	return fmt.Sprintf("%s: gave up (%s)", name, last)
}

func redo(c *docweave.Client, name string) error {
	found, err := c.@@dw_exists(«name»)
	if err != nil || !found {
		return err
	}
	return c.@@dw_drop(«name»)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	c := docweave.Connect()
	var head []string
	var body []string
	for _, line := range strings.Split(strings.TrimSuffix(string(data), "\n"), "\n") {
		switch {
		case head == nil:
			head, body = strings.SplitN(line, " ", 2), nil
		case line != "end":
			body = append(body, line)
		default:
			op, name := head[0], head[1]
			head = nil
			if op == "redo" {
				if err := redo(c, name); err != nil {
					fmt.Fprintf(w, "%s: %s\n", name, kindOf(err))
					continue
				}
			}
			fmt.Fprintln(w, buildDoc(c, name, body))
		}
	}
}
