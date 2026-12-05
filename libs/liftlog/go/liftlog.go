// Package liftlog is the client for a workout-logging site. See liftlog.md.
package liftlog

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
	fixtureFile = "liftlog_fixture.txt"
	stateFile   = "liftlog_state.txt"
	maxDay      = 100000
	maxGrams    = 1000000
	maxReps     = 1000
	maxWait     = 10000
	pageMax     = 50
	batchMax    = 50
	setBatchMax = 20
	setsMax     = 50
	tagsMax     = 8
	textMax     = 140
)

// Sentinels for errors.Is; every returned error wraps exactly one.
var (
	ErrInvalid      = errors.New("invalid")
	ErrNotFound     = errors.New("not_found")
	ErrConflict     = errors.New("conflict")
	ErrDenied       = errors.New("denied")
	ErrUnauthorized = errors.New("unauthorized")
	ErrExpired      = errors.New("expired")
	ErrRateLimited  = errors.New("rate_limited")
	ErrRetryable    = errors.New("retryable")
	ErrFailed       = errors.New("failed")
)

var (
	slugRe   = regexp.MustCompile(`^[a-z0-9_]{1,24}$`)
	wordRe   = regexp.MustCompile(`^[A-Za-z0-9_.:-]{1,32}$`)
	cursorRe = regexp.MustCompile(`^c[1-9][0-9]{0,8}$`)
	intRe    = regexp.MustCompile(`^-?[0-9]+$`)
)

// Athlete is a public profile.
type Athlete struct {
	ID     int64
	Handle string
	Name   string
	Hidden bool
}

// Stats are an athlete's training totals.
type Stats struct {
	Workouts int64
	Sets     int64
	Volume   int64
	Records  int64
}

// Exercise is an entry of the exercise catalog.
type Exercise struct {
	ID    int64
	Name  string
	Group string
}

// Workout is one logged training session; Sets counts its sets.
type Workout struct {
	ID      int64
	Athlete int64
	Day     int64
	Title   string
	Key     string
	Sets    int64
}

// Set is one exercise done for reps at a weight in grams.
type Set struct {
	ID       int64
	Workout  int64
	Exercise int64
	Grams    int64
	Reps     int64
}

// Record is an athlete's best set of one exercise.
type Record struct {
	ID       int64
	Athlete  int64
	Exercise int64
	Grams    int64
	Reps     int64
	Day      int64
	Workout  int64
}

// Club is a group of athletes; Members counts them.
type Club struct {
	ID      int64
	Name    string
	Owner   int64
	Open    bool
	Members int64
}

// Member is one athlete's membership of a club.
type Member struct {
	Athlete int64
	Role    string
	Since   int64
}

// Comment is a note on a workout, a record or a club.
type Comment struct {
	ID     int64
	Author int64
	Kind   string
	Target int64
	Day    int64
	Text   string
}

// Upload is a workout being built in steps; Lines counts the waiting lines.
type Upload struct {
	ID      int64
	Day     int64
	Title   string
	Key     string
	State   string
	Workout int64
	Lines   int64
}

// Page is one page of a list and the cursor of the next, empty after the last.
type Page[T any] struct {
	Items []T
	Next  string
}

type athleteRow struct {
	id                     int64
	handle, password, name string
	hidden                 bool
}

type workoutRow struct {
	id, athlete, day int64
	title, key       string
}

type clubRow struct {
	id    int64
	name  string
	owner int64
	open  bool
}

type memberRow struct {
	club, athlete int64
	role          string
	since         int64
}

type tagRow struct {
	workout int64
	tag     string
}

type uploadRow struct {
	id, athlete, day  int64
	title, key, state string
	workout           int64
	lines             [][3]int64
}

type session struct {
	athlete, uses int64
}

// Client is a connection to the site.
type Client struct {
	athletes  map[int64]*athleteRow
	exercises map[int64]*Exercise
	workouts  map[int64]*workoutRow
	sets      map[int64]*Set
	records   map[int64]*Record
	clubs     map[int64]*clubRow
	comments  map[int64]*Comment
	uploads   map[int64]*uploadRow
	tags      []tagRow
	members   []memberRow
	invites   [][2]int64
	follows   [][2]int64
	today     int64
	limit     [2]int64
	ttl       int64
	faults    map[string]string
	nextID    int64
	sessions  map[string]*session
	logins    int64
	clock     int64
	window    int64
	used      int64
	tally     map[string]int64
	save      string
	calls     int64
}

type failure struct{ err error }

func fail(kind error, format string, a ...any) {
	panic(failure{fmt.Errorf("%w: %s", kind, fmt.Sprintf(format, a...))})
}

func checkSlug(s string) {
	if !slugRe.MatchString(s) {
		fail(ErrInvalid, "bad name %q", s)
	}
}

func checkWord(s string) {
	if !wordRe.MatchString(s) {
		fail(ErrInvalid, "bad word %q", s)
	}
}

func checkText(s string) {
	ok := len(s) >= 1 && len(s) <= textMax && s[0] != ' ' && s[len(s)-1] != ' '
	for i := 0; ok && i < len(s); i++ {
		ok = s[i] >= ' ' && s[i] <= '~'
	}
	if !ok {
		fail(ErrInvalid, "bad text")
	}
}

func checkRange(v, lo, hi int64, what string) {
	if v < lo || v > hi {
		fail(ErrInvalid, "bad %s %d", what, v)
	}
}

func checkDay(d int64) { checkRange(d, 0, maxDay, "day") }

func checkLoad(grams, reps int64) {
	checkRange(grams, 0, maxGrams, "grams")
	checkRange(reps, 1, maxReps, "reps")
}

func checkKind(kind string) {
	if kind != "workout" && kind != "record" && kind != "club" {
		fail(ErrInvalid, "bad kind %q", kind)
	}
}

// cursorOffset is the offset a cursor stands for, after checking it and the page size.
func cursorOffset(cursor string, limit int64) int64 {
	checkRange(limit, 1, pageMax, "limit")
	if cursor == "" {
		return 0
	}
	if !cursorRe.MatchString(cursor) {
		fail(ErrInvalid, "bad cursor %q", cursor)
	}
	n, _ := strconv.ParseInt(cursor[1:], 10, 64)
	return n
}

func slice[T any](items []T, off, limit int64) Page[T] {
	end := off + limit
	out := Page[T]{Items: []T{}}
	for i := off; i < end && i < int64(len(items)); i++ {
		out.Items = append(out.Items, items[i])
	}
	if end < int64(len(items)) {
		out.Next = fmt.Sprintf("c%d", end)
	}
	return out
}

func idList(ids []int64, most int) []int64 {
	if len(ids) < 1 || len(ids) > most {
		fail(ErrInvalid, "bad id list")
	}
	seen := map[int64]bool{}
	out := []int64{}
	for _, id := range ids {
		if !seen[id] {
			seen[id] = true
			out = append(out, id)
		}
	}
	sort.Slice(out, func(i, j int) bool { return out[i] < out[j] })
	return out
}

func sortedIDs[T any](m map[int64]*T) []int64 {
	ids := make([]int64, 0, len(m))
	for id := range m {
		ids = append(ids, id)
	}
	sort.Slice(ids, func(i, j int) bool { return ids[i] < ids[j] })
	return ids
}

func rows[T any](m map[int64]*T) []*T {
	out := []*T{}
	for _, id := range sortedIDs(m) {
		out = append(out, m[id])
	}
	return out
}

func lookup[T any](m map[int64]*T, id int64, what string) *T {
	r, ok := m[id]
	if !ok {
		fail(ErrNotFound, "no %s %d", what, id)
	}
	return r
}

func pairLess(a, b [2]int64) bool {
	if a[0] != b[0] {
		return a[0] < b[0]
	}
	return a[1] < b[1]
}

