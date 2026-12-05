package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strings"

	"lr/cronicle"
)

const page = 20

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

func agenda(c *cronicle.Client, res, a, b string) []string {
	first, err := c.@@cr_parse_date(«a»)
	var last cronicle.Date
	if err == nil {
		last, err = c.@@cr_parse_date(«b»)
	}
	if errors.Is(err, cronicle.ErrInvalid) {
		return []string{"bad date"}
	} else if err != nil {
		panic(err)
	}
	since := must(c.@@cr_stamp(«first, 0»))
	till := must(c.@@cr_stamp(«last, 999»)) + 1
	if till < since {
		return []string{"bad range"}
	}
	var rows []cronicle.Booking
	at := since
	for {
		p, err := c.@@cr_bookings(«res, at, till, page»)
		if errors.Is(err, cronicle.ErrNotFound) || errors.Is(err, cronicle.ErrInvalid) {
			return []string{"no such resource"}
		} else if err != nil {
			panic(err)
		}
		rows = append(rows, p...)
		if len(p) < page {
			break
		}
		at = p[len(p)-1].Start + 1
	}
	out := []string{}
	for _, bk := range rows {
		day := must(c.@@cr_stamp_date(«bk.Start»))
		base := bk.Start - bk.Start%1000
		weekday := "fold"
		if wd, err := c.@@cr_weekday(«day»); err == nil {
			weekday = fmt.Sprintf("w%d", wd)
		} else if !errors.Is(err, cronicle.ErrOutside) {
			panic(err)
		}
		start := must(c.@@cr_format_time(«bk.Start - base»))
		stop := must(c.@@cr_format_time(«bk.Stop - base»))
		date := must(c.@@cr_format_date(«day»))
		out = append(out, fmt.Sprintf("%s %s %s-%s %s #%d", date, weekday, start, stop, bk.Who, bk.ID))
	}
	return append(out, fmt.Sprintf("total %d", len(rows)))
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
		for _, s := range agenda(c, f[0], f[1], f[2]) {
			fmt.Fprintln(w, s)
		}
	}
}
