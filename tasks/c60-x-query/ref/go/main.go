package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"slices"
	"sort"
	"strconv"
	"strings"

	"lr/kvtape"
	"lr/liftlog"
)

const (
	tapeName = "lift"
	scanMax  = 100
	pageSize = 50
	setBatch = 20
	exBatch  = 50
	lastDay  = 100000
)

var keywords = map[string]bool{"select": true, "from": true, "where": true, "group": true, "by": true,
	"order": true, "asc": true, "desc": true, "limit": true, "and": true, "or": true, "not": true, "count": true,
	"sum": true, "min": true, "max": true, "avg": true, "workouts": true, "lifts": true}

var comparisons = map[string]bool{"=": true, "!=": true, "<": true, "<=": true, ">": true, ">=": true}

var attrTypes = map[string]map[string]string{
	"workouts": {"athlete": "name", "workout": "int", "day": "int", "sets": "int", "reps": "int", "volume": "int",
		"top": "int"},
	"lifts": {"athlete": "name", "workout": "int", "day": "int", "exercise": "name", "sets": "int", "reps": "int",
		"volume": "int", "top": "int"},
}

var kinds = []error{liftlog.ErrInvalid, liftlog.ErrNotFound, liftlog.ErrConflict, liftlog.ErrDenied,
	liftlog.ErrUnauthorized, liftlog.ErrExpired, liftlog.ErrRateLimited, liftlog.ErrRetryable, liftlog.ErrFailed}

func kindOf(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k) {
			return k.Error()
		}
	}
	return err.Error()
}

func fatal(err error) {
	fmt.Fprintln(os.Stderr, err)
	os.Exit(1)
}

// session calls liftlog with a token, riding out the rate limit and expiry.
type session struct {
	client           *liftlog.Client
	handle, password string
	token            string
}

func call[T any](s *session, fn func(c *liftlog.Client, token string) (T, error)) (T, error) {
	for {
		v, err := fn(s.client, s.token)
		switch {
		case errors.Is(err, liftlog.ErrRateLimited):
			ticks, err := call(s, func(c *liftlog.Client, t string) (int64, error) { return c.@@ll_retry_after(«t») })
			if err != nil {
				return v, err
			}
			if ticks > 0 {
				if _, err := call(s, func(c *liftlog.Client, t string) (bool, error) { return true, c.@@ll_wait(«t, ticks») }); err != nil {
					return v, err
				}
			}
		case errors.Is(err, liftlog.ErrExpired):
			if s.token, err = s.client.@@ll_login(«s.handle, s.password»); err != nil {
				return v, err
			}
		default:
			return v, err
		}
	}
}

// index is the tape and a copy of its live keys.
type index struct {
	store *kvtape.Client
	s     *session
	keys  map[string]int64
}

func loadIndex(store *kvtape.Client) *index {
	ix := &index{store: store, keys: map[string]int64{}}
	after := ""
	for {
		got, err := store.@@scan(«tapeName, "", after, scanMax»)
		if errors.Is(err, kvtape.ErrNotFound) {
			if err := store.@@create(«tapeName»); err != nil {
				fatal(err)
			}
			return ix
		} else if err != nil {
			fatal(err)
		}
		for _, e := range got {
			ix.keys[e.Key] = e.Value
		}
		if len(got) < scanMax {
			return ix
		}
		after = got[len(got)-1].Key
	}
}

func (ix *index) workoutsOf(athlete int64) []int64 {
	var out []int64
	for k, v := range ix.keys {
		if strings.HasPrefix(k, "w:") && v == athlete {
			w, _ := strconv.ParseInt(k[2:], 10, 64)
			out = append(out, w)
		}
	}
	return out
}

func (ix *index) forgetWorkout(want map[string]int64, w int64) {
	id := strconv.FormatInt(w, 10)
	delete(want, "w:"+id)
	delete(want, "d:"+id)
	delete(want, "n:"+id)
	prefix := "l:" + id + ":"
	for k := range ix.keys {
		if strings.HasPrefix(k, prefix) {
			delete(want, k)
		}
	}
}

