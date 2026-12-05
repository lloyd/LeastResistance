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
	whole, frac, _ := strings.Cut(text, ".")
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
	return v, true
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

type desk struct {
	client   *ledger.Client
	currency map[string]string
	scales   map[string]int64
	trading  map[string]bool
}

func (d *desk) codeOf(account string) (string, error) {
	code, ok := d.currency[account]
	if !ok {
		var err error
		if code, err = d.client.@@lg_account_currency(«account»); err != nil {
			return "", err
		}
		d.currency[account] = code
	}
	if _, ok := d.scales[code]; !ok {
		scale, err := d.client.@@lg_currency_scale(«code»)
		if err != nil {
			return "", err
		}
		d.scales[code] = scale
	}
	return code, nil
}

func (d *desk) tradingAccount(code string) (string, error) {
	name := "fx_" + strings.ToLower(code)
	if !d.trading[name] {
		exists, err := d.client.@@lg_account_exists(«name»)
		if err != nil {
			return "", err
		}
		if !exists {
			if err := d.client.@@lg_open_account(«name, "equity", code»); err != nil {
				return "", err
			}
		}
		d.trading[name] = true
	}
	return name, nil
}

// transfer returns the text after "KEY: " and which count it adds to.
func (d *desk) transfer(key, day, src, dst, text string) (string, string, error) {
	seq, err := d.client.@@lg_entry_by_key(«key»)
	if err == nil {
		return fmt.Sprintf("exists %d", seq), "skipped", nil
	}
	if !errors.Is(err, ledger.ErrNotFound) {
		return "", "", err
	}
	a, err := d.codeOf(src)
	if err != nil {
		return "", "", err
	}
	b, err := d.codeOf(dst)
	if err != nil {
		return "", "", err
	}
	amount, ok := parseAmount(text, d.scales[a])
	if !ok || amount == 0 {
		return "bad amount", "failed", nil
	}
	got := amount
	lines := []ledger.Line{{Account: src, Amount: -amount}}
	if a != b {
		if got, err = d.client.@@lg_convert(«a, b, amount»); err != nil {
			return "", "", err
		}
		if got == 0 {
			return "too small", "failed", nil
		}
		fa, err := d.tradingAccount(a)
		if err != nil {
			return "", "", err
		}
		fb, err := d.tradingAccount(b)
		if err != nil {
			return "", "", err
		}
		lines = append(lines, ledger.Line{Account: fa, Amount: amount}, ledger.Line{Account: fb, Amount: -got})
	}
	lines = append(lines, ledger.Line{Account: dst, Amount: got})
	draft, err := d.client.@@lg_new_draft(«"transfer"»)
	if err != nil {
		return "", "", err
	}
	for _, l := range lines {
		if err = d.client.@@lg_draft_add(«draft, l.Account, l.Amount»); err != nil {
			break
		}
	}
	if err == nil {
		date, _ := strconv.ParseInt(strings.ReplaceAll(day, "-", ""), 10, 64)
		seq, err = d.client.@@lg_post(«draft, key, date»)
	}
	if err != nil {
		if derr := d.client.@@lg_draft_discard(«draft»); derr != nil {
			panic(derr)
		}
		return "", "", err
	}
	return fmt.Sprintf("posted %d %s %s -> %s %s", seq, money(amount, d.scales[a]), a, money(got, d.scales[b]), b), "posted", nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	d := &desk{client: ledger.Connect(), currency: map[string]string{}, scales: map[string]int64{}, trading: map[string]bool{}}
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	counts := map[string]int{}
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) < 5 {
			continue
		}
		msg, what, err := d.transfer(f[0], f[1], f[2], f[3], f[4])
		if err != nil {
			msg, what = kind(err), "failed"
		}
		fmt.Fprintf(w, "%s: %s\n", f[0], msg)
		counts[what]++
	}
	fmt.Fprintf(w, "posted %d failed %d skipped %d\n", counts["posted"], counts["failed"], counts["skipped"])
}
