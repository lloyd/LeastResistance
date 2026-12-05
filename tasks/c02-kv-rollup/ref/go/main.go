package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"sort"
	"strings"

	"lr/kvtape"
)

type total struct {
	sum   int64
	count int
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
	client := kvtape.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	var tapes []string
	for _, name := range strings.Fields(lines[0])[1:] {
		err := client.@@open(«name»)
		switch {
		case err == nil:
			tapes = append(tapes, name)
		case errors.Is(err, kvtape.ErrNotFound):
			fmt.Fprintf(w, "%s missing\n", name)
		case errors.Is(err, kvtape.ErrInvalid):
			fmt.Fprintf(w, "%s invalid\n", name)
		default:
			panic(err)
		}
	}

	for _, line := range lines[1:] {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		prefix := ""
		if len(f) > 1 {
			prefix = f[1]
		}
		totals := map[string]*total{}
		for _, tape := range tapes {
			after := ""
			for {
				page, err := client.@@scan(«tape, prefix, after, 100»)
				if err != nil {
					panic(err)
				}
				for _, e := range page {
					t, ok := totals[e.Key]
					if !ok {
						t = &total{}
						totals[e.Key] = t
					}
					t.sum += e.Value
					t.count++
				}
				if len(page) < 100 {
					break
				}
				after = page[len(page)-1].Key
			}
		}
		keys := make([]string, 0, len(totals))
		for k := range totals {
			keys = append(keys, k)
		}
		sort.Strings(keys)
		var grand int64
		for _, k := range keys {
			fmt.Fprintf(w, "%s %d %d\n", k, totals[k].sum, totals[k].count)
			grand += totals[k].sum
		}
		fmt.Fprintf(w, "matched %d total %d\n", len(keys), grand)
	}
}
