// Package kvtape stores named append-only key-value tapes. See kvtape.md.
package kvtape

import (
	"errors"
	"fmt"
	"os"
	"regexp"
	"sort"
	"strconv"
	"strings"
)

const (
	fixtureFile = "kvtape_fixture.txt"
	stateFile   = "kvtape_state.txt"
	limit53     = int64(1) << 53
)

// Sentinels for errors.Is; every returned error wraps exactly one.
var (
	ErrInvalid  = errors.New("invalid")
	ErrNotFound = errors.New("not_found")
	ErrConflict = errors.New("conflict")
)

var (
	nameRe = regexp.MustCompile(`^[a-z0-9_]{1,16}$`)
	keyRe  = regexp.MustCompile(`^[a-z0-9_.:-]{1,32}$`)
)

type record struct {
	key   string
	value int64
	del   bool
}

// Entry is one live key and its value.
type Entry struct {
	Key   string
	Value int64
}

// Client is a connection to the store.
type Client struct {
	tapes map[string][]record
	save  string
	calls int
}

func fail(kind error, format string, a ...any) error {
	return fmt.Errorf("%w: %s", kind, fmt.Sprintf(format, a...))
}

func parse(text string) map[string][]record {
	tapes := map[string][]record{}
	cur := ""
	for _, line := range strings.Split(text, "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		switch f[0] {
		case "tape":
			cur = f[1]
			if _, ok := tapes[cur]; !ok {
				tapes[cur] = []record{}
			}
		case "put":
			v, _ := strconv.ParseInt(f[2], 10, 64)
			tapes[cur] = append(tapes[cur], record{key: f[1], value: v})
		case "del":
			tapes[cur] = append(tapes[cur], record{key: f[1], del: true})
		}
	}
	return tapes
}

func live(log []record) map[string]int64 {
	m := map[string]int64{}
	for _, r := range log {
		if r.del {
			delete(m, r.key)
		} else {
			m[r.key] = r.value
		}
	}
	return m
}

