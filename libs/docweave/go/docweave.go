// Package docweave stores named documents built as trees of nodes. See docweave.md.
package docweave

import (
	"errors"
	"fmt"
	"os"
	"regexp"
	"slices"
	"sort"
	"strconv"
	"strings"
)

const (
	fixtureFile = "docweave_fixture.txt"
	stateFile   = "docweave_state.txt"
	maxAttrs    = 8
)

// Sentinels for errors.Is; every returned error wraps exactly one.
var (
	ErrInvalid  = errors.New("invalid")
	ErrNotFound = errors.New("not_found")
	ErrConflict = errors.New("conflict")
	ErrNesting  = errors.New("nesting")
	ErrBroken   = errors.New("broken")
	ErrBusy     = errors.New("busy")
)

var (
	nameRe  = regexp.MustCompile(`^[a-z0-9_]{1,16}$`)
	textRe  = regexp.MustCompile(`^[ -~]{1,64}$`)
	keyRe   = regexp.MustCompile(`^[a-z0-9_-]{1,16}$`)
	valueRe = regexp.MustCompile(`^[a-z0-9_.:-]{1,32}$`)
	wraps   = map[string]string{"plain": "", "bold": "*", "italic": "_", "code": "`"}
	blocks  = []string{"section", "para", "list", "table"}
	holds   = map[string][]string{
		"root":    blocks,
		"section": blocks,
		"list":    {"item"},
		"table":   {"row"},
		"row":     {"cell"},
		"para":    {"span"},
		"item":    {"span"},
		"cell":    {"span"},
		"span":    {},
	}
)

// Step is one node met by a walk.
type Step struct {
	ID    int64
	Depth int64
	Kind  string
}

// Attr is one attribute of a node.
type Attr struct {
	Key   string
	Value string
}

type node struct {
	id, parent int64
	kind       string
	text       string
	style      string
	ordered    bool
	columns    int64
	attrs      map[string]string
	kids       []int64
}

func newNode(id, parent int64, kind string) *node {
	return &node{id: id, parent: parent, kind: kind, style: "plain", attrs: map[string]string{}}
}

func (n *node) copy() *node {
	c := *n
	c.attrs = make(map[string]string, len(n.attrs))
	for k, v := range n.attrs {
		c.attrs[k] = v
	}
	c.kids = slices.Clone(n.kids)
	return &c
}

type doc struct {
	nodes map[int64]*node
	root  int64
	next  int64
}

func newDoc(next int64) *doc {
	return &doc{nodes: map[int64]*node{}, next: next}
}

func (d *doc) copy() *doc {
	c := newDoc(d.next)
	c.root = d.root
	for i, n := range d.nodes {
		c.nodes[i] = n.copy()
	}
	return c
}

func (d *doc) add(parent int64, kind string, at int64) *node {
	n := newNode(d.next, parent, kind)
	d.next++
	d.nodes[n.id] = n
	if parent == 0 {
		d.root = n.id
		return n
	}
	p := d.nodes[parent]
	if at < 0 {
		p.kids = append(p.kids, n.id)
	} else {
		p.kids = slices.Insert(p.kids, int(at), n.id)
	}
	return n
}

type placed struct {
	n     *node
	depth int64
}

// order lists a subtree in document order.
func (d *doc) order(start int64) []placed {
	out := []placed{}
	stack := []placed{{d.nodes[start], 0}}
	for len(stack) > 0 {
		top := stack[len(stack)-1]
		stack = stack[:len(stack)-1]
		out = append(out, top)
		for k := len(top.n.kids) - 1; k >= 0; k-- {
			stack = append(stack, placed{d.nodes[top.n.kids[k]], top.depth + 1})
		}
	}
	return out
}

func (d *doc) columnsOfRow(row *node) int64 {
	return d.nodes[row.parent].columns
}

func line(n *node) string {
	head := fmt.Sprintf("node %d %d %s", n.id, n.parent, n.kind)
	switch n.kind {
	case "section":
		return head + " " + n.text
	case "span":
		return head + " " + n.style + " " + n.text
	case "list":
		if n.ordered {
			return head + " ordered"
		}
		return head + " bullet"
	case "table":
		return head + " " + strconv.FormatInt(n.columns, 10)
	}
	return head
}