// write makes the tape hold want, writing only what differs, in key order.
func (ix *index) write(want map[string]int64) int {
	var all []string
	for k := range ix.keys {
		all = append(all, k)
	}
	for k := range want {
		if _, ok := ix.keys[k]; !ok {
			all = append(all, k)
		}
	}
	sort.Strings(all)
	writes := 0
	for _, k := range all {
		v, keep := want[k]
		old, had := ix.keys[k]
		var err error
		switch {
		case !keep:
			_, err = ix.store.@@remove(«tapeName, k»)
		case !had || old != v:
			_, err = ix.store.@@put(«tapeName, k, v»)
		default:
			continue
		}
		if err != nil {
			fatal(err)
		}
		writes++
	}
	ix.keys = want
	return writes
}

func clone(m map[string]int64) map[string]int64 {
	out := make(map[string]int64, len(m))
	for k, v := range m {
		out[k] = v
	}
	return out
}

func (ix *index) track(handle string) string {
	if _, ok := ix.keys["ath:"+handle]; ok {
		return "track " + handle + ": already tracked"
	}
	a, err := call(ix.s, func(c *liftlog.Client, t string) (liftlog.Athlete, error) { return c.@@ll_athlete_find(«t, handle») })
	if err != nil {
		return "track " + handle + ": " + kindOf(err)
	}
	want := clone(ix.keys)
	want["ath:"+handle] = a.ID
	ix.write(want)
	return fmt.Sprintf("track %s: tracked as %d", handle, a.ID)
}

func (ix *index) untrack(handle string) string {
	athlete, ok := ix.keys["ath:"+handle]
	if !ok {
		return "untrack " + handle + ": not tracked"
	}
	want := clone(ix.keys)
	gone := ix.workoutsOf(athlete)
	for _, w := range gone {
		ix.forgetWorkout(want, w)
	}
	delete(want, "ath:"+handle)
	ix.write(want)
	return fmt.Sprintf("untrack %s: removed %d workouts", handle, len(gone))
}

func (ix *index) listWorkouts(athlete int64) ([]liftlog.Workout, error) {
	var items []liftlog.Workout
	cursor := ""
	for {
		got, err := call(ix.s, func(c *liftlog.Client, t string) (liftlog.Page[liftlog.Workout], error) {
			return c.@@ll_workouts_list(«t, athlete, 0, lastDay, cursor, pageSize»)
		})
		if err != nil {
			return nil, err
		}
		items = append(items, got.Items...)
		if got.Next == "" {
			return items, nil
		}
		cursor = got.Next
	}
}

func chunks(xs []int64, n int) [][]int64 {
	var out [][]int64
	for i := 0; i < len(xs); i += n {
		out = append(out, xs[i:min(i+n, len(xs))])
	}
	return out
}