func (c *Client) dump() string {
	names := make([]string, 0, len(c.tapes))
	for n := range c.tapes {
		names = append(names, n)
	}
	sort.Strings(names)
	var b strings.Builder
	for _, n := range names {
		fmt.Fprintf(&b, "tape %s\n", n)
		for _, r := range c.tapes[n] {
			if r.del {
				fmt.Fprintf(&b, "del %s\n", r.key)
			} else {
				fmt.Fprintf(&b, "put %s %d\n", r.key, r.value)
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

func (c *Client) tape(name string) ([]record, error) {
	if !nameRe.MatchString(name) {
		return nil, fail(ErrInvalid, "bad tape name %q", name)
	}
	log, ok := c.tapes[name]
	if !ok {
		return nil, fail(ErrNotFound, "no tape %s", name)
	}
	return log, nil
}

func checkKey(key string) error {
	if !keyRe.MatchString(key) {
		return fail(ErrInvalid, "bad key %q", key)
	}
	return nil
}

// @@create creates an empty tape.
func (c *Client) @@create(«tape string») error {
	c.calls++
	defer c.done()
	if !nameRe.MatchString(tape) {
		return fail(ErrInvalid, "bad tape name %q", tape)
	}
	if _, ok := c.tapes[tape]; ok {
		return fail(ErrConflict, "tape %s exists", tape)
	}
	c.tapes[tape] = []record{}
	return nil
}

// @@open checks that a tape exists.
func (c *Client) @@open(«tape string») error {
	c.calls++
	defer c.done()
	_, err := c.tape(tape)
	return err
}

// @@put appends a put record and returns its offset.
func (c *Client) @@put(«tape string, key string, value int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkKey(key); err != nil {
		return 0, err
	}
	log, err := c.tape(tape)
	if err != nil {
		return 0, err
	}
	if value <= -limit53 || value >= limit53 {
		return 0, fail(ErrInvalid, "bad value %d", value)
	}
	c.tapes[tape] = append(log, record{key: key, value: value})
	return int64(len(log)), nil
}

// @@get returns the value of a live key.
func (c *Client) @@get(«tape string, key string») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkKey(key); err != nil {
		return 0, err
	}
	log, err := c.tape(tape)
	if err != nil {
		return 0, err
	}
	v, ok := live(log)[key]
	if !ok {
		return 0, fail(ErrNotFound, "no key %s", key)
	}
	return v, nil
}

// @@remove appends a delete record for a live key and returns its offset.
func (c *Client) @@remove(«tape string, key string») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkKey(key); err != nil {
		return 0, err
	}
	log, err := c.tape(tape)
	if err != nil {
		return 0, err
	}
	if _, ok := live(log)[key]; !ok {
		return 0, fail(ErrNotFound, "no key %s", key)
	}
	c.tapes[tape] = append(log, record{key: key, del: true})
	return int64(len(log)), nil
}

// @@contains reports whether a key is live.
func (c *Client) @@contains(«tape string, key string») (bool, error) {
	c.calls++
	defer c.done()
	if err := checkKey(key); err != nil {
		return false, err
	}
	log, err := c.tape(tape)
	if err != nil {
		return false, err
	}
	_, ok := live(log)[key]
	return ok, nil
}

// @@size returns the number of live keys.
func (c *Client) @@size(«tape string») (int64, error) {
	c.calls++
	defer c.done()
	log, err := c.tape(tape)
	if err != nil {
		return 0, err
	}
	return int64(len(live(log))), nil
}

// @@records returns the number of records in the log.
func (c *Client) @@records(«tape string») (int64, error) {
	c.calls++
	defer c.done()
	log, err := c.tape(tape)
	if err != nil {
		return 0, err
	}
	return int64(len(log)), nil
}

// @@scan returns up to limit live keys with the prefix that sort after after.
func (c *Client) @@scan(«tape string, prefix string, after string, limit int64») ([]Entry, error) {
	c.calls++
	defer c.done()
	log, err := c.tape(tape)
	if err != nil {
		return nil, err
	}
	if limit < 1 || limit > 100 {
		return nil, fail(ErrInvalid, "bad limit %d", limit)
	}
	m := live(log)
	keys := []string{}
	for k := range m {
		if strings.HasPrefix(k, prefix) && k > after {
			keys = append(keys, k)
		}
	}
	sort.Strings(keys)
	out := []Entry{}
	for i := 0; i < len(keys) && int64(i) < limit; i++ {
		out = append(out, Entry{keys[i], m[keys[i]]})
	}
	return out, nil
}

// @@compact rewrites the log as one put per live key and returns the number dropped.
func (c *Client) @@compact(«tape string») (int64, error) {
	c.calls++
	defer c.done()
	log, err := c.tape(tape)
	if err != nil {
		return 0, err
	}
	m := live(log)
	last := map[string]int{}
	for i, r := range log {
		if !r.del {
			last[r.key] = i
		}
	}
	keep := make([]string, 0, len(m))
	for k := range m {
		keep = append(keep, k)
	}
	sort.Slice(keep, func(i, j int) bool { return last[keep[i]] < last[keep[j]] })
	next := make([]record, 0, len(keep))
	for _, k := range keep {
		next = append(next, record{key: k, value: m[k]})
	}
	c.tapes[tape] = next
	return int64(len(log) - len(next)), nil
}

// @@mark returns the current number of records.
func (c *Client) @@mark(«tape string») (int64, error) {
	c.calls++
	defer c.done()
	log, err := c.tape(tape)
	if err != nil {
		return 0, err
	}
	return int64(len(log)), nil
}

// @@rewind truncates the log to its first offset records.
func (c *Client) @@rewind(«tape string, offset int64») error {
	c.calls++
	defer c.done()
	log, err := c.tape(tape)
	if err != nil {
		return err
	}
	if offset < 0 || offset > int64(len(log)) {
		return fail(ErrInvalid, "bad offset %d", offset)
	}
	c.tapes[tape] = log[:offset]
	return nil
}

// Connect loads the store. It is not counted as a call.
func Connect() *Client {
	text, err := os.ReadFile(fixtureFile)
	if err != nil {
		text = nil
	}
	return &Client{tapes: parse(string(text)), save: stateFile}
}