func hasPair(list [][2]int64, a, b int64) int {
	for i, p := range list {
		if p[0] == a && p[1] == b {
			return i
		}
	}
	return -1
}

func atoi(s string) int64 {
	if !intRe.MatchString(s) {
		return 0
	}
	n, _ := strconv.ParseInt(s, 10, 64)
	return n
}

func orDash(s string) string {
	if s == "" {
		return "-"
	}
	return s
}

func noDash(s string) string {
	if s == "-" {
		return ""
	}
	return s
}

func bit(b bool) int {
	if b {
		return 1
	}
	return 0
}

func (c *Client) parse(text string) {
	ids := int64(0)
	for _, line := range strings.Split(text, "\n") {
		f := strings.Split(line, " ")
		n := make([]int64, len(f))
		for i := 1; i < len(f); i++ {
			n[i-1] = atoi(f[i])
		}
		switch {
		case f[0] == "athlete" && len(f) >= 6:
			c.athletes[n[0]] = &athleteRow{n[0], f[2], f[3], f[4], n[4] != 0}
		case f[0] == "exercise" && len(f) >= 4:
			c.exercises[n[0]] = &Exercise{n[0], f[2], f[3]}
		case f[0] == "workout" && len(f) >= 6:
			c.workouts[n[0]] = &workoutRow{n[0], n[1], n[2], f[4], noDash(f[5])}
		case f[0] == "set" && len(f) >= 6:
			c.sets[n[0]] = &Set{n[0], n[1], n[2], n[3], n[4]}
		case f[0] == "tag" && len(f) >= 3:
			if c.tagIndex(n[0], f[2]) < 0 {
				c.tags = append(c.tags, tagRow{n[0], f[2]})
			}
		case f[0] == "record" && len(f) >= 8:
			c.records[n[0]] = &Record{n[0], n[1], n[2], n[3], n[4], n[5], n[6]}
		case f[0] == "club" && len(f) >= 5:
			c.clubs[n[0]] = &clubRow{n[0], f[2], n[2], n[3] != 0}
		case f[0] == "member" && len(f) >= 5:
			c.dropMember(n[0], n[1])
			c.members = append(c.members, memberRow{n[0], n[1], f[3], n[3]})
		case f[0] == "invite" && len(f) >= 3:
			if hasPair(c.invites, n[0], n[1]) < 0 {
				c.invites = append(c.invites, [2]int64{n[0], n[1]})
			}
		case f[0] == "follow" && len(f) >= 3:
			if hasPair(c.follows, n[0], n[1]) < 0 {
				c.follows = append(c.follows, [2]int64{n[0], n[1]})
			}
		case f[0] == "comment" && len(f) >= 7:
			c.comments[n[0]] = &Comment{n[0], n[1], f[3], n[3], n[4], strings.Join(f[6:], " ")}
		case f[0] == "upload" && len(f) >= 8:
			c.uploads[n[0]] = &uploadRow{n[0], n[1], n[2], f[4], noDash(f[5]), f[6], n[6], nil}
		case f[0] == "line" && len(f) >= 5:
			if u, ok := c.uploads[n[0]]; ok {
				u.lines = append(u.lines, [3]int64{n[1], n[2], n[3]})
			}
		case f[0] == "today" && len(f) >= 2:
			c.today = n[0]
		case f[0] == "limit" && len(f) >= 3 && n[0] > 0 && n[1] > 0:
			c.limit = [2]int64{n[0], n[1]}
		case f[0] == "ttl" && len(f) >= 2:
			c.ttl = n[0]
		case f[0] == "fault" && len(f) >= 4:
			c.faults[fmt.Sprintf("%s %d", f[1], n[1])] = f[3]
		case f[0] == "ids" && len(f) >= 2:
			ids = n[0]
		}
	}
	top := int64(0)
	for _, l := range [][]int64{sortedIDs(c.athletes), sortedIDs(c.exercises), sortedIDs(c.workouts),
		sortedIDs(c.sets), sortedIDs(c.records), sortedIDs(c.clubs), sortedIDs(c.comments), sortedIDs(c.uploads)} {
		if len(l) > 0 && l[len(l)-1] > top {
			top = l[len(l)-1]
		}
	}
	c.nextID = max(ids, top+1)
}

func (c *Client) dump() string {
	var b strings.Builder
	for _, a := range rows(c.athletes) {
		fmt.Fprintf(&b, "athlete %d %s %s %s %d\n", a.id, a.handle, a.password, a.name, bit(a.hidden))
	}
	for _, e := range rows(c.exercises) {
		fmt.Fprintf(&b, "exercise %d %s %s\n", e.ID, e.Name, e.Group)
	}
	for _, w := range rows(c.workouts) {
		fmt.Fprintf(&b, "workout %d %d %d %s %s\n", w.id, w.athlete, w.day, w.title, orDash(w.key))
	}
	for _, s := range rows(c.sets) {
		fmt.Fprintf(&b, "set %d %d %d %d %d\n", s.ID, s.Workout, s.Exercise, s.Grams, s.Reps)
	}
	tags := append([]tagRow{}, c.tags...)
	sort.Slice(tags, func(i, j int) bool {
		if tags[i].workout != tags[j].workout {
			return tags[i].workout < tags[j].workout
		}
		return tags[i].tag < tags[j].tag
	})
	for _, t := range tags {
		fmt.Fprintf(&b, "tag %d %s\n", t.workout, t.tag)
	}
	for _, r := range rows(c.records) {
		fmt.Fprintf(&b, "record %d %d %d %d %d %d %d\n", r.ID, r.Athlete, r.Exercise, r.Grams, r.Reps, r.Day, r.Workout)
	}
	for _, k := range rows(c.clubs) {
		fmt.Fprintf(&b, "club %d %s %d %d\n", k.id, k.name, k.owner, bit(k.open))
	}
	members := append([]memberRow{}, c.members...)
	sort.Slice(members, func(i, j int) bool {
		return pairLess([2]int64{members[i].club, members[i].athlete}, [2]int64{members[j].club, members[j].athlete})
	})
	for _, m := range members {
		fmt.Fprintf(&b, "member %d %d %s %d\n", m.club, m.athlete, m.role, m.since)
	}
	invites := append([][2]int64{}, c.invites...)
	sort.Slice(invites, func(i, j int) bool { return pairLess(invites[i], invites[j]) })
	for _, p := range invites {
		fmt.Fprintf(&b, "invite %d %d\n", p[0], p[1])
	}
	follows := append([][2]int64{}, c.follows...)
	sort.Slice(follows, func(i, j int) bool { return pairLess(follows[i], follows[j]) })
	for _, p := range follows {
		fmt.Fprintf(&b, "follow %d %d\n", p[0], p[1])
	}
	for _, k := range rows(c.comments) {
		fmt.Fprintf(&b, "comment %d %d %s %d %d %s\n", k.ID, k.Author, k.Kind, k.Target, k.Day, k.Text)
	}
	for _, u := range rows(c.uploads) {
		fmt.Fprintf(&b, "upload %d %d %d %s %s %s %d\n", u.id, u.athlete, u.day, u.title, orDash(u.key), u.state, u.workout)
		for _, l := range u.lines {
			fmt.Fprintf(&b, "line %d %d %d %d\n", u.id, l[0], l[1], l[2])
		}
	}
	return b.String()
}

// finish saves the site and turns a failure raised by the call into its error.
func (c *Client) finish(err *error) {
	r := recover()
	if c.save != "" {
		_ = os.WriteFile(c.save, []byte(c.dump()+fmt.Sprintf("calls %d\n", c.calls)), 0o644)
	}
	if r != nil {
		f, ok := r.(failure)
		if !ok {
			panic(r)
		}
		*err = f.err
	}
}

