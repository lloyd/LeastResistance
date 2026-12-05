// Package pulse runs event streams on a virtual clock. See pulse.md.
package pulse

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
	fixtureFile = "pulse_fixture.txt"
	stateFile   = "pulse_state.txt"
	lim         = int64(1_000_000_000_000)
	maxCount    = 100
)

// Sentinels for errors.Is; every returned error wraps exactly one.
var (
	ErrInvalid   = errors.New("invalid")
	ErrNotFound  = errors.New("not_found")
	ErrConflict  = errors.New("conflict")
	ErrRetryable = errors.New("retryable")
)

var nameRe = regexp.MustCompile(`^[a-z0-9_]{1,16}$`)

// Event is one emitted value.
type Event struct {
	ID    int64
	Tick  int64
	Value int64
}

// Due is one scheduled value and the tick it is due at.
type Due struct {
	Tick  int64
	Value int64
}

// Callback handles one event and reports whether it handled it.
type Callback func(Event) bool

type stream struct {
	kind    string
	parents []string
	a, b    int64
	emitted int64
	// Window: c values seen, d their sum. Debounce: c due tick (0 = idle), d held value.
	c, d int64
}

type entry struct {
	tick   int64
	source string
	value  int64
}

type sub struct {
	stream                 string
	cb                     Callback
	pending, dead, backlog []Event
	stall                  int64
}

// Client is a connection to the store.
type Client struct {
	clock, nextEvent, nextSub int64
	streams                   map[string]*stream
	subs                      map[int64]*sub
	jam                       map[string]int64
	schedule                  []entry
	save                      string
	calls                     int
	busy                      bool
	emits                     int64
}

func fail(kind error, format string, a ...any) error {
	return fmt.Errorf("%w: %s", kind, fmt.Sprintf(format, a...))
}

func clamp(v int64) int64 {
	return max(-lim, min(lim, v))
}

func insert(list []Event, ev Event) []Event {
	i := len(list)
	for i > 0 && list[i-1].ID > ev.ID {
		i--
	}
	list = append(list, Event{})
	copy(list[i+1:], list[i:])
	list[i] = ev
	return list
}

func page(list []Event, after, limit int64) ([]Event, error) {
	if limit < 1 || limit > 100 {
		return nil, fail(ErrInvalid, "bad limit %d", limit)
	}
	out := []Event{}
	for _, e := range list {
		if int64(len(out)) == limit {
			break
		}
		if e.ID > after {
			out = append(out, e)
		}
	}
	return out, nil
}

func atoi(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func (c *Client) parse(text string) {
	for _, line := range strings.Split(text, "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		switch f[0] {
		case "clock":
			c.clock = atoi(f[1])
		case "next_event":
			c.nextEvent = atoi(f[1])
		case "next_sub":
			c.nextSub = atoi(f[1])
		case "stream":
			s := &stream{kind: f[2], emitted: atoi(f[3]), parents: []string{}}
			switch s.kind {
			case "source":
			case "merge":
				s.parents = []string{f[4], f[5]}
			case "map", "filter":
				s.parents = []string{f[4]}
				s.a, s.b = atoi(f[5]), atoi(f[6])
			default:
				s.parents = []string{f[4]}
				s.a, s.c, s.d = atoi(f[5]), atoi(f[6]), atoi(f[7])
			}
			c.streams[f[1]] = s
		case "at":
			c.schedule = append(c.schedule, entry{atoi(f[1]), f[2], atoi(f[3])})
		case "jam":
			c.jam[f[1]] = atoi(f[2])
		case "sub":
			c.subs[atoi(f[1])] = &sub{stream: f[2]}
		case "stall":
			c.subs[atoi(f[1])].stall = atoi(f[2])
		case "pending", "dead", "backlog":
			s := c.subs[atoi(f[1])]
			ev := Event{atoi(f[2]), atoi(f[3]), atoi(f[4])}
			switch f[0] {
			case "pending":
				s.pending = append(s.pending, ev)
			case "dead":
				s.dead = append(s.dead, ev)
			default:
				s.backlog = append(s.backlog, ev)
			}
		}
	}
	sort.SliceStable(c.schedule, func(i, j int) bool {
		x, y := c.schedule[i], c.schedule[j]
		if x.tick != y.tick {
			return x.tick < y.tick
		}
		return x.source < y.source
	})
	for _, s := range c.subs {
		for _, l := range [][]Event{s.pending, s.dead, s.backlog} {
			sort.Slice(l, func(i, j int) bool { return l[i].ID < l[j].ID })
		}
	}
}

