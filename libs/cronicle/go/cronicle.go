// Package cronicle books resources on the Cronicle calendar. See cronicle.md.
package cronicle

import (
	"errors"
	"fmt"
	"os"
	"regexp"
	"sort"
	"strconv"
	"strings"
)

const (
	fixtureFile = "cronicle_fixture.txt"
	stateFile   = "cronicle_state.txt"
	dayLen      = int64(1000)
	maxYear     = int64(9999)
	pageMax     = int64(20)
	searchDays  = int64(100)
	maxID       = int64(1<<63 - 1)
)

// Sentinels for errors.Is; every returned error wraps exactly one.
var (
	ErrInvalid  = errors.New("invalid")
	ErrNotFound = errors.New("not_found")
	ErrConflict = errors.New("conflict")
	ErrBlocked  = errors.New("blocked")
	ErrOutside  = errors.New("outside")
	ErrRefused  = errors.New("refused")
)

var (
	nameRe  = regexp.MustCompile(`^[a-z0-9_]{1,16}$`)
	dateRe  = regexp.MustCompile(`^([1-9][0-9]{0,3})\.([0-9]{2})\.([0-9]{2})$`)
	timeRe  = regexp.MustCompile(`^([0-9]{2}):([0-9]{2})$`)
	countRe = regexp.MustCompile(`^(0|[1-9][0-9]{0,3})$`)
)

// Date is a day of the Cronicle calendar; month 14 is the fold.
type Date struct {
	Year, Month, Day int64
}

// Booking is one booking of a resource, from Start up to Stop.
type Booking struct {
	ID       int64
	Resource string
	Start    int64
	Stop     int64
	Who      string
}

// Holiday is a holiday's date and name.
type Holiday struct {
	Date Date
	Name string
}

// Span runs from Start up to, not including, Stop.
type Span struct {
	Start, Stop int64
}

// Hours are a resource's opening and closing minutes.
type Hours struct {
	Open, Close int64
}

type resInfo struct {
	open, close int64
	rest        map[int64]bool
	blackouts   []Span
	flaky       []int64
	tries       int64
}

type holidayKey struct {
	year, month, day int64
}

// Client is a connection to the store.
type Client struct {
	next     int64
	holidays map[holidayKey]string
	res      map[string]*resInfo
	bookings map[int64]Booking
	save     string
	calls    int
}

func fail(kind error, format string, a ...any) error {
	return fmt.Errorf("%w: %s", kind, fmt.Sprintf(format, a...))
}

func isLong(y int64) bool { return y%6 == 0 && y%90 != 0 }

func monthLen(y, m int64) int64 {
	if m <= 13 {
		return 28
	}
	if isLong(y) {
		return 2
	}
	return 1
}

func beforeYear(y int64) int64 {
	n := y - 1
	return 365*n + n/6 - n/90
}

var totalDays = beforeYear(maxYear + 1)
var maxStamp = totalDays * dayLen

func okDate(d Date) bool {
	return d.Year >= 1 && d.Year <= maxYear && d.Month >= 1 && d.Month <= 14 && d.Day >= 1 && d.Day <= monthLen(d.Year, d.Month)
}

func checkDate(d Date) error {
	if !okDate(d) {
		return fail(ErrInvalid, "bad date %v", d)
	}
	return nil
}

func number(d Date) int64 { return beforeYear(d.Year) + (d.Month-1)*28 + d.Day - 1 }

func ofNumber(n int64) (Date, error) {
	if n < 0 || n >= totalDays {
		return Date{}, fail(ErrInvalid, "day %d is outside the calendar", n)
	}
	y := n/365 + 1
	for beforeYear(y) > n {
		y--
	}
	r := n - beforeYear(y)
	return Date{y, r/28 + 1, r%28 + 1}, nil
}

func mustDate(n int64) Date {
	d, _ := ofNumber(n)
	return d
}

func weekday(d Date) int64 { return (364*(d.Year-1) + (d.Month-1)*28 + d.Day - 1) % 9 }

func checkName(s string) error {
	if !nameRe.MatchString(s) {
		return fail(ErrInvalid, "bad name %q", s)
	}
	return nil
}