func openCall[T any](c *Client, fn func() T) (out T, err error) {
	c.calls++
	c.clock++
	defer c.finish(&err)
	return fn(), nil
}

// call counts the call, ticks the clock, checks the session and, for a
// metered function, the rate limit, then runs fn with the athlete id.
func call[T any](c *Client, token string, metered bool, fn func(me int64) T) (out T, err error) {
	c.calls++
	c.clock++
	defer c.finish(&err)
	me := c.session(token)
	if metered {
		c.meter()
	}
	return fn(me), nil
}

func do(c *Client, token string, metered bool, fn func(me int64)) error {
	_, err := call(c, token, metered, func(me int64) bool {
		fn(me)
		return true
	})
	return err
}

func (c *Client) session(token string) int64 {
	s, ok := c.sessions[token]
	if !ok {
		fail(ErrUnauthorized, "no such session")
	}
	if c.ttl > 0 && s.uses >= c.ttl {
		delete(c.sessions, token)
		fail(ErrExpired, "session expired")
	}
	s.uses++
	return s.athlete
}

func floorDiv(a, b int64) int64 {
	q := a / b
	if a%b != 0 && a < 0 {
		q--
	}
	return q
}

func (c *Client) meter() {
	if c.limit[0] == 0 {
		return
	}
	w := floorDiv(c.clock-1, c.limit[1])
	if w != c.window {
		c.window, c.used = w, 0
	}
	if c.used >= c.limit[0] {
		fail(ErrRateLimited, "rate limited")
	}
	c.used++
}

func (c *Client) fault(op string) string {
	c.tally[op]++
	return c.faults[fmt.Sprintf("%s %d", op, c.tally[op])]
}

func (c *Client) newID() int64 {
	c.nextID++
	return c.nextID - 1
}

func (c *Client) athlete(id int64) *athleteRow { return lookup(c.athletes, id, "athlete") }

func (c *Client) workout(id int64) *workoutRow { return lookup(c.workouts, id, "workout") }

func (c *Client) club(id int64) *clubRow { return lookup(c.clubs, id, "club") }

func (c *Client) exercise(id int64) *Exercise { return lookup(c.exercises, id, "exercise") }

func (c *Client) hasFollow(a, b int64) bool { return hasPair(c.follows, a, b) >= 0 }

func (c *Client) canSee(me, athlete int64) bool {
	return athlete == me || !c.athletes[athlete].hidden || c.hasFollow(athlete, me)
}

func (c *Client) see(me, athlete int64) {
	if !c.canSee(me, athlete) {
		fail(ErrDenied, "hidden athlete")
	}
}

func own(me, athlete int64) {
	if athlete != me {
		fail(ErrDenied, "not yours")
	}
}

func (c *Client) member(club, athlete int64) *memberRow {
	for i := range c.members {
		if c.members[i].club == club && c.members[i].athlete == athlete {
			return &c.members[i]
		}
	}
	return nil
}

func (c *Client) role(club, athlete int64) string {
	if m := c.member(club, athlete); m != nil {
		return m.role
	}
	return ""
}

func (c *Client) isAdmin(club, athlete int64) bool {
	r := c.role(club, athlete)
	return r == "owner" || r == "admin"
}

func (c *Client) dropMember(club, athlete int64) {
	out := c.members[:0]
	for _, m := range c.members {
		if m.club != club || m.athlete != athlete {
			out = append(out, m)
		}
	}
	c.members = out
}

func (c *Client) tagIndex(w int64, tag string) int {
	for i, t := range c.tags {
		if t.workout == w && t.tag == tag {
			return i
		}
	}
	return -1
}

// target is the athlete whose visibility guards a comment target, or 0 for a club.
func (c *Client) target(kind string, target int64) int64 {
	switch kind {
	case "workout":
		return c.workout(target).athlete
	case "record":
		return lookup(c.records, target, "record").Athlete
	}
	c.club(target)
	return 0
}

func (c *Client) seeTarget(me int64, kind string, target int64) {
	if owner := c.target(kind, target); owner != 0 {
		c.see(me, owner)
	}
}

func (c *Client) setsOf(w int64) []*Set {
	out := []*Set{}
	for _, s := range rows(c.sets) {
		if s.Workout == w {
			out = append(out, s)
		}
	}
	return out
}

func athleteView(a *athleteRow) Athlete { return Athlete{a.id, a.handle, a.name, a.hidden} }

func (c *Client) workoutViews(ws []*workoutRow) []Workout {
	counts := map[int64]int64{}
	for _, s := range c.sets {
		counts[s.Workout]++
	}
	out := []Workout{}
	for _, w := range ws {
		out = append(out, Workout{w.id, w.athlete, w.day, w.title, w.key, counts[w.id]})
	}
	return out
}

func (c *Client) clubView(k *clubRow) Club {
	n := int64(0)
	for _, m := range c.members {
		if m.club == k.id {
			n++
		}
	}
	return Club{k.id, k.name, k.owner, k.open, n}
}

func (c *Client) clubViews(ks []*clubRow) []Club {
	out := []Club{}
	for _, k := range ks {
		out = append(out, c.clubView(k))
	}
	return out
}

func uploadView(u *uploadRow) Upload {
	return Upload{u.id, u.day, u.title, u.key, u.state, u.workout, int64(len(u.lines))}
}

func values[T any](ps []*T) []T {
	out := []T{}
	for _, p := range ps {
		out = append(out, *p)
	}
	return out
}

func filter[T any](items []*T, keep func(*T) bool) []*T {
	out := []*T{}
	for _, x := range items {
		if keep(x) {
			out = append(out, x)
		}
	}
	return out
}

// bump raises the athlete's record for the exercise if the set beats it.
func (c *Client) bump(athlete, exercise, grams, reps, day, workout int64) {
	for _, r := range c.records {
		if r.Athlete == athlete && r.Exercise == exercise {
			if grams > r.Grams || (grams == r.Grams && reps > r.Reps) {
				r.Grams, r.Reps, r.Day, r.Workout = grams, reps, day, workout
			}
			return
		}
	}
	id := c.newID()
	c.records[id] = &Record{id, athlete, exercise, grams, reps, day, workout}
}

func (c *Client) addSet(w *workoutRow, exercise, grams, reps int64) int64 {
	id := c.newID()
	c.sets[id] = &Set{id, w.id, exercise, grams, reps}
	c.bump(w.athlete, exercise, grams, reps, w.day, w.id)
	return id
}

func (c *Client) makeWorkout(athlete, day int64, title, key string) *workoutRow {
	w := &workoutRow{c.newID(), athlete, day, title, key}
	c.workouts[w.id] = w
	return w
}

func (c *Client) findAthlete(handle string) *athleteRow {
	for _, a := range c.athletes {
		if a.handle == handle {
			return a
		}
	}
	return nil
}

func (c *Client) clubIDByName(name string) *clubRow {
	for _, k := range c.clubs {
		if k.name == name {
			return k
		}
	}
	return nil
}

func (c *Client) upload(me, id int64) *uploadRow {
	u := lookup(c.uploads, id, "upload")
	own(me, u.athlete)
	return u
}

// Sessions and the site.

// @@ll_register creates an athlete and returns its id.
func (c *Client) @@ll_register(«handle string, password string, name string») (int64, error) {
	return openCall(c, func() int64 {
		checkSlug(handle)
		checkWord(password)
		checkWord(name)
		if c.findAthlete(handle) != nil {
			fail(ErrConflict, "handle %s taken", handle)
		}
		id := c.newID()
		c.athletes[id] = &athleteRow{id, handle, password, name, false}
		return id
	})
}