func (c *Client) streamNames() []string {
	names := make([]string, 0, len(c.streams))
	for n := range c.streams {
		names = append(names, n)
	}
	sort.Strings(names)
	return names
}

func (c *Client) subIDs() []int64 {
	ids := make([]int64, 0, len(c.subs))
	for id := range c.subs {
		ids = append(ids, id)
	}
	sort.Slice(ids, func(i, j int) bool { return ids[i] < ids[j] })
	return ids
}

func (c *Client) dump() string {
	var b strings.Builder
	fmt.Fprintf(&b, "clock %d\nnext_event %d\nnext_sub %d\n", c.clock, c.nextEvent, c.nextSub)
	for _, n := range c.streamNames() {
		s := c.streams[n]
		fmt.Fprintf(&b, "stream %s %s %d", n, s.kind, s.emitted)
		switch s.kind {
		case "map", "filter":
			fmt.Fprintf(&b, " %s %d %d", s.parents[0], s.a, s.b)
		case "window", "debounce":
			fmt.Fprintf(&b, " %s %d %d %d", s.parents[0], s.a, s.c, s.d)
		case "merge":
			fmt.Fprintf(&b, " %s %s", s.parents[0], s.parents[1])
		}
		b.WriteString("\n")
	}
	jams := make([]string, 0, len(c.jam))
	for n := range c.jam {
		jams = append(jams, n)
	}
	sort.Strings(jams)
	for _, n := range jams {
		if c.jam[n] > 0 {
			fmt.Fprintf(&b, "jam %s %d\n", n, c.jam[n])
		}
	}
	for _, e := range c.schedule {
		fmt.Fprintf(&b, "at %d %s %d\n", e.tick, e.source, e.value)
	}
	for _, id := range c.subIDs() {
		s := c.subs[id]
		fmt.Fprintf(&b, "sub %d %s\n", id, s.stream)
		if s.stall > 0 {
			fmt.Fprintf(&b, "stall %d %d\n", id, s.stall)
		}
		for _, e := range s.pending {
			fmt.Fprintf(&b, "pending %d %d %d %d\n", id, e.ID, e.Tick, e.Value)
		}
		for _, e := range s.dead {
			fmt.Fprintf(&b, "dead %d %d %d %d\n", id, e.ID, e.Tick, e.Value)
		}
		for _, e := range s.backlog {
			fmt.Fprintf(&b, "backlog %d %d %d %d\n", id, e.ID, e.Tick, e.Value)
		}
	}
	return b.String()
}

// enter counts a call and refuses one made from inside a callback.
func (c *Client) enter() error {
	c.calls++
	if c.busy {
		return fail(ErrConflict, "called from inside a callback")
	}
	return nil
}

func (c *Client) done() {
	if c.save != "" && !c.busy {
		_ = os.WriteFile(c.save, []byte(c.dump()+fmt.Sprintf("calls %d\n", c.calls)), 0o644)
	}
}

func checkName(name string) error {
	if !nameRe.MatchString(name) {
		return fail(ErrInvalid, "bad stream name %q", name)
	}
	return nil
}

func checkValue(v int64) error {
	if v < -lim || v > lim {
		return fail(ErrInvalid, "bad value %d", v)
	}
	return nil
}

func (c *Client) stream(name string) (*stream, error) {
	if err := checkName(name); err != nil {
		return nil, err
	}
	s, ok := c.streams[name]
	if !ok {
		return nil, fail(ErrNotFound, "no stream %s", name)
	}
	return s, nil
}

func (c *Client) source(name string) (*stream, error) {
	s, err := c.stream(name)
	if err != nil {
		return nil, err
	}
	if s.kind != "source" {
		return nil, fail(ErrInvalid, "%s is not a source", name)
	}
	return s, nil
}

func (c *Client) sub(id int64) (*sub, error) {
	s, ok := c.subs[id]
	if !ok {
		return nil, fail(ErrNotFound, "no subscription %d", id)
	}
	return s, nil
}

func (c *Client) callBack(s *sub, ev Event) bool {
	c.busy = true
	ok := func() bool {
		defer func() { c.busy = false }()
		return s.cb(ev)
	}()
	if ok {
		s.pending = insert(s.pending, ev)
	} else {
		s.dead = insert(s.dead, ev)
	}
	return ok
}

