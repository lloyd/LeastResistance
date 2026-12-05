package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/parcelpost"
)

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

func atoi(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func why(err error) string {
	switch {
	case errors.Is(err, parcelpost.ErrBadAddress):
		return "bad route"
	case errors.Is(err, parcelpost.ErrUnavailable):
		return "carrier down"
	case errors.Is(err, parcelpost.ErrInsufficient):
		return "insufficient funds"
	}
	return "no service"
}

func order(client *parcelpost.Client, account string, keys map[string]string, f []string) string {
	from, ok1 := keys[f[0]]
	to, ok2 := keys[f[1]]
	if !ok1 || !ok2 {
		return "unknown address"
	}
	weight, length, width, height := atoi(f[2]), atoi(f[3]), atoi(f[4]), atoi(f[5])
	carrier, service := f[6], f[7]
	p, err := client.@@pp_create_parcel(«account, weight, length, width, height»)
	if errors.Is(err, parcelpost.ErrInvalid) {
		return "invalid parcel"
	}
	if err != nil {
		panic(err)
	}
	var label string
	err = client.@@pp_set_route(«p, from, to»)
	if err == nil {
		var q string
		q, err = client.@@pp_get_quote(«p, carrier, service»)
		if err == nil {
			label, err = client.@@pp_buy_label(«q»)
		}
	}
	if err != nil {
		if e := client.@@pp_cancel_parcel(«p»); e != nil {
			panic(e)
		}
		return why(err)
	}
	return fmt.Sprintf("%s %s %d", p, must(client.@@pp_label_tracking(«label»)), must(client.@@pp_label_price(«label»)))
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	var lines [][]string
	for _, l := range strings.Split(string(data), "\n") {
		if f := strings.Fields(l); len(f) > 0 {
			lines = append(lines, f)
		}
	}
	account := lines[0][1]
	client := parcelpost.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	status, err := client.@@pp_account_status(«account»)
	if errors.Is(err, parcelpost.ErrNotFound) {
		if err := client.@@pp_open_account(«account»); err != nil {
			panic(err)
		}
		fmt.Fprintf(w, "opened %s\n", account)
	} else if err != nil {
		panic(err)
	} else if status == "closed" {
		fmt.Fprintf(w, "%s closed\n", account)
		return
	}
	keys := map[string]string{}
	orders := 0
	for _, f := range lines[1:] {
		switch f[0] {
		case "deposit":
			balance, err := client.@@pp_deposit(«account, atoi(f[1])»)
			if errors.Is(err, parcelpost.ErrInvalid) {
				fmt.Fprintln(w, "invalid amount")
			} else if err != nil {
				panic(err)
			} else {
				fmt.Fprintf(w, "balance %d\n", balance)
			}
		case "address":
			delete(keys, f[1])
			a, err := client.@@pp_add_address(«account, f[2], f[3], f[4]»)
			if errors.Is(err, parcelpost.ErrBadAddress) {
				fmt.Fprintf(w, "%s bad address\n", f[1])
			} else if err != nil {
				panic(err)
			} else {
				keys[f[1]] = a
				fmt.Fprintf(w, "%s %s\n", f[1], a)
			}
		case "order":
			orders++
			fmt.Fprintf(w, "order %d: %s\n", orders, order(client, account, keys, f[1:]))
		}
	}
	fmt.Fprintf(w, "balance %d\n", must(client.@@pp_balance(«account»)))
}
