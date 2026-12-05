package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/ledger"
)

const tries = 3

var kinds = []struct {
	err  error
	name string
}{
	{ledger.ErrInvalid, "invalid"},
	{ledger.ErrNotFound, "not_found"},
	{ledger.ErrConflict, "conflict"},
	{ledger.ErrUnbalanced, "unbalanced"},
	{ledger.ErrClosed, "closed"},
	{ledger.ErrRetryable, "retryable"},
}

func kind(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k.err) {
			return k.name
		}
	}
	panic(err)
}

// errGaveUp marks a commit whose every try was retryable and that the key shows never happened.
var errGaveUp = errors.New("gave up")

type block struct {
	seq   int64
	key   string
	date  int64
	lines []ledger.Line
}

type fixer struct{ c *ledger.Client }

// retried makes the call while the store says to retry; after the last try
// the key tells whether one committed.
func (f *fixer) retried(call func() (int64, error), key string) (int64, error) {
	for i := 0; i < tries; i++ {
		seq, err := call()
		if !errors.Is(err, ledger.ErrRetryable) {
			return seq, err
		}
	}
	seq, err := f.c.@@lg_entry_by_key(«key»)
	if errors.Is(err, ledger.ErrNotFound) {
		return 0, errGaveUp
	}
	return seq, err
}

func (f *fixer) discard(draft int64) {
	if err := f.c.@@lg_draft_discard(«draft»); err != nil {
		panic(err)
	}
}

// fix returns the text after "KEY: " and which count it adds to.
func (f *fixer) fix(b block) (string, string, error) {
	c := f.c
	done, err := c.@@lg_entry_by_key(«b.key»)
	if err == nil {
		return fmt.Sprintf("already %d", done), "already", nil
	}
	if !errors.Is(err, ledger.ErrNotFound) {
		return "", "", err
	}
	memo, err := c.@@lg_entry_memo(«b.seq»)
	if err != nil {
		return "", "", err
	}
	draft, err := c.@@lg_new_draft(«memo»)
	if err != nil {
		return "", "", err
	}
	for _, l := range b.lines {
		if err = c.@@lg_draft_add(«draft, l.Account, l.Amount»); err != nil {
			f.discard(draft)
			return "", "", err
		}
	}
	revKey := b.key + ":rev"
	rev, err := f.retried(func() (int64, error) { return c.@@lg_reverse(«b.seq, revKey, b.date») }, revKey)
	if err != nil {
		f.discard(draft)
		if errors.Is(err, errGaveUp) {
			return "gave up", "failed", nil
		}
		return "", "", err
	}
	made, err := f.retried(func() (int64, error) { return c.@@lg_post(«draft, b.key, b.date») }, b.key)
	if err == nil {
		return fmt.Sprintf("reversed %d as %d posted %d", b.seq, rev, made), "fixed", nil
	}
	why := "retryable"
	if !errors.Is(err, errGaveUp) {
		why = kind(err)
	}
	f.discard(draft)
	undoKey := b.key + ":undo"
	if _, err := f.retried(func() (int64, error) { return c.@@lg_reverse(«rev, undoKey, b.date») }, undoKey); err != nil {
		return "rollback failed " + why, "failed", nil
	}
	return "rolled back " + why, "failed", nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	var blocks []block
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		switch {
		case len(f) == 0 || f[0] == "end":
		case f[0] == "fix" && len(f) >= 4:
			seq, _ := strconv.ParseInt(f[1], 10, 64)
			date, _ := strconv.ParseInt(strings.ReplaceAll(f[3], "-", ""), 10, 64)
			blocks = append(blocks, block{seq: seq, key: f[2], date: date})
		case len(f) >= 2 && len(blocks) > 0:
			v, _ := strconv.ParseInt(f[1], 10, 64)
			b := &blocks[len(blocks)-1]
			b.lines = append(b.lines, ledger.Line{Account: f[0], Amount: v})
		}
	}
	fx := &fixer{c: ledger.Connect()}
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	counts := map[string]int{}
	for _, b := range blocks {
		msg, what, err := fx.fix(b)
		if err != nil {
			msg, what = kind(err), "failed"
		}
		fmt.Fprintf(w, "%s: %s\n", b.key, msg)
		counts[what]++
	}
	fmt.Fprintf(w, "fixed %d failed %d already %d\n", counts["fixed"], counts["failed"], counts["already"])
}
