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

	"lr/ledger"
)

const retained = "equity:retained"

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

func money(v, scale int64) string {
	if scale == 0 {
		return strconv.FormatInt(v, 10)
	}
	unit := int64(1)
	for i := int64(0); i < scale; i++ {
		unit *= 10
	}
	sign, a := "", v
	if v < 0 {
		sign, a = "-", -v
	}
	return fmt.Sprintf("%s%d.%0*d", sign, a/unit, int(scale), a%unit)
}

func lastDay(period int64) int64 {
	y, m := period/100, period%100
	switch {
	case m == 2 && y%4 == 0 && (y%100 != 0 || y%400 == 0):
		return 29
	case m == 2:
		return 28
	case m == 4 || m == 6 || m == 9 || m == 11:
		return 30
	}
	return 31
}

type closer struct {
	client   *ledger.Client
	code     string
	scale    int64
	types    map[string]string
	currency map[string]string
}

// counts reports whether the account's lines go into the closing entry.
func (c *closer) counts(account string) (bool, error) {
	t, ok := c.types[account]
	if !ok {
		var err error
		if t, err = c.client.@@lg_account_type(«account»); err != nil {
			return false, err
		}
		c.types[account] = t
	}
	if t != "income" && t != "expense" {
		return false, nil
	}
	code, ok := c.currency[account]
	if !ok {
		var err error
		if code, err = c.client.@@lg_account_currency(«account»); err != nil {
			return false, err
		}
		c.currency[account] = code
	}
	return code == c.code, nil
}

func (c *closer) sums(period int64) ([]ledger.Line, error) {
	net := map[string]int64{}
	first, last := period*100+1, period*100+31
	for after := int64(0); ; {
		page, err := c.client.@@lg_entries_dated(«first, last, after, 100»)
		if err != nil {
			return nil, err
		}
		for _, seq := range page {
			lines, err := c.client.@@lg_entry_lines(«seq»)
			if err != nil {
				return nil, err
			}
			for _, l := range lines {
				ok, err := c.counts(l.Account)
				if err != nil {
					return nil, err
				}
				if ok {
					net[l.Account] += l.Amount
				}
			}
		}
		if len(page) < 100 {
			break
		}
		after = page[len(page)-1]
	}
	var out []ledger.Line
	for account, v := range net {
		if v != 0 {
			out = append(out, ledger.Line{Account: account, Amount: v})
		}
	}
	sort.Slice(out, func(i, j int) bool { return out[i].Account < out[j].Account })
	return out, nil
}

func (c *closer) post(period int64, key string) (string, error) {
	net, err := c.sums(period)
	if err != nil {
		return "", err
	}
	if len(net) == 0 {
		return "no entry", nil
	}
	total := int64(0)
	for _, l := range net {
		total += l.Amount
	}
	draft, err := c.client.@@lg_new_draft(«"closing"»)
	if err != nil {
		return "", err
	}
	for _, l := range net {
		if err = c.client.@@lg_draft_add(«draft, l.Account, -l.Amount»); err != nil {
			break
		}
	}
	if err == nil && total != 0 {
		err = c.client.@@lg_draft_add(«draft, retained, total»)
	}
	var seq int64
	if err == nil {
		date := period*100 + lastDay(period)
		seq, err = c.client.@@lg_post(«draft, key, date»)
	}
	if err != nil {
		if derr := c.client.@@lg_draft_discard(«draft»); derr != nil {
			panic(derr)
		}
		return "", err
	}
	return fmt.Sprintf("entry %d profit %s %s", seq, money(-total, c.scale), c.code), nil
}

func (c *closer) close(period int64) (string, error) {
	closed, err := c.client.@@lg_period_closed(«period»)
	if err != nil {
		return "", err
	}
	if closed {
		return "already closed", nil
	}
	key := fmt.Sprintf("close:%d", period)
	var msg string
	seq, err := c.client.@@lg_entry_by_key(«key»)
	switch {
	case err == nil:
		msg = fmt.Sprintf("entry %d exists", seq)
	case errors.Is(err, ledger.ErrNotFound):
		if msg, err = c.post(period, key); err != nil {
			return "", err
		}
	default:
		return "", err
	}
	if err := c.client.@@lg_close_period(«period»); err != nil {
		return "", err
	}
	return msg, nil
}

func main() {
	client := ledger.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	code, err := client.@@lg_account_currency(«retained»)
	var scale int64
	if err == nil {
		scale, err = client.@@lg_currency_scale(«code»)
	}
	if err != nil {
		fmt.Fprintf(w, "%s: %s\n", retained, kind(err))
		return
	}
	c := &closer{client: client, code: code, scale: scale, types: map[string]string{}, currency: map[string]string{}}
	data, _ := io.ReadAll(os.Stdin)
	for _, text := range strings.Fields(string(data)) {
		period, _ := strconv.ParseInt(text, 10, 64)
		msg, err := c.close(period)
		if err != nil {
			msg = kind(err)
		}
		fmt.Fprintf(w, "%s: %s\n", text, msg)
	}
}
