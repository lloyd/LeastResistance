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

const attempts = 3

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

func archive(client *quant.Client, series, unit, reg string) (string, error) {
	q, err := client.@@qu_load(«reg»)
	if err != nil {
		return "", err
	}
	v, err := client.@@qu_convert(«q, unit, "nearest"»)
	if err != nil {
		return "", err
	}
	index, err := client.@@qu_record(«series, v»)
	if err != nil {
		return "", err
	}
	for attempt := 1; ; attempt++ {
		err = client.@@qu_clear(«reg»)
		if err == nil {
			return fmt.Sprintf("%s: archived as %s[%d] = %d %s", reg, series, index, v.Amount, v.Unit), nil
		}
		if !errors.Is(err, quant.ErrBusy) || attempt == attempts {
			break
		}
	}
	if terr := client.@@qu_truncate(«series, index»); terr != nil {
		panic(terr)
	}
	return "", err
}

func matching(client *quant.Client, prefix string) []string {
	names := []string{}
	after := ""
	for {
		page, err := client.@@qu_registers(«prefix, after, 100»)
		if err != nil {
			panic(err)
		}
		names = append(names, page...)
		if len(page) < 100 {
			return names
		}
		after = page[len(page)-1]
	}
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimSuffix(string(data), "\n"), "\n")
	head := strings.Split(lines[0], " ")
	series, unit := head[1], head[2]
	client := quant.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	if _, err := client.@@qu_dimension_of(«unit»); err != nil {
		fmt.Fprintf(w, "%s: %s\n", unit, kind(err))
		return
	}
	for _, line := range lines[1:] {
		names := []string{line}
		if prefix, ok := strings.CutSuffix(line, "*"); ok {
			names = matching(client, prefix)
			if len(names) == 0 {
				fmt.Fprintf(w, "%s: none\n", line)
			}
		}
		for _, reg := range names {
			text, err := archive(client, series, unit, reg)
			if err != nil {
				text = reg + ": " + kind(err)
			}
			fmt.Fprintln(w, text)
		}
	}
	n, err := client.@@qu_series_length(«series»)
	if err != nil && !errors.Is(err, quant.ErrNotFound) {
		panic(err)
	}
	fmt.Fprintf(w, "%s: %d readings\n", series, n)
}
