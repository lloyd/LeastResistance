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

func buy(client *parcelpost.Client, p, service string, carriers []string) string {
	for _, carrier := range carriers {
		q, err := client.@@pp_get_quote(«p, carrier, service»)
		switch {
		case errors.Is(err, parcelpost.ErrUnavailable), errors.Is(err, parcelpost.ErrNotFound),
			errors.Is(err, parcelpost.ErrInvalid):
			continue
		case errors.Is(err, parcelpost.ErrConflict):
			return "not ready"
		case err != nil:
			panic(err)
		}
		for failures := 0; failures < 3; {
			label, err := client.@@pp_buy_label(«q»)
			switch {
			case err == nil:
				return fmt.Sprintf("%s %d", must(client.@@pp_label_tracking(«label»)), must(client.@@pp_label_price(«label»)))
			case errors.Is(err, parcelpost.ErrRetryable):
				failures++
			case errors.Is(err, parcelpost.ErrExpired):
				q = must(client.@@pp_get_quote(«p, carrier, service»))
			case errors.Is(err, parcelpost.ErrInsufficient):
				return "insufficient funds"
			default:
				panic(err)
			}
		}
	}
	return "failed"
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := parcelpost.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range strings.Split(string(data), "\n") {
		if f := strings.Fields(line); len(f) > 0 {
			fmt.Fprintf(w, "%s %s\n", f[0], buy(client, f[0], f[1], f[2:]))
		}
	}
}
