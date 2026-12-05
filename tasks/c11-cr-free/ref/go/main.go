package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/cronicle"
)

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

func answer(c *cronicle.Client, res, text string, length int64) string {
	date, err := c.@@cr_parse_date(«text»)
	if errors.Is(err, cronicle.ErrInvalid) {
		return "bad date"
	} else if err != nil {
		panic(err)
	}
	windows, err := c.@@cr_free_windows(«res, date»)
	switch {
	case errors.Is(err, cronicle.ErrNotFound), errors.Is(err, cronicle.ErrInvalid):
		return "no such resource"
	case errors.Is(err, cronicle.ErrBlocked):
		name, herr := c.@@cr_holiday(«date»)
		if errors.Is(herr, cronicle.ErrNotFound) {
			return "closed: rest"
		} else if herr != nil {
			panic(herr)
		}
		return "closed: " + name
	case err != nil:
		panic(err)
	}
	spans := []string{}
	for _, w := range windows {
		if w.Stop-w.Start >= length {
			base := w.Start - w.Start%1000
			a := must(c.@@cr_format_time(«w.Start - base»))
			b := must(c.@@cr_format_time(«w.Stop - base»))
			spans = append(spans, a+"-"+b)
		}
	}
	if len(spans) > 0 {
		return "free: " + strings.Join(spans, " ")
	}
	next := must(c.@@cr_add_days(«date, 1»))
	start := must(c.@@cr_stamp(«next, 0»))
	found, err := c.@@cr_first_fit(«res, start, length»)
	if errors.Is(err, cronicle.ErrNotFound) {
		return "full; next: none"
	} else if err != nil {
		panic(err)
	}
	return "full; next: " + must(c.@@cr_format_stamp(«found»))
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	c := cronicle.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) != 3 {
			continue
		}
		length, _ := strconv.ParseInt(f[2], 10, 64)
		fmt.Fprintln(w, answer(c, f[0], f[1], length))
	}
}