func checkStamp(s int64) error {
	if s < 0 || s >= maxStamp {
		return fail(ErrInvalid, "bad stamp %d", s)
	}
	return nil
}

func checkSpan(start, stop int64) error {
	if err := checkStamp(start); err != nil {
		return err
	}
	if stop <= start || stop > maxStamp {
		return fail(ErrInvalid, "bad span %d %d", start, stop)
	}
	return nil
}

func checkRange(v, lo, hi int64, what string) error {
	if v < lo || v > hi {
		return fail(ErrInvalid, "bad %s %d", what, v)
	}
	return nil
}

func parseDate(text string) (Date, error) {
	m := dateRe.FindStringSubmatch(text)
	if m == nil {
		return Date{}, fail(ErrInvalid, "bad date %q", text)
	}
	y, _ := strconv.ParseInt(m[1], 10, 64)
	mo, _ := strconv.ParseInt(m[2], 10, 64)
	d, _ := strconv.ParseInt(m[3], 10, 64)
	out := Date{y, mo, d}
	return out, checkDate(out)
}

func formatDate(d Date) string { return fmt.Sprintf("%d.%02d.%02d", d.Year, d.Month, d.Day) }

func parseTime(text string, allowEnd bool) (int64, error) {
	m := timeRe.FindStringSubmatch(text)
	if m == nil {
		return 0, fail(ErrInvalid, "bad time %q", text)
	}
	h, _ := strconv.ParseInt(m[1], 10, 64)
	mi, _ := strconv.ParseInt(m[2], 10, 64)
	if allowEnd && h == 20 && mi == 0 {
		return dayLen, nil
	}
	if h > 19 || mi > 49 {
		return 0, fail(ErrInvalid, "bad time %q", text)
	}
	return h*50 + mi, nil
}

func formatTime(m int64) string { return fmt.Sprintf("%02d:%02d", m/50, m%50) }

func holidayText(k holidayKey) string {
	if k.year == 0 {
		return fmt.Sprintf("%02d.%02d", k.month, k.day)
	}
	return formatDate(Date{k.year, k.month, k.day})
}