func (c *Client) children(name string) []string {
	out := []string{}
	for _, n := range c.streamNames() {
		for _, p := range c.streams[n].parents {
			if p == name {
				out = append(out, n)
				break
			}
		}
	}
	return out
}

func (c *Client) emit(name string, value int64) {
	s := c.streams[name]
	ev := Event{c.nextEvent, c.clock, value}
	c.nextEvent++
	s.emitted++
	c.emits++
	for _, id := range c.subIDs() {
		sb := c.subs[id]
		if sb.stream != name {
			continue
		}
		if sb.cb == nil {
			sb.backlog = append(sb.backlog, ev)
		} else {
			c.callBack(sb, ev)
		}
	}
	for _, child := range c.children(name) {
		c.feed(child, value)
	}
}

func (c *Client) feed(name string, v int64) {
	s := c.streams[name]
	switch s.kind {
	case "map":
		c.emit(name, clamp(v*s.a+s.b))
	case "filter":
		if ((v%s.a)+s.a)%s.a == s.b {
			c.emit(name, v)
		}
	case "window":
		s.c++
		s.d += v
		if s.c == s.a {
			total := clamp(s.d)
			s.c, s.d = 0, 0
			c.emit(name, total)
		}
	case "debounce":
		s.c, s.d = c.clock+s.a, v
	default:
		c.emit(name, v)
	}
}

func (c *Client) due() (int64, bool) {
	best, found := int64(0), false
	for _, s := range c.streams {
		if s.kind == "debounce" && s.c > 0 && (!found || s.c < best) {
			best, found = s.c, true
		}
	}
	if len(c.schedule) > 0 && (!found || c.schedule[0].tick < best) {
		best, found = c.schedule[0].tick, true
	}
	return best, found
}

func (c *Client) runTo(target int64) int64 {
	c.emits = 0
	for {
		t, ok := c.due()
		if !ok || t > target {
			break
		}
		c.clock = t
		for _, n := range c.streamNames() {
			s := c.streams[n]
			if s.kind == "debounce" && s.c == t {
				v := s.d
				s.c, s.d = 0, 0
				c.emit(n, v)
			}
		}
		for len(c.schedule) > 0 && c.schedule[0].tick == t {
			e := c.schedule[0]
			c.schedule = c.schedule[1:]
			c.emit(e.source, e.value)
		}
	}
	c.clock = target
	return c.emits
}

// @@pu_now returns the current tick.
func (c *Client) @@pu_now() (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	return c.clock, nil
}

// @@pu_advance advances the clock by ticks and returns how many events were emitted.
func (c *Client) @@pu_advance(«ticks int64») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	if ticks < 0 || ticks > lim-c.clock {
		return 0, fail(ErrInvalid, "bad ticks %d", ticks)
	}
	return c.runTo(c.clock + ticks), nil
}

// @@pu_advance_to advances the clock to tick and returns how many events were emitted.
func (c *Client) @@pu_advance_to(«tick int64») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	if tick < c.clock || tick > lim {
		return 0, fail(ErrInvalid, "bad tick %d", tick)
	}
	return c.runTo(tick), nil
}

// @@pu_next_due returns the earliest tick at which something is due.
func (c *Client) @@pu_next_due() (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	t, ok := c.due()
	if !ok {
		return 0, fail(ErrNotFound, "nothing is due")
	}
	return t, nil
}

// @@pu_open_source creates a source.
func (c *Client) @@pu_open_source(«name string») error {
	defer c.done()
	if err := c.enter(); err != nil {
		return err
	}
	if err := checkName(name); err != nil {
		return err
	}
	if _, ok := c.streams[name]; ok {
		return fail(ErrConflict, "stream %s exists", name)
	}
	if len(c.streams) >= maxCount {
		return fail(ErrConflict, "too many streams")
	}
	c.streams[name] = &stream{kind: "source", parents: []string{}}
	return nil
}

// @@pu_publish emits a value on a source now and returns the event's id.
func (c *Client) @@pu_publish(«source string, value int64») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	if _, err := c.source(source); err != nil {
		return 0, err
	}
	if err := checkValue(value); err != nil {
		return 0, err
	}
	if c.jam[source] > 0 {
		c.jam[source]--
		return 0, fail(ErrRetryable, "source %s is jammed", source)
	}
	id := c.nextEvent
	c.emit(source, value)
	return id, nil
}