// @@ll_login starts a session and returns its token.
func (c *Client) @@ll_login(«handle string, password string») (string, error) {
	return openCall(c, func() string {
		checkSlug(handle)
		checkWord(password)
		a := c.findAthlete(handle)
		if a == nil || a.password != password {
			fail(ErrDenied, "bad credentials")
		}
		c.logins++
		token := fmt.Sprintf("tok%d", c.logins)
		c.sessions[token] = &session{athlete: a.id}
		return token
	})
}

// @@ll_logout ends the session.
func (c *Client) @@ll_logout(«token string») error {
	return do(c, token, false, func(int64) { delete(c.sessions, token) })
}

// @@ll_whoami returns your athlete id.
func (c *Client) @@ll_whoami(«token string») (int64, error) {
	return call(c, token, true, func(me int64) int64 { return me })
}

// @@ll_today returns the site's current day.
func (c *Client) @@ll_today(«token string») (int64, error) {
	return call(c, token, true, func(int64) int64 { return c.today })
}

// @@ll_quota returns how many more metered calls the window allows, or -1.
func (c *Client) @@ll_quota(«token string») (int64, error) {
	return call(c, token, false, func(int64) int64 {
		if c.limit[0] == 0 {
			return -1
		}
		if floorDiv(c.clock-1, c.limit[1]) != c.window {
			return c.limit[0]
		}
		return c.limit[0] - c.used
	})
}

// @@ll_retry_after returns how many ticks to wait before a metered call succeeds.
func (c *Client) @@ll_retry_after(«token string») (int64, error) {
	return call(c, token, false, func(int64) int64 {
		if c.limit[0] == 0 {
			return 0
		}
		w := floorDiv(c.clock-1, c.limit[1])
		if w != c.window || c.used < c.limit[0] {
			return 0
		}
		return (w+1)*c.limit[1] - c.clock
	})
}

// @@ll_wait lets ticks pass.
func (c *Client) @@ll_wait(«token string, ticks int64») error {
	return do(c, token, false, func(int64) {
		checkRange(ticks, 1, maxWait, "ticks")
		c.clock += ticks - 1
	})
}

// Athletes.

// @@ll_athlete_get returns an athlete.
func (c *Client) @@ll_athlete_get(«token string, athlete int64») (Athlete, error) {
	return call(c, token, true, func(int64) Athlete { return athleteView(c.athlete(athlete)) })
}

// @@ll_athlete_find returns the athlete with a handle.
func (c *Client) @@ll_athlete_find(«token string, handle string») (Athlete, error) {
	return call(c, token, true, func(int64) Athlete {
		checkSlug(handle)
		a := c.findAthlete(handle)
		if a == nil {
			fail(ErrNotFound, "no athlete %s", handle)
		}
		return athleteView(a)
	})
}

// @@ll_athletes_get_many returns athletes by id.
func (c *Client) @@ll_athletes_get_many(«token string, ids []int64») ([]Athlete, error) {
	return call(c, token, true, func(int64) []Athlete {
		out := []Athlete{}
		for _, id := range idList(ids, batchMax) {
			out = append(out, athleteView(c.athlete(id)))
		}
		return out
	})
}

func athleteViews(as []*athleteRow) []Athlete {
	out := []Athlete{}
	for _, a := range as {
		out = append(out, athleteView(a))
	}
	return out
}

// @@ll_athletes_list returns a page of athletes by id.
func (c *Client) @@ll_athletes_list(«token string, cursor string, limit int64») (Page[Athlete], error) {
	return call(c, token, true, func(int64) Page[Athlete] {
		off := cursorOffset(cursor, limit)
		return slice(athleteViews(rows(c.athletes)), off, limit)
	})
}

// @@ll_athletes_search returns a page of athletes whose handle starts with prefix, by handle.
func (c *Client) @@ll_athletes_search(«token string, prefix string, cursor string, limit int64») (Page[Athlete], error) {
	return call(c, token, true, func(int64) Page[Athlete] {
		off := cursorOffset(cursor, limit)
		if prefix != "" {
			checkSlug(prefix)
		}
		as := filter(rows(c.athletes), func(a *athleteRow) bool { return strings.HasPrefix(a.handle, prefix) })
		sort.Slice(as, func(i, j int) bool { return as[i].handle < as[j].handle })
		return slice(athleteViews(as), off, limit)
	})
}

// @@ll_athlete_rename sets your display name.
func (c *Client) @@ll_athlete_rename(«token string, name string») error {
	return do(c, token, true, func(me int64) {
		checkWord(name)
		c.athletes[me].name = name
	})
}

// @@ll_athlete_set_hidden hides or shows your training.
func (c *Client) @@ll_athlete_set_hidden(«token string, hidden bool») error {
	return do(c, token, true, func(me int64) { c.athletes[me].hidden = hidden })
}

// @@ll_athlete_stats returns an athlete's training totals.
func (c *Client) @@ll_athlete_stats(«token string, athlete int64») (Stats, error) {
	return call(c, token, true, func(me int64) Stats {
		c.athlete(athlete)
		c.see(me, athlete)
		var st Stats
		mine := map[int64]bool{}
		for _, w := range c.workouts {
			if w.athlete == athlete {
				mine[w.id] = true
				st.Workouts++
			}
		}
		for _, s := range c.sets {
			if mine[s.Workout] {
				st.Sets++
				st.Volume += s.Grams * s.Reps
			}
		}
		for _, r := range c.records {
			if r.Athlete == athlete {
				st.Records++
			}
		}
		return st
	})
}

// Exercises.

// @@ll_exercise_get returns an exercise.
func (c *Client) @@ll_exercise_get(«token string, exercise int64») (Exercise, error) {
	return call(c, token, true, func(int64) Exercise { return *c.exercise(exercise) })
}

// @@ll_exercise_find returns the exercise with a name.
func (c *Client) @@ll_exercise_find(«token string, name string») (Exercise, error) {
	return call(c, token, true, func(int64) Exercise {
		checkSlug(name)
		for _, e := range c.exercises {
			if e.Name == name {
				return *e
			}
		}
		fail(ErrNotFound, "no exercise %s", name)
		return Exercise{}
	})
}

// @@ll_exercises_get_many returns exercises by id.
func (c *Client) @@ll_exercises_get_many(«token string, ids []int64») ([]Exercise, error) {
	return call(c, token, true, func(int64) []Exercise {
		out := []Exercise{}
		for _, id := range idList(ids, batchMax) {
			out = append(out, *c.exercise(id))
		}
		return out
	})
}

// @@ll_exercises_list returns a page of exercises by id.
func (c *Client) @@ll_exercises_list(«token string, cursor string, limit int64») (Page[Exercise], error) {
	return call(c, token, true, func(int64) Page[Exercise] {
		off := cursorOffset(cursor, limit)
		return slice(values(rows(c.exercises)), off, limit)
	})
}

// @@ll_exercises_in_group returns a page of a group's exercises by name.
func (c *Client) @@ll_exercises_in_group(«token string, group string, cursor string, limit int64») (Page[Exercise], error) {
	return call(c, token, true, func(int64) Page[Exercise] {
		off := cursorOffset(cursor, limit)
		checkSlug(group)
		es := filter(rows(c.exercises), func(e *Exercise) bool { return e.Group == group })
		sort.Slice(es, func(i, j int) bool { return es[i].Name < es[j].Name })
		return slice(values(es), off, limit)
	})
}

// @@ll_exercise_create adds an exercise to the catalog and returns its id.
func (c *Client) @@ll_exercise_create(«token string, name string, group string») (int64, error) {
	return call(c, token, true, func(int64) int64 {
		checkSlug(name)
		checkSlug(group)
		for _, e := range c.exercises {
			if e.Name == name {
				fail(ErrConflict, "exercise %s exists", name)
			}
		}
		id := c.newID()
		c.exercises[id] = &Exercise{id, name, group}
		return id
	})
}

