package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"sort"
	"strconv"
	"strings"
)

const ws = " \t"

func isName(s string) bool {
	if s == "" || s[0] < 'a' || s[0] > 'z' {
		return false
	}
	for i := 1; i < len(s); i++ {
		c := s[i]
		if !(c >= 'a' && c <= 'z' || c >= '0' && c <= '9' || c == '_') {
			return false
		}
	}
	return true
}

func trim(s string) string { return strings.Trim(s, ws) }

type kind int

const (
	kindInt kind = iota
	kindBool
	kindString
	kindList
)

var kindNames = [...]string{"int", "bool", "string", "list"}

// part is literal text, or a ${...} reference when isRef is set; an empty
// section names a key of the section the value is expanded for.
type part struct {
	text    string
	isRef   bool
	section string
	key     string
}

type value struct {
	kind  kind
	num   int64
	flag  bool
	parts []part
	items []*value
}

func parseParts(text string, escapes bool) ([]part, error) {
	var parts []part
	var buf strings.Builder
	flush := func() {
		if buf.Len() > 0 {
			parts = append(parts, part{text: buf.String()})
			buf.Reset()
		}
	}
	for i := 0; i < len(text); {
		c := text[i]
		switch {
		case escapes && c == '\\':
			if i+1 >= len(text) {
				return nil, errors.New("bad escape")
			}
			switch text[i+1] {
			case '"', '\\', '$':
				buf.WriteByte(text[i+1])
			case 't':
				buf.WriteByte('\t')
			default:
				return nil, errors.New("bad escape")
			}
			i += 2
		case strings.HasPrefix(text[i:], "${"):
			end := strings.IndexByte(text[i:], '}')
			if end < 0 {
				return nil, errors.New("bad reference")
			}
			inner := text[i+2 : i+end]
			ref := part{isRef: true, key: inner}
			if !isName(inner) {
				sec, key, ok := strings.Cut(inner, ".")
				if !ok || !isName(sec) || !isName(key) {
					return nil, errors.New("bad reference")
				}
				ref.section, ref.key = sec, key
			}
			flush()
			parts = append(parts, ref)
			i += end + 1
		default:
			buf.WriteByte(c)
			i++
		}
	}
	flush()
	return parts, nil
}

// scanQuoted returns the raw body of the quoted string at text[start] and the index after it.
func scanQuoted(text string, start int) (string, int, error) {
	for i := start + 1; i < len(text); i++ {
		switch text[i] {
		case '\\':
			i++
		case '"':
			return text[start+1 : i], i + 1, nil
		}
	}
	return "", 0, errors.New("unterminated string")
}

// parseScalar returns nil without an error when the text is not a scalar.
func parseScalar(text string) (*value, error) {
	switch text {
	case "true", "false":
		return &value{kind: kindBool, flag: text == "true"}, nil
	}
	digits := strings.TrimPrefix(text, "-")
	if digits == "" || strings.Trim(digits, "0123456789") != "" {
		return nil, nil
	}
	n, err := strconv.ParseInt(text, 10, 64)
	if err != nil {
		return nil, errors.New("integer out of range")
	}
	return &value{kind: kindInt, num: n}, nil
}

func skipWS(text string, i int) int {
	for i < len(text) && (text[i] == ' ' || text[i] == '\t') {
		i++
	}
	return i
}

func parseList(text string) (*value, error) {
	list := &value{kind: kindList}
	errBadList := errors.New("bad list")
	i := 1
	for {
		i = skipWS(text, i)
		if len(list.items) == 0 && i < len(text) && text[i] == ']' {
			i++
			break
		}
		if i < len(text) && text[i] == '"' {
			body, next, err := scanQuoted(text, i)
			if err != nil {
				return nil, err
			}
			parts, err := parseParts(body, true)
			if err != nil {
				return nil, err
			}
			list.items = append(list.items, &value{kind: kindString, parts: parts})
			i = next
		} else {
			end := strings.IndexAny(text[i:], ",]")
			if end < 0 {
				end = len(text)
			} else {
				end += i
			}
			item, err := parseScalar(trim(text[i:end]))
			if err != nil {
				return nil, err
			}
			if item == nil {
				return nil, errBadList
			}
			list.items = append(list.items, item)
			i = end
		}
		i = skipWS(text, i)
		if i < len(text) && text[i] == ',' {
			i++
			continue
		}
		if i < len(text) && text[i] == ']' {
			i++
			break
		}
		return nil, errBadList
	}
	if trim(text[i:]) != "" {
		return nil, errBadList
	}
	return list, nil
}