func (ix *index) refresh() []string {
	var out []string
	want := clone(ix.keys)
	var read []int64
	var handles []string
	for k := range ix.keys {
		if strings.HasPrefix(k, "ath:") {
			handles = append(handles, k[4:])
		}
	}
	sort.Strings(handles)
	for _, handle := range handles {
		athlete := ix.keys["ath:"+handle]
		listed, err := ix.listWorkouts(athlete)
		if err != nil {
			out = append(out, "refresh "+handle+": "+kindOf(err))
			continue
		}
		indexed := map[int64]bool{}
		for _, w := range ix.workoutsOf(athlete) {
			indexed[w] = true
		}
		seen := map[int64]bool{}
		for _, w := range listed {
			seen[w.ID] = true
		}
		var fresh, changed, gone, kept int
		for w := range indexed {
			if !seen[w] {
				gone++
				ix.forgetWorkout(want, w)
			}
		}
		for _, w := range listed {
			id := strconv.FormatInt(w.ID, 10)
			if indexed[w.ID] {
				if ix.keys["d:"+id] == w.Day && ix.keys["n:"+id] == w.Sets {
					kept++
					continue
				}
				changed++
			} else {
				fresh++
			}
			ix.forgetWorkout(want, w.ID)
			want["w:"+id] = athlete
			want["d:"+id] = w.Day
			want["n:"+id] = w.Sets
			if w.Sets > 0 {
				read = append(read, w.ID)
			}
		}
		out = append(out, fmt.Sprintf("refresh %s: %d new, %d changed, %d gone, %d kept", handle, fresh, changed, gone, kept))
	}
	slices.Sort(read)
	var sets []liftlog.Set
	for _, ids := range chunks(read, setBatch) {
		got, err := call(ix.s, func(c *liftlog.Client, t string) ([]liftlog.Set, error) { return c.@@ll_sets_for_workouts(«t, ids») })
		if err != nil {
			fatal(err)
		}
		sets = append(sets, got...)
	}
	known := map[int64]bool{}
	for k, v := range ix.keys {
		if strings.HasPrefix(k, "ex:") {
			known[v] = true
		}
	}
	var unknown []int64
	for _, x := range sets {
		if !known[x.Exercise] {
			known[x.Exercise] = true
			unknown = append(unknown, x.Exercise)
		}
	}
	slices.Sort(unknown)
	for _, ids := range chunks(unknown, exBatch) {
		got, err := call(ix.s, func(c *liftlog.Client, t string) ([]liftlog.Exercise, error) { return c.@@ll_exercises_get_many(«t, ids») })
		if err != nil {
			fatal(err)
		}
		for _, e := range got {
			want["ex:"+e.Name] = e.ID
		}
	}
	for _, x := range sets {
		base := fmt.Sprintf("l:%d:%d:", x.Workout, x.Exercise)
		want[base+"s"]++
		want[base+"r"] += x.Reps
		want[base+"v"] += x.Grams * x.Reps
		want[base+"t"] = max(want[base+"t"], x.Grams)
	}
	return append(out, fmt.Sprintf("refresh: %d writes", ix.write(want)))
}

// value is an integer or, when isName, a name.
type value struct {
	n      int64
	s      string
	isName bool
}

func compare(a, b value) int {
	if a.isName {
		return strings.Compare(a.s, b.s)
	}
	switch {
	case a.n < b.n:
		return -1
	case a.n > b.n:
		return 1
	}
	return 0
}

func (v value) String() string {
	if v.isName {
		return v.s
	}
	return strconv.FormatInt(v.n, 10)
}

type row map[string]value

func (ix *index) tables() map[string][]row {
	handles, names := map[int64]string{}, map[int64]string{}
	for k, v := range ix.keys {
		if strings.HasPrefix(k, "ath:") {
			handles[v] = k[4:]
		} else if strings.HasPrefix(k, "ex:") {
			names[v] = k[3:]
		}
	}
	workouts := map[int64]row{}
	for k, v := range ix.keys {
		if !strings.HasPrefix(k, "w:") {
			continue
		}
		w, _ := strconv.ParseInt(k[2:], 10, 64)
		workouts[w] = row{"athlete": {s: handles[v], isName: true}, "workout": {n: w}, "day": {n: ix.keys["d:"+k[2:]]},
			"sets": {n: ix.keys["n:"+k[2:]]}, "reps": {}, "volume": {}, "top": {}}
	}
	type liftID struct{ w, e int64 }
	field := map[string]string{"s": "sets", "r": "reps", "v": "volume", "t": "top"}
	lifts := map[liftID]row{}
	for k, v := range ix.keys {
		parts := strings.Split(k, ":")
		if parts[0] != "l" {
			continue
		}
		w, _ := strconv.ParseInt(parts[1], 10, 64)
		e, _ := strconv.ParseInt(parts[2], 10, 64)
		id := liftID{w, e}
		r, ok := lifts[id]
		if !ok {
			owner := workouts[w]
			r = row{"athlete": owner["athlete"], "workout": {n: w}, "day": owner["day"],
				"exercise": {s: names[e], isName: true}}
			lifts[id] = r
		}
		r[field[parts[3]]] = value{n: v}
	}
	ids := make([]liftID, 0, len(lifts))
	for id, r := range lifts {
		owner := workouts[id.w]
		owner["reps"] = value{n: owner["reps"].n + r["reps"].n}
		owner["volume"] = value{n: owner["volume"].n + r["volume"].n}
		owner["top"] = value{n: max(owner["top"].n, r["top"].n)}
		ids = append(ids, id)
	}
	sort.Slice(ids, func(i, j int) bool {
		if ids[i].w != ids[j].w {
			return ids[i].w < ids[j].w
		}
		return ids[i].e < ids[j].e
	})
	ws := make([]int64, 0, len(workouts))
	for w := range workouts {
		ws = append(ws, w)
	}
	slices.Sort(ws)
	out := map[string][]row{}
	for _, w := range ws {
		out["workouts"] = append(out["workouts"], workouts[w])
	}
	for _, id := range ids {
		out["lifts"] = append(out["lifts"], lifts[id])
	}
	return out
}

