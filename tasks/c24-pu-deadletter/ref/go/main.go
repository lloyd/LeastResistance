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

const page = 100

func num(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

func kindOf(err error) string {
	for _, k := range []error{pulse.ErrInvalid, pulse.ErrNotFound, pulse.ErrConflict, pulse.ErrRetryable} {
		if errors.Is(err, k) {
			return k.Error()
		}
	}
	panic(err)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	var stream string
	var ticks, rounds int64
	flaky := map[int64]int{}
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) < 2 {
			continue
		}
		switch f[0] {
		case "watch":
			stream = f[1]
		case "flaky":
			flaky[num(f[1])] = int(num(f[2]))
		case "run":
			ticks = num(f[1])
		case "rounds":
			rounds = num(f[1])
		}
	}
	client := pulse.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	tries := map[int64]int{}
	var handled, failed, top int64
	any := false
	handler := func(ev pulse.Event) bool {
		tries[ev.ID]++
		if tries[ev.ID] <= flaky[ev.Value] {
			failed++
			return false
		}
		handled++
		if !any || ev.ID > top {
			top, any = ev.ID, true
		}
		return true
	}

	sub, err := client.@@pu_subscribe(«stream, handler»)
	if err != nil {
		fmt.Fprintf(w, "error %s\n", kindOf(err))
		return
	}
	fmt.Fprintf(w, "watching %s as %d\n", stream, sub)
	emitted := must(client.@@pu_advance(«ticks»))
	fmt.Fprintf(w, "run emitted %d handled %d failed %d\n", emitted, handled, failed)
	left := failed
	for k := int64(1); k <= rounds && left > 0; k++ {
		moved := must(client.@@pu_redrive(«sub»))
		left -= moved
		fmt.Fprintf(w, "round %d moved %d left %d\n", k, moved, left)
	}
	if left > 0 {
		after := int64(0)
		for {
			got := must(client.@@pu_dead_letters(«sub, after, page»))
			for _, e := range got {
				fmt.Fprintf(w, "dead %d %d %d\n", e.ID, e.Tick, e.Value)
			}
			if len(got) < page {
				break
			}
			after = got[len(got)-1].ID
		}
		fmt.Fprintf(w, "purged %d\n", must(client.@@pu_purge(«sub»)))
	}
	acked := int64(0)
	if any {
		acked = must(client.@@pu_ack(«sub, top»))
	}
	fmt.Fprintf(w, "acked %d\n", acked)
	if err := client.@@pu_unsubscribe(«sub»); err != nil {
		panic(err)
	}
	fmt.Fprintf(w, "closed %d\n", sub)
}
