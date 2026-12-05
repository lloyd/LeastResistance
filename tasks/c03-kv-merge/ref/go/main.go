package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strings"

	"lr/kvtape"
)

func readAll(client *kvtape.Client, tape, prefix string) ([]kvtape.Entry, error) {
	var rows []kvtape.Entry
	after := ""
	for {
		page, err := client.@@scan(«tape, prefix, after, 100»)
		if err != nil {
			return nil, err
		}
		rows = append(rows, page...)
		if len(page) < 100 {
			return rows, nil
		}
		after = page[len(page)-1].Key
	}
}

func merged(rule string, cur, src int64) int64 {
	switch rule {
	case "keep":
		return cur
	case "take":
		return src
	case "sum":
		return cur + src
	}
	return max(cur, src)
}

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

func job(client *kvtape.Client, f []string, w io.Writer) {
	cmd, src, dst, rule := f[0], f[1], f[2], f[3]
	prefix := ""
	if len(f) > 4 {
		prefix = f[4]
	}
	rows, err := readAll(client, src, prefix)
	switch {
	case errors.Is(err, kvtape.ErrNotFound):
		fmt.Fprintf(w, "%s missing\n", src)
		return
	case errors.Is(err, kvtape.ErrInvalid):
		fmt.Fprintf(w, "%s invalid\n", src)
		return
	case err != nil:
		panic(err)
	}
	have := map[string]int64{}
	got, err := readAll(client, dst, prefix)
	switch {
	case errors.Is(err, kvtape.ErrNotFound):
		if err := client.@@create(«dst»); err != nil {
			panic(err)
		}
		fmt.Fprintf(w, "created %s\n", dst)
	case errors.Is(err, kvtape.ErrInvalid):
		fmt.Fprintf(w, "%s invalid\n", dst)
		return
	case err != nil:
		panic(err)
	}
	for _, e := range got {
		have[e.Key] = e.Value
	}
	var added, updated, same int
	var taken []string
	for _, e := range rows {
		cur, ok := have[e.Key]
		switch {
		case !ok:
			must(client.@@put(«dst, e.Key, e.Value»))
			added++
		case merged(rule, cur, e.Value) == cur:
			same++
		default:
			_, err := client.@@put(«dst, e.Key, merged(rule, cur, e.Value)»)
			if errors.Is(err, kvtape.ErrInvalid) {
				continue
			} else if err != nil {
				panic(err)
			}
			updated++
		}
		taken = append(taken, e.Key)
	}
	var dropped int64
	if added+updated > 0 {
		dropped = must(client.@@compact(«dst»))
	}
	fmt.Fprintf(w, "%s %s %s added %d updated %d unchanged %d rejected %d dropped %d",
		cmd, src, dst, added, updated, same, len(rows)-len(taken), dropped)
	if cmd == "drain" {
		for _, k := range taken {
			must(client.@@remove(«src, k»))
		}
		var cleared int64
		if len(taken) > 0 {
			cleared = must(client.@@compact(«src»))
		}
		fmt.Fprintf(w, " cleared %d", cleared)
	}
	fmt.Fprintln(w)
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := kvtape.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range strings.Split(string(data), "\n") {
		if f := strings.Fields(line); len(f) > 0 {
			job(client, f, w)
		}
	}
}
