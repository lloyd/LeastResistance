package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"regexp"
	"strings"

	"lr/docweave"
)

var (
	styles  = map[byte]string{'*': "bold", '_': "italic", '`': "code"}
	ordered = regexp.MustCompile(`^\d+\. `)
	kinds   = []error{docweave.ErrInvalid, docweave.ErrNotFound, docweave.ErrConflict, docweave.ErrNesting, docweave.ErrBroken, docweave.ErrBusy}
)

type segment struct{ style, text string }

func segments(text string) []segment {
	out := []segment{}
	plain := ""
	for i := 0; i < len(text); {
		ch := text[i]
		j := -1
		if _, ok := styles[ch]; ok {
			if k := strings.IndexByte(text[i+1:], ch); k >= 0 {
				j = i + 1 + k
			}
		}
		if j > i+1 {
			if plain != "" {
				out = append(out, segment{"plain", plain})
				plain = ""
			}
			out = append(out, segment{styles[ch], text[i+1 : j]})
			i = j + 1
		} else {
			plain += string(ch)
			i++
		}
	}
	if plain != "" {
		out = append(out, segment{"plain", plain})
	}
	return out
}

type line struct {
	kind   string
	level  int
	text   string
	cells  []string
	key    string
	value  string
}

func classify(s string) line {
	level := len(s) - len(strings.TrimLeft(s, "#"))
	switch {
	case level > 0 && strings.HasPrefix(s[level:], " "):
		return line{kind: "heading", level: level, text: s[level+1:]}
	case strings.HasPrefix(s, "- "):
		return line{kind: "bullet", text: s[2:]}
	case ordered.MatchString(s):
		return line{kind: "ordered", text: s[len(ordered.FindString(s)):]}
	case len(s) >= 4 && strings.HasPrefix(s, "| ") && strings.HasSuffix(s, " |"):
		return line{kind: "row", cells: strings.Split(s[2:len(s)-2], " | ")}
	case strings.HasPrefix(s, "@") && strings.Contains(s, "="):
		key, value, _ := strings.Cut(s[1:], "=")
		return line{kind: "attr", key: key, value: value}
	}
	return line{kind: "para", text: s}
}

type importer struct {
	b        *docweave.Builder
	sections int
	block    string
}

func (im *importer) inline(kind, text string) error {
	b := im.b
	segs := segments(text)
	if len(segs) == 1 && segs[0].style == "plain" {
		t := segs[0].text
		switch kind {
		case "para":
			return b.@@dw_para(«t»)
		case "item":
			return b.@@dw_item(«t»)
		}
		return b.@@dw_cell(«t»)
	}
	var err error
	switch kind {
	case "para":
		err = b.@@dw_open_para()
	case "item":
		err = b.@@dw_open_item()
	default:
		err = b.@@dw_open_cell()
	}
	for _, s := range segs {
		if err != nil {
			return err
		}
		t, style := s.text, s.style
		if style == "plain" {
			err = b.@@dw_plain(«t»)
		} else {
			err = b.@@dw_styled(«t, style»)
		}
	}
	if err != nil {
		return err
	}
	switch kind {
	case "para":
		return b.@@dw_close_para()
	case "item":
		return b.@@dw_close_item()
	}
	return b.@@dw_close_cell()
}

func (im *importer) endBlock() error {
	var err error
	switch im.block {
	case "row":
		err = im.b.@@dw_close_table()
	case "bullet", "ordered":
		err = im.b.@@dw_close_list()
	}
	im.block = ""
	return err
}

func (im *importer) row(cells []string) error {
	if err := im.b.@@dw_open_row(); err != nil {
		return err
	}
	for _, c := range cells {
		if err := im.inline("cell", c); err != nil {
			return err
		}
	}
	return im.b.@@dw_close_row()
}

func (im *importer) add(l line) error {
	b := im.b
	switch l.kind {
	case "attr":
		key, value := l.key, l.value
		return b.@@dw_attr(«key, value»)
	case "bullet", "ordered", "row":
		if im.block != l.kind {
			if err := im.endBlock(); err != nil {
				return err
			}
			var err error
			if l.kind == "row" {
				err = b.@@dw_open_table(«int64(len(l.cells))»)
			} else {
				err = b.@@dw_open_list(«l.kind == "ordered"»)
			}
			if err != nil {
				return err
			}
			im.block = l.kind
		}
		if l.kind == "row" {
			return im.row(l.cells)
		}
		return im.inline("item", l.text)
	}
	if err := im.endBlock(); err != nil {
		return err
	}
	if l.kind == "para" {
		return im.inline("para", l.text)
	}
	for ; im.sections >= l.level; im.sections-- {
		if err := b.@@dw_close_section(); err != nil {
			return err
		}
	}
	title := l.text
	if err := b.@@dw_open_section(«title»); err != nil {
		return err
	}
	im.sections++
	return nil
}

func (im *importer) finish() (int64, error) {
	if err := im.endBlock(); err != nil {
		return 0, err
	}
	for ; im.sections > 0; im.sections-- {
		if err := im.b.@@dw_close_section(); err != nil {
			return 0, err
		}
	}
	return im.b.@@dw_commit()
}

func kindOf(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k) {
			return k.Error()
		}
	}
	panic(err)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimSuffix(string(data), "\n"), "\n")
	client := docweave.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	name := ""
	inDoc := false
	var im *importer
	for i, s := range lines {
		n := i + 1
		switch {
		case !inDoc:
			name = strings.TrimPrefix(s, "doc ")
			inDoc = true
			b, err := client.@@dw_begin(«name»)
			im = nil
			if err != nil {
				fmt.Fprintf(w, "%s: %s at line %d\n", name, kindOf(err), n)
			} else {
				im = &importer{b: b}
			}
		case s == "end":
			inDoc = false
			if im == nil {
				continue
			}
			made, err := im.finish()
			if err != nil {
				fmt.Fprintf(w, "%s: %s at line %d\n", name, kindOf(err), n)
				if err := im.b.@@dw_abandon(); err != nil {
					panic(err)
				}
			} else {
				fmt.Fprintf(w, "%s: %d nodes\n", name, made)
			}
		case im != nil:
			if err := im.add(classify(s)); err != nil {
				fmt.Fprintf(w, "%s: %s at line %d\n", name, kindOf(err), n)
				if err := im.b.@@dw_abandon(); err != nil {
					panic(err)
				}
				im = nil
			}
		}
	}
}
