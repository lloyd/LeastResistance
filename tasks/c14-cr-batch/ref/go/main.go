package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"math"
	"os"
	"strconv"
	"strings"

	"lr/cronicle"
)

const attempts = 3

var reasons = []struct {
	kind error
	text string
}{
	{cronicle.ErrInvalid, "invalid"},
	{cronicle.ErrNotFound, "missing"},
	{cronicle.ErrBlocked, "blocked"},
	{cronicle.ErrConflict, "taken"},
	{cronicle.ErrRefused, "refused"},
}

// done records a finished step: old is the start a moved booking had, or -1 for a new booking.
type done struct {
	id, old int64
}

func num(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func write(op func() error, tries int) error {
	for k := 1; ; k++ {
		err := op()
		if !errors.Is(err, cronicle.ErrRefused) || k == tries {
			return err
		}
	}
}

func step(c *cronicle.Client, f []string, log *[]done) (string, error) {
	d, err := c.@@cr_parse_date(«f[2]»)
	if err != nil {
		return "", err
	}
	t, err := c.@@cr_parse_time(«f[3]»)
	if err != nil {
		return "", err
	}
	start, err := c.@@cr_stamp(«d, t»)
	if err != nil {
		return "", err
	}
	if f[0] == "book" {
		res, who := f[1], f[5]
		stop := start + num(f[4])
		var id int64
		err := write(func() error {
			var err error
			id, err = c.@@cr_book(«res, start, stop, who»)
			return err
		}, attempts)
		if err != nil {
			return "", err
		}
		*log = append(*log, done{id, -1})
		return fmt.Sprintf("#%d", id), nil
	}
	id := num(f[1])
	bk, err := c.@@cr_booking(«id»)
	if err != nil {
		return "", err
	}
	if err := write(func() error { return c.@@cr_move(«id, start») }, attempts); err != nil {
		return "", err
	}
	*log = append(*log, done{id, bk.Start})
	return fmt.Sprintf("~%d", id), nil
}

func undo(c *cronicle.Client, log []done) {
	for i := len(log) - 1; i >= 0; i-- {
		d := log[i]
		var err error
		if d.old < 0 {
			err = c.@@cr_cancel(«d.id»)
		} else {
			err = write(func() error { return c.@@cr_move(«d.id, d.old») }, math.MaxInt)
		}
		if err != nil {
			panic(err)
		}
	}
}

func batch(c *cronicle.Client, n int, steps [][]string) string {
	var log []done
	var words []string
	for k, f := range steps {
		word, err := step(c, f, &log)
		if err == nil {
			words = append(words, word)
			continue
		}
		for _, r := range reasons {
			if errors.Is(err, r.kind) {
				undo(c, log)
				return fmt.Sprintf("batch %d failed at step %d: %s", n, k+1, r.text)
			}
		}
		panic(err)
	}
	return fmt.Sprintf("batch %d ok: %s", n, strings.Join(words, " "))
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	c := cronicle.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	n := 0
	var steps [][]string
	open := false
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		switch {
		case len(f) == 1 && f[0] == "batch":
			steps, open = nil, true
		case len(f) == 1 && f[0] == "end" && open:
			n++
			fmt.Fprintln(w, batch(c, n, steps))
			open = false
		case open && len(f) > 0:
			steps = append(steps, f)
		}
	}
}
