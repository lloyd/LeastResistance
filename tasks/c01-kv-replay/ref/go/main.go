package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/kvtape"
)

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := strings.Split(strings.TrimRight(string(data), "\n"), "\n")
	tape := strings.Fields(lines[0])[1]
	client := kvtape.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	if err := client.@@open(«tape»); err != nil {
		if !errors.Is(err, kvtape.ErrNotFound) {
			panic(err)
		}
		if err := client.@@create(«tape»); err != nil {
			panic(err)
		}
		fmt.Fprintf(w, "created %s\n", tape)
	}

	for _, line := range lines[1:] {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		var text string
		var err error
		switch f[0] {
		case "set":
			v, _ := strconv.ParseInt(f[2], 10, 64)
			var off int64
			off, err = client.@@put(«tape, f[1], v»)
			text = strconv.FormatInt(off, 10)
		case "get":
			var v int64
			v, err = client.@@get(«tape, f[1]»)
			text = strconv.FormatInt(v, 10)
		case "del":
			var off int64
			off, err = client.@@remove(«tape, f[1]»)
			text = strconv.FormatInt(off, 10)
		case "has":
			var ok bool
			ok, err = client.@@contains(«tape, f[1]»)
			text = "no"
			if ok {
				text = "yes"
			}
		case "count":
			var n int64
			n, err = client.@@size(«tape»)
			text = strconv.FormatInt(n, 10)
		case "list":
			prefix := ""
			if len(f) > 1 {
				prefix = f[1]
			}
			var b strings.Builder
			after, n := "", 0
			for {
				var page []kvtape.Entry
				page, err = client.@@scan(«tape, prefix, after, 100»)
				if err != nil {
					break
				}
				for _, e := range page {
					fmt.Fprintf(&b, "%s %d\n", e.Key, e.Value)
				}
				n += len(page)
				if len(page) < 100 {
					break
				}
				after = page[len(page)-1].Key
			}
			fmt.Fprintf(&b, "listed %d", n)
			text = b.String()
		case "compact":
			var n int64
			n, err = client.@@compact(«tape»)
			text = fmt.Sprintf("dropped %d", n)
		default:
			continue
		}
		switch {
		case errors.Is(err, kvtape.ErrNotFound):
			text = "missing"
		case errors.Is(err, kvtape.ErrInvalid):
			text = "invalid"
		case err != nil:
			panic(err)
		}
		fmt.Fprintln(w, text)
	}
}
