package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strings"

	"lr/ledger"
)

func money(v, scale int64) string {
	if scale == 0 {
		return fmt.Sprint(v)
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

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := ledger.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	scales := map[string]int64{}
	dates := map[int64]string{}

	for _, name := range strings.Fields(string(data)) {
		code, err := client.@@lg_account_currency(«name»)
		switch {
		case errors.Is(err, ledger.ErrInvalid):
			fmt.Fprintf(w, "%s: invalid\n", name)
			continue
		case errors.Is(err, ledger.ErrNotFound):
			fmt.Fprintf(w, "%s: not found\n", name)
			continue
		case err != nil:
			panic(err)
		}
		scale, ok := scales[code]
		if !ok {
			if scale, err = client.@@lg_currency_scale(«code»); err != nil {
				panic(err)
			}
			scales[code] = scale
		}
		fmt.Fprintf(w, "%s %s\n", name, code)
		after, total, n := int64(0), int64(0), 0
		for {
			page, err := client.@@lg_register(«name, after, 100»)
			if err != nil {
				panic(err)
			}
			for _, h := range page {
				if _, ok := dates[h.Seq]; !ok {
					d, err := client.@@lg_entry_date(«h.Seq»)
					if err != nil {
						panic(err)
					}
					dates[h.Seq] = fmt.Sprintf("%04d-%02d-%02d", d/10000, d/100%100, d%100)
				}
				total += h.Amount
				n++
				fmt.Fprintf(w, "%d %s %s %s\n", h.Seq, dates[h.Seq], money(h.Amount, scale), money(total, scale))
			}
			if len(page) < 100 {
				break
			}
			after = page[len(page)-1].Seq
		}
		fmt.Fprintf(w, "lines %d balance %s\n", n, money(total, scale))
	}
}
