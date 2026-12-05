package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"sort"
	"strings"

	"lr/parcelpost"
)

type quote struct {
	price            int64
	carrier, service string
}

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := parcelpost.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	var offers [][2]string
	for _, carrier := range must(client.@@pp_list_carriers()) {
		if must(client.@@pp_carrier_up(«carrier»)) {
			for _, service := range must(client.@@pp_list_services(«carrier»)) {
				offers = append(offers, [2]string{carrier, service})
			}
		}
	}

	for _, line := range strings.Split(string(data), "\n") {
		p := strings.TrimSpace(line)
		if p == "" {
			continue
		}
		status, err := client.@@pp_parcel_status(«p»)
		switch {
		case errors.Is(err, parcelpost.ErrInvalid):
			fmt.Fprintf(w, "%s invalid\n", p)
			continue
		case errors.Is(err, parcelpost.ErrNotFound):
			fmt.Fprintf(w, "%s unknown\n", p)
			continue
		case err != nil:
			panic(err)
		case status != "created":
			fmt.Fprintf(w, "%s %s\n", p, status)
			continue
		}
		var quotes []quote
		routed := true
		for _, o := range offers {
			q, err := client.@@pp_get_quote(«p, o[0], o[1]»)
			if errors.Is(err, parcelpost.ErrNotFound) {
				continue
			}
			if errors.Is(err, parcelpost.ErrConflict) {
				routed = false
				break
			}
			if err != nil {
				panic(err)
			}
			quotes = append(quotes, quote{must(client.@@pp_quote_price(«q»)), o[0], o[1]})
		}
		if !routed {
			fmt.Fprintf(w, "%s no route\n", p)
			continue
		}
		sort.Slice(quotes, func(i, j int) bool {
			a, b := quotes[i], quotes[j]
			if a.price != b.price {
				return a.price < b.price
			}
			if a.carrier != b.carrier {
				return a.carrier < b.carrier
			}
			return a.service < b.service
		})
		fmt.Fprintf(w, "%s %d quotes\n", p, len(quotes))
		for _, q := range quotes {
			fmt.Fprintf(w, "  %s %s %d\n", q.carrier, q.service, q.price)
		}
	}
}
