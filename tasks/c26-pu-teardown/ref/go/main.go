package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"math"
	"os"
	"strings"

	"lr/pulse"
)

const tries = 3

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

type cleaner struct {
	client *pulse.Client
}

func (c cleaner) visit(name string, kids []string, seen map[string]bool, order []string) []string {
	seen[name] = true
	for _, child := range kids {
		if !seen[child] {
			order = c.visit(child, must(c.client.@@pu_children(«child»)), seen, order)
		}
	}
	return append(order, name)
}

func (c cleaner) clean(sub int64) string {
	skipped := must(c.client.@@pu_skip_backlog(«sub»))
	failed := 0
	handler := func(ev pulse.Event) bool {
		if ev.Value >= 0 {
			return true
		}
		failed++
		return false
	}
	must(c.client.@@pu_attach(«sub, handler»))
	var moved int64
	var err error
	for k := 0; k < tries; k++ {
		if moved, err = c.client.@@pu_redrive(«sub»); !errors.Is(err, pulse.ErrRetryable) {
			break
		}
	}
	if err != nil && !errors.Is(err, pulse.ErrRetryable) {
		panic(err)
	}
	purged := int64(0)
	if err != nil || failed > 0 {
		purged = must(c.client.@@pu_purge(«sub»))
	}
	acked := must(c.client.@@pu_ack(«sub, math.MaxInt64»))
	if err := c.client.@@pu_unsubscribe(«sub»); err != nil {
		panic(err)
	}
	how := fmt.Sprintf("redriven %d", moved)
	if err != nil {
		how = "stalled"
	}
	return fmt.Sprintf("  sub %d skipped %d %s purged %d acked %d", sub, skipped, how, purged, acked)
}

func main() {
	client := pulse.Connect()
	c := cleaner{client}
	on := map[string][]int64{}
	for _, sub := range must(client.@@pu_subscriptions()) {
		target := must(client.@@pu_target(«sub»))
		on[target] = append(on[target], sub)
	}
	data, _ := io.ReadAll(os.Stdin)
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range strings.Split(string(data), "\n") {
		name := strings.TrimSpace(line)
		if name == "" {
			continue
		}
		kids, err := client.@@pu_children(«name»)
		switch {
		case errors.Is(err, pulse.ErrNotFound):
			fmt.Fprintf(w, "%s missing\n", name)
			continue
		case errors.Is(err, pulse.ErrInvalid):
			fmt.Fprintf(w, "%s invalid\n", name)
			continue
		case err != nil:
			panic(err)
		}
		fmt.Fprintf(w, "teardown %s\n", name)
		for _, stream := range c.visit(name, kids, map[string]bool{}, nil) {
			for _, sub := range on[stream] {
				fmt.Fprintln(w, c.clean(sub))
			}
			if err := client.@@pu_drop_stream(«stream»); err != nil {
				panic(err)
			}
			fmt.Fprintf(w, "  dropped %s\n", stream)
		}
	}
}