func atoi(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func parse(text string) (map[string]*doc, map[int64]bool, map[int64]bool) {
	docs, snags, stalls := map[string]*doc{}, map[int64]bool{}, map[int64]bool{}
	var cur *doc
	for _, ln := range strings.Split(text, "\n") {
		f := strings.Split(ln, " ")
		switch {
		case f[0] == "doc" && len(f) >= 3:
			cur = newDoc(atoi(f[2]))
			docs[f[1]] = cur
		case f[0] == "node" && cur != nil && len(f) >= 4:
			p := strings.SplitN(ln, " ", 5)
			n := newNode(atoi(p[1]), atoi(p[2]), p[3])
			rest := ""
			if len(p) > 4 {
				rest = p[4]
			}
			switch n.kind {
			case "section":
				n.text = rest
			case "span":
				n.style, n.text, _ = strings.Cut(rest, " ")
			case "list":
				n.ordered = rest == "ordered"
			case "table":
				n.columns = atoi(rest)
			}
			cur.nodes[n.id] = n
			if n.parent == 0 {
				cur.root = n.id
			} else {
				pn := cur.nodes[n.parent]
				pn.kids = append(pn.kids, n.id)
			}
		case f[0] == "attr" && cur != nil && len(f) >= 4:
			cur.nodes[atoi(f[1])].attrs[f[2]] = f[3]
		case f[0] == "snag" && len(f) >= 2:
			snags[atoi(f[1])] = true
		case f[0] == "stall" && len(f) >= 2:
			stalls[atoi(f[1])] = true
		}
	}
	return docs, snags, stalls
}

func inline(d *doc, n *node) string {
	if n.kind == "span" {
		w := wraps[n.style]
		return w + n.text + w
	}
	var b strings.Builder
	for _, k := range n.kids {
		b.WriteString(inline(d, d.nodes[k]))
	}
	return b.String()
}

func lines(d *doc, n *node) []string {
	switch n.kind {
	case "list", "table":
		out := []string{}
		for _, k := range n.kids {
			out = append(out, lines(d, d.nodes[k])[0])
		}
		return out
	case "item":
		lst := d.nodes[n.parent]
		mark := "- "
		if lst.ordered {
			mark = strconv.Itoa(slices.Index(lst.kids, n.id)+1) + ". "
		}
		return []string{mark + inline(d, n)}
	}
	var b strings.Builder
	b.WriteString("|")
	for _, k := range n.kids {
		b.WriteString(" " + inline(d, d.nodes[k]) + " |")
	}
	return []string{b.String()}
}

// blocksOf lists the blocks of a node, each a slice of lines; depth counts the sections above it.
func blocksOf(d *doc, n *node, depth int, out [][]string) [][]string {
	switch {
	case n.kind == "section":
		out = append(out, []string{strings.Repeat("#", depth+1) + " " + n.text})
		for _, k := range n.kids {
			out = blocksOf(d, d.nodes[k], depth+1, out)
		}
	case n.kind == "root":
		for _, k := range n.kids {
			out = blocksOf(d, d.nodes[k], depth, out)
		}
	case len(n.kids) == 0:
	case n.kind == "para":
		out = append(out, []string{inline(d, n)})
	default:
		out = append(out, lines(d, n))
	}
	return out
}

func render(d *doc, n *node) string {
	var out []string
	switch n.kind {
	case "root", "section", "para", "list", "table":
		depth := 0
		for p := n.parent; p != 0; p = d.nodes[p].parent {
			if d.nodes[p].kind == "section" {
				depth++
			}
		}
		for _, b := range blocksOf(d, n, depth, nil) {
			if len(out) > 0 {
				out = append(out, "")
			}
			out = append(out, b...)
		}
	case "item", "row":
		out = lines(d, n)
	default:
		out = []string{inline(d, n)}
	}
	var b strings.Builder
	for _, l := range out {
		b.WriteString(l + "\n")
	}
	return b.String()
}

func fail(kind error, format string, a ...any) error {
	return fmt.Errorf("%w: %s", kind, fmt.Sprintf(format, a...))
}

func checkRe(re *regexp.Regexp, s, what string) error {
	if !re.MatchString(s) {
		return fail(ErrInvalid, "bad %s %q", what, s)
	}
	return nil
}

func checkStyle(s string) error {
	if _, ok := wraps[s]; !ok {
		return fail(ErrInvalid, "bad style %q", s)
	}
	return nil
}

func checkLimit(v, hi int64) error {
	if v < 1 || v > hi {
		return fail(ErrInvalid, "bad limit %d", v)
	}
	return nil
}

func checkIndex(index int64, count int) error {
	if index < -1 || index > int64(count) {
		return fail(ErrInvalid, "bad index %d", index)
	}
	return nil
}

// firstErr returns the first failure among checks already made, in order.
func firstErr(errs ...error) error {
	for _, e := range errs {
		if e != nil {
			return e
		}
	}
	return nil
}

func setAttr(n *node, key, value string) error {
	if _, ok := n.attrs[key]; !ok && len(n.attrs) >= maxAttrs {
		return fail(ErrInvalid, "node %d has %d attributes", n.id, maxAttrs)
	}
	n.attrs[key] = value
	return nil
}

// Client is a connection to the store.
type Client struct {
	docs          map[string]*doc
	snags, stalls map[int64]bool
	locks         map[string]*Builder
	made, tried   int64
	save          string
	calls         int
}

// Builder collects new nodes in a private copy of a document until committed.
type Builder struct {
	c              *Client
	name           string
	d              *doc
	stack          []int64
	at             int64
	fresh          bool
	closed, broken bool
	made, last     int64
}

func (c *Client) dump() string {
	names := make([]string, 0, len(c.docs))
	for n := range c.docs {
		names = append(names, n)
	}
	sort.Strings(names)
	var b strings.Builder
	for _, name := range names {
		d := c.docs[name]
		fmt.Fprintf(&b, "doc %s %d\n", name, d.next)
		for _, p := range d.order(d.root) {
			b.WriteString(line(p.n) + "\n")
			keys := make([]string, 0, len(p.n.attrs))
			for k := range p.n.attrs {
				keys = append(keys, k)
			}
			sort.Strings(keys)
			for _, k := range keys {
				fmt.Fprintf(&b, "attr %d %s %s\n", p.n.id, k, p.n.attrs[k])
			}
		}
	}
	return b.String()
}

func (c *Client) done() {
	if c.save != "" {
		_ = os.WriteFile(c.save, []byte(c.dump()+fmt.Sprintf("calls %d\n", c.calls)), 0o644)
	}
}

func (c *Client) begin() {
	c.calls++
}

func (c *Client) getDoc(name string) (*doc, error) {
	d, ok := c.docs[name]
	if !ok {
		return nil, fail(ErrNotFound, "no document %s", name)
	}
	return d, nil
}

func (c *Client) writable(name string) error {
	if _, ok := c.locks[name]; ok {
		return fail(ErrConflict, "document %s is locked", name)
	}
	return nil
}

func getNode(d *doc, id int64) (*node, error) {
	n, ok := d.nodes[id]
	if !ok {
		return nil, fail(ErrNotFound, "no node %d", id)
	}
	return n, nil
}

// locate runs the shared checks in their fixed order: the document name,
// the call's own argument checks, the document, its lock when writing, then
// the node.
func (c *Client) locate(name string, id int64, write bool, args ...error) (*doc, *node, error) {
	if err := firstErr(append([]error{checkRe(nameRe, name, "document name")}, args...)...); err != nil {
		return nil, nil, err
	}
	d, err := c.getDoc(name)
	if err != nil {
		return nil, nil, err
	}
	if write {
		if err := c.writable(name); err != nil {
			return nil, nil, err
		}
	}
	n, err := getNode(d, id)
	if err != nil {
		return nil, nil, err
	}
	return d, n, nil
}

func (c *Client) start(name string) (*Builder, error) {
	if err := checkRe(nameRe, name, "document name"); err != nil {
		return nil, err
	}
	if _, ok := c.docs[name]; ok {
		return nil, fail(ErrConflict, "document %s exists", name)
	}
	if err := c.writable(name); err != nil {
		return nil, err
	}
	d := newDoc(1)
	d.add(0, "root", -1)
	b := &Builder{c: c, name: name, d: d, stack: []int64{d.root}, at: -1, fresh: true}
	c.locks[name] = b
	return b, nil
}

func (b *Builder) live() error {
	if b.closed {
		return fail(ErrInvalid, "builder is closed")
	}
	if b.broken {
		return fail(ErrBroken, "builder is broken")
	}
	return nil
}

func (b *Builder) top() *node {
	return b.d.nodes[b.stack[len(b.stack)-1]]
}

func (b *Builder) fits(kind string) error {
	top := b.top()
	if !slices.Contains(holds[top.kind], kind) {
		return fail(ErrNesting, "a %s cannot go in a %s", kind, top.kind)
	}
	if kind == "cell" && int64(len(top.kids)) >= b.d.columnsOfRow(top) {
		return fail(ErrNesting, "the row is full")
	}
	return nil
}

func (b *Builder) make(kind string) (*node, error) {
	b.c.made++
	if b.c.snags[b.c.made] {
		b.broken = true
		return nil, fail(ErrBroken, "the store failed to create a node")
	}
	at := int64(-1)
	if len(b.stack) == 1 && b.at >= 0 {
		at = b.at
		b.at++
	}
	n := b.d.add(b.stack[len(b.stack)-1], kind, at)
	b.made++
	b.last = n.id
	return n, nil
}

func (b *Builder) open(kind string, arg error, set func(*node)) error {
	b.c.begin()
	defer b.c.done()
	if err := firstErr(b.live(), arg); err != nil {
		return err
	}
	if err := b.fits(kind); err != nil {
		return err
	}
	n, err := b.make(kind)
	if err != nil {
		return err
	}
	if set != nil {
		set(n)
	}
	b.stack = append(b.stack, n.id)
	return nil
}

func (b *Builder) close(kind string) error {
	b.c.begin()
	defer b.c.done()
	if err := b.live(); err != nil {
		return err
	}
	top := b.top()
	if len(b.stack) == 1 || top.kind != kind {
		return fail(ErrNesting, "the innermost open node is not a %s", kind)
	}
	if kind == "row" && int64(len(top.kids)) != b.d.columnsOfRow(top) {
		return fail(ErrNesting, "the row is not full")
	}
	b.stack = b.stack[:len(b.stack)-1]
	return nil
}

func (b *Builder) span(text, style string) error {
	n, err := b.make("span")
	if err != nil {
		return err
	}
	n.text, n.style = text, style
	return nil
}

func (b *Builder) addSpan(text, style string) error {
	b.c.begin()
	defer b.c.done()
	if err := b.live(); err != nil {
		return err
	}
	if err := firstErr(checkRe(textRe, text, "text"), checkStyle(style)); err != nil {
		return err
	}
	if err := b.fits("span"); err != nil {
		return err
	}
	return b.span(text, style)
}

func (b *Builder) whole(kind, text string) error {
	b.c.begin()
	defer b.c.done()
	if err := b.live(); err != nil {
		return err
	}
	if err := checkRe(textRe, text, "text"); err != nil {
		return err
	}
	if err := b.fits(kind); err != nil {
		return err
	}
	n, err := b.make(kind)
	if err != nil {
		return err
	}
	b.stack = append(b.stack, n.id)
	err = b.span(text, "plain")
	b.stack = b.stack[:len(b.stack)-1]
	return err
}

func (b *Builder) seal() (int64, error) {
	if err := b.live(); err != nil {
		return 0, err
	}
	if len(b.stack) > 1 {
		return 0, fail(ErrNesting, "a node is still open")
	}
	b.c.tried++
	if b.c.stalls[b.c.tried] {
		return 0, fail(ErrBusy, "the store is busy")
	}
	b.c.docs[b.name] = b.d
	b.discard()
	return b.made, nil
}

func (b *Builder) discard() {
	b.closed = true
	delete(b.c.locks, b.name)
}

// @@dw_commit saves the builder's work and returns how many nodes it made.
func (b *Builder) @@dw_commit() (int64, error) {
	b.c.begin()
	defer b.c.done()
	return b.seal()
}

// @@dw_abandon throws the builder's work away.
func (b *Builder) @@dw_abandon() error {
	b.c.begin()
	defer b.c.done()
	if b.closed {
		return fail(ErrInvalid, "builder is closed")
	}
	b.discard()
	return nil
}

// @@dw_open_section opens a section with this title.
func (b *Builder) @@dw_open_section(«title string») error {
	return b.open("section", checkRe(textRe, title, "text"), func(n *node) { n.text = title })
}

// @@dw_close_section closes the innermost open node, a section.
func (b *Builder) @@dw_close_section() error { return b.close("section") }

// @@dw_open_para opens an empty paragraph.
func (b *Builder) @@dw_open_para() error { return b.open("para", nil, nil) }

// @@dw_close_para closes the innermost open node, a paragraph.
func (b *Builder) @@dw_close_para() error { return b.close("para") }

// @@dw_open_list opens an ordered or bullet list.
func (b *Builder) @@dw_open_list(«ordered bool») error {
	return b.open("list", nil, func(n *node) { n.ordered = ordered })
}

// @@dw_close_list closes the innermost open node, a list.
func (b *Builder) @@dw_close_list() error { return b.close("list") }

// @@dw_open_item opens an item.
func (b *Builder) @@dw_open_item() error { return b.open("item", nil, nil) }

// @@dw_close_item closes the innermost open node, an item.
func (b *Builder) @@dw_close_item() error { return b.close("item") }

// @@dw_open_table opens a table with 1 to 8 columns.
func (b *Builder) @@dw_open_table(«columns int64») error {
	var arg error
	if columns < 1 || columns > 8 {
		arg = fail(ErrInvalid, "bad column count %d", columns)
	}
	return b.open("table", arg, func(n *node) { n.columns = columns })
}

// @@dw_close_table closes the innermost open node, a table.
func (b *Builder) @@dw_close_table() error { return b.close("table") }

// @@dw_open_row opens a row.
func (b *Builder) @@dw_open_row() error { return b.open("row", nil, nil) }

// @@dw_close_row closes the innermost open node, a full row.
func (b *Builder) @@dw_close_row() error { return b.close("row") }

// @@dw_open_cell opens a cell.
func (b *Builder) @@dw_open_cell() error { return b.open("cell", nil, nil) }

// @@dw_close_cell closes the innermost open node, a cell.
func (b *Builder) @@dw_close_cell() error { return b.close("cell") }

// @@dw_plain adds a plain span.
func (b *Builder) @@dw_plain(«text string») error { return b.addSpan(text, "plain") }

// @@dw_styled adds a span with this style.
func (b *Builder) @@dw_styled(«text string, style string») error { return b.addSpan(text, style) }

// @@dw_para adds a paragraph holding one plain span.
func (b *Builder) @@dw_para(«text string») error { return b.whole("para", text) }

// @@dw_item adds an item holding one plain span.
func (b *Builder) @@dw_item(«text string») error { return b.whole("item", text) }

// @@dw_cell adds a cell holding one plain span.
func (b *Builder) @@dw_cell(«text string») error { return b.whole("cell", text) }

// @@dw_attr sets an attribute on the innermost open node.
func (b *Builder) @@dw_attr(«key string, value string») error {
	b.c.begin()
	defer b.c.done()
	if err := firstErr(b.live(), checkRe(keyRe, key, "key"), checkRe(valueRe, value, "value")); err != nil {
		return err
	}
	if len(b.stack) == 1 && !b.fresh {
		return fail(ErrNesting, "the graft's base is not the builder's")
	}
	return setAttr(b.top(), key, value)
}

// @@dw_last_id returns the id of the last node this builder made.
func (b *Builder) @@dw_last_id() (int64, error) {
	b.c.begin()
	defer b.c.done()
	if err := b.live(); err != nil {
		return 0, err
	}
	return b.last, nil
}

// @@dw_docs returns up to limit document names after `after`.
func (c *Client) @@dw_docs(«after string, limit int64») ([]string, error) {
	c.begin()
	defer c.done()
	if err := checkLimit(limit, 50); err != nil {
		return nil, err
	}
	out := []string{}
	for n := range c.docs {
		if n > after {
			out = append(out, n)
		}
	}
	sort.Strings(out)
	if int64(len(out)) > limit {
		out = out[:limit]
	}
	return out, nil
}

// @@dw_exists reports whether a document exists.
func (c *Client) @@dw_exists(«name string») (bool, error) {
	c.begin()
	defer c.done()
	if err := checkRe(nameRe, name, "document name"); err != nil {
		return false, err
	}
	_, ok := c.docs[name]
	return ok, nil
}

// @@dw_drop deletes a document.
func (c *Client) @@dw_drop(«name string») error {
	c.begin()
	defer c.done()
	if err := checkRe(nameRe, name, "document name"); err != nil {
		return err
	}
	if _, err := c.getDoc(name); err != nil {
		return err
	}
	if err := c.writable(name); err != nil {
		return err
	}
	delete(c.docs, name)
	return nil
}

// @@dw_copy copies a document to a new name.
func (c *Client) @@dw_copy(«src string, dst string») error {
	c.begin()
	defer c.done()
	if err := firstErr(checkRe(nameRe, src, "document name"), checkRe(nameRe, dst, "document name")); err != nil {
		return err
	}
	d, err := c.getDoc(src)
	if err != nil {
		return err
	}
	if err := c.writable(dst); err != nil {
		return err
	}
	if _, ok := c.docs[dst]; ok {
		return fail(ErrConflict, "document %s exists", dst)
	}
	c.docs[dst] = d.copy()
	return nil
}

// @@dw_rename renames a document.
func (c *Client) @@dw_rename(«src string, dst string») error {
	c.begin()
	defer c.done()
	if err := firstErr(checkRe(nameRe, src, "document name"), checkRe(nameRe, dst, "document name")); err != nil {
		return err
	}
	d, err := c.getDoc(src)
	if err != nil {
		return err
	}
	if err := firstErr(c.writable(src), c.writable(dst)); err != nil {
		return err
	}
	if _, ok := c.docs[dst]; ok {
		return fail(ErrConflict, "document %s exists", dst)
	}
	delete(c.docs, src)
	c.docs[dst] = d
	return nil
}

// @@dw_size returns the number of nodes in a document.
func (c *Client) @@dw_size(«name string») (int64, error) {
	c.begin()
	defer c.done()
	if err := checkRe(nameRe, name, "document name"); err != nil {
		return 0, err
	}
	d, err := c.getDoc(name)
	if err != nil {
		return 0, err
	}
	return int64(len(d.nodes)), nil
}

// @@dw_render returns the rendering of a node.
func (c *Client) @@dw_render(«name string, id int64») (string, error) {
	c.begin()
	defer c.done()
	d, n, err := c.locate(name, id, false)
	if err != nil {
		return "", err
	}
	return render(d, n), nil
}

// @@dw_begin returns a builder for a new document.
func (c *Client) @@dw_begin(«name string») (*Builder, error) {
	c.begin()
	defer c.done()
	return c.start(name)
}

// @@dw_graft returns a builder that inserts into node parent of a saved document.
func (c *Client) @@dw_graft(«name string, parent int64, index int64») (*Builder, error) {
	c.begin()
	defer c.done()
	d, p, err := c.locate(name, parent, true)
	if err != nil {
		return nil, err
	}
	if p.kind == "span" {
		return nil, fail(ErrNesting, "a span holds no nodes")
	}
	if err := checkIndex(index, len(p.kids)); err != nil {
		return nil, err
	}
	b := &Builder{c: c, name: name, d: d.copy(), stack: []int64{parent}, at: index}
	c.locks[name] = b
	return b, nil
}

// @@dw_build runs plan on a builder for a new document and commits it when the plan succeeds.
func (c *Client) @@dw_build(«name string, plan func(*Builder) error») (int64, error) {
	c.begin()
	defer c.done()
	b, err := c.start(name)
	if err != nil {
		return 0, err
	}
	defer func() {
		if !b.closed {
			b.discard()
		}
	}()
	if err := plan(b); err != nil {
		return 0, err
	}
	return b.seal()
}

// @@dw_root returns the id of the root.
func (c *Client) @@dw_root(«name string») (int64, error) {
	c.begin()
	defer c.done()
	if err := checkRe(nameRe, name, "document name"); err != nil {
		return 0, err
	}
	d, err := c.getDoc(name)
	if err != nil {
		return 0, err
	}
	return d.root, nil
}

// @@dw_parent returns the id of the node's parent, 0 for the root.
func (c *Client) @@dw_parent(«name string, id int64») (int64, error) {
	c.begin()
	defer c.done()
	_, n, err := c.locate(name, id, false)
	if err != nil {
		return 0, err
	}
	return n.parent, nil
}

// @@dw_children returns the ids of the node's children.
func (c *Client) @@dw_children(«name string, id int64») ([]int64, error) {
	c.begin()
	defer c.done()
	_, n, err := c.locate(name, id, false)
	if err != nil {
		return nil, err
	}
	return append([]int64{}, n.kids...), nil
}

// @@dw_kind returns the node's kind.
func (c *Client) @@dw_kind(«name string, id int64») (string, error) {
	c.begin()
	defer c.done()
	_, n, err := c.locate(name, id, false)
	if err != nil {
		return "", err
	}
	return n.kind, nil
}

// @@dw_text_of returns a section's title or a span's text.
func (c *Client) @@dw_text_of(«name string, id int64») (string, error) {
	c.begin()
	defer c.done()
	_, n, err := c.locate(name, id, false)
	if err != nil {
		return "", err
	}
	if n.kind != "section" && n.kind != "span" {
		return "", fail(ErrNesting, "a %s has no text of its own", n.kind)
	}
	return n.text, nil
}

// @@dw_style_of returns a span's style.
func (c *Client) @@dw_style_of(«name string, id int64») (string, error) {
	c.begin()
	defer c.done()
	_, n, err := c.locate(name, id, false)
	if err != nil {
		return "", err
	}
	if n.kind != "span" {
		return "", fail(ErrNesting, "a %s has no style", n.kind)
	}
	return n.style, nil
}

// @@dw_walk returns up to limit nodes in document order after node `after`.
func (c *Client) @@dw_walk(«name string, after int64, limit int64») ([]Step, error) {
	c.begin()
	defer c.done()
	if err := firstErr(checkRe(nameRe, name, "document name"), checkLimit(limit, 50)); err != nil {
		return nil, err
	}
	d, err := c.getDoc(name)
	if err != nil {
		return nil, err
	}
	order := d.order(d.root)
	start := 0
	if after != 0 {
		if _, err := getNode(d, after); err != nil {
			return nil, err
		}
		for i, p := range order {
			if p.n.id == after {
				start = i + 1
			}
		}
	}
	out := []Step{}
	for i := start; i < len(order) && int64(i-start) < limit; i++ {
		out = append(out, Step{order[i].n.id, order[i].depth, order[i].n.kind})
	}
	return out, nil
}

// @@dw_find returns the ids of the nodes whose attribute key is value.
func (c *Client) @@dw_find(«name string, key string, value string») ([]int64, error) {
	c.begin()
	defer c.done()
	if err := firstErr(checkRe(nameRe, name, "document name"), checkRe(keyRe, key, "key"), checkRe(valueRe, value, "value")); err != nil {
		return nil, err
	}
	d, err := c.getDoc(name)
	if err != nil {
		return nil, err
	}
	out := []int64{}
	for _, p := range d.order(d.root) {
		if v, ok := p.n.attrs[key]; ok && v == value {
			out = append(out, p.n.id)
		}
	}
	return out, nil
}

// @@dw_get_attr returns the node's value for key.
func (c *Client) @@dw_get_attr(«name string, id int64, key string») (string, error) {
	c.begin()
	defer c.done()
	_, n, err := c.locate(name, id, false, checkRe(keyRe, key, "key"))
	if err != nil {
		return "", err
	}
	v, ok := n.attrs[key]
	if !ok {
		return "", fail(ErrNotFound, "node %d has no %s", id, key)
	}
	return v, nil
}

// @@dw_attrs returns the node's attributes by ascending key.
func (c *Client) @@dw_attrs(«name string, id int64») ([]Attr, error) {
	c.begin()
	defer c.done()
	_, n, err := c.locate(name, id, false)
	if err != nil {
		return nil, err
	}
	out := []Attr{}
	for k, v := range n.attrs {
		out = append(out, Attr{k, v})
	}
	sort.Slice(out, func(i, j int) bool { return out[i].Key < out[j].Key })
	return out, nil
}

// @@dw_set_attr sets an attribute.
func (c *Client) @@dw_set_attr(«name string, id int64, key string, value string») error {
	c.begin()
	defer c.done()
	_, n, err := c.locate(name, id, true, checkRe(keyRe, key, "key"), checkRe(valueRe, value, "value"))
	if err != nil {
		return err
	}
	return setAttr(n, key, value)
}

// @@dw_del_attr removes an attribute.
func (c *Client) @@dw_del_attr(«name string, id int64, key string») error {
	c.begin()
	defer c.done()
	_, n, err := c.locate(name, id, true, checkRe(keyRe, key, "key"))
	if err != nil {
		return err
	}
	if _, ok := n.attrs[key]; !ok {
		return fail(ErrNotFound, "node %d has no %s", id, key)
	}
	delete(n.attrs, key)
	return nil
}

// @@dw_set_text sets a section's title or a span's text, or replaces an inline holder's spans.
func (c *Client) @@dw_set_text(«name string, id int64, text string») error {
	c.begin()
	defer c.done()
	d, n, err := c.locate(name, id, true, checkRe(textRe, text, "text"))
	if err != nil {
		return err
	}
	switch n.kind {
	case "section", "span":
		n.text = text
	case "para", "item", "cell":
		for _, k := range n.kids {
			delete(d.nodes, k)
		}
		n.kids = nil
		d.add(n.id, "span", -1).text = text
	default:
		return fail(ErrNesting, "a %s has no text", n.kind)
	}
	return nil
}

// @@dw_restyle sets a span's style.
func (c *Client) @@dw_restyle(«name string, id int64, style string») error {
	c.begin()
	defer c.done()
	_, n, err := c.locate(name, id, true, checkStyle(style))
	if err != nil {
		return err
	}
	if n.kind != "span" {
		return fail(ErrNesting, "a %s has no style", n.kind)
	}
	n.style = style
	return nil
}

// @@dw_insert_para inserts a paragraph holding one plain span and returns its id.
func (c *Client) @@dw_insert_para(«name string, parent int64, index int64, text string») (int64, error) {
	c.begin()
	defer c.done()
	d, p, err := c.locate(name, parent, true, checkRe(textRe, text, "text"))
	if err != nil {
		return 0, err
	}
	if !slices.Contains(holds[p.kind], "para") {
		return 0, fail(ErrNesting, "a %s cannot hold a para", p.kind)
	}
	if err := checkIndex(index, len(p.kids)); err != nil {
		return 0, err
	}
	para := d.add(p.id, "para", index)
	d.add(para.id, "span", -1).text = text
	return para.id, nil
}

// @@dw_delete deletes a node and everything in it, returning how many nodes went.
func (c *Client) @@dw_delete(«name string, id int64») (int64, error) {
	c.begin()
	defer c.done()
	d, n, err := c.locate(name, id, true)
	if err != nil {
		return 0, err
	}
	if n.kind == "root" || n.kind == "cell" {
		return 0, fail(ErrNesting, "a %s cannot be deleted", n.kind)
	}
	gone := d.order(n.id)
	p := d.nodes[n.parent]
	p.kids = slices.Delete(p.kids, slices.Index(p.kids, n.id), slices.Index(p.kids, n.id)+1)
	for _, g := range gone {
		delete(d.nodes, g.n.id)
	}
	return int64(len(gone)), nil
}

// @@dw_move moves a node, with everything in it, under a new parent.
func (c *Client) @@dw_move(«name string, id int64, parent int64, index int64») error {
	c.begin()
	defer c.done()
	d, n, err := c.locate(name, id, true)
	if err != nil {
		return err
	}
	p, err := getNode(d, parent)
	if err != nil {
		return err
	}
	if n.kind == "root" || n.kind == "cell" {
		return fail(ErrNesting, "a %s cannot be moved", n.kind)
	}
	for up := p.id; up != 0; up = d.nodes[up].parent {
		if up == n.id {
			return fail(ErrNesting, "cannot move a node into itself")
		}
	}
	if !slices.Contains(holds[p.kind], n.kind) {
		return fail(ErrNesting, "a %s cannot go in a %s", n.kind, p.kind)
	}
	if n.kind == "row" && p.columns != d.columnsOfRow(n) {
		return fail(ErrNesting, "the tables have different column counts")
	}
	count := len(p.kids)
	if slices.Contains(p.kids, n.id) {
		count--
	}
	if err := checkIndex(index, count); err != nil {
		return err
	}
	old := d.nodes[n.parent]
	i := slices.Index(old.kids, n.id)
	old.kids = slices.Delete(old.kids, i, i+1)
	if index < 0 {
		p.kids = append(p.kids, n.id)
	} else {
		p.kids = slices.Insert(p.kids, int(index), n.id)
	}
	n.parent = p.id
	return nil
}

// Connect loads the store. It is not counted as a call.
func Connect() *Client {
	text, err := os.ReadFile(fixtureFile)
	if err != nil {
		text = nil
	}
	docs, snags, stalls := parse(string(text))
	return &Client{docs: docs, snags: snags, stalls: stalls, locks: map[string]*Builder{}, save: stateFile}
}
