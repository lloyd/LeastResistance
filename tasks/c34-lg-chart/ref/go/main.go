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

var types = []string{"asset", "liability", "equity", "income", "expense"}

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

type chart struct {
	client *ledger.Client
	w      *bufio.Writer
	scales map[string]int64
}

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

func (ch *chart) children(parent string) []string {
	var names []string
	after := ""
	for {
		page := must(ch.client.@@lg_children(«parent, after, 100»))
		names = append(names, page...)
		if len(page) < 100 {
			return names
		}
		after = page[len(page)-1]
	}
}

func (ch *chart) show(name string, depth int, code string, asOf int64) int64 {
	total := must(ch.client.@@lg_rollup(«name, asOf»))
	mark := ""
	if must(ch.client.@@lg_account_closed(«name»)) {
		mark = " closed"
	}
	fmt.Fprintf(ch.w, "%s%s %s %s%s\n", strings.Repeat("  ", depth), name, money(total, ch.scales[code]), code, mark)
	for _, child := range ch.children(name) {
		ch.show(child, depth+1, code, asOf)
	}
	return total
}

// tree prints the tree under name; a failure to find its root comes back as an error.
func (ch *chart) tree(name string, asOf int64) (string, int64, error) {
	code, err := ch.client.@@lg_account_currency(«name»)
	if err != nil {
		return "", 0, err
	}
	if _, ok := ch.scales[code]; !ok {
		ch.scales[code] = must(ch.client.@@lg_currency_scale(«code»))
	}
	return code, ch.show(name, 0, code, asOf), nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	ch := &chart{client: ledger.Connect(), w: w, scales: map[string]int64{}}
	last := must(ch.client.@@lg_last_seq())
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		asOf, err := strconv.ParseInt(f[0], 10, 64)
		if f[0] == "last" {
			asOf, err = last, nil
		}
		if err != nil || asOf < 0 || asOf > last {
			fmt.Fprintf(w, "as of %s: invalid\n", f[0])
			continue
		}
		fmt.Fprintf(w, "as of %d\n", asOf)
		if len(f) > 1 {
			_, _, err := ch.tree(f[1], asOf)
			switch {
			case errors.Is(err, ledger.ErrInvalid):
				fmt.Fprintf(w, "%s: invalid\n", f[1])
			case errors.Is(err, ledger.ErrNotFound):
				fmt.Fprintf(w, "%s: not found\n", f[1])
			case err != nil:
				panic(err)
			}
			continue
		}
		totals := map[string]map[string]int64{}
		for _, name := range ch.children("") {
			kind := must(ch.client.@@lg_account_type(«name»))
			code, total, err := ch.tree(name, asOf)
			if err != nil {
				panic(err)
			}
			if totals[kind] == nil {
				totals[kind] = map[string]int64{}
			}
			totals[kind][code] += total
		}
		for _, kind := range types {
			codes := []string{}
			for code := range totals[kind] {
				codes = append(codes, code)
			}
			sort.Strings(codes)
			for _, code := range codes {
				fmt.Fprintf(w, "total %s %s %s\n", kind, code, money(totals[kind][code], ch.scales[code]))
			}
		}
	}
}
