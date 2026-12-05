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

type step struct {
	withdrew bool
	reg      string
	q        quant.Quantity
}

// apply runs one batch; on failure it rolls the batch back and returns the move number and the error.
func apply(client *quant.Client, line string) (int, error) {
	var done []step
	for k, mv := range strings.Split(line, "; ") {
		f := strings.Split(mv, " ")
		amount, _ := strconv.ParseInt(f[2], 10, 64)
		q := quant.Quantity{Amount: amount, Unit: f[3]}
		_, err := client.@@qu_withdraw(«f[0], q»)
		if err == nil {
			done = append(done, step{true, f[0], q})
			if _, err = client.@@qu_deposit(«f[1], q»); err == nil {
				done = append(done, step{false, f[1], q})
			}
		}
		if err == nil {
			continue
		}
		for i := len(done) - 1; i >= 0; i-- {
			s := done[i]
			var undoErr error
			if s.withdrew {
				_, undoErr = client.@@qu_deposit(«s.reg, s.q»)
			} else {
				_, undoErr = client.@@qu_withdraw(«s.reg, s.q»)
			}
			if undoErr != nil {
				panic(undoErr)
			}
		}
		return k + 1, err
	}
	return 0, nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := quant.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for n, line := range strings.Split(strings.TrimSuffix(string(data), "\n"), "\n") {
		if k, err := apply(client, line); err != nil {
			fmt.Fprintf(w, "batch %d failed at move %d: %s\n", n+1, k, kind(err))
		} else {
			fmt.Fprintf(w, "batch %d ok\n", n+1)
		}
	}
	after := ""
	for {
		page, err := client.@@qu_registers(«"", after, 100»)
		if err != nil {
			panic(err)
		}
		for _, reg := range page {
			q, err := client.@@qu_load(«reg»)
			if err != nil {
				panic(err)
			}
			fmt.Fprintf(w, "%s = %d %s\n", reg, q.Amount, q.Unit)
		}
		if len(page) < 100 {
			break
		}
		after = page[len(page)-1]
	}
}