func parseValue(text string) (*value, error) {
	if text == "" {
		return nil, errors.New("missing value")
	}
	if v, err := parseScalar(text); err != nil || v != nil {
		return v, err
	}
	switch text[0] {
	case '"':
		body, end, err := scanQuoted(text, 0)
		if err != nil {
			return nil, err
		}
		if trim(text[end:]) != "" {
			return nil, errors.New("trailing text")
		}
		parts, err := parseParts(body, true)
		if err != nil {
			return nil, err
		}
		return &value{kind: kindString, parts: parts}, nil
	case '[':
		return parseList(text)
	}
	parts, err := parseParts(text, false)
	if err != nil {
		return nil, err
	}
	return &value{kind: kindString, parts: parts}, nil
}

type section struct {
	name    string
	parents []*section
	entries map[string]*value
}

type config struct {
	order    []string
	sections map[string]*section
}

func newConfig() *config { return &config{sections: map[string]*section{}} }

func (c *config) header(line string) (*section, error) {
	errBadHeader := errors.New("bad section header")
	if !strings.HasSuffix(line, "]") {
		return nil, errBadHeader
	}
	inner := strings.TrimSuffix(strings.TrimPrefix(line, "["), "]")
	name, list, hasParents := strings.Cut(inner, ":")
	name = trim(name)
	var parents []string
	if hasParents {
		parents = strings.Split(list, ",")
	}
	for i := range parents {
		parents[i] = trim(parents[i])
		if !isName(parents[i]) {
			return nil, errBadHeader
		}
	}
	if !isName(name) {
		return nil, errBadHeader
	}
	existing, exists := c.sections[name]
	if exists && hasParents {
		return nil, errors.New("parents redeclared")
	}
	s := &section{name: name, entries: map[string]*value{}}
	for i, p := range parents {
		for _, q := range parents[:i] {
			if p == q {
				return nil, fmt.Errorf("duplicate parent %s", p)
			}
		}
		parent, ok := c.sections[p]
		if !ok {
			return nil, fmt.Errorf("unknown parent %s", p)
		}
		s.parents = append(s.parents, parent)
	}
	if exists {
		return existing, nil
	}
	c.sections[name] = s
	c.order = append(c.order, name)
	return s, nil
}

func (c *config) store(s *section, key string, v *value) {
	s.entries[key] = v
}

func (c *config) entry(current *section, line string) error {
	key, rest, ok := strings.Cut(line, "=")
	if !ok {
		return errors.New("missing =")
	}
	key = trim(key)
	if !isName(key) {
		return errors.New("bad key")
	}
	if current == nil {
		return errors.New("key outside section")
	}
	v, err := parseValue(trim(rest))
	if err != nil {
		return err
	}
	if _, dup := current.entries[key]; dup {
		return fmt.Errorf("duplicate key %s", key)
	}
	c.store(current, key, v)
	return nil
}

func (c *config) parse(lines []string) error {
	var current *section
	for n, raw := range lines {
		line := trim(raw)
		var err error
		switch {
		case line == "" || line[0] == '#' || line[0] == ';':
		case line[0] == '[':
			var s *section
			if s, err = c.header(line); err == nil {
				current = s
			}
		default:
			err = c.entry(current, line)
		}
		if err != nil {
			return fmt.Errorf("line %d: %w", n+1, err)
		}
	}
	return nil
}

func (c *config) section(name string) (*section, error) {
	s, ok := c.sections[name]
	if !ok {
		return nil, fmt.Errorf("no section %s", name)
	}
	return s, nil
}

// lineage lists s, then each parent's lineage in turn, each section once.
func lineage(s *section) []*section {
	var order []*section
	seen := map[*section]bool{}
	var visit func(*section)
	visit = func(s *section) {
		if seen[s] {
			return
		}
		seen[s] = true
		order = append(order, s)
		for _, p := range s.parents {
			visit(p)
		}
	}
	visit(s)
	return order
}