// @@pu_schedule schedules a value on a source at a later tick.
func (c *Client) @@pu_schedule(«source string, tick int64, value int64») error {
	defer c.done()
	if err := c.enter(); err != nil {
		return err
	}
	if _, err := c.source(source); err != nil {
		return err
	}
	if tick <= c.clock || tick > lim {
		return fail(ErrInvalid, "bad tick %d", tick)
	}
	if err := checkValue(value); err != nil {
		return err
	}
	i := len(c.schedule)
	for i > 0 {
		e := c.schedule[i-1]
		if e.tick < tick || (e.tick == tick && e.source <= source) {
			break
		}
		i--
	}
	c.schedule = append(c.schedule, entry{})
	copy(c.schedule[i+1:], c.schedule[i:])
	c.schedule[i] = entry{tick, source, value}
	return nil
}

// @@pu_scheduled lists a source's scheduled values in firing order.
func (c *Client) @@pu_scheduled(«source string, start int64, limit int64») ([]Due, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return nil, err
	}
	if _, err := c.source(source); err != nil {
		return nil, err
	}
	if start < 0 {
		return nil, fail(ErrInvalid, "bad start %d", start)
	}
	if limit < 1 || limit > 100 {
		return nil, fail(ErrInvalid, "bad limit %d", limit)
	}
	out := []Due{}
	seen := int64(0)
	for _, e := range c.schedule {
		if e.source != source {
			continue
		}
		seen++
		if seen > start && int64(len(out)) < limit {
			out = append(out, Due{e.tick, e.value})
		}
	}
	return out, nil
}

// @@pu_cancel_scheduled removes a source's values scheduled for a tick and returns how many.
func (c *Client) @@pu_cancel_scheduled(«source string, tick int64») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	if _, err := c.source(source); err != nil {
		return 0, err
	}
	keep := []entry{}
	for _, e := range c.schedule {
		if e.source != source || e.tick != tick {
			keep = append(keep, e)
		}
	}
	n := int64(len(c.schedule) - len(keep))
	c.schedule = keep
	return n, nil
}

func (c *Client) derive(name string, parents []string, kind string, check func() error, a, b int64) error {
	if err := c.enter(); err != nil {
		return err
	}
	if err := checkName(name); err != nil {
		return err
	}
	for _, p := range parents {
		if err := checkName(p); err != nil {
			return err
		}
	}
	for _, p := range parents {
		if _, err := c.stream(p); err != nil {
			return err
		}
	}
	if _, ok := c.streams[name]; ok {
		return fail(ErrConflict, "stream %s exists", name)
	}
	if err := check(); err != nil {
		return err
	}
	if len(c.streams) >= maxCount {
		return fail(ErrConflict, "too many streams")
	}
	c.streams[name] = &stream{kind: kind, parents: parents, a: a, b: b}
	return nil
}

// @@pu_map creates a stream of value * factor + offset.
func (c *Client) @@pu_map(«name string, parent string, factor int64, offset int64») error {
	defer c.done()
	return c.derive(name, []string{parent}, "map", func() error {
		if factor < -1000 || factor > 1000 {
			return fail(ErrInvalid, "bad factor %d", factor)
		}
		return checkValue(offset)
	}, factor, offset)
}

// @@pu_filter creates a stream of the values with a given remainder.
func (c *Client) @@pu_filter(«name string, parent string, modulus int64, remainder int64») error {
	defer c.done()
	return c.derive(name, []string{parent}, "filter", func() error {
		if modulus < 1 || modulus > 1000 {
			return fail(ErrInvalid, "bad modulus %d", modulus)
		}
		if remainder < 0 || remainder >= modulus {
			return fail(ErrInvalid, "bad remainder %d", remainder)
		}
		return nil
	}, modulus, remainder)
}

// @@pu_window creates a stream of sums of size values.
func (c *Client) @@pu_window(«name string, parent string, size int64») error {
	defer c.done()
	return c.derive(name, []string{parent}, "window", func() error {
		if size < 1 || size > 100 {
			return fail(ErrInvalid, "bad size %d", size)
		}
		return nil
	}, size, 0)
}