func atoi(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func parse(text string) *Client {
	c := &Client{next: 1, holidays: map[holidayKey]string{}, res: map[string]*resInfo{}, bookings: map[int64]Booking{}}
	for _, line := range strings.Split(text, "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		var r *resInfo
		if len(f) > 1 {
			r = c.res[f[1]]
		}
		switch {
		case f[0] == "next" && len(f) == 2:
			c.next = atoi(f[1])
		case f[0] == "holiday" && len(f) == 3:
			p := strings.Split(f[1], ".")
			if len(p) == 2 {
				c.holidays[holidayKey{0, atoi(p[0]), atoi(p[1])}] = f[2]
			} else if len(p) == 3 {
				c.holidays[holidayKey{atoi(p[0]), atoi(p[1]), atoi(p[2])}] = f[2]
			}
		case f[0] == "resource" && len(f) >= 4:
			nr := &resInfo{open: atoi(f[2]), close: atoi(f[3]), rest: map[int64]bool{}}
			for _, w := range f[4:] {
				nr.rest[atoi(w)] = true
			}
			c.res[f[1]] = nr
		case f[0] == "blackout" && r != nil && len(f) == 4:
			r.blackouts = append(r.blackouts, Span{atoi(f[2]), atoi(f[3])})
		case f[0] == "flaky" && r != nil && len(f) == 3:
			r.flaky = append(r.flaky, atoi(f[2]))
		case f[0] == "tries" && r != nil && len(f) == 3:
			r.tries = atoi(f[2])
		case f[0] == "booking" && len(f) == 6:
			id := atoi(f[1])
			c.bookings[id] = Booking{id, f[2], atoi(f[3]), atoi(f[4]), f[5]}
		}
	}
	return c
}

func sortSpans(s []Span) {
	sort.Slice(s, func(i, j int) bool {
		if s[i].Start != s[j].Start {
			return s[i].Start < s[j].Start
		}
		return s[i].Stop < s[j].Stop
	})
}

func (c *Client) bookingsOf(name string) []Booking {
	out := []Booking{}
	for _, b := range c.bookings {
		if b.Resource == name {
			out = append(out, b)
		}
	}
	sort.Slice(out, func(i, j int) bool {
		if out[i].Start != out[j].Start {
			return out[i].Start < out[j].Start
		}
		return out[i].ID < out[j].ID
	})
	return out
}

func (c *Client) dump() string {
	var b strings.Builder
	fmt.Fprintf(&b, "next %d\n", c.next)
	hol := []string{}
	for k, v := range c.holidays {
		hol = append(hol, "holiday "+holidayText(k)+" "+v)
	}
	sort.Strings(hol)
	for _, h := range hol {
		b.WriteString(h + "\n")
	}
	names := make([]string, 0, len(c.res))
	for n := range c.res {
		names = append(names, n)
	}
	sort.Strings(names)
	for _, n := range names {
		r := c.res[n]
		fmt.Fprintf(&b, "resource %s %d %d", n, r.open, r.close)
		for w := int64(0); w < 9; w++ {
			if r.rest[w] {
				fmt.Fprintf(&b, " %d", w)
			}
		}
		b.WriteString("\n")
		bl := append([]Span{}, r.blackouts...)
		sortSpans(bl)
		for _, s := range bl {
			fmt.Fprintf(&b, "blackout %s %d %d\n", n, s.Start, s.Stop)
		}
		fl := append([]int64{}, r.flaky...)
		sort.Slice(fl, func(i, j int) bool { return fl[i] < fl[j] })
		for _, x := range fl {
			fmt.Fprintf(&b, "flaky %s %d\n", n, x)
		}
		if r.tries != 0 {
			fmt.Fprintf(&b, "tries %s %d\n", n, r.tries)
		}
		for _, bk := range c.bookingsOf(n) {
			fmt.Fprintf(&b, "booking %d %s %d %d %s\n", bk.ID, n, bk.Start, bk.Stop, bk.Who)
		}
	}
	return b.String()
}

func (c *Client) done() {
	if c.save != "" {
		_ = os.WriteFile(c.save, []byte(c.dump()+fmt.Sprintf("calls %d\n", c.calls)), 0o644)
	}
}

func (c *Client) resource(name string) (*resInfo, error) {
	r, ok := c.res[name]
	if !ok {
		return nil, fail(ErrNotFound, "no resource %s", name)
	}
	return r, nil
}

func (c *Client) holidayOf(d Date) (string, bool) {
	if n, ok := c.holidays[holidayKey{d.Year, d.Month, d.Day}]; ok {
		return n, true
	}
	n, ok := c.holidays[holidayKey{0, d.Month, d.Day}]
	return n, ok
}

func (c *Client) closed(r *resInfo, d Date) bool {
	if d.Month <= 13 && r.rest[weekday(d)] {
		return true
	}
	_, ok := c.holidayOf(d)
	return ok
}

// screen runs the blocked and conflict checks of a booking, ignoring booking skip.
func (c *Client) screen(name string, start, stop, skip int64) error {
	r := c.res[name]
	day := start / dayLen
	if (stop-1)/dayLen != day || start-day*dayLen < r.open || stop-day*dayLen > r.close {
		return fail(ErrBlocked, "outside opening hours")
	}
	if c.closed(r, mustDate(day)) {
		return fail(ErrBlocked, "closed that day")
	}
	for _, s := range r.blackouts {
		if s.Start < stop && start < s.Stop {
			return fail(ErrBlocked, "blacked out")
		}
	}
	for _, b := range c.bookings {
		if b.ID != skip && b.Resource == name && b.Start < stop && start < b.Stop {
			return fail(ErrConflict, "overlaps a booking")
		}
	}
	return nil
}

func (c *Client) commit(name string) error {
	r := c.res[name]
	r.tries++
	for _, x := range r.flaky {
		if x == r.tries {
			return fail(ErrRefused, "the store refused the write")
		}
	}
	return nil
}

func (c *Client) windows(name string, day int64) []Span {
	r := c.res[name]
	lo, hi := day*dayLen+r.open, day*dayLen+r.close
	busy := []Span{}
	add := func(a, b int64) {
		if a < hi && lo < b {
			busy = append(busy, Span{max(a, lo), min(b, hi)})
		}
	}
	for _, b := range c.bookings {
		if b.Resource == name {
			add(b.Start, b.Stop)
		}
	}
	for _, s := range r.blackouts {
		add(s.Start, s.Stop)
	}
	sortSpans(busy)
	out := []Span{}
	at := lo
	for _, s := range busy {
		if s.Start > at {
			out = append(out, Span{at, s.Start})
		}
		at = max(at, s.Stop)
	}
	if at < hi {
		out = append(out, Span{at, hi})
	}
	return out
}

// @@cr_date returns the date, if it exists.
func (c *Client) @@cr_date(«year int64, month int64, day int64») (Date, error) {
	c.calls++
	defer c.done()
	d := Date{year, month, day}
	return d, checkDate(d)
}

// @@cr_parse_date parses Y.MM.DD text.
func (c *Client) @@cr_parse_date(«text string») (Date, error) {
	c.calls++
	defer c.done()
	return parseDate(text)
}

// @@cr_format_date returns the Y.MM.DD text of a date.
func (c *Client) @@cr_format_date(«date Date») (string, error) {
	c.calls++
	defer c.done()
	if err := checkDate(date); err != nil {
		return "", err
	}
	return formatDate(date), nil
}

// @@cr_day_number returns the date's day number.
func (c *Client) @@cr_day_number(«date Date») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkDate(date); err != nil {
		return 0, err
	}
	return number(date), nil
}