// Workouts.

// @@ll_workout_create creates an empty workout of yours and returns its id.
func (c *Client) @@ll_workout_create(«token string, day int64, title string») (int64, error) {
	return call(c, token, true, func(me int64) int64 {
		checkDay(day)
		checkWord(title)
		return c.makeWorkout(me, day, title, "").id
	})
}

// @@ll_workout_get returns a workout.
func (c *Client) @@ll_workout_get(«token string, workout int64») (Workout, error) {
	return call(c, token, true, func(me int64) Workout {
		w := c.workout(workout)
		c.see(me, w.athlete)
		return c.workoutViews([]*workoutRow{w})[0]
	})
}

// @@ll_workout_find returns the athlete's workout with a key.
func (c *Client) @@ll_workout_find(«token string, athlete int64, key string») (Workout, error) {
	return call(c, token, true, func(me int64) Workout {
		checkWord(key)
		c.athlete(athlete)
		c.see(me, athlete)
		for _, w := range c.workouts {
			if w.athlete == athlete && w.key == key {
				return c.workoutViews([]*workoutRow{w})[0]
			}
		}
		fail(ErrNotFound, "no workout with key %s", key)
		return Workout{}
	})
}

// @@ll_workouts_get_many returns workouts by id.
func (c *Client) @@ll_workouts_get_many(«token string, ids []int64») ([]Workout, error) {
	return call(c, token, true, func(me int64) []Workout {
		ws := []*workoutRow{}
		for _, id := range idList(ids, batchMax) {
			ws = append(ws, c.workout(id))
		}
		for _, w := range ws {
			c.see(me, w.athlete)
		}
		return c.workoutViews(ws)
	})
}

// @@ll_workouts_list returns a page of the athlete's workouts on days first to last, by day then id.
func (c *Client) @@ll_workouts_list(«token string, athlete int64, first int64, last int64, cursor string, limit int64») (Page[Workout], error) {
	return call(c, token, true, func(me int64) Page[Workout] {
		off := cursorOffset(cursor, limit)
		checkDay(first)
		checkDay(last)
		if first > last {
			fail(ErrInvalid, "first day after last")
		}
		c.athlete(athlete)
		c.see(me, athlete)
		ws := filter(rows(c.workouts), func(w *workoutRow) bool {
			return w.athlete == athlete && w.day >= first && w.day <= last
		})
		sort.SliceStable(ws, func(i, j int) bool { return ws[i].day < ws[j].day })
		return slice(c.workoutViews(ws), off, limit)
	})
}

// @@ll_feed returns a page of the workouts of athletes you follow, latest first.
func (c *Client) @@ll_feed(«token string, cursor string, limit int64») (Page[Workout], error) {
	return call(c, token, true, func(me int64) Page[Workout] {
		off := cursorOffset(cursor, limit)
		ws := filter(rows(c.workouts), func(w *workoutRow) bool {
			return c.hasFollow(me, w.athlete) && c.canSee(me, w.athlete)
		})
		sort.Slice(ws, func(i, j int) bool {
			if ws[i].day != ws[j].day {
				return ws[i].day > ws[j].day
			}
			return ws[i].id > ws[j].id
		})
		return slice(c.workoutViews(ws), off, limit)
	})
}

// @@ll_workout_rename sets a workout's title.
func (c *Client) @@ll_workout_rename(«token string, workout int64, title string») error {
	return do(c, token, true, func(me int64) {
		checkWord(title)
		w := c.workout(workout)
		own(me, w.athlete)
		w.title = title
	})
}

// @@ll_workout_move sets a workout's day.
func (c *Client) @@ll_workout_move(«token string, workout int64, day int64») error {
	return do(c, token, true, func(me int64) {
		checkDay(day)
		w := c.workout(workout)
		own(me, w.athlete)
		w.day = day
	})
}

// @@ll_workout_delete deletes a workout with its sets, tags and comments.
func (c *Client) @@ll_workout_delete(«token string, workout int64») error {
	return do(c, token, true, func(me int64) {
		w := c.workout(workout)
		own(me, w.athlete)
		delete(c.workouts, w.id)
		for _, s := range c.setsOf(w.id) {
			delete(c.sets, s.ID)
		}
		tags := []tagRow{}
		for _, t := range c.tags {
			if t.workout != w.id {
				tags = append(tags, t)
			}
		}
		c.tags = tags
		for id, k := range c.comments {
			if k.Kind == "workout" && k.Target == w.id {
				delete(c.comments, id)
			}
		}
	})
}

// @@ll_workout_copy copies a workout you can see into a new one of yours and returns its id.
func (c *Client) @@ll_workout_copy(«token string, workout int64, day int64») (int64, error) {
	return call(c, token, true, func(me int64) int64 {
		checkDay(day)
		src := c.workout(workout)
		c.see(me, src.athlete)
		w := c.makeWorkout(me, day, src.title, "")
		for _, s := range c.setsOf(src.id) {
			c.addSet(w, s.Exercise, s.Grams, s.Reps)
		}
		return w.id
	})
}

// @@ll_workout_tag adds a tag to a workout.
func (c *Client) @@ll_workout_tag(«token string, workout int64, tag string») error {
	return do(c, token, true, func(me int64) {
		checkSlug(tag)
		w := c.workout(workout)
		own(me, w.athlete)
		if c.tagIndex(w.id, tag) >= 0 {
			fail(ErrConflict, "already tagged %s", tag)
		}
		n := 0
		for _, t := range c.tags {
			if t.workout == w.id {
				n++
			}
		}
		if n >= tagsMax {
			fail(ErrConflict, "too many tags")
		}
		c.tags = append(c.tags, tagRow{w.id, tag})
	})
}

// @@ll_workout_untag removes a tag from a workout.
func (c *Client) @@ll_workout_untag(«token string, workout int64, tag string») error {
	return do(c, token, true, func(me int64) {
		checkSlug(tag)
		w := c.workout(workout)
		own(me, w.athlete)
		i := c.tagIndex(w.id, tag)
		if i < 0 {
			fail(ErrNotFound, "not tagged %s", tag)
		}
		c.tags = append(c.tags[:i], c.tags[i+1:]...)
	})
}

// @@ll_workout_tags returns a workout's tags in ascending order.
func (c *Client) @@ll_workout_tags(«token string, workout int64») ([]string, error) {
	return call(c, token, true, func(me int64) []string {
		w := c.workout(workout)
		c.see(me, w.athlete)
		out := []string{}
		for _, t := range c.tags {
			if t.workout == w.id {
				out = append(out, t.tag)
			}
		}
		sort.Strings(out)
		return out
	})
}

// @@ll_workouts_tagged returns a page of the athlete's workouts with a tag, by id.
func (c *Client) @@ll_workouts_tagged(«token string, athlete int64, tag string, cursor string, limit int64») (Page[Workout], error) {
	return call(c, token, true, func(me int64) Page[Workout] {
		off := cursorOffset(cursor, limit)
		checkSlug(tag)
		c.athlete(athlete)
		c.see(me, athlete)
		ws := filter(rows(c.workouts), func(w *workoutRow) bool {
			return w.athlete == athlete && c.tagIndex(w.id, tag) >= 0
		})
		return slice(c.workoutViews(ws), off, limit)
	})
}

// Sets.

// @@ll_set_add adds a set to a workout and returns its id.
func (c *Client) @@ll_set_add(«token string, workout int64, exercise int64, grams int64, reps int64») (int64, error) {
	return call(c, token, true, func(me int64) int64 {
		checkLoad(grams, reps)
		w := c.workout(workout)
		c.exercise(exercise)
		own(me, w.athlete)
		if len(c.setsOf(w.id)) >= setsMax {
			fail(ErrConflict, "workout is full")
		}
		return c.addSet(w, exercise, grams, reps)
	})
}