// @@pu_debounce creates a stream that emits a value after quiet ticks without another.
func (c *Client) @@pu_debounce(«name string, parent string, quiet int64») error {
	defer c.done()
	return c.derive(name, []string{parent}, "debounce", func() error {
		if quiet < 1 || quiet > 1000 {
			return fail(ErrInvalid, "bad quiet %d", quiet)
		}
		return nil
	}, quiet, 0)
}

// @@pu_merge creates a stream of every value of two parents.
func (c *Client) @@pu_merge(«name string, left string, right string») error {
	defer c.done()
	return c.derive(name, []string{left, right}, "merge", func() error {
		if left == right {
			return fail(ErrInvalid, "a merge needs two different parents")
		}
		return nil
	}, 0, 0)
}

// @@pu_streams returns every stream's name, ascending.
func (c *Client) @@pu_streams() ([]string, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return nil, err
	}
	return c.streamNames(), nil
}

// @@pu_kind returns a stream's kind.
func (c *Client) @@pu_kind(«name string») (string, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return "", err
	}
	s, err := c.stream(name)
	if err != nil {
		return "", err
	}
	return s.kind, nil
}

// @@pu_parents returns the streams a stream is derived from.
func (c *Client) @@pu_parents(«name string») ([]string, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return nil, err
	}
	s, err := c.stream(name)
	if err != nil {
		return nil, err
	}
	return append([]string{}, s.parents...), nil
}

// @@pu_children returns the streams derived directly from a stream, ascending.
func (c *Client) @@pu_children(«name string») ([]string, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return nil, err
	}
	if _, err := c.stream(name); err != nil {
		return nil, err
	}
	return c.children(name), nil
}

// @@pu_emitted returns how many events a stream has emitted.
func (c *Client) @@pu_emitted(«name string») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	s, err := c.stream(name)
	if err != nil {
		return 0, err
	}
	return s.emitted, nil
}

// @@pu_drop_stream deletes a stream with its scheduled values.
func (c *Client) @@pu_drop_stream(«name string») error {
	defer c.done()
	if err := c.enter(); err != nil {
		return err
	}
	if _, err := c.stream(name); err != nil {
		return err
	}
	if len(c.children(name)) > 0 {
		return fail(ErrConflict, "streams are derived from %s", name)
	}
	for _, s := range c.subs {
		if s.stream == name {
			return fail(ErrConflict, "%s has subscriptions", name)
		}
	}
	delete(c.streams, name)
	delete(c.jam, name)
	keep := []entry{}
	for _, e := range c.schedule {
		if e.source != name {
			keep = append(keep, e)
		}
	}
	c.schedule = keep
	return nil
}

// @@pu_subscribe subscribes a callback to a stream and returns the subscription's id.
func (c *Client) @@pu_subscribe(«name string, callback Callback») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	if _, err := c.stream(name); err != nil {
		return 0, err
	}
	if len(c.subs) >= maxCount {
		return 0, fail(ErrConflict, "too many subscriptions")
	}
	id := c.nextSub
	c.nextSub++
	c.subs[id] = &sub{stream: name, cb: callback}
	return id, nil
}

// @@pu_unsubscribe deletes a subscription that holds no events.
func (c *Client) @@pu_unsubscribe(«id int64») error {
	defer c.done()
	if err := c.enter(); err != nil {
		return err
	}
	s, err := c.sub(id)
	if err != nil {
		return err
	}
	if len(s.pending)+len(s.dead)+len(s.backlog) > 0 {
		return fail(ErrConflict, "subscription %d still holds events", id)
	}
	delete(c.subs, id)
	return nil
}

// @@pu_attach attaches a callback, delivers the backlog to it and returns how many it handled.
func (c *Client) @@pu_attach(«id int64, callback Callback») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	s, err := c.sub(id)
	if err != nil {
		return 0, err
	}
	if s.cb != nil {
		return 0, fail(ErrConflict, "subscription %d is attached", id)
	}
	s.cb = callback
	backlog := s.backlog
	s.backlog = nil
	n := int64(0)
	for _, ev := range backlog {
		if c.callBack(s, ev) {
			n++
		}
	}
	return n, nil
}

// @@pu_detach detaches a subscription's callback.
func (c *Client) @@pu_detach(«id int64») error {
	defer c.done()
	if err := c.enter(); err != nil {
		return err
	}
	s, err := c.sub(id)
	if err != nil {
		return err
	}
	if s.cb == nil {
		return fail(ErrConflict, "subscription %d is detached", id)
	}
	s.cb = nil
	return nil
}