// @@cr_date_of returns the date with a day number.
func (c *Client) @@cr_date_of(«day int64») (Date, error) {
	c.calls++
	defer c.done()
	return ofNumber(day)
}

// @@cr_weekday returns the weekday, 0 to 8.
func (c *Client) @@cr_weekday(«date Date») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkDate(date); err != nil {
		return 0, err
	}
	if date.Month == 14 {
		return 0, fail(ErrOutside, "fold days are outside the week")
	}
	return weekday(date), nil
}

// @@cr_add_days returns the date days later.
func (c *Client) @@cr_add_days(«date Date, days int64») (Date, error) {
	c.calls++
	defer c.done()
	if err := checkDate(date); err != nil {
		return Date{}, err
	}
	if days < -totalDays || days > totalDays {
		return Date{}, fail(ErrInvalid, "bad days %d", days)
	}
	return ofNumber(number(date) + days)
}

// @@cr_add_months returns the same day months later.
func (c *Client) @@cr_add_months(«date Date, months int64») (Date, error) {
	c.calls++
	defer c.done()
	if err := checkDate(date); err != nil {
		return Date{}, err
	}
	if date.Month == 14 || months < -13*maxYear || months > 13*maxYear {
		return Date{}, fail(ErrInvalid, "cannot add months")
	}
	m := (date.Year-1)*13 + date.Month - 1 + months
	if m < 0 || m >= 13*maxYear {
		return Date{}, fail(ErrInvalid, "result is outside the calendar")
	}
	return Date{m/13 + 1, m%13 + 1, date.Day}, nil
}

// @@cr_days_between returns the day number of last minus that of first.
func (c *Client) @@cr_days_between(«first Date, last Date») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkDate(first); err != nil {
		return 0, err
	}
	if err := checkDate(last); err != nil {
		return 0, err
	}
	return number(last) - number(first), nil
}

// @@cr_month_length returns the number of days in a month.
func (c *Client) @@cr_month_length(«year int64, month int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkRange(year, 1, maxYear, "year"); err != nil {
		return 0, err
	}
	if err := checkRange(month, 1, 14, "month"); err != nil {
		return 0, err
	}
	return monthLen(year, month), nil
}

// @@cr_year_length returns the number of days in a year.
func (c *Client) @@cr_year_length(«year int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkRange(year, 1, maxYear, "year"); err != nil {
		return 0, err
	}
	if isLong(year) {
		return 366, nil
	}
	return 365, nil
}