// queryError is a problem with a query, printed as the answer.
type queryError struct {
	col     int
	problem string
}

func (e *queryError) Error() string { return fmt.Sprintf("error at %d: %s", e.col, e.problem) }

type token struct {
	kind, text string
	col        int
}

func isDigit(ch byte) bool     { return ch >= '0' && ch <= '9' }
func isWordStart(ch byte) bool { return ch >= 'a' && ch <= 'z' || ch == '_' }
func isWordChar(ch byte) bool  { return isWordStart(ch) || isDigit(ch) }

func tokenize(line string) ([]token, error) {
	var toks []token
	n := len(line)
	for i := 0; i < n; {
		ch := line[i]
		if ch == ' ' {
			i++
			continue
		}
		j, kind := i+1, ""
		switch {
		case isDigit(ch):
			for j < n && isDigit(line[j]) {
				j++
			}
			if j-i > 15 {
				return nil, &queryError{i + 1, "bad token"}
			}
			kind = "int"
		case isWordStart(ch):
			for j < n && isWordChar(line[j]) {
				j++
			}
			kind = "ident"
			if keywords[line[i:j]] {
				kind = "kw"
			}
		case ch == '\'':
			for j < n && isWordChar(line[j]) {
				j++
			}
			if j >= n || line[j] != '\'' || j-i < 2 || j-i > 25 {
				return nil, &queryError{i + 1, "bad token"}
			}
			j++
			kind = "name"
		case i+1 < n && (line[i:i+2] == "!=" || line[i:i+2] == "<=" || line[i:i+2] == ">="):
			j, kind = i+2, "sym"
		case strings.IndexByte(",()*+-/%=<>", ch) >= 0:
			kind = "sym"
		default:
			return nil, &queryError{i + 1, "bad token"}
		}
		toks = append(toks, token{kind, line[i:j], i + 1})
		i = j
	}
	return append(toks, token{"end", "end", n + 1}), nil
}

// node is an expression: kind says which, and op holds an operator,
// aggregate or attribute name.
type node struct {
	kind string
	op   string
	n    int64
	s    string
	l, r *node
	col  int
}

type orderKey struct {
	e    *node
	desc bool
}

type query struct {
	items    []*node
	table    string
	where    *node
	whereCol int
	group    []token
	order    []orderKey
	limit    int64
}

// parser is a recursive descent. The grammar needs one token of lookahead,
// so the first token no rule accepts is the first one no query can continue with.
type parser struct {
	toks []token
	pos  int
}

// bail carries a queryError out of the descent.
type bail struct{ err *queryError }

func (p *parser) current() token { return p.toks[p.pos] }

func (p *parser) at(texts ...string) bool {
	t := p.toks[p.pos]
	return (t.kind == "kw" || t.kind == "sym") && slices.Contains(texts, t.text)
}

func (p *parser) advance() token {
	t := p.toks[p.pos]
	p.pos++
	return t
}

func (p *parser) fail() {
	t := p.current()
	panic(bail{&queryError{t.col, "unexpected " + t.text}})
}

func (p *parser) expect(text string) {
	if !p.at(text) {
		p.fail()
	}
	p.advance()
}

