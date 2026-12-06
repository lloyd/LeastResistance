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
	"lr/ledger"
	"lr/liftlog"
)

const (
	pageSize = 50
	batch    = 50
	bookings = 20
	tries    = 3
	income   = "income:camp"
)

var kinds = []struct {
	err  error
	name string
}{
	{ledger.ErrInvalid, "invalid"},
	{ledger.ErrNotFound, "not_found"},
	{ledger.ErrConflict, "conflict"},
	{ledger.ErrUnbalanced, "unbalanced"},
	{ledger.ErrClosed, "closed"},
	{ledger.ErrRetryable, "retryable"},
	{cronicle.ErrInvalid, "invalid"},
	{cronicle.ErrNotFound, "not_found"},
	{cronicle.ErrConflict, "conflict"},
	{cronicle.ErrBlocked, "blocked"},
	{cronicle.ErrOutside, "outside"},
	{cronicle.ErrRefused, "refused"},
	{liftlog.ErrInvalid, "invalid"},
	{liftlog.ErrNotFound, "not_found"},
	{liftlog.ErrConflict, "conflict"},
	{liftlog.ErrDenied, "denied"},
	{liftlog.ErrUnauthorized, "unauthorized"},
	{liftlog.ErrExpired, "expired"},
	{liftlog.ErrRateLimited, "rate_limited"},
	{liftlog.ErrRetryable, "retryable"},
	{liftlog.ErrFailed, "failed"},
}

func kind(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k.err) {
			return k.name
		}
	}
	panic(err)
}

func must[T any](v T, err error) T {
	if err != nil {
		panic(err)
	}
	return v
}

// session makes liftlog calls with a token, riding out the rate limit and expired tokens.
type session struct {
	client           *liftlog.Client
	handle, password string
	token            string
}

func call[T any](s *session, fn func(token string) (T, error)) (T, error) {
	for {
		v, err := fn(s.token)
		switch {
		case errors.Is(err, liftlog.ErrRateLimited):
			ticks, err := call(s, func(token string) (int64, error) { return s.client.@@ll_retry_after(«token») })
			if err != nil {
				return v, err
			}
			if ticks > 0 {
				if _, err := call(s, func(token string) (bool, error) { return true, s.client.@@ll_wait(«token, ticks») }); err != nil {
					return v, err
				}
			}
		case errors.Is(err, liftlog.ErrExpired):
			if s.token, err = s.client.@@ll_login(«s.handle, s.password»); err != nil {
				return v, err
			}
		default:
			return v, err
		}
	}
}

// every reads every item of a paged list.
func every[T any](s *session, read func(token, cursor string) (liftlog.Page[T], error)) []T {
	var items []T
	cursor := ""
	for {
		p := must(call(s, func(token string) (liftlog.Page[T], error) { return read(token, cursor) }))
		items = append(items, p.Items...)
		if p.Next == "" {
			return items
		}
		cursor = p.Next
	}
}

type track struct {
	resource      string
	sessions, fee int64
	read          bool
	held          []cronicle.Booking
	failure       error
}

// session of an athlete: a booking's id and start.
type slot struct{ id, start int64 }

type camp struct {
	site                   *liftlog.Client
	cal                    *cronicle.Client
	books                  *ledger.Client
	s                      *session
	cfg                    map[string][]string
	name, currency         string
	date, days, length     int64
	threshold              int64
	exercise, first        int64
	tracks                 map[string]*track
	attendees              []liftlog.Athlete
	billed, booked, total  int64
}

func number(text string) int64 {
	n, _ := strconv.ParseInt(text, 10, 64)
	return n
}

func newCamp(cfg map[string][]string) *camp {
	c := &camp{site: liftlog.Connect(), cal: cronicle.Connect(), books: ledger.Connect(), cfg: cfg,
		name: cfg["camp"][0], date: number(cfg["camp"][1]), currency: cfg["camp"][2], days: number(cfg["days"][0]),
		length: number(cfg["length"][0]), threshold: number(cfg["cutoff"][1]), tracks: map[string]*track{}}
	for _, level := range []string{"heavy", "light"} {
		t := cfg[level]
		c.tracks[level] = &track{resource: t[0], sessions: number(t[1]), fee: number(t[2])}
	}
	return c
}