// @@cr_next_weekday returns the first date on or after date with the weekday.
func (c *Client) @@cr_next_weekday(«date Date, weekday int64») (Date, error) {
	c.calls++
	defer c.done()
	if err := checkDate(date); err != nil {
		return Date{}, err
	}
	if err := checkRange(weekday, 0, 8, "weekday"); err != nil {
		return Date{}, err
	}
	n := firstOn("weekday", weekday, number(date))
	return ofNumber(n)
}

// @@cr_parse_time parses HH:MM text into a minute.
func (c *Client) @@cr_parse_time(«text string») (int64, error) {
	c.calls++
	defer c.done()
	return parseTime(text, true)
}

// @@cr_format_time returns the HH:MM text of a minute.
func (c *Client) @@cr_format_time(«minute int64») (string, error) {
	c.calls++
	defer c.done()
	if err := checkRange(minute, 0, dayLen, "minute"); err != nil {
		return "", err
	}
	return formatTime(minute), nil
}

// @@cr_stamp returns the stamp of a minute on a date.
func (c *Client) @@cr_stamp(«date Date, minute int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkDate(date); err != nil {
		return 0, err
	}
	if err := checkRange(minute, 0, dayLen-1, "minute"); err != nil {
		return 0, err
	}
	return number(date)*dayLen + minute, nil
}

// @@cr_stamp_date returns the date a stamp falls on.
func (c *Client) @@cr_stamp_date(«stamp int64») (Date, error) {
	c.calls++
	defer c.done()
	if err := checkStamp(stamp); err != nil {
		return Date{}, err
	}
	return ofNumber(stamp / dayLen)
}

// @@cr_format_stamp returns the Y.MM.DD@HH:MM text of a stamp.
func (c *Client) @@cr_format_stamp(«stamp int64») (string, error) {
	c.calls++
	defer c.done()
	if err := checkStamp(stamp); err != nil {
		return "", err
	}
	return formatDate(mustDate(stamp/dayLen)) + "@" + formatTime(stamp%dayLen), nil
}

// @@cr_parse_stamp parses Y.MM.DD@HH:MM text into a stamp.
func (c *Client) @@cr_parse_stamp(«text string») (int64, error) {
	c.calls++
	defer c.done()
	parts := strings.Split(text, "@")
	if len(parts) != 2 {
		return 0, fail(ErrInvalid, "bad stamp %q", text)
	}
	d, err := parseDate(parts[0])
	if err != nil {
		return 0, err
	}
	m, err := parseTime(parts[1], false)
	if err != nil {
		return 0, err
	}
	return number(d)*dayLen + m, nil
}

// @@cr_holiday returns the name of the holiday on a date.
func (c *Client) @@cr_holiday(«date Date») (string, error) {
	c.calls++
	defer c.done()
	if err := checkDate(date); err != nil {
		return "", err
	}
	n, ok := c.holidayOf(date)
	if !ok {
		return "", fail(ErrNotFound, "no holiday that day")
	}
	return n, nil
}

// @@cr_holidays returns every holiday in a year, in date order.
func (c *Client) @@cr_holidays(«year int64») ([]Holiday, error) {
	c.calls++
	defer c.done()
	if err := checkRange(year, 1, maxYear, "year"); err != nil {
		return nil, err
	}
	out := []Holiday{}
	for m := int64(1); m <= 14; m++ {
		for d := int64(1); d <= monthLen(year, m); d++ {
			if n, ok := c.holidayOf(Date{year, m, d}); ok {
				out = append(out, Holiday{Date{year, m, d}, n})
			}
		}
	}
	return out, nil
}

// @@cr_add_holiday makes a date a holiday.
func (c *Client) @@cr_add_holiday(«date Date, name string») error {
	c.calls++
	defer c.done()
	if err := checkDate(date); err != nil {
		return err
	}
	if err := checkName(name); err != nil {
		return err
	}
	if _, ok := c.holidayOf(date); ok {
		return fail(ErrConflict, "already a holiday")
	}
	c.holidays[holidayKey{date.Year, date.Month, date.Day}] = name
	return nil
}