func (p *parser) query() *query {
	p.expect("select")
	q := &query{limit: -1}
	q.items = append(q.items, p.expr())
	for p.at(",") {
		p.advance()
		q.items = append(q.items, p.expr())
	}
	p.expect("from")
	if !p.at("workouts", "lifts") {
		p.fail()
	}
	q.table = p.advance().text
	if p.at("where") {
		q.whereCol = p.advance().col
		q.where = p.expr()
	}
	if p.at("group") {
		p.advance()
		p.expect("by")
		for {
			if p.current().kind != "ident" {
				p.fail()
			}
			q.group = append(q.group, p.advance())
			if !p.at(",") {
				break
			}
			p.advance()
		}
	}
	if p.at("order") {
		p.advance()
		p.expect("by")
		for {
			k := orderKey{e: p.expr()}
			if p.at("asc", "desc") {
				k.desc = p.advance().text == "desc"
			}
			q.order = append(q.order, k)
			if !p.at(",") {
				break
			}
			p.advance()
		}
	}
	if p.at("limit") {
		p.advance()
		if p.current().kind != "int" {
			p.fail()
		}
		q.limit, _ = strconv.ParseInt(p.advance().text, 10, 64)
	}
	if p.current().kind != "end" {
		p.fail()
	}
	return q
}

func (p *parser) chain(operand func() *node, ops ...string) *node {
	left := operand()
	for p.at(ops...) {
		t := p.advance()
		left = &node{kind: "bin", op: t.text, l: left, r: operand(), col: t.col}
	}
	return left
}

func (p *parser) expr() *node { return p.chain(p.conj, "or") }

func (p *parser) conj() *node { return p.chain(p.neg, "and") }

func (p *parser) sum() *node { return p.chain(p.term, "+", "-") }

func (p *parser) neg() *node {
	if p.at("not") {
		col := p.advance().col
		return &node{kind: "not", l: p.neg(), col: col}
	}
	left := p.sum()
	if !p.at("=", "!=", "<", "<=", ">", ">=") {
		return left
	}
	t := p.advance()
	return &node{kind: "bin", op: t.text, l: left, r: p.sum(), col: t.col}
}

func (p *parser) term() *node { return p.chain(p.unary, "*", "/", "%") }

func (p *parser) unary() *node {
	t := p.current()
	switch {
	case p.at("-"):
		p.advance()
		return &node{kind: "minus", l: p.unary(), col: t.col}
	case t.kind == "int":
		p.advance()
		v, _ := strconv.ParseInt(t.text, 10, 64)
		return &node{kind: "int", n: v, col: t.col}
	case t.kind == "name":
		p.advance()
		return &node{kind: "name", s: t.text[1 : len(t.text)-1], col: t.col}
	case t.kind == "ident":
		p.advance()
		return &node{kind: "attr", op: t.text, col: t.col}
	case p.at("("):
		p.advance()
		e := p.expr()
		p.expect(")")
		return e
	case p.at("count"):
		p.advance()
		p.expect("(")
		p.expect("*")
		p.expect(")")
		return &node{kind: "agg", op: "count", col: t.col}
	case p.at("sum", "min", "max", "avg"):
		p.advance()
		p.expect("(")
		e := p.expr()
		p.expect(")")
		return &node{kind: "agg", op: t.text, l: e, col: t.col}
	}
	p.fail()
	return nil
}

func parse(line string) (q *query, err error) {
	toks, err := tokenize(line)
	if err != nil {
		return nil, err
	}
	defer func() {
		if r := recover(); r != nil {
			b, ok := r.(bail)
			if !ok {
				panic(r)
			}
			q, err = nil, b.err
		}
	}()
	return (&parser{toks: toks}).query(), nil
}

func hasAggregate(e *node) bool {
	switch e.kind {
	case "agg":
		return true
	case "bin":
		return hasAggregate(e.l) || hasAggregate(e.r)
	case "minus", "not":
		return hasAggregate(e.l)
	}
	return false
}

// checker finds a query's first problem.
type checker struct {
	attrs      map[string]string
	grouped    map[string]bool
	aggregated bool
}

