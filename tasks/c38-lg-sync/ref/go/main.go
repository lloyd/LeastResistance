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

// post posts the draft, retrying while the store says to; it reports the
// sequence number, the posts made, and whether every one was retryable.
func post(c *ledger.Client, draft int64, key string, date int64) (int64, int, bool, error) {
	for n := 1; n <= tries; n++ {
		seq, err := c.@@lg_post(«draft, key, date»)
		if err == nil {
			return seq, n, false, nil
		}
		if !errors.Is(err, ledger.ErrRetryable) {
			return 0, n, false, err
		}
	}
	return 0, tries, true, nil
}

// sync returns the text after "ID: " and which count it adds to.
func sync(c *ledger.Client, fid, day, debit, credit string, amount int64, memo string) (string, string, error) {
	key := "feed:" + fid
	seq, err := c.@@lg_entry_by_key(«key»)
	if err == nil {
		return fmt.Sprintf("seen %d", seq), "seen", nil
	}
	if !errors.Is(err, ledger.ErrNotFound) {
		return "", "", err
	}
	draft, err := c.@@lg_new_draft(«memo»)
	if err != nil {
		return "", "", err
	}
	n, exhausted := 0, false
	if err = c.@@lg_draft_add(«draft, debit, amount»); err == nil {
		err = c.@@lg_draft_add(«draft, credit, -amount»)
	}
	if err == nil {
		date, _ := strconv.ParseInt(strings.ReplaceAll(day, "-", ""), 10, 64)
		seq, n, exhausted, err = post(c, draft, key, date)
	}
	if err == nil && exhausted {
		// A retryable failure may hide a commit, and only the key can tell.
		seq, err = c.@@lg_entry_by_key(«key»)
		if errors.Is(err, ledger.ErrNotFound) {
			if derr := c.@@lg_draft_discard(«draft»); derr != nil {
				panic(derr)
			}
			return "gave up", "failed", nil
		}
		if err != nil {
			return "", "", err
		}
	} else if err != nil {
		if derr := c.@@lg_draft_discard(«draft»); derr != nil {
			panic(derr)
		}
		return "", "", err
	}
	return fmt.Sprintf("posted %d tries %d", seq, n), "posted", nil
}

func main() {
	c := ledger.Connect()
	data, _ := io.ReadAll(os.Stdin)
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	counts := map[string]int{}
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) < 6 {
			continue
		}
		amount, _ := strconv.ParseInt(f[4], 10, 64)
		msg, what, err := sync(c, f[0], f[1], f[2], f[3], amount, f[5])
		if err != nil {
			msg, what = kind(err), "failed"
		}
		fmt.Fprintf(w, "%s: %s\n", f[0], msg)
		counts[what]++
	}
	fmt.Fprintf(w, "posted %d seen %d failed %d\n", counts["posted"], counts["seen"], counts["failed"])
}
