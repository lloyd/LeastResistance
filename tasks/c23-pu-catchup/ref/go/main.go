package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/pulse"
)

type tally struct {
	sub                      int64
	floor                    int64
	handled, rejected, total int64
	top                      int64
	any                      bool
}

func (t *tally) handle(ev pulse.Event) bool {
	if ev.Value < t.floor {
		t.rejected++
		return false
	}
	t.handled++
	t.total += ev.Value
	t.top = ev.ID
	t.any = true
	return true
}

func num(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
	client := pulse.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	var attached []*tally
	for _, line := range lines[:len(lines)-1] {
		f := strings.Fields(line)
		t := &tally{sub: num(f[0]), floor: num(f[1])}
		n, err := client.@@pu_attach(«t.sub, t.handle»)
		switch {
		case errors.Is(err, pulse.ErrNotFound):
			fmt.Fprintf(w, "%d missing\n", t.sub)
		case errors.Is(err, pulse.ErrConflict):
			fmt.Fprintf(w, "%d busy\n", t.sub)
		case err != nil:
			panic(err)
		default:
			attached = append(attached, t)
			fmt.Fprintf(w, "%d attached %d\n", t.sub, n)
		}
	}
	until := num(strings.Fields(lines[len(lines)-1])[1])
	n, err := client.@@pu_advance_to(«until»)
	switch {
	case errors.Is(err, pulse.ErrInvalid):
		fmt.Fprintf(w, "cannot advance to %d\n", until)
	case err != nil:
		panic(err)
	default:
		fmt.Fprintf(w, "clock %d emitted %d\n", until, n)
	}
	for _, t := range attached {
		acked := int64(0)
		if t.any {
			if acked, err = client.@@pu_ack(«t.sub, t.top»); err != nil {
				panic(err)
			}
		}
		fmt.Fprintf(w, "%d handled %d rejected %d sum %d acked %d\n", t.sub, t.handled, t.rejected, t.total, acked)
		if err := client.@@pu_detach(«t.sub»); err != nil {
			panic(err)
		}
	}
}
