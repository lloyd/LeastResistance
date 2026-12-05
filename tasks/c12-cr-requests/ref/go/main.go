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

var reasons = []struct {
	kind error
	text string
}{
	{cronicle.ErrInvalid, "invalid"},
	{cronicle.ErrNotFound, "missing"},
	{cronicle.ErrBlocked, "blocked"},
	{cronicle.ErrConflict, "taken"},
}

func num(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func startOf(c *cronicle.Client, date, time string) (int64, error) {
	d, err := c.@@cr_parse_date(«date»)
	if err != nil {
		return 0, err
	}
	t, err := c.@@cr_parse_time(«time»)
	if err != nil {
		return 0, err
	}
	return c.@@cr_stamp(«d, t»)
}

func bookOrBump(c *cronicle.Client, f []string) (string, error) {
	res, length, who := f[1], num(f[4]), f[5]
	s, err := startOf(c, f[2], f[3])
	if err != nil {
		return "", err
	}
	stop := s + length
	id, err := c.@@cr_book(«res, s, stop, who»)
	if err == nil {
		return fmt.Sprintf("#%d", id), nil
	}
	if f[0] == "book" || !errors.Is(err, cronicle.ErrConflict) {
		return "", err
	}
	found, err := c.@@cr_first_fit(«res, s, length»)
	if errors.Is(err, cronicle.ErrNotFound) {
		return "taken", nil
	} else if err != nil {
		return "", err
	}
	if found/1000 != s/1000 {
		return "taken", nil
	}
	stop = found + length
	if id, err = c.@@cr_book(«res, found, stop, who»); err != nil {
		return "", err
	}
	t, err := c.@@cr_format_time(«found % 1000»)
	return fmt.Sprintf("#%d at %s", id, t), err
}

func request(c *cronicle.Client, f []string) (string, error) {
	switch f[0] {
	case "book", "bump":
		return bookOrBump(c, f)
	case "cancel":
		return "cancelled #" + f[1], c.@@cr_cancel(«num(f[1])»)
	case "move":
		s, err := startOf(c, f[2], f[3])
		if err != nil {
			return "", err
		}
		return "moved #" + f[1], c.@@cr_move(«num(f[1]), s»)
	case "shift":
		bk, err := c.@@cr_booking(«num(f[1])»)
		if err != nil {
			return "", err
		}
		d, err := c.@@cr_stamp_date(«bk.Start»)
		if err != nil {
			return "", err
		}
		day, err := c.@@cr_add_days(«d, num(f[2])»)
		if err != nil {
			return "", err
		}
		minute := bk.Start % 1000
		s, err := c.@@cr_stamp(«day, minute»)
		if err != nil {
			return "", err
		}
		if err := c.@@cr_move(«bk.ID, s»); err != nil {
			return "", err
		}
		text, err := c.@@cr_format_date(«day»)
		return fmt.Sprintf("moved #%d to %s", bk.ID, text), err
	case "show":
		bk, err := c.@@cr_booking(«num(f[1])»)
		if err != nil {
			return "", err
		}
		base := bk.Start - bk.Start%1000
		d, err := c.@@cr_stamp_date(«bk.Start»)
		if err != nil {
			return "", err
		}
		date, err := c.@@cr_format_date(«d»)
		if err != nil {
			return "", err
		}
		start, err := c.@@cr_format_time(«bk.Start - base»)
		if err != nil {
			return "", err
		}
		stop, err := c.@@cr_format_time(«bk.Stop - base»)
		return fmt.Sprintf("#%d %s %s %s-%s %s", bk.ID, bk.Resource, date, start, stop, bk.Who), err
	}
	return "", nil
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	c := cronicle.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		text, err := request(c, f)
		if err != nil {
			text = ""
			for _, r := range reasons {
				if errors.Is(err, r.kind) {
					text = r.text
				}
			}
			if text == "" {
				panic(err)
			}
		}
		if text != "" {
			fmt.Fprintln(w, text)
		}
	}
}
