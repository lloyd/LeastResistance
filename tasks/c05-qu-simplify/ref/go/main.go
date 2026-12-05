package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"sort"
	"strings"

	"lr/quant"
)

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(string(data), "\n")
	lines = lines[:len(lines)-1]
	client := quant.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	dimOf := map[string]string{}
	factor := map[string]quant.Factor{}
	ranked := map[string][]string{}

	for _, line := range lines {
		q, err := client.@@qu_parse(«line»)
		switch {
		case errors.Is(err, quant.ErrInvalid):
			fmt.Fprintln(w, "invalid")
			continue
		case errors.Is(err, quant.ErrNotFound):
			fmt.Fprintln(w, "unknown")
			continue
		case err != nil:
			panic(err)
		}
		d, ok := dimOf[q.Unit]
		if !ok {
			if d, err = client.@@qu_dimension_of(«q.Unit»); err != nil {
				panic(err)
			}
			dimOf[q.Unit] = d
		}
		if _, ok := ranked[d]; !ok {
			names, err := client.@@qu_units(«d»)
			if err != nil {
				panic(err)
			}
			for _, n := range names {
				if _, ok := factor[n]; !ok {
					f, err := client.@@qu_factor(«n»)
					if err != nil {
						panic(err)
					}
					factor[n] = f
				}
			}
			sort.SliceStable(names, func(i, j int) bool {
				a, b := factor[names[i]], factor[names[j]]
				if a.Num*b.Den != b.Num*a.Den {
					return a.Num*b.Den > b.Num*a.Den
				}
				return names[i] < names[j]
			})
			ranked[d] = names
		}
		for _, cand := range ranked[d] {
			r, err := client.@@qu_convert(«q, cand, "exact"»)
			if errors.Is(err, quant.ErrInexact) {
				continue
			}
			if err != nil {
				panic(err)
			}
			fmt.Fprintf(w, "%d %s\n", r.Amount, r.Unit)
			break
		}
	}
}
