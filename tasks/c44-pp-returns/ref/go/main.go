package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strings"

	"lr/parcelpost"
)

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

func refund(client *parcelpost.Client, p string) string {
	label := must(client.@@pp_parcel_label(«p»))
	amount, err := client.@@pp_void_label(«label»)
	if errors.Is(err, parcelpost.ErrConflict) {
		return "in use"
	}
	if err != nil {
		panic(err)
	}
	return fmt.Sprint(amount)
}

func shipReturn(client *parcelpost.Client, p string) string {
	r, err := client.@@pp_create_return(«p»)
	if errors.Is(err, parcelpost.ErrConflict) {
		return "not returnable"
	}
	if err != nil {
		panic(err)
	}
	offer := must(client.@@pp_label_carrier(«must(client.@@pp_parcel_label(«p»))»))
	var label string
	q, err := client.@@pp_get_quote(«r, offer.First, offer.Second»)
	if err == nil {
		label, err = client.@@pp_buy_label(«q»)
	}
	if err != nil {
		var why string
		switch {
		case errors.Is(err, parcelpost.ErrUnavailable):
			why = "carrier down"
		case errors.Is(err, parcelpost.ErrNotFound):
			why = "no service"
		case errors.Is(err, parcelpost.ErrInsufficient):
			why = "insufficient funds"
		default:
			panic(err)
		}
		if err := client.@@pp_cancel_parcel(«r»); err != nil {
			panic(err)
		}
		return "failed " + why
	}
	return fmt.Sprintf("%s %s %d", r, must(client.@@pp_label_tracking(«label»)), must(client.@@pp_label_price(«label»)))
}

func statement(w io.Writer, client *parcelpost.Client, account string) {
	head := "statement " + account
	n, err := client.@@pp_ledger_size(«account»)
	switch {
	case errors.Is(err, parcelpost.ErrInvalid):
		fmt.Fprintln(w, head+" invalid")
		return
	case errors.Is(err, parcelpost.ErrNotFound):
		fmt.Fprintln(w, head+" unknown")
		return
	case err != nil:
		panic(err)
	}
	var entries []parcelpost.Entry
	if n > 0 {
		entries = must(client.@@pp_ledger(«account, max(0, n-5), 5»))
	}
	fmt.Fprintf(w, "%s %d\n", head, must(client.@@pp_balance(«account»)))
	for _, e := range entries {
		fmt.Fprintf(w, "  %d %s\n", e.Amount, e.Memo)
	}
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := parcelpost.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) < 2 {
			continue
		}
		if f[0] == "statement" {
			statement(w, client, f[1])
			continue
		}
		head := f[0] + " " + f[1]
		p, err := client.@@pp_find_tracking(«f[1]»)
		switch {
		case errors.Is(err, parcelpost.ErrInvalid):
			fmt.Fprintln(w, head+" invalid")
		case errors.Is(err, parcelpost.ErrNotFound):
			fmt.Fprintln(w, head+" unknown")
		case err != nil:
			panic(err)
		case f[0] == "refund":
			fmt.Fprintln(w, head+" "+refund(client, p))
		default:
			fmt.Fprintln(w, head+" "+shipReturn(client, p))
		}
	}
}
