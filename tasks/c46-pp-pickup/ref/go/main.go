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

var kinds = []struct {
	err  error
	name string
}{
	{parcelpost.ErrInvalid, "invalid"}, {parcelpost.ErrNotFound, "not_found"}, {parcelpost.ErrConflict, "conflict"},
	{parcelpost.ErrDenied, "denied"}, {parcelpost.ErrBadAddress, "bad_address"},
	{parcelpost.ErrUnavailable, "unavailable"}, {parcelpost.ErrExpired, "expired"},
	{parcelpost.ErrInsufficient, "insufficient"}, {parcelpost.ErrRetryable, "retryable"},
	{parcelpost.ErrIllegal, "illegal"},
}

func kind(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k.err) {
			return k.name
		}
	}
	panic(err)
}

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

// retry calls fn again after up to two retryable failures and returns the last call's error.
func retry[T any](fn func() (T, error)) (T, error) {
	v, err := fn()
	for i := 1; i < 3 && errors.Is(err, parcelpost.ErrRetryable); i++ {
		v, err = fn()
	}
	return v, err
}

func buy(client *parcelpost.Client, p, carrier, service string) (string, error) {
	q, err := client.@@pp_get_quote(«p, carrier, service»)
	if err != nil {
		return "", err
	}
	failures := 0
	for {
		label, err := client.@@pp_buy_label(«q»)
		switch {
		case err == nil:
			return label, nil
		case errors.Is(err, parcelpost.ErrRetryable):
			failures++
			if failures == 3 {
				return "", err
			}
		case errors.Is(err, parcelpost.ErrExpired):
			if q, err = client.@@pp_get_quote(«p, carrier, service»); err != nil {
				return "", err
			}
		default:
			return "", err
		}
	}
}

func shipment(w io.Writer, client *parcelpost.Client, n int, account, origin string, day int64, items [][]string) {
	var parcels, labels []string
	for k, it := range items {
		err := func() error {
			p, err := client.@@pp_create_parcel(«account, atoi(it[1]), atoi(it[2]), atoi(it[3]), atoi(it[4])»)
			if err != nil {
				return err
			}
			parcels = append(parcels, p)
			if err := client.@@pp_set_route(«p, origin, it[0]»); err != nil {
				return err
			}
			label, err := buy(client, p, it[5], it[6])
			if err != nil {
				return err
			}
			labels = append(labels, label)
			return nil
		}()
		if err == nil {
			continue
		}
		fmt.Fprintf(w, "shipment %d failed at parcel %d: %s\n", n, k+1, kind(err))
		stuck := map[string]bool{}
		for i, label := range labels {
			_, err := retry(func() (int64, error) { return client.@@pp_void_label(«label») })
			if errors.Is(err, parcelpost.ErrRetryable) {
				fmt.Fprintf(w, "  stuck %s\n", label)
				stuck[parcels[i]] = true
			} else if err != nil {
				panic(err)
			}
		}
		for _, p := range parcels {
			if !stuck[p] {
				if err := client.@@pp_cancel_parcel(«p»); err != nil {
					panic(err)
				}
			}
		}
		return
	}
	pickup, err := client.@@pp_create_pickup(«account, origin, day»)
	if err != nil {
		fmt.Fprintf(w, "shipment %d not picked up: %s\n", n, kind(err))
	} else {
		for _, p := range parcels {
			if err := client.@@pp_pickup_add(«pickup, p»); err != nil {
				panic(err)
			}
		}
		accepted, err := retry(func() (int64, error) { return client.@@pp_complete_pickup(«pickup») })
		switch {
		case err == nil:
			fmt.Fprintf(w, "shipment %d picked up %s %d\n", n, pickup, accepted)
		case errors.Is(err, parcelpost.ErrRetryable):
			if err := client.@@pp_cancel_pickup(«pickup»); err != nil {
				panic(err)
			}
			fmt.Fprintf(w, "shipment %d not picked up: retryable\n", n)
		default:
			panic(err)
		}
	}
	for i, p := range parcels {
		fmt.Fprintf(w, "  %s %s %d\n", p, must(client.@@pp_label_tracking(«labels[i]»)), must(client.@@pp_label_price(«labels[i]»)))
	}
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	var lines [][]string
	for _, l := range strings.Split(string(data), "\n") {
		if f := strings.Fields(l); len(f) > 0 {
			lines = append(lines, f)
		}
	}
	client := parcelpost.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for i, n := 0, 1; i < len(lines); n++ {
		head := lines[i]
		i++
		var items [][]string
		for lines[i][0] != "end" {
			items = append(items, lines[i])
			i++
		}
		i++
		shipment(w, client, n, head[1], head[2], atoi(head[3]), items)
	}
}
