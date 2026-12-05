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

const page = 20

func num(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

// failure maps the errors that end a whole command to the line it prints.
func failure(err error) []string {
	switch {
	case errors.Is(err, cronicle.ErrInvalid):
		return []string{"invalid"}
	case errors.Is(err, cronicle.ErrNotFound):
		return []string{"missing"}
	}
	panic(err)
}

func series(c *cronicle.Client, f []string) []string {
	res, count, length, who, rule := f[1], num(f[3]), num(f[5]), f[6], strings.Join(f[7:], " ")
	first, err := c.@@cr_parse_date(«f[2]»)
	if err != nil {
		return failure(err)
	}
	minute, err := c.@@cr_parse_time(«f[4]»)
	if err != nil {
		return failure(err)
	}
	dates, err := c.@@cr_occurrences(«rule, first, count»)
	if err != nil {
		return failure(err)
	}
	var out []string
	booked := 0
	for _, d := range dates {
		s, err := c.@@cr_stamp(«d, minute»)
		if err != nil {
			return failure(err)
		}
		stop := s + length
		id, err := c.@@cr_book(«res, s, stop, who»)
		var note string
		switch {
		case err == nil:
			note = fmt.Sprintf("#%d", id)
			booked++
		case errors.Is(err, cronicle.ErrBlocked):
			note = "closed"
		case errors.Is(err, cronicle.ErrConflict):
			note = "taken"
		default:
			return failure(err)
		}
		text, err := c.@@cr_format_date(«d»)
		if err != nil {
			panic(err)
		}
		out = append(out, text+" "+note)
	}
	return append(out, fmt.Sprintf("booked %d of %d", booked, len(dates)))
}

func clear(c *cronicle.Client, res, who, a, b string) []string {
	from, err := c.@@cr_parse_date(«a»)
	if err != nil {
		return failure(err)
	}
	to, err := c.@@cr_parse_date(«b»)
	if err != nil {
		return failure(err)
	}
	at, err := c.@@cr_stamp(«from, 0»)
	if err != nil {
		return failure(err)
	}
	till, err := c.@@cr_stamp(«to, 999»)
	if err != nil {
		return failure(err)
	}
	till++
	n := 0
	for {
		rows, err := c.@@cr_bookings(«res, at, till, page»)
		if err != nil {
			return failure(err)
		}
		for _, bk := range rows {
			if bk.Who == who {
				if err := c.@@cr_cancel(«bk.ID»); err != nil {
					return failure(err)
				}
				n++
			}
		}
		if len(rows) < page {
			break
		}
		at = rows[len(rows)-1].Start + 1
	}
	return []string{fmt.Sprintf("cleared %d", n)}
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	c := cronicle.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		var out []string
		if len(f) >= 8 && f[0] == "series" {
			out = series(c, f)
		} else if len(f) == 5 && f[0] == "clear" {
			out = clear(c, f[1], f[2], f[3], f[4])
		}
		for _, l := range out {
			fmt.Fprintln(w, l)
		}
	}
}
