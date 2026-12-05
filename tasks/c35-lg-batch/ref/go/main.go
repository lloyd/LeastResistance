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

type txn struct {
	key, day, memo string
	lines          [][2]string
}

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

// parseAmount returns minor units, or false if the amount has more decimals than the scale.
func parseAmount(text string, scale int64) (int64, bool) {
	neg := strings.HasPrefix(text, "-")
	whole, frac, _ := strings.Cut(strings.TrimPrefix(text, "-"), ".")
	if int64(len(frac)) > scale {
		return 0, false
	}
	v, _ := strconv.ParseInt(whole, 10, 64)
	for i := int64(0); i < scale; i++ {
		v *= 10
		if i < int64(len(frac)) {
			v += int64(frac[i] - '0')
		}
	}
	if neg {
		v = -v
	}
	return v, true
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	var batch []*txn
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		switch {
		case len(f) == 0 || f[0] == "end":
		case f[0] == "txn":
			batch = append(batch, &txn{key: f[1], day: f[2], memo: f[3]})
		default:
			t := batch[len(batch)-1]
			t.lines = append(t.lines, [2]string{f[0], f[1]})
		}
	}

	client := ledger.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	currency := map[string]string{}
	scales := map[string]int64{}
	posted, failed, skipped := 0, 0, 0
	fail := func(key, why string) {
		fmt.Fprintf(w, "%s: %s\n", key, why)
		failed++
	}

	// amounts resolves every line in order; the first failure comes back as text.
	amounts := func(t *txn) ([]int64, string) {
		var out []int64
		for _, l := range t.lines {
			code, ok := currency[l[0]]
			if !ok {
				var err error
				if code, err = client.@@lg_account_currency(«l[0]»); err != nil {
					return nil, kind(err)
				}
				currency[l[0]] = code
			}
			scale, ok := scales[code]
			if !ok {
				var err error
				if scale, err = client.@@lg_currency_scale(«code»); err != nil {
					return nil, kind(err)
				}
				scales[code] = scale
			}
			v, ok := parseAmount(l[1], scale)
			if !ok {
				return nil, "bad amount"
			}
			out = append(out, v)
		}
		return out, ""
	}

	for _, t := range batch {
		seq, err := client.@@lg_entry_by_key(«t.key»)
		if err == nil {
			fmt.Fprintf(w, "%s: exists %d\n", t.key, seq)
			skipped++
			continue
		}
		if !errors.Is(err, ledger.ErrNotFound) {
			fail(t.key, kind(err))
			continue
		}
		vals, why := amounts(t)
		if why != "" {
			fail(t.key, why)
			continue
		}
		draft, err := client.@@lg_new_draft(«t.memo»)
		if err != nil {
			fail(t.key, kind(err))
			continue
		}
		for i, l := range t.lines {
			if err = client.@@lg_draft_add(«draft, l[0], vals[i]»); err != nil {
				break
			}
		}
		if err == nil {
			date, _ := strconv.ParseInt(strings.ReplaceAll(t.day, "-", ""), 10, 64)
			seq, err = client.@@lg_post(«draft, t.key, date»)
		}
		if err != nil {
			if derr := client.@@lg_draft_discard(«draft»); derr != nil {
				panic(derr)
			}
			fail(t.key, kind(err))
			continue
		}
		fmt.Fprintf(w, "%s: posted %d\n", t.key, seq)
		posted++
	}
	fmt.Fprintf(w, "posted %d failed %d skipped %d\n", posted, failed, skipped)
}
