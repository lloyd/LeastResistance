package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/docweave"
	"lr/kvtape"
	"lr/pulse"
)

const (
	pageSize = 100
	tries    = 3
	nextKey  = "next"
)

var kinds = []error{
	pulse.ErrInvalid, pulse.ErrNotFound, pulse.ErrConflict, pulse.ErrRetryable,
	docweave.ErrInvalid, docweave.ErrNotFound, docweave.ErrConflict, docweave.ErrNesting,
	docweave.ErrBroken, docweave.ErrBusy,
	kvtape.ErrInvalid, kvtape.ErrNotFound, kvtape.ErrConflict,
}

// kind names a library failure by the sentinel it wraps, whose text is the kind.
func kind(err error) string {
	for _, k := range kinds {
		if errors.Is(err, k) {
			return k.Error()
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

func check(err error) {
	if err != nil {
		panic(err)
	}
}

type watch struct {
	sub, floor int64
	label      string
	rejected   int64
}

type config struct {
	tape, prefix, index, source string
	size, first, until          int64
	watches                     []*watch
}

func atoi(s string) int64 {
	n, err := strconv.ParseInt(s, 10, 64)
	check(err)
	return n
}

func parse(text string) config {
	var cfg config
	for _, line := range strings.Split(text, "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		switch f[0] {
		case "tape":
			cfg.tape = f[1]
		case "reports":
			cfg.prefix = f[1]
		case "index":
			cfg.index = f[1]
		case "window":
			cfg.size, cfg.first, cfg.until = atoi(f[1]), atoi(f[2]), atoi(f[3])
		case "notify":
			cfg.source = f[1]
		case "follow":
			label := strings.SplitN(line, " ", 4)[3]
			cfg.watches = append(cfg.watches, &watch{sub: atoi(f[1]), floor: atoi(f[2]), label: label})
		}
	}
	return cfg
}

func windowPrefix(end int64) string { return fmt.Sprintf("w:%012d:", end) }

func sum(evs []pulse.Event) int64 {
	var s int64
	for _, e := range evs {
		s += e.Value
	}
	return s
}

// weave builds a document with a fresh builder from start, running body on
// it, and commits; it returns what the commit returned or the failure that
// ended the attempt.
func weave(start func() (*docweave.Builder, error), body func(*docweave.Builder) error) (int64, error) {
	for build := 1; ; build++ {
		b := must(start())
		if err := body(b); err != nil {
			check(b.@@dw_abandon())
			if errors.Is(err, docweave.ErrBroken) && build < tries {
				continue
			}
			return 0, err
		}
		for attempt := 1; ; attempt++ {
			made, err := b.@@dw_commit()
			if err == nil {
				return made, nil
			}
			if !errors.Is(err, docweave.ErrBusy) || attempt == tries {
				check(b.@@dw_abandon())
				return 0, err
			}
		}
	}
}

type window struct {
	w   *watch
	evs []pulse.Event
}

type digest struct {
	cfg    config
	events *pulse.Client
	docs   *docweave.Client
	tapes  *kvtape.Client
	out    *bufio.Writer
	clock  int64
}

func (d *digest) attach() []*watch {
	var attached []*watch
	for _, w := range d.cfg.watches {
		handler := func(ev pulse.Event) bool {
			if ev.Value >= w.floor {
				return true
			}
			w.rejected++
			return false
		}
		handled, err := d.events.@@pu_attach(«w.sub, handler»)
		if err != nil {
			fmt.Fprintf(d.out, "%d: %s\n", w.sub, kind(err))
			continue
		}
		text := fmt.Sprintf("%d: attached %d", w.sub, handled)
		if len(must(d.events.@@pu_dead_letters(«w.sub, 0, 1»))) > 0 {
			text += " " + d.redrive(w.sub)
		}
		fmt.Fprintln(d.out, text)
		attached = append(attached, w)
	}
	return attached
}

func (d *digest) redrive(sub int64) string {
	for i := 0; i < tries; i++ {
		moved, err := d.events.@@pu_redrive(«sub»)
		if err == nil {
			return fmt.Sprintf("redrove %d", moved)
		}
		if !errors.Is(err, pulse.ErrRetryable) {
			panic(err)
		}
	}
	return "stalled"
}

// due reads the pending events up to tick end, no further than needed.
func (d *digest) due(sub, end int64) []pulse.Event {
	var got []pulse.Event
	var after int64
	for {
		page := must(d.events.@@pu_pending(«sub, after, pageSize»))
		for _, e := range page {
			if e.Tick <= end {
				got = append(got, e)
			}
		}
		if len(page) < pageSize || page[len(page)-1].Tick > end {
			return got
		}
		after = page[len(page)-1].ID
	}
}

func reportBody(start, end int64, report []window) func(*docweave.Builder) error {
	return func(b *docweave.Builder) error {
		from, to := strconv.FormatInt(start, 10), strconv.FormatInt(end, 10)
		if err := b.@@dw_attr(«"from", from»); err != nil {
			return err
		}
		if err := b.@@dw_attr(«"to", to»); err != nil {
			return err
		}
		for _, r := range report {
			if len(r.evs) == 0 {
				continue
			}
			if err := b.@@dw_open_section(«r.w.label»); err != nil {
				return err
			}
			sub := strconv.FormatInt(r.w.sub, 10)
			if err := b.@@dw_attr(«"sub", sub»); err != nil {
				return err
			}
			if err := b.@@dw_open_list(«false»); err != nil {
				return err
			}
			for _, e := range r.evs {
				text := fmt.Sprintf("#%d at %d: %d", e.ID, e.Tick, e.Value)
				if err := b.@@dw_item(«text»); err != nil {
					return err
				}
			}
			if err := b.@@dw_close_list(); err != nil {
				return err
			}
			total := fmt.Sprintf("total %d", sum(r.evs))
			if err := b.@@dw_para(«total»); err != nil {
				return err
			}
			if err := b.@@dw_close_section(); err != nil {
				return err
			}
		}
		return nil
	}
}

func countEvents(report []window) int64 {
	var n int64
	for _, r := range report {
		n += int64(len(r.evs))
	}
	return n
}

func (d *digest) record(end int64, report []window) {
	tape, prefix := d.cfg.tape, windowPrefix(end)
	live := map[string]int64{}
	for _, e := range must(d.tapes.@@scan(«tape, prefix, "", pageSize»)) {
		live[e.Key] = e.Value
	}
	want := []kvtape.Entry{{Key: prefix + "count", Value: countEvents(report)}}
	for _, r := range report {
		if len(r.evs) > 0 {
			want = append(want, kvtape.Entry{Key: fmt.Sprintf("%ssub:%d", prefix, r.w.sub), Value: sum(r.evs)})
		}
	}
	for _, e := range want {
		if v, ok := live[e.Key]; !ok || v != e.Value {
			key, value := e.Key, e.Value
			must(d.tapes.@@put(«tape, key, value»))
		}
	}
	must(d.tapes.@@put(«tape, nextKey, end»))
}

func (d *digest) windows(watches []*watch, start int64) (int64, int64) {
	var done, total int64
	for start+d.cfg.size <= d.cfg.until {
		end := start + d.cfg.size
		if d.clock < end {
			must(d.events.@@pu_advance_to(«end»))
			d.clock = end
		}
		due := map[int64][]pulse.Event{}
		var report []window
		for _, w := range watches {
			due[w.sub] = d.due(w.sub, end)
			var evs []pulse.Event
			for _, e := range due[w.sub] {
				if e.Tick > start {
					evs = append(evs, e)
				}
			}
			report = append(report, window{w, evs})
		}
		name := d.cfg.prefix + strconv.FormatInt(end, 10)
		exists, err := d.docs.@@dw_exists(«name»)
		how := "kept"
		if err == nil && !exists {
			begin := func() (*docweave.Builder, error) { return d.docs.@@dw_begin(«name») }
			var made int64
			made, err = weave(begin, reportBody(start, end, report))
			how = fmt.Sprintf("made %d", made)
		}
		if err != nil {
			fmt.Fprintf(d.out, "%d: %s\n", end, kind(err))
			break
		}
		d.record(end, report)
		var acked int64
		for _, w := range watches {
			if evs := due[w.sub]; len(evs) > 0 {
				through := evs[len(evs)-1].ID
				acked += must(d.events.@@pu_ack(«w.sub, through»))
			}
		}
		count := countEvents(report)
		fmt.Fprintf(d.out, "%d: %s %s events %d acked %d\n", end, name, how, count, acked)
		done++
		total += count
		start = end
	}
	return done, total
}

// listedUpto returns the root of the existing index and the END of the
// last window it lists.
func (d *digest) listedUpto(name string) (int64, int64) {
	root := must(d.docs.@@dw_root(«name»))
	kids := must(d.docs.@@dw_children(«name, root»))
	if len(kids) == 0 {
		return root, 0
	}
	last := kids[len(kids)-1]
	to, err := d.docs.@@dw_get_attr(«name, last, "to"»)
	if errors.Is(err, docweave.ErrNotFound) {
		return root, 0
	}
	check(err)
	return root, atoi(to)
}

func (d *digest) recordedAfter(upto int64) []kvtape.Entry {
	var found []kvtape.Entry
	after := ""
	for {
		page := must(d.tapes.@@scan(«d.cfg.tape, "w:", after, pageSize»))
		for _, e := range page {
			if strings.HasSuffix(e.Key, ":count") {
				if end := atoi(e.Key[2:14]); end > upto {
					found = append(found, kvtape.Entry{Key: strconv.FormatInt(end, 10), Value: e.Value})
				}
			}
		}
		if len(page) < pageSize {
			return found
		}
		after = page[len(page)-1].Key
	}
}

func (d *digest) index() {
	name := d.cfg.index
	exists, err := d.docs.@@dw_exists(«name»)
	if err != nil {
		fmt.Fprintf(d.out, "index: %s\n", kind(err))
		return
	}
	var root, upto int64
	if exists {
		root, upto = d.listedUpto(name)
	}
	fresh := d.recordedAfter(upto)
	if len(fresh) == 0 {
		fmt.Fprintf(d.out, "index %s added 0\n", name)
		return
	}
	start := func() (*docweave.Builder, error) {
		if exists {
			return d.docs.@@dw_graft(«name, root, -1»)
		}
		return d.docs.@@dw_begin(«name»)
	}
	body := func(b *docweave.Builder) error {
		for _, w := range fresh {
			text := fmt.Sprintf("%s: %d events", w.Key, w.Value)
			if err := b.@@dw_open_para(); err != nil {
				return err
			}
			if err := b.@@dw_attr(«"to", w.Key»); err != nil {
				return err
			}
			if err := b.@@dw_plain(«text»); err != nil {
				return err
			}
			if err := b.@@dw_close_para(); err != nil {
				return err
			}
		}
		return nil
	}
	if _, err := weave(start, body); err != nil {
		fmt.Fprintf(d.out, "index: %s\n", kind(err))
		return
	}
	fmt.Fprintf(d.out, "index %s added %d\n", name, len(fresh))
}

func (d *digest) notify(count int64) {
	for i := 0; i < tries; i++ {
		id, err := d.events.@@pu_publish(«d.cfg.source, count»)
		if err == nil {
			fmt.Fprintf(d.out, "notified %d\n", id)
			return
		}
		if !errors.Is(err, pulse.ErrRetryable) {
			fmt.Fprintf(d.out, "notify %s\n", kind(err))
			return
		}
	}
	fmt.Fprintln(d.out, "notify retryable")
}

func (d *digest) run() {
	tape := d.cfg.tape
	err := d.tapes.@@open(«tape»)
	if errors.Is(err, kvtape.ErrNotFound) {
		err = d.tapes.@@create(«tape»)
	}
	if err != nil {
		fmt.Fprintf(d.out, "tape: %s\n", kind(err))
		return
	}
	start, err := d.tapes.@@get(«tape, nextKey»)
	if errors.Is(err, kvtape.ErrNotFound) {
		start = d.cfg.first
	} else {
		check(err)
	}
	fmt.Fprintf(d.out, "start %d\n", start)
	d.clock = must(d.events.@@pu_now())
	watches := d.attach()
	done, total := d.windows(watches, start)
	d.index()
	if total > 0 {
		d.notify(total)
	}
	var rejected int64
	for _, w := range watches {
		rejected += w.rejected
	}
	fmt.Fprintf(d.out, "reported %d windows %d events rejected %d\n", done, total, rejected)
}

func main() {
	text, err := io.ReadAll(os.Stdin)
	check(err)
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	d := &digest{
		cfg:    parse(string(text)),
		events: pulse.Connect(),
		docs:   docweave.Connect(),
		tapes:  kvtape.Connect(),
		out:    out,
	}
	d.run()
}