// @@cr_add_resource adds a resource with no rest days.
func (c *Client) @@cr_add_resource(«name string, opens int64, closes int64») error {
	c.calls++
	defer c.done()
	if err := checkName(name); err != nil {
		return err
	}
	if opens < 0 || opens >= dayLen || closes <= opens || closes > dayLen {
		return fail(ErrInvalid, "bad hours %d %d", opens, closes)
	}
	if _, ok := c.res[name]; ok {
		return fail(ErrConflict, "resource %s exists", name)
	}
	c.res[name] = &resInfo{open: opens, close: closes, rest: map[int64]bool{}}
	return nil
}

// @@cr_resources returns every resource name, ascending.
func (c *Client) @@cr_resources() ([]string, error) {
	c.calls++
	defer c.done()
	out := []string{}
	for n := range c.res {
		out = append(out, n)
	}
	sort.Strings(out)
	return out, nil
}

// @@cr_hours returns a resource's opening hours.
func (c *Client) @@cr_hours(«name string») (Hours, error) {
	c.calls++
	defer c.done()
	if err := checkName(name); err != nil {
		return Hours{}, err
	}
	r, err := c.resource(name)
	if err != nil {
		return Hours{}, err
	}
	return Hours{r.open, r.close}, nil
}

// @@cr_set_hours changes a resource's opening hours.
func (c *Client) @@cr_set_hours(«name string, opens int64, closes int64») error {
	c.calls++
	defer c.done()
	if err := checkName(name); err != nil {
		return err
	}
	if opens < 0 || opens >= dayLen || closes <= opens || closes > dayLen {
		return fail(ErrInvalid, "bad hours %d %d", opens, closes)
	}
	r, err := c.resource(name)
	if err != nil {
		return err
	}
	for _, b := range c.bookings {
		day := b.Start / dayLen
		if b.Resource == name && (b.Start-day*dayLen < opens || b.Stop-day*dayLen > closes) {
			return fail(ErrConflict, "booking %d falls outside the new hours", b.ID)
		}
	}
	r.open, r.close = opens, closes
	return nil
}

// @@cr_rest_days returns a resource's rest weekdays, ascending.
func (c *Client) @@cr_rest_days(«name string») ([]int64, error) {
	c.calls++
	defer c.done()
	if err := checkName(name); err != nil {
		return nil, err
	}
	r, err := c.resource(name)
	if err != nil {
		return nil, err
	}
	out := []int64{}
	for w := int64(0); w < 9; w++ {
		if r.rest[w] {
			out = append(out, w)
		}
	}
	return out, nil
}

// @@cr_set_rest makes a weekday a rest day or a working day.
func (c *Client) @@cr_set_rest(«name string, weekday int64, resting bool») error {
	c.calls++
	defer c.done()
	if err := checkName(name); err != nil {
		return err
	}
	if err := checkRange(weekday, 0, 8, "weekday"); err != nil {
		return err
	}
	r, err := c.resource(name)
	if err != nil {
		return err
	}
	if resting {
		r.rest[weekday] = true
	} else {
		delete(r.rest, weekday)
	}
	return nil
}

// @@cr_remove_resource removes a resource that has no bookings.
func (c *Client) @@cr_remove_resource(«name string») error {
	c.calls++
	defer c.done()
	if err := checkName(name); err != nil {
		return err
	}
	if _, err := c.resource(name); err != nil {
		return err
	}
	for _, b := range c.bookings {
		if b.Resource == name {
			return fail(ErrConflict, "resource %s has bookings", name)
		}
	}
	delete(c.res, name)
	return nil
}

// @@cr_add_blackout blacks out a resource from since up to till.
func (c *Client) @@cr_add_blackout(«resource string, since int64, till int64») error {
	c.calls++
	defer c.done()
	if err := checkName(resource); err != nil {
		return err
	}
	if err := checkSpan(since, till); err != nil {
		return err
	}
	r, err := c.resource(resource)
	if err != nil {
		return err
	}
	for _, s := range r.blackouts {
		if s.Start < till && since < s.Stop {
			return fail(ErrConflict, "overlaps a blackout")
		}
	}
	for _, b := range c.bookings {
		if b.Resource == resource && b.Start < till && since < b.Stop {
			return fail(ErrConflict, "overlaps a booking")
		}
	}
	r.blackouts = append(r.blackouts, Span{since, till})
	return nil
}