func (c *checker) typed(e *node, clause string, inside bool) (string, error) {
	switch e.kind {
	case "int", "name":
		return e.kind, nil
	case "attr":
		t, ok := c.attrs[e.op]
		if !ok {
			return "", &queryError{e.col, "unknown attribute " + e.op}
		}
		if c.aggregated && clause != "where" && !inside && !c.grouped[e.op] {
			return "", &queryError{e.col, "ungrouped attribute " + e.op}
		}
		return t, nil
	case "agg":
		t := "int"
		if e.l != nil {
			var err error
			if t, err = c.typed(e.l, clause, true); err != nil {
				return "", err
			}
		}
		if inside || clause == "where" || (clause == "order" && !c.aggregated) {
			return "", &queryError{e.col, "misplaced aggregate"}
		}
		if t != "int" {
			return "", &queryError{e.col, "type mismatch"}
		}
		return "int", nil
	case "minus", "not":
		t, err := c.typed(e.l, clause, inside)
		if err != nil {
			return "", err
		}
		if t != "int" {
			return "", &queryError{e.col, "type mismatch"}
		}
		return "int", nil
	}
	a, err := c.typed(e.l, clause, inside)
	if err != nil {
		return "", err
	}
	b, err := c.typed(e.r, clause, inside)
	if err != nil {
		return "", err
	}
	bad := a != "int" || b != "int"
	if comparisons[e.op] {
		bad = a != b
	}
	if bad {
		return "", &queryError{e.col, "type mismatch"}
	}
	return "int", nil
}

func check(q *query) (bool, error) {
	c := &checker{attrs: attrTypes[q.table], grouped: map[string]bool{}, aggregated: len(q.group) > 0}
	for _, g := range q.group {
		c.grouped[g.text] = true
	}
	for _, e := range q.items {
		c.aggregated = c.aggregated || hasAggregate(e)
	}
	for _, e := range q.items {
		if _, err := c.typed(e, "select", false); err != nil {
			return false, err
		}
	}
	if q.where != nil {
		t, err := c.typed(q.where, "where", false)
		if err != nil {
			return false, err
		}
		if t != "int" {
			return false, &queryError{q.whereCol, "type mismatch"}
		}
	}
	for _, g := range q.group {
		if _, ok := c.attrs[g.text]; !ok {
			return false, &queryError{g.col, "unknown attribute " + g.text}
		}
	}
	for _, k := range q.order {
		if _, err := c.typed(k.e, "order", false); err != nil {
			return false, err
		}
	}
	return c.aggregated, nil
}

func divide(a, b int64) int64 {
	if b == 0 {
		return 0
	}
	return a / b
}

func boolValue(b bool) value {
	if b {
		return value{n: 1}
	}
	return value{}
}

func evaluate(e *node, r row, group []row) value {
	switch e.kind {
	case "int":
		return value{n: e.n}
	case "name":
		return value{s: e.s, isName: true}
	case "attr":
		return r[e.op]
	case "agg":
		if e.op == "count" {
			return value{n: int64(len(group))}
		}
		if len(group) == 0 {
			return value{}
		}
		var total, lo, hi int64
		for i, g := range group {
			v := evaluate(e.l, g, nil).n
			total += v
			if i == 0 || v < lo {
				lo = v
			}
			if i == 0 || v > hi {
				hi = v
			}
		}
		switch e.op {
		case "min":
			return value{n: lo}
		case "max":
			return value{n: hi}
		case "sum":
			return value{n: total}
		}
		n := int64(len(group))
		q := total / n
		if rem := total - q*n; 2*max(rem, -rem) >= n {
			if total > 0 {
				q++
			} else {
				q--
			}
		}
		return value{n: q}
	case "minus":
		return value{n: -evaluate(e.l, r, group).n}
	case "not":
		return boolValue(evaluate(e.l, r, group).n == 0)
	}
	a, b := evaluate(e.l, r, group), evaluate(e.r, r, group)
	switch e.op {
	case "and":
		return boolValue(a.n != 0 && b.n != 0)
	case "or":
		return boolValue(a.n != 0 || b.n != 0)
	case "=":
		return boolValue(compare(a, b) == 0)
	case "!=":
		return boolValue(compare(a, b) != 0)
	case "<":
		return boolValue(compare(a, b) < 0)
	case "<=":
		return boolValue(compare(a, b) <= 0)
	case ">":
		return boolValue(compare(a, b) > 0)
	case ">=":
		return boolValue(compare(a, b) >= 0)
	case "+":
		return value{n: a.n + b.n}
	case "-":
		return value{n: a.n - b.n}
	case "*":
		return value{n: a.n * b.n}
	case "/":
		return value{n: divide(a.n, b.n)}
	}
	if b.n == 0 {
		return value{}
	}
	return value{n: a.n % b.n}
}