// @@ll_set_get returns a set.
func (c *Client) @@ll_set_get(«token string, set int64») (Set, error) {
	return call(c, token, true, func(me int64) Set {
		s := lookup(c.sets, set, "set")
		c.see(me, c.workouts[s.Workout].athlete)
		return *s
	})
}

// @@ll_set_update changes a set's weight and reps.
func (c *Client) @@ll_set_update(«token string, set int64, grams int64, reps int64») error {
	return do(c, token, true, func(me int64) {
		checkLoad(grams, reps)
		s := lookup(c.sets, set, "set")
		w := c.workouts[s.Workout]
		own(me, w.athlete)
		s.Grams, s.Reps = grams, reps
		c.bump(w.athlete, s.Exercise, grams, reps, w.day, w.id)
	})
}

// @@ll_set_delete deletes a set.
func (c *Client) @@ll_set_delete(«token string, set int64») error {
	return do(c, token, true, func(me int64) {
		s := lookup(c.sets, set, "set")
		own(me, c.workouts[s.Workout].athlete)
		delete(c.sets, s.ID)
	})
}

// @@ll_sets_list returns a page of a workout's sets by id.
func (c *Client) @@ll_sets_list(«token string, workout int64, cursor string, limit int64») (Page[Set], error) {
	return call(c, token, true, func(me int64) Page[Set] {
		off := cursorOffset(cursor, limit)
		w := c.workout(workout)
		c.see(me, w.athlete)
		return slice(values(c.setsOf(w.id)), off, limit)
	})
}

// @@ll_sets_for_workouts returns every set of up to 20 workouts, by workout id then set id.
func (c *Client) @@ll_sets_for_workouts(«token string, ids []int64») ([]Set, error) {
	return call(c, token, true, func(me int64) []Set {
		ws := []*workoutRow{}
		for _, id := range idList(ids, setBatchMax) {
			ws = append(ws, c.workout(id))
		}
		out := []Set{}
		for _, w := range ws {
			c.see(me, w.athlete)
		}
		for _, w := range ws {
			out = append(out, values(c.setsOf(w.id))...)
		}
		return out
	})
}

// @@ll_sets_by_exercise returns a page of the athlete's sets of an exercise, by id.
func (c *Client) @@ll_sets_by_exercise(«token string, athlete int64, exercise int64, cursor string, limit int64») (Page[Set], error) {
	return call(c, token, true, func(me int64) Page[Set] {
		off := cursorOffset(cursor, limit)
		c.athlete(athlete)
		c.exercise(exercise)
		c.see(me, athlete)
		ss := filter(rows(c.sets), func(s *Set) bool {
			return s.Exercise == exercise && c.workouts[s.Workout].athlete == athlete
		})
		return slice(values(ss), off, limit)
	})
}

// Personal records.

func byExercise(rs []*Record) []Record {
	sort.Slice(rs, func(i, j int) bool { return rs[i].Exercise < rs[j].Exercise })
	return values(rs)
}

// @@ll_record_get returns a record.
func (c *Client) @@ll_record_get(«token string, record int64») (Record, error) {
	return call(c, token, true, func(me int64) Record {
		r := lookup(c.records, record, "record")
		c.see(me, r.Athlete)
		return *r
	})
}

// @@ll_record_find returns the athlete's record for an exercise.
func (c *Client) @@ll_record_find(«token string, athlete int64, exercise int64») (Record, error) {
	return call(c, token, true, func(me int64) Record {
		c.athlete(athlete)
		c.exercise(exercise)
		c.see(me, athlete)
		for _, r := range c.records {
			if r.Athlete == athlete && r.Exercise == exercise {
				return *r
			}
		}
		fail(ErrNotFound, "no record")
		return Record{}
	})
}

// @@ll_records_get_many returns records by id.
func (c *Client) @@ll_records_get_many(«token string, ids []int64») ([]Record, error) {
	return call(c, token, true, func(me int64) []Record {
		rs := []*Record{}
		for _, id := range idList(ids, batchMax) {
			rs = append(rs, lookup(c.records, id, "record"))
		}
		for _, r := range rs {
			c.see(me, r.Athlete)
		}
		return values(rs)
	})
}

// @@ll_records_list returns a page of the athlete's records by exercise id.
func (c *Client) @@ll_records_list(«token string, athlete int64, cursor string, limit int64») (Page[Record], error) {
	return call(c, token, true, func(me int64) Page[Record] {
		off := cursorOffset(cursor, limit)
		c.athlete(athlete)
		c.see(me, athlete)
		rs := filter(rows(c.records), func(r *Record) bool { return r.Athlete == athlete })
		return slice(byExercise(rs), off, limit)
	})
}

// @@ll_records_since returns a page of the athlete's records from a day on, by exercise id.
func (c *Client) @@ll_records_since(«token string, athlete int64, day int64, cursor string, limit int64») (Page[Record], error) {
	return call(c, token, true, func(me int64) Page[Record] {
		off := cursorOffset(cursor, limit)
		checkDay(day)
		c.athlete(athlete)
		c.see(me, athlete)
		rs := filter(rows(c.records), func(r *Record) bool { return r.Athlete == athlete && r.Day >= day })
		return slice(byExercise(rs), off, limit)
	})
}

// Clubs.

// @@ll_club_create founds a club you own and returns its id.
func (c *Client) @@ll_club_create(«token string, name string, open bool») (int64, error) {
	return call(c, token, true, func(me int64) int64 {
		checkSlug(name)
		if c.clubIDByName(name) != nil {
			fail(ErrConflict, "club %s exists", name)
		}
		id := c.newID()
		c.clubs[id] = &clubRow{id, name, me, open}
		c.members = append(c.members, memberRow{id, me, "owner", c.today})
		return id
	})
}

// @@ll_club_get returns a club.
func (c *Client) @@ll_club_get(«token string, club int64») (Club, error) {
	return call(c, token, true, func(int64) Club { return c.clubView(c.club(club)) })
}

// @@ll_club_find returns the club with a name.
func (c *Client) @@ll_club_find(«token string, name string») (Club, error) {
	return call(c, token, true, func(int64) Club {
		checkSlug(name)
		k := c.clubIDByName(name)
		if k == nil {
			fail(ErrNotFound, "no club %s", name)
		}
		return c.clubView(k)
	})
}

// @@ll_clubs_list returns a page of clubs by id.
func (c *Client) @@ll_clubs_list(«token string, cursor string, limit int64») (Page[Club], error) {
	return call(c, token, true, func(int64) Page[Club] {
		off := cursorOffset(cursor, limit)
		return slice(c.clubViews(rows(c.clubs)), off, limit)
	})
}

// @@ll_clubs_of returns a page of the clubs an athlete belongs to, by id.
func (c *Client) @@ll_clubs_of(«token string, athlete int64, cursor string, limit int64») (Page[Club], error) {
	return call(c, token, true, func(int64) Page[Club] {
		off := cursorOffset(cursor, limit)
		c.athlete(athlete)
		ks := filter(rows(c.clubs), func(k *clubRow) bool { return c.member(k.id, athlete) != nil })
		return slice(c.clubViews(ks), off, limit)
	})
}

// @@ll_club_join joins an open club or one that invited you.
func (c *Client) @@ll_club_join(«token string, club int64») error {
	return do(c, token, true, func(me int64) {
		k := c.club(club)
		member := c.member(k.id, me) != nil
		invited := hasPair(c.invites, k.id, me)
		if !k.open && !member && invited < 0 {
			fail(ErrDenied, "club is closed")
		}
		if member {
			fail(ErrConflict, "already a member")
		}
		if invited >= 0 {
			c.invites = append(c.invites[:invited], c.invites[invited+1:]...)
		}
		c.members = append(c.members, memberRow{k.id, me, "member", c.today})
	})
}

