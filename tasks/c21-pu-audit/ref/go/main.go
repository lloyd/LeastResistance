package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strings"

	"lr/pulse"
)

const page = 100

func countEvents(read func(after int64) ([]pulse.Event, error)) int {
	after, n := int64(0), 0
	for {
		got, err := read(after)
		if err != nil {
			panic(err)
		}
		n += len(got)
		if len(got) < page {
			return n
		}
		after = got[len(got)-1].ID
	}
}

func main() {
	client := pulse.Connect()
	subs, err := client.@@pu_subscriptions()
	if err != nil {
		panic(err)
	}
	on := map[string][]int64{}
	for _, sub := range subs {
		target, err := client.@@pu_target(«sub»)
		if err != nil {
			panic(err)
		}
		on[target] = append(on[target], sub)
	}

	seen := map[string][]string{}
	var names []string
	report := func(name string) []string {
		if lines, ok := seen[name]; ok {
			return lines
		}
		var lines []string
		kind, err := client.@@pu_kind(«name»)
		switch {
		case errors.Is(err, pulse.ErrNotFound):
			lines = []string{name + " missing"}
		case errors.Is(err, pulse.ErrInvalid):
			lines = []string{name + " invalid"}
		case err != nil:
			panic(err)
		default:
			head := name + " " + kind
			if kind != "source" {
				parents, err := client.@@pu_parents(«name»)
				if err != nil {
					panic(err)
				}
				head += " from " + strings.Join(parents, " ")
			}
			emitted, err := client.@@pu_emitted(«name»)
			if err != nil {
				panic(err)
			}
			lines = append(lines, fmt.Sprintf("%s emitted %d", head, emitted))
			if kind == "source" {
				start := int64(0)
				for {
					got, err := client.@@pu_scheduled(«name, start, page»)
					if err != nil {
						panic(err)
					}
					start += int64(len(got))
					if len(got) < page {
						break
					}
				}
				lines = append(lines, fmt.Sprintf("  scheduled %d", start))
			}
			for _, sub := range on[name] {
				p := countEvents(func(after int64) ([]pulse.Event, error) { return client.@@pu_pending(«sub, after, page») })
				d := countEvents(func(after int64) ([]pulse.Event, error) { return client.@@pu_dead_letters(«sub, after, page») })
				b := countEvents(func(after int64) ([]pulse.Event, error) { return client.@@pu_backlog(«sub, after, page») })
				lines = append(lines, fmt.Sprintf("  sub %d pending %d dead %d backlog %d", sub, p, d, b))
			}
		}
		seen[name] = lines
		return lines
	}

	data, _ := io.ReadAll(os.Stdin)
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range strings.Split(string(data), "\n") {
		q := strings.TrimSpace(line)
		var list []string
		switch {
		case q == "*":
			if names == nil {
				if names, err = client.@@pu_streams(); err != nil {
					panic(err)
				}
			}
			list = names
		case q != "":
			list = []string{q}
		}
		for _, name := range list {
			for _, l := range report(name) {
				fmt.Fprintln(w, l)
			}
		}
	}
}