// @@cr_blackouts returns a resource's blackouts, ascending.
func (c *Client) @@cr_blackouts(«resource string») ([]Span, error) {
	c.calls++
	defer c.done()
	if err := checkName(resource); err != nil {
		return nil, err
	}
	r, err := c.resource(resource)
	if err != nil {
		return nil, err
	}
	out := append([]Span{}, r.blackouts...)
	sortSpans(out)
	return out, nil
}

// @@cr_lift_blackout removes the blackout that starts at since.
func (c *Client) @@cr_lift_blackout(«resource string, since int64») error {
	c.calls++
	defer c.done()
	if err := checkName(resource); err != nil {
		return err
	}
	if err := checkStamp(since); err != nil {
		return err
	}
	r, err := c.resource(resource)
	if err != nil {
		return err
	}
	for i, s := range r.blackouts {
		if s.Start == since {
			r.blackouts = append(r.blackouts[:i], r.blackouts[i+1:]...)
			return nil
		}
	}
	return fail(ErrNotFound, "no blackout starts there")
}

// @@cr_book books a resource from start up to stop and returns the new id.
func (c *Client) @@cr_book(«resource string, start int64, stop int64, who string») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkName(resource); err != nil {
		return 0, err
	}
	if err := checkSpan(start, stop); err != nil {
		return 0, err
	}
	if err := checkName(who); err != nil {
		return 0, err
	}
	if _, err := c.resource(resource); err != nil {
		return 0, err
	}
	if err := c.screen(resource, start, stop, 0); err != nil {
		return 0, err
	}
	if err := c.commit(resource); err != nil {
		return 0, err
	}
	id := c.next
	c.next++
	c.bookings[id] = Booking{id, resource, start, stop, who}
	return id, nil
}

// @@cr_cancel removes a booking.
func (c *Client) @@cr_cancel(«id int64») error {
	c.calls++
	defer c.done()
	if err := checkRange(id, 1, maxID, "id"); err != nil {
		return err
	}
	if _, ok := c.bookings[id]; !ok {
		return fail(ErrNotFound, "no booking %d", id)
	}
	delete(c.bookings, id)
	return nil
}

// @@cr_booking returns the booking with an id.
func (c *Client) @@cr_booking(«id int64») (Booking, error) {
	c.calls++
	defer c.done()
	if err := checkRange(id, 1, maxID, "id"); err != nil {
		return Booking{}, err
	}
	b, ok := c.bookings[id]
	if !ok {
		return Booking{}, fail(ErrNotFound, "no booking %d", id)
	}
	return b, nil
}

// @@cr_bookings returns up to limit bookings starting from since up to till, ascending.
func (c *Client) @@cr_bookings(«resource string, since int64, till int64, limit int64») ([]Booking, error) {
	c.calls++
	defer c.done()
	if err := checkName(resource); err != nil {
		return nil, err
	}
	if since < 0 || since > maxStamp || till < since || till > maxStamp {
		return nil, fail(ErrInvalid, "bad range %d %d", since, till)
	}
	if err := checkRange(limit, 1, pageMax, "limit"); err != nil {
		return nil, err
	}
	if _, err := c.resource(resource); err != nil {
		return nil, err
	}
	out := []Booking{}
	for _, b := range c.bookingsOf(resource) {
		if b.Start >= since && b.Start < till && int64(len(out)) < limit {
			out = append(out, b)
		}
	}
	return out, nil
}

// @@cr_check runs the checks of booking a span without writing anything.
func (c *Client) @@cr_check(«resource string, start int64, stop int64») error {
	c.calls++
	defer c.done()
	if err := checkName(resource); err != nil {
		return err
	}
	if err := checkSpan(start, stop); err != nil {
		return err
	}
	if _, err := c.resource(resource); err != nil {
		return err
	}
	return c.screen(resource, start, stop, 0)
}

// @@cr_free_windows returns the free windows of a resource on a date.
func (c *Client) @@cr_free_windows(«resource string, date Date») ([]Span, error) {
	c.calls++
	defer c.done()
	if err := checkName(resource); err != nil {
		return nil, err
	}
	if err := checkDate(date); err != nil {
		return nil, err
	}
	r, err := c.resource(resource)
	if err != nil {
		return nil, err
	}
	if c.closed(r, date) {
		return nil, fail(ErrBlocked, "closed that day")
	}
	return c.windows(resource, number(date)), nil
}