// @@ll_club_leave leaves a club.
func (c *Client) @@ll_club_leave(«token string, club int64») error {
	return do(c, token, true, func(me int64) {
		k := c.club(club)
		switch c.role(k.id, me) {
		case "":
			fail(ErrNotFound, "not a member")
		case "owner":
			fail(ErrConflict, "the owner cannot leave")
		}
		c.dropMember(k.id, me)
	})
}

// @@ll_club_members returns a page of a club's members by athlete id.
func (c *Client) @@ll_club_members(«token string, club int64, cursor string, limit int64») (Page[Member], error) {
	return call(c, token, true, func(int64) Page[Member] {
		off := cursorOffset(cursor, limit)
		k := c.club(club)
		out := []Member{}
		for _, m := range c.members {
			if m.club == k.id {
				out = append(out, Member{m.athlete, m.role, m.since})
			}
		}
		sort.Slice(out, func(i, j int) bool { return out[i].Athlete < out[j].Athlete })
		return slice(out, off, limit)
	})
}

// @@ll_club_role returns a member's role.
func (c *Client) @@ll_club_role(«token string, club int64, athlete int64») (string, error) {
	return call(c, token, true, func(int64) string {
		k := c.club(club)
		c.athlete(athlete)
		r := c.role(k.id, athlete)
		if r == "" {
			fail(ErrNotFound, "not a member")
		}
		return r
	})
}

// @@ll_club_set_role makes a member an admin or a plain member.
func (c *Client) @@ll_club_set_role(«token string, club int64, athlete int64, role string») error {
	return do(c, token, true, func(me int64) {
		if role != "admin" && role != "member" {
			fail(ErrInvalid, "bad role %q", role)
		}
		k := c.club(club)
		c.athlete(athlete)
		m := c.member(k.id, athlete)
		if m == nil {
			fail(ErrNotFound, "not a member")
		}
		if k.owner != me {
			fail(ErrDenied, "not the owner")
		}
		if athlete == k.owner {
			fail(ErrConflict, "the owner keeps its role")
		}
		m.role = role
	})
}

// @@ll_club_kick removes a member.
func (c *Client) @@ll_club_kick(«token string, club int64, athlete int64») error {
	return do(c, token, true, func(me int64) {
		k := c.club(club)
		c.athlete(athlete)
		target := c.role(k.id, athlete)
		if target == "" {
			fail(ErrNotFound, "not a member")
		}
		mine := c.role(k.id, me)
		if mine != "owner" && !(mine == "admin" && target == "member") {
			fail(ErrDenied, "not allowed")
		}
		if target == "owner" {
			fail(ErrConflict, "the owner cannot be removed")
		}
		c.dropMember(k.id, athlete)
	})
}

// @@ll_club_invite invites an athlete to a club.
func (c *Client) @@ll_club_invite(«token string, club int64, athlete int64») error {
	return do(c, token, true, func(me int64) {
		k := c.club(club)
		c.athlete(athlete)
		if !c.isAdmin(k.id, me) {
			fail(ErrDenied, "not an admin")
		}
		if c.role(k.id, athlete) != "" || hasPair(c.invites, k.id, athlete) >= 0 {
			fail(ErrConflict, "already a member or invited")
		}
		c.invites = append(c.invites, [2]int64{k.id, athlete})
	})
}

// @@ll_club_invites returns a page of the ids of invited athletes, ascending.
func (c *Client) @@ll_club_invites(«token string, club int64, cursor string, limit int64») (Page[int64], error) {
	return call(c, token, true, func(me int64) Page[int64] {
		off := cursorOffset(cursor, limit)
		k := c.club(club)
		if !c.isAdmin(k.id, me) {
			fail(ErrDenied, "not an admin")
		}
		ids := []int64{}
		for _, p := range c.invites {
			if p[0] == k.id {
				ids = append(ids, p[1])
			}
		}
		sort.Slice(ids, func(i, j int) bool { return ids[i] < ids[j] })
		return slice(ids, off, limit)
	})
}

// @@ll_club_rename renames a club you own.
func (c *Client) @@ll_club_rename(«token string, club int64, name string») error {
	return do(c, token, true, func(me int64) {
		checkSlug(name)
		k := c.club(club)
		if k.owner != me {
			fail(ErrDenied, "not the owner")
		}
		if c.clubIDByName(name) != nil {
			fail(ErrConflict, "club %s exists", name)
		}
		k.name = name
	})
}

// @@ll_club_transfer makes a member the owner of a club you own.
func (c *Client) @@ll_club_transfer(«token string, club int64, athlete int64») error {
	return do(c, token, true, func(me int64) {
		k := c.club(club)
		c.athlete(athlete)
		m := c.member(k.id, athlete)
		if m == nil {
			fail(ErrNotFound, "not a member")
		}
		if k.owner != me {
			fail(ErrDenied, "not the owner")
		}
		if athlete == me {
			fail(ErrConflict, "already the owner")
		}
		c.member(k.id, me).role = "admin"
		m.role = "owner"
		k.owner = athlete
	})
}

// Comments.

// @@ll_comment_post comments on a workout, a record or a club and returns the comment's id.
func (c *Client) @@ll_comment_post(«token string, kind string, target int64, text string») (int64, error) {
	return call(c, token, true, func(me int64) int64 {
		checkKind(kind)
		checkText(text)
		owner := c.target(kind, target)
		if kind == "club" {
			if c.role(target, me) == "" {
				fail(ErrDenied, "not a member")
			}
		} else {
			c.see(me, owner)
		}
		f := c.fault("post")
		if f == "retryable" || f == "failed" {
			fail(ErrRetryable, "try again")
		}
		id := c.newID()
		c.comments[id] = &Comment{id, me, kind, target, c.today, text}
		if f == "lost" {
			fail(ErrRetryable, "try again")
		}
		return id
	})
}

// @@ll_comment_get returns a comment.
func (c *Client) @@ll_comment_get(«token string, comment int64») (Comment, error) {
	return call(c, token, true, func(me int64) Comment {
		k := lookup(c.comments, comment, "comment")
		c.seeTarget(me, k.Kind, k.Target)
		return *k
	})
}

// @@ll_comment_edit replaces the text of your comment.
func (c *Client) @@ll_comment_edit(«token string, comment int64, text string») error {
	return do(c, token, true, func(me int64) {
		checkText(text)
		k := lookup(c.comments, comment, "comment")
		own(me, k.Author)
		k.Text = text
	})
}

// @@ll_comment_delete deletes a comment.
func (c *Client) @@ll_comment_delete(«token string, comment int64») error {
	return do(c, token, true, func(me int64) {
		k := lookup(c.comments, comment, "comment")
		owner := c.target(k.Kind, k.Target)
		allowed := owner == me
		if k.Kind == "club" {
			allowed = c.isAdmin(k.Target, me)
		}
		if k.Author != me && !allowed {
			fail(ErrDenied, "not allowed")
		}
		delete(c.comments, k.ID)
	})
}

// @@ll_comments_list returns a page of the comments on a target, by id.
func (c *Client) @@ll_comments_list(«token string, kind string, target int64, cursor string, limit int64») (Page[Comment], error) {
	return call(c, token, true, func(me int64) Page[Comment] {
		off := cursorOffset(cursor, limit)
		checkKind(kind)
		c.seeTarget(me, kind, target)
		ks := filter(rows(c.comments), func(k *Comment) bool { return k.Kind == kind && k.Target == target })
		return slice(values(ks), off, limit)
	})
}