// setup logs in and resolves the club, the lift and the first day; it
// returns the line to print when one of them fails, else "".
func (c *camp) setup() string {
	token, err := c.site.@@ll_login(«c.cfg["coach"][0], c.cfg["coach"][1]»)
	if err != nil {
		return "coach: " + kind(err)
	}
	c.s = &session{client: c.site, handle: c.cfg["coach"][0], password: c.cfg["coach"][1], token: token}
	site := c.site
	me := must(call(c.s, func(token string) (int64, error) { return site.@@ll_whoami(«token») }))
	clubName := c.cfg["club"][0]
	club, err := call(c.s, func(token string) (liftlog.Club, error) { return site.@@ll_club_find(«token, clubName») })
	if err != nil {
		return "club: " + kind(err)
	}
	lift := c.cfg["cutoff"][0]
	exercise, err := call(c.s, func(token string) (liftlog.Exercise, error) { return site.@@ll_exercise_find(«token, lift») })
	if err != nil {
		return "lift: " + kind(err)
	}
	c.exercise = exercise.ID
	day, err := c.cal.@@cr_parse_date(«c.cfg["start"][0]»)
	if err == nil {
		c.first, err = c.cal.@@cr_day_number(«day»)
	}
	if err != nil {
		return "start: " + kind(err)
	}
	members := every(c.s, func(token, cursor string) (liftlog.Page[liftlog.Member], error) {
		return site.@@ll_club_members(«token, club.ID, cursor, pageSize»)
	})
	var ids []int64
	for _, m := range members {
		if m.Athlete != me {
			ids = append(ids, m.Athlete)
		}
	}
	for i := 0; i < len(ids); i += batch {
		chunk := ids[i:min(i+batch, len(ids))]
		got := must(call(c.s, func(token string) ([]liftlog.Athlete, error) { return site.@@ll_athletes_get_many(«token, chunk») }))
		c.attendees = append(c.attendees, got...)
	}
	return ""
}

// heldOn reads every camp booking on the track's resource, once per run.
func (c *camp) heldOn(t *track) ([]cronicle.Booking, error) {
	if !t.read {
		t.read = true
		since, till := c.first*1000, (c.first+c.days)*1000
		for {
			page, err := c.cal.@@cr_bookings(«t.resource, since, till, bookings»)
			if err != nil {
				t.held, t.failure = nil, err
				break
			}
			t.held = append(t.held, page...)
			if len(page) < bookings {
				break
			}
			since = page[len(page)-1].Start + 1
		}
	}
	return t.held, t.failure
}

// bookOne books the next session at or after since; it returns the kind of
// the failure, or "".
func (c *camp) bookOne(t *track, handle string, since int64) (slot, string) {
	start, err := c.cal.@@cr_first_fit(«t.resource, since, c.length»)
	if errors.Is(err, cronicle.ErrNotFound) {
		return slot{}, "full"
	}
	if err != nil {
		return slot{}, kind(err)
	}
	if start/1000 >= c.first+c.days {
		return slot{}, "full"
	}
	stop := start + c.length
	for refused := 0; ; {
		id, err := c.cal.@@cr_book(«t.resource, start, stop, handle»)
		if err == nil {
			return slot{id, start}, ""
		}
		if !errors.Is(err, cronicle.ErrRefused) {
			return slot{}, kind(err)
		}
		if refused++; refused == tries {
			return slot{}, "refused"
		}
	}
}

// book books sessions until the athlete holds the track's count; it returns
// the sessions and the kind of the failure that stopped it, or "".
func (c *camp) book(t *track, handle string, mine []slot) ([]slot, string) {
	since := c.first * 1000
	if len(mine) > 0 {
		since = (mine[len(mine)-1].start/1000 + 1) * 1000
	}
	for int64(len(mine)) < t.sessions {
		got, why := c.bookOne(t, handle, since)
		if why != "" {
			return mine, why
		}
		mine = append(mine, got)
		since = (got.start/1000 + 1) * 1000
	}
	return mine, ""
}

