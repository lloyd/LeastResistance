package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/quant"
)

var kinds = []struct {
	err  error
	name string
}{
	{quant.ErrInvalid, "invalid"}, {quant.ErrNotFound, "not_found"}, {quant.ErrConflict, "conflict"},
	{quant.ErrDenied, "denied"}, {quant.ErrBusy, "busy"}, {quant.ErrMismatch, "mismatch"},
	{quant.ErrInexact, "inexact"}, {quant.ErrInsufficient, "insufficient"}, {quant.ErrOverflow, "overflow"},
	{quant.ErrFull, "full"},
}

func kind(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k.err) {
			return k.name
		}
	}
	panic(err)
}

func fmtQ(q quant.Quantity) string {
	return fmt.Sprintf("%d %s", q.Amount, q.Unit)
}

func atoi(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func total(client *quant.Client, unit string) (string, error) {
	acc, err := client.@@qu_make(«0, unit»)
	if err != nil {
		return "", err
	}
	n, after := 0, ""
	for {
		page, err := client.@@qu_registers(«"", after, 100»)
		if err != nil {
			return "", err
		}
		for _, reg := range page {
			q, err := client.@@qu_load(«reg»)
			if err != nil {
				return "", err
			}
			v, err := client.@@qu_convert(«q, unit, "nearest"»)
			if errors.Is(err, quant.ErrMismatch) {
				continue
			}
			if err != nil {
				return "", err
			}
			if acc, err = client.@@qu_add(«acc, v»); err != nil {
				return "", err
			}
			n++
		}
		if len(page) < 100 {
			break
		}
		after = page[len(page)-1]
	}
	return fmt.Sprintf("total %s over %d registers", fmtQ(acc), n), nil
}

func dims(client *quant.Client) (string, error) {
	ds, err := client.@@qu_dimensions()
	if err != nil {
		return "", err
	}
	lines := []string{}
	for _, d := range ds {
		base, err := client.@@qu_base_unit(«d»)
		if err != nil {
			return "", err
		}
		units, err := client.@@qu_units(«d»)
		if err != nil {
			return "", err
		}
		lines = append(lines, fmt.Sprintf("%s %s %d", d, base, len(units)))
	}
	return strings.Join(lines, "\n"), nil
}

func run(client *quant.Client, f []string) (string, error) {
	a := ""
	if len(f) > 1 {
		a = f[1]
	}
	switch f[0] {
	case "set", "add", "sub":
		q, err := client.@@qu_parse(«f[2] + " " + f[3]»)
		if err != nil {
			return "", err
		}
		r := q
		switch f[0] {
		case "set":
			err = client.@@qu_store(«a, q»)
		case "sub":
			r, err = client.@@qu_withdraw(«a, q»)
		default:
			r, err = client.@@qu_deposit(«a, q»)
			if errors.Is(err, quant.ErrNotFound) {
				r, err = q, client.@@qu_store(«a, q»)
			}
		}
		if err != nil {
			return "", err
		}
		return a + " = " + fmtQ(r), nil
	case "in":
		r, err := client.@@qu_rebase(«a, f[2], f[3]»)
		if err != nil {
			return "", err
		}
		return a + " = " + fmtQ(r), nil
	case "scale":
		q, err := client.@@qu_load(«a»)
		if err != nil {
			return "", err
		}
		if q, err = client.@@qu_scale(«q, atoi(f[2]), atoi(f[3]), f[4]»); err != nil {
			return "", err
		}
		if err = client.@@qu_store(«a, q»); err != nil {
			return "", err
		}
		return a + " = " + fmtQ(q), nil
	case "drop":
		return a + " dropped", client.@@qu_clear(«a»)
	case "seal":
		return a + " sealed", client.@@qu_seal(«a»)
	case "unseal":
		return a + " unsealed", client.@@qu_unseal(«a»)
	case "unit":
		if err := client.@@qu_define_unit(«a, f[4], atoi(f[2]), atoi(f[3])»); err != nil {
			return "", err
		}
		fac, err := client.@@qu_factor(«a»)
		if err != nil {
			return "", err
		}
		dim, err := client.@@qu_dimension_of(«a»)
		if err != nil {
			return "", err
		}
		base, err := client.@@qu_base_unit(«dim»)
		if err != nil {
			return "", err
		}
		return fmt.Sprintf("%s = %d/%d %s", a, fac.Num, fac.Den, base), nil
	case "dim":
		return a + " base " + f[2], client.@@qu_define_dimension(«a, f[2]»)
	case "forget":
		return a + " forgotten", client.@@qu_remove_unit(«a»)
	case "total":
		return total(client, a)
	}
	return dims(client)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := quant.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range strings.Split(strings.TrimSuffix(string(data), "\n"), "\n") {
		text, err := run(client, strings.Split(line, " "))
		if err != nil {
			text = kind(err)
		}
		fmt.Fprintln(w, text)
	}
}