// @@ll_comments_by returns a page of an athlete's comments you can see, by id.
func (c *Client) @@ll_comments_by(«token string, athlete int64, cursor string, limit int64») (Page[Comment], error) {
	return call(c, token, true, func(me int64) Page[Comment] {
		off := cursorOffset(cursor, limit)
		c.athlete(athlete)
		ks := filter(rows(c.comments), func(k *Comment) bool {
			owner := c.target(k.Kind, k.Target)
			return k.Author == athlete && (owner == 0 || c.canSee(me, owner))
		})
		return slice(values(ks), off, limit)
	})
}

// @@ll_comments_count returns how many comments a target has.
func (c *Client) @@ll_comments_count(«token string, kind string, target int64») (int64, error) {
	return call(c, token, true, func(me int64) int64 {
		checkKind(kind)
		c.seeTarget(me, kind, target)
		n := int64(0)
		for _, k := range c.comments {
			if k.Kind == kind && k.Target == target {
				n++
			}
		}
		return n
	})
}

// Follows.

// @@ll_follow follows an athlete.
func (c *Client) @@ll_follow(«token string, athlete int64») error {
	return do(c, token, true, func(me int64) {
		c.athlete(athlete)
		if athlete == me || c.hasFollow(me, athlete) {
			fail(ErrConflict, "cannot follow")
		}
		c.follows = append(c.follows, [2]int64{me, athlete})
	})
}

// @@ll_unfollow stops following an athlete.
func (c *Client) @@ll_unfollow(«token string, athlete int64») error {
	return do(c, token, true, func(me int64) {
		c.athlete(athlete)
		i := hasPair(c.follows, me, athlete)
		if i < 0 {
			fail(ErrNotFound, "not following")
		}
		c.follows = append(c.follows[:i], c.follows[i+1:]...)
	})
}

func (c *Client) followIDs(athlete int64, side int, cursor string, limit int64) Page[int64] {
	off := cursorOffset(cursor, limit)
	c.athlete(athlete)
	ids := []int64{}
	for _, p := range c.follows {
		if p[1-side] == athlete {
			ids = append(ids, p[side])
		}
	}
	sort.Slice(ids, func(i, j int) bool { return ids[i] < ids[j] })
	return slice(ids, off, limit)
}

// @@ll_followers returns a page of the ids of the athlete's followers, ascending.
func (c *Client) @@ll_followers(«token string, athlete int64, cursor string, limit int64») (Page[int64], error) {
	return call(c, token, true, func(int64) Page[int64] { return c.followIDs(athlete, 0, cursor, limit) })
}

// @@ll_following returns a page of the ids of the athletes the athlete follows, ascending.
func (c *Client) @@ll_following(«token string, athlete int64, cursor string, limit int64») (Page[int64], error) {
	return call(c, token, true, func(int64) Page[int64] { return c.followIDs(athlete, 1, cursor, limit) })
}

// @@ll_follows reports whether follower follows followee.
func (c *Client) @@ll_follows(«token string, follower int64, followee int64») (bool, error) {
	return call(c, token, true, func(int64) bool {
		c.athlete(follower)
		c.athlete(followee)
		return c.hasFollow(follower, followee)
	})
}

// Uploads.

// @@ll_upload_begin opens an upload of a workout of yours and returns its id.
func (c *Client) @@ll_upload_begin(«token string, day int64, title string, key string») (int64, error) {
	return call(c, token, true, func(me int64) int64 {
		checkDay(day)
		checkWord(title)
		if key != "" {
			checkWord(key)
			for _, w := range c.workouts {
				if w.athlete == me && w.key == key {
					fail(ErrConflict, "key %s in use", key)
				}
			}
			for _, u := range c.uploads {
				if u.athlete == me && u.key == key && u.state != "committed" {
					fail(ErrConflict, "key %s in use", key)
				}
			}
		}
		f := c.fault("begin")
		if f == "retryable" || f == "failed" {
			fail(ErrRetryable, "try again")
		}
		id := c.newID()
		c.uploads[id] = &uploadRow{id, me, day, title, key, "open", 0, nil}
		if f == "lost" {
			fail(ErrRetryable, "try again")
		}
		return id
	})
}

// @@ll_upload_add adds a line to an open upload and returns how many it has.
func (c *Client) @@ll_upload_add(«token string, upload int64, exercise int64, grams int64, reps int64») (int64, error) {
	return call(c, token, true, func(me int64) int64 {
		checkLoad(grams, reps)
		u := lookup(c.uploads, upload, "upload")
		c.exercise(exercise)
		own(me, u.athlete)
		if u.state != "open" {
			fail(ErrConflict, "upload is %s", u.state)
		}
		if len(u.lines) >= setsMax {
			fail(ErrConflict, "upload is full")
		}
		switch c.fault("add") {
		case "retryable":
			fail(ErrRetryable, "try again")
		case "failed":
			u.state = "failed"
			fail(ErrFailed, "upload damaged")
		case "lost":
			u.lines = append(u.lines, [3]int64{exercise, grams, reps})
			fail(ErrRetryable, "try again")
		}
		u.lines = append(u.lines, [3]int64{exercise, grams, reps})
		return int64(len(u.lines))
	})
}

// @@ll_upload_commit creates the upload's workout and returns its id.
func (c *Client) @@ll_upload_commit(«token string, upload int64») (int64, error) {
	return call(c, token, true, func(me int64) int64 {
		u := c.upload(me, upload)
		if u.state != "open" {
			fail(ErrConflict, "upload is %s", u.state)
		}
		if len(u.lines) == 0 {
			fail(ErrConflict, "upload is empty")
		}
		f := c.fault("commit")
		if f == "retryable" {
			fail(ErrRetryable, "try again")
		}
		if f == "failed" {
			u.state = "failed"
			fail(ErrFailed, "upload damaged")
		}
		w := c.makeWorkout(me, u.day, u.title, u.key)
		for _, l := range u.lines {
			c.addSet(w, l[0], l[1], l[2])
		}
		u.state, u.workout, u.lines = "committed", w.id, nil
		if f == "lost" {
			fail(ErrRetryable, "try again")
		}
		return w.id
	})
}

// @@ll_upload_abort deletes an open or failed upload.
func (c *Client) @@ll_upload_abort(«token string, upload int64») error {
	return do(c, token, true, func(me int64) {
		u := c.upload(me, upload)
		if u.state == "committed" {
			fail(ErrConflict, "upload is committed")
		}
		delete(c.uploads, u.id)
	})
}

// @@ll_upload_get returns one of your uploads.
func (c *Client) @@ll_upload_get(«token string, upload int64») (Upload, error) {
	return call(c, token, true, func(me int64) Upload { return uploadView(c.upload(me, upload)) })
}

// @@ll_uploads_list returns a page of your uploads by id.
func (c *Client) @@ll_uploads_list(«token string, cursor string, limit int64») (Page[Upload], error) {
	return call(c, token, true, func(me int64) Page[Upload] {
		off := cursorOffset(cursor, limit)
		out := []Upload{}
		for _, u := range rows(c.uploads) {
			if u.athlete == me {
				out = append(out, uploadView(u))
			}
		}
		return slice(out, off, limit)
	})
}

// Connect loads the site. It is not counted as a call.
func Connect() *Client {
	text, err := os.ReadFile(fixtureFile)
	if err != nil {
		text = nil
	}
	c := &Client{
		athletes: map[int64]*athleteRow{}, exercises: map[int64]*Exercise{}, workouts: map[int64]*workoutRow{},
		sets: map[int64]*Set{}, records: map[int64]*Record{}, clubs: map[int64]*clubRow{},
		comments: map[int64]*Comment{}, uploads: map[int64]*uploadRow{}, faults: map[string]string{},
		sessions: map[string]*session{}, tally: map[string]int64{}, window: -1, save: stateFile,
	}
	c.parse(string(text))
	return c
}