// find returns the section of s's lineage that holds key, or nil.
func (c *config) find(s *section, key string) *section {
	for _, l := range lineage(s) {
		if _, ok := l.entries[key]; ok {
			return l
		}
	}
	return nil
}

// lookup returns the value of key as seen from s, or nil.
func (c *config) lookup(s *section, key string) *value {
	if owner := c.find(s, key); owner != nil {
		return owner.entries[key]
	}
	return nil
}

func (c *config) keys(s *section) []string {
	seen := map[string]bool{}
	var keys []string
	for _, l := range lineage(s) {
		for k := range l.entries {
			if !seen[k] {
				seen[k] = true
				keys = append(keys, k)
			}
		}
	}
	sort.Strings(keys)
	return keys
}

func (c *config) value(sec, key string) (*value, error) {
	s, err := c.section(sec)
	if err != nil {
		return nil, err
	}
	v := c.lookup(s, key)
	if v == nil {
		return nil, fmt.Errorf("no key %s.%s", sec, key)
	}
	return v, nil
}

// expander expands references; active holds the section.key pairs being
// expanded, so a reference back into one of them is a cycle. A bare reference
// resolves in the section the value is expanded for, which for an inherited
// value is not the one holding it.
type expander struct {
	cfg    *config
	active []string
}

func (e *expander) resolve(p part, context *section) (string, error) {
	sec := p.section
	if sec == "" {
		sec = context.name
	}
	var v *value
	s, ok := e.cfg.sections[sec]
	if ok {
		v = e.cfg.lookup(s, p.key)
	}
	pair := sec + "." + p.key
	if v == nil {
		return "", fmt.Errorf("undefined reference %s", pair)
	}
	for _, a := range e.active {
		if a == pair {
			return "", fmt.Errorf("reference cycle at %s", pair)
		}
	}
	e.active = append(e.active, pair)
	defer func() { e.active = e.active[:len(e.active)-1] }()
	return e.display(v, s, false)
}

func (e *expander) display(v *value, context *section, quote bool) (string, error) {
	switch v.kind {
	case kindInt:
		return strconv.FormatInt(v.num, 10), nil
	case kindBool:
		return strconv.FormatBool(v.flag), nil
	case kindString:
		var b strings.Builder
		for _, p := range v.parts {
			if !p.isRef {
				b.WriteString(p.text)
				continue
			}
			text, err := e.resolve(p, context)
			if err != nil {
				return "", err
			}
			b.WriteString(text)
		}
		if quote {
			return `"` + b.String() + `"`, nil
		}
		return b.String(), nil
	}
	shown := make([]string, len(v.items))
	for i, item := range v.items {
		text, err := e.display(item, context, true)
		if err != nil {
			return "", err
		}
		shown[i] = text
	}
	return "[" + strings.Join(shown, ", ") + "]", nil
}

func (c *config) expand(sec, key string, v *value) (string, error) {
	e := &expander{cfg: c, active: []string{sec + "." + key}}
	return e.display(v, c.sections[sec], false)
}

var errBadQuery = errors.New("bad query")

func splitPath(path string) (string, string, error) {
	sec, key, ok := strings.Cut(path, ".")
	if !ok || !isName(sec) || !isName(key) {
		return "", "", errBadQuery
	}
	return sec, key, nil
}

func orNone(s string) string {
	if s == "" {
		return "(none)"
	}
	return s
}

var arity = map[string]int{
	"sections": 0, "keys": 1, "get": 1, "type": 1, "has": 1, "len": 1, "sum": 1, "dump": 1, "unset": 1,
	"origin": 1, "lineage": 1,
}