// @@pu_subscriptions returns every subscription's id, ascending.
func (c *Client) @@pu_subscriptions() ([]int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return nil, err
	}
	return c.subIDs(), nil
}

// @@pu_target returns the name of the stream a subscription is on.
func (c *Client) @@pu_target(«id int64») (string, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return "", err
	}
	s, err := c.sub(id)
	if err != nil {
		return "", err
	}
	return s.stream, nil
}

// @@pu_attached reports whether a callback is attached.
func (c *Client) @@pu_attached(«id int64») (bool, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return false, err
	}
	s, err := c.sub(id)
	if err != nil {
		return false, err
	}
	return s.cb != nil, nil
}

// @@pu_pending reads the pending list after an id.
func (c *Client) @@pu_pending(«id int64, after int64, limit int64») ([]Event, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return nil, err
	}
	s, err := c.sub(id)
	if err != nil {
		return nil, err
	}
	return page(s.pending, after, limit)
}

// @@pu_ack removes the pending events up to an id and returns how many.
func (c *Client) @@pu_ack(«id int64, through int64») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	s, err := c.sub(id)
	if err != nil {
		return 0, err
	}
	keep := []Event{}
	for _, e := range s.pending {
		if e.ID > through {
			keep = append(keep, e)
		}
	}
	n := int64(len(s.pending) - len(keep))
	s.pending = keep
	return n, nil
}

// @@pu_nack moves one pending event to the dead letters.
func (c *Client) @@pu_nack(«id int64, event int64») error {
	defer c.done()
	if err := c.enter(); err != nil {
		return err
	}
	s, err := c.sub(id)
	if err != nil {
		return err
	}
	for i, e := range s.pending {
		if e.ID == event {
			s.pending = append(s.pending[:i:i], s.pending[i+1:]...)
			s.dead = insert(s.dead, e)
			return nil
		}
	}
	return fail(ErrNotFound, "event %d is not pending", event)
}

// @@pu_dead_letters reads the dead letters after an id.
func (c *Client) @@pu_dead_letters(«id int64, after int64, limit int64») ([]Event, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return nil, err
	}
	s, err := c.sub(id)
	if err != nil {
		return nil, err
	}
	return page(s.dead, after, limit)
}

// @@pu_redrive hands the dead letters to the callback again and returns how many it handled.
func (c *Client) @@pu_redrive(«id int64») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	s, err := c.sub(id)
	if err != nil {
		return 0, err
	}
	if s.cb == nil {
		return 0, fail(ErrConflict, "subscription %d is detached", id)
	}
	if s.stall > 0 {
		s.stall--
		return 0, fail(ErrRetryable, "subscription %d is stalled", id)
	}
	dead := s.dead
	s.dead = nil
	n := int64(0)
	for _, ev := range dead {
		if c.callBack(s, ev) {
			n++
		}
	}
	return n, nil
}

// @@pu_purge discards the dead letters and returns how many.
func (c *Client) @@pu_purge(«id int64») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	s, err := c.sub(id)
	if err != nil {
		return 0, err
	}
	n := int64(len(s.dead))
	s.dead = nil
	return n, nil
}

// @@pu_backlog reads the backlog after an id.
func (c *Client) @@pu_backlog(«id int64, after int64, limit int64») ([]Event, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return nil, err
	}
	s, err := c.sub(id)
	if err != nil {
		return nil, err
	}
	return page(s.backlog, after, limit)
}

// @@pu_skip_backlog discards the backlog and returns how many events it held.
func (c *Client) @@pu_skip_backlog(«id int64») (int64, error) {
	defer c.done()
	if err := c.enter(); err != nil {
		return 0, err
	}
	s, err := c.sub(id)
	if err != nil {
		return 0, err
	}
	n := int64(len(s.backlog))
	s.backlog = nil
	return n, nil
}

// Connect loads the store. It is not counted as a call.
func Connect() *Client {
	text, err := os.ReadFile(fixtureFile)
	if err != nil {
		text = nil
	}
	c := &Client{nextEvent: 1, nextSub: 1, streams: map[string]*stream{}, subs: map[int64]*sub{}, jam: map[string]int64{}, save: stateFile}
	c.parse(string(text))
	return c
}
