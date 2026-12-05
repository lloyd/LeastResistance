package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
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

func report(client *quant.Client, name, unit, mode string) (string, error) {
	var readings []quant.Quantity
	for {
		page, err := client.@@qu_readings(«name, int64(len(readings)), 100»)
		if err != nil {
			return "", err
		}
		readings = append(readings, page...)
		if len(page) < 100 {
			break
		}
	}
	if len(readings) == 0 {
		return name + ": n=0", nil
	}
	total, err := client.@@qu_convert(«readings[0], unit, mode»)
	if err != nil {
		return "", err
	}
	lo, hi := readings[0], readings[0]
	for _, r := range readings[1:] {
		v, err := client.@@qu_convert(«r, unit, mode»)
		if err != nil {
			return "", err
		}
		if total, err = client.@@qu_add(«total, v»); err != nil {
			return "", err
		}
		c, err := client.@@qu_compare(«r, lo»)
		if err != nil {
			return "", err
		}
		if c < 0 {
			lo = r
			continue
		}
		if c, err = client.@@qu_compare(«r, hi»); err != nil {
			return "", err
		}
		if c > 0 {
			hi = r
		}
	}
	return fmt.Sprintf("%s: n=%d sum=%d %s min=%d %s max=%d %s", name, len(readings), total.Amount, total.Unit,
		lo.Amount, lo.Unit, hi.Amount, hi.Unit), nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := quant.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range strings.Split(strings.TrimSuffix(string(data), "\n"), "\n") {
		f := strings.Split(line, " ")
		text, err := report(client, f[0], f[1], f[2])
		if err != nil {
			text = f[0] + ": " + kind(err)
		}
		fmt.Fprintln(w, text)
	}
}