// @@cr_first_fit returns the earliest stamp from since where length minutes fit.
func (c *Client) @@cr_first_fit(«resource string, since int64, length int64») (int64, error) {
	c.calls++
	defer c.done()
	if err := checkName(resource); err != nil {
		return 0, err
	}
	if err := checkStamp(since); err != nil {
		return 0, err
	}
	if err := checkRange(length, 1, dayLen, "length"); err != nil {
		return 0, err
	}
	r, err := c.resource(resource)
	if err != nil {
		return 0, err
	}
	first := since / dayLen
	for day := first; day < first+searchDays && day < totalDays; day++ {
		if c.closed(r, mustDate(day)) {
			continue
		}
		for _, w := range c.windows(resource, day) {
			s := max(w.Start, since)
			if w.Stop-s >= length {
				return s, nil
			}
		}
	}
	return 0, fail(ErrNotFound, "no room within the search horizon")
}

// @@cr_move moves a booking to a new start, keeping its length.
func (c *Client) @@cr_move(«id int64, start int64») error {
	c.calls++
	defer c.done()
	if err := checkRange(id, 1, maxID, "id"); err != nil {
		return err
	}
	if err := checkStamp(start); err != nil {
		return err
	}
	b, ok := c.bookings[id]
	if !ok {
		return fail(ErrNotFound, "no booking %d", id)
	}
	stop := start + b.Stop - b.Start
	if err := c.screen(b.Resource, start, stop, id); err != nil {
		return err
	}
	if err := c.commit(b.Resource); err != nil {
		return err
	}
	b.Start, b.Stop = start, stop
	c.bookings[id] = b
	return nil
}

// firstOn returns the first day on or after day n that a rule picks, or totalDays.
func firstOn(kind string, arg, n int64) int64 {
	if n >= totalDays {
		return totalDays
	}
	d := mustDate(n)
	switch kind {
	case "every":
		return n
	case "fold":
		if d.Month == 14 {
			return n
		}
		return beforeYear(d.Year) + 364
	case "monthday":
		if d.Month <= 13 && d.Day <= arg {
			return n + arg - d.Day
		}
		if d.Month <= 12 {
			return beforeYear(d.Year) + d.Month*28 + arg - 1
		}
		return min(beforeYear(d.Year+1)+arg-1, totalDays)
	}
	for ; n < totalDays; n++ {
		d = mustDate(n)
		if d.Month <= 13 && weekday(d) == arg {
			return n
		}
	}
	return n
}

// @@cr_occurrences returns the first count dates on or after first that a rule picks.
func (c *Client) @@cr_occurrences(«rule string, first Date, count int64») ([]Date, error) {
	c.calls++
	defer c.done()
	f := strings.Split(rule, " ")
	if err := checkDate(first); err != nil {
		return nil, err
	}
	if err := checkRange(count, 1, 100, "count"); err != nil {
		return nil, err
	}
	arg := int64(-1)
	if len(f) == 2 && countRe.MatchString(f[1]) {
		arg = atoi(f[1])
	}
	kind := f[0]
	ok := (len(f) == 1 && kind == "fold") || (kind == "every" && arg >= 1 && arg <= 400) ||
		(kind == "weekday" && arg >= 0 && arg <= 8) || (kind == "monthday" && arg >= 1 && arg <= 28)
	if !ok {
		return nil, fail(ErrInvalid, "bad rule %q", rule)
	}
	out := []Date{}
	n := firstOn(kind, arg, number(first))
	for int64(len(out)) < count && n < totalDays {
		out = append(out, mustDate(n))
		if kind == "every" {
			n += arg
		} else {
			n = firstOn(kind, arg, n+1)
		}
	}
	return out, nil
}

// Connect loads the store. It is not counted as a call.
func Connect() *Client {
	text, err := os.ReadFile(fixtureFile)
	if err != nil {
		text = nil
	}
	c := parse(string(text))
	c.save = stateFile
	return c
}