func (c *camp) release(mine []slot) {
	for _, b := range mine {
		must(0, c.cal.@@cr_cancel(«b.id»))
	}
}

// bill returns the entry's sequence number, or the kind of the failure.
func (c *camp) bill(account, key string, amount int64) (int64, string) {
	books := c.books
	draft := must(books.@@lg_new_draft(«"camp"»))
	neg := -amount
	err := books.@@lg_draft_add(«draft, account, amount»)
	if err == nil {
		err = books.@@lg_draft_add(«draft, income, neg»)
	}
	if err == nil {
		for n := 0; n < tries; n++ {
			seq, e := books.@@lg_post(«draft, key, c.date»)
			if e == nil {
				return seq, ""
			}
			if err = e; !errors.Is(e, ledger.ErrRetryable) {
				break
			}
		}
	}
	if errors.Is(err, ledger.ErrRetryable) {
		// A retryable failure may hide a commit, and only the key can tell.
		seq, e := books.@@lg_entry_by_key(«key»)
		if e == nil {
			return seq, ""
		}
		if !errors.Is(e, ledger.ErrNotFound) {
			panic(e)
		}
	}
	must(0, books.@@lg_draft_discard(«draft»))
	return 0, kind(err)
}

func (c *camp) athlete(a liftlog.Athlete) string {
	books, site := c.books, c.site
	key := "camp:" + c.name + ":" + a.Handle
	seq, err := books.@@lg_entry_by_key(«key»)
	if err == nil {
		return fmt.Sprintf("billed %d", seq)
	}
	if !errors.Is(err, ledger.ErrNotFound) {
		return kind(err)
	}
	level := "light"
	record, err := call(c.s, func(token string) (liftlog.Record, error) { return site.@@ll_record_find(«token, a.ID, c.exercise») })
	switch {
	case err == nil:
		if record.Grams >= c.threshold {
			level = "heavy"
		}
	case errors.Is(err, liftlog.ErrDenied):
		return "hidden"
	case !errors.Is(err, liftlog.ErrNotFound):
		panic(err)
	}
	t := c.tracks[level]
	account := "receivable:" + a.Handle
	exists, err := books.@@lg_account_exists(«account»)
	if err == nil && !exists {
		err = books.@@lg_open_account(«account, "asset", c.currency»)
	}
	if err != nil {
		return kind(err)
	}
	held, err := c.heldOn(t)
	if err != nil {
		return "unbooked " + kind(err)
	}
	var mine []slot
	for _, b := range held {
		if b.Who == a.Handle {
			mine = append(mine, slot{b.ID, b.Start})
		}
	}
	before := len(mine)
	mine, why := c.book(t, a.Handle, mine)
	if why != "" {
		c.release(mine)
		return "unbooked " + why
	}
	amount := t.sessions * t.fee
	seq, why = c.bill(account, key, amount)
	if why != "" {
		c.release(mine)
		return "unbilled " + why
	}
	c.billed++
	c.booked += int64(len(mine) - before)
	c.total += amount
	ids := make([]string, len(mine))
	for i, b := range mine {
		ids[i] = strconv.FormatInt(b.id, 10)
	}
	return fmt.Sprintf("%s billed %d sessions %s", level, seq, strings.Join(ids, " "))
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	cfg := map[string][]string{}
	for _, line := range strings.Split(string(data), "\n") {
		if f := strings.Fields(line); len(f) > 0 {
			cfg[f[0]] = f[1:]
		}
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	c := newCamp(cfg)
	if failed := c.setup(); failed != "" {
		fmt.Fprintln(out, failed)
		return
	}
	for _, a := range c.attendees {
		fmt.Fprintf(out, "%s: %s\n", a.Handle, c.athlete(a))
	}
	fmt.Fprintf(out, "camp %s billed %d sessions %d total %d\n", c.name, c.billed, c.booked, c.total)
}