func (c *config) query(line string) ([]string, error) {
	words := strings.Fields(line)
	if words[0] == "set" {
		rest := strings.TrimLeft(trim(line)[3:], ws)
		cut := strings.IndexAny(rest, ws)
		if cut < 0 {
			return nil, errBadQuery
		}
		path, text := rest[:cut], trim(rest[cut:])
		sec, key, err := splitPath(path)
		if err != nil {
			return nil, err
		}
		s, err := c.section(sec)
		if err != nil {
			return nil, err
		}
		v, err := parseValue(text)
		if err != nil {
			return nil, err
		}
		c.store(s, key, v)
		return []string{"ok"}, nil
	}
	if n, ok := arity[words[0]]; !ok || len(words) != n+1 {
		return nil, errBadQuery
	}
	switch words[0] {
	case "sections":
		return []string{orNone(strings.Join(c.order, " "))}, nil
	case "keys", "dump", "lineage":
		s, err := c.section(words[1])
		if err != nil {
			return nil, err
		}
		if words[0] == "lineage" {
			var names []string
			for _, l := range lineage(s) {
				names = append(names, l.name)
			}
			return []string{strings.Join(names, " ")}, nil
		}
		if words[0] == "keys" {
			return []string{orNone(strings.Join(c.keys(s), " "))}, nil
		}
		out := []string{"[" + s.name + "]"}
		for _, k := range c.keys(s) {
			text, err := c.expand(s.name, k, c.lookup(s, k))
			if err != nil {
				out = append(out, k+" ! "+err.Error())
			} else {
				out = append(out, k+" = "+text)
			}
		}
		return out, nil
	}
	sec, key, err := splitPath(words[1])
	if err != nil {
		return nil, err
	}
	switch words[0] {
	case "has":
		s, err := c.section(sec)
		if err != nil {
			return nil, err
		}
		return []string{strconv.FormatBool(c.lookup(s, key) != nil)}, nil
	case "unset":
		s, err := c.section(sec)
		if err != nil {
			return nil, err
		}
		if _, ok := s.entries[key]; !ok {
			return nil, fmt.Errorf("no key %s.%s", sec, key)
		}
		delete(s.entries, key)
		return []string{"ok"}, nil
	}
	v, err := c.value(sec, key)
	if err != nil {
		return nil, err
	}
	switch words[0] {
	case "origin":
		return []string{c.find(c.sections[sec], key).name}, nil
	case "type":
		return []string{kindNames[v.kind]}, nil
	case "get":
		text, err := c.expand(sec, key, v)
		if err != nil {
			return nil, err
		}
		return []string{text}, nil
	case "len":
		switch v.kind {
		case kindList:
			return []string{strconv.Itoa(len(v.items))}, nil
		case kindString:
			text, err := c.expand(sec, key, v)
			if err != nil {
				return nil, err
			}
			return []string{strconv.Itoa(len(text))}, nil
		}
		return nil, errors.New("no length")
	}
	return c.sum(v)
}

func (c *config) sum(v *value) ([]string, error) {
	errNotNumeric := errors.New("not numeric")
	switch v.kind {
	case kindInt:
		return []string{strconv.FormatInt(v.num, 10)}, nil
	case kindList:
		for _, item := range v.items {
			if item.kind != kindInt {
				return nil, errNotNumeric
			}
		}
		var total int64
		for _, item := range v.items {
			next := total + item.num
			// Go wraps silently: an overflow shows as a sum on the wrong side.
			if (item.num > 0 && next < total) || (item.num < 0 && next > total) {
				return nil, errors.New("overflow")
			}
			total = next
		}
		return []string{strconv.FormatInt(total, 10)}, nil
	}
	return nil, errNotNumeric
}

func main() {
	input, err := io.ReadAll(os.Stdin)
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
	lines := strings.Split(string(input), "\n")
	if len(lines) > 0 && lines[len(lines)-1] == "" {
		lines = lines[:len(lines)-1]
	}
	split := len(lines)
	for i, l := range lines {
		if trim(l) == "%%" {
			split = i
			break
		}
	}
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	cfg := newConfig()
	if err := cfg.parse(lines[:split]); err != nil {
		fmt.Fprintf(w, "error: %v\n", err)
		return
	}
	for i := split + 1; i < len(lines); i++ {
		if strings.TrimSpace(lines[i]) == "" {
			continue
		}
		out, err := cfg.query(lines[i])
		if err != nil {
			fmt.Fprintf(w, "error: %v\n", err)
			continue
		}
		for _, l := range out {
			fmt.Fprintln(w, l)
		}
	}
}