type unit struct {
	r     row
	group []row
}

type result struct {
	values, keys []value
}

func answer(line string, tables map[string][]row) []string {
	q, err := parse(line)
	var aggregated bool
	if err == nil {
		aggregated, err = check(q)
	}
	if err != nil {
		return []string{err.Error()}
	}
	var rows []row
	for _, r := range tables[q.table] {
		if q.where == nil || evaluate(q.where, r, nil).n != 0 {
			rows = append(rows, r)
		}
	}
	var units []unit
	switch {
	case !aggregated:
		for _, r := range rows {
			units = append(units, unit{r: r})
		}
	case len(q.group) == 0:
		units = []unit{{group: rows}}
	default:
		byKey := map[string]int{}
		for _, r := range rows {
			parts := make([]string, len(q.group))
			for i, g := range q.group {
				parts[i] = r[g.text].String()
			}
			id := strings.Join(parts, "\x00")
			i, ok := byKey[id]
			if !ok {
				i = len(units)
				byKey[id] = i
				units = append(units, unit{r: r})
			}
			units[i].group = append(units[i].group, r)
		}
		sort.SliceStable(units, func(i, j int) bool {
			for _, g := range q.group {
				if c := compare(units[i].r[g.text], units[j].r[g.text]); c != 0 {
					return c < 0
				}
			}
			return false
		})
	}
	results := make([]result, len(units))
	for i, u := range units {
		for _, e := range q.items {
			results[i].values = append(results[i].values, evaluate(e, u.r, u.group))
		}
		for _, k := range q.order {
			results[i].keys = append(results[i].keys, evaluate(k.e, u.r, u.group))
		}
	}
	sort.SliceStable(results, func(i, j int) bool {
		for k, o := range q.order {
			if c := compare(results[i].keys[k], results[j].keys[k]); c != 0 {
				return (c < 0) != o.desc
			}
		}
		return false
	})
	if q.limit >= 0 && q.limit < int64(len(results)) {
		results = results[:q.limit]
	}
	out := []string{fmt.Sprintf("rows %d", len(results))}
	for _, res := range results {
		parts := make([]string, len(res.values))
		for i, v := range res.values {
			parts[i] = v.String()
		}
		out = append(out, strings.Join(parts, " "))
	}
	return out
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
	first := strings.Fields(lines[0])
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	ix := loadIndex(kvtape.Connect())
	client := liftlog.Connect()
	token, err := client.@@ll_login(«first[1], first[2]»)
	if errors.Is(err, liftlog.ErrDenied) {
		fmt.Fprintln(w, "login denied")
		return
	} else if err != nil {
		fatal(err)
	}
	ix.s = &session{client: client, handle: first[1], password: first[2], token: token}
	var tables map[string][]row
	for _, line := range lines[1:] {
		f := strings.Fields(line)
		var out []string
		switch f[0] {
		case "track":
			out = []string{ix.track(f[1])}
		case "untrack":
			out = []string{ix.untrack(f[1])}
		case "refresh":
			out = ix.refresh()
		default:
			if tables == nil {
				tables = ix.tables()
			}
			out = answer(line, tables)
		}
		if f[0] == "track" || f[0] == "untrack" || f[0] == "refresh" {
			tables = nil
		}
		for _, l := range out {
			fmt.Fprintln(w, l)
		}
	}
}
