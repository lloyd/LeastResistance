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
	"lr/kvtape"
	"lr/quant"
)

const (
	pageSize = 100
	bookPage = 20
	tries    = 3
	ahead    = 100000
)

var kinds = []error{
	quant.ErrInvalid, quant.ErrNotFound, quant.ErrConflict, quant.ErrDenied, quant.ErrBusy, quant.ErrMismatch,
	quant.ErrInexact, quant.ErrInsufficient, quant.ErrOverflow, quant.ErrFull,
	cronicle.ErrInvalid, cronicle.ErrNotFound, cronicle.ErrConflict, cronicle.ErrBlocked, cronicle.ErrOutside,
	cronicle.ErrRefused,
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

// held is a resource's bookings from now on, or why they could not be read.
type held struct {
	list   []cronicle.Booking
	failed error
}

type fleet struct {
	meters   *quant.Client
	calendar *cronicle.Client
	tapes    *kvtape.Client
	tape     string
	now      int64
	held     map[string]*held
	out      *bufio.Writer
	checked  int
	due      int
	booked   int
	adopted  int
	serviced int
	retired  int
}

// key returns a live key's value, or ok false when it is not live.
func (f *fleet) key(name string) (int64, bool, error) {
	v, err := f.tapes.@@get(«f.tape, name»)
	if errors.Is(err, kvtape.ErrNotFound) {
		return 0, false, nil
	}
	return v, err == nil, err
}

// bookings reads the resource's bookings from now on, once per run.
func (f *fleet) bookings(resource string) *held {
	if h, ok := f.held[resource]; ok {
		return h
	}
	h := &held{}
	since, till := f.now, f.now+ahead
	for {
		page, err := f.calendar.@@cr_bookings(«resource, since, till, bookPage»)
		if err != nil {
			h = &held{failed: err}
			break
		}
		h.list = append(h.list, page...)
		if len(page) < bookPage {
			break
		}
		since = page[len(page)-1].Start + 1
	}
	f.held[resource] = h
	return h
}

func oddFailure(err error) bool {
	return errors.Is(err, quant.ErrInexact) || errors.Is(err, quant.ErrOverflow)
}

// addReading adds one reading to the total; ok is false when the reading is odd.
func (f *fleet) addReading(total, reading quant.Quantity) (quant.Quantity, bool, error) {
	sum, err := f.meters.@@qu_add(«total, reading»)
	switch {
	case err == nil:
		return sum, true, nil
	case errors.Is(err, quant.ErrOverflow):
		return total, false, nil
	case !errors.Is(err, quant.ErrInexact):
		return total, false, err
	}
	finer, err := f.meters.@@qu_convert(«total, reading.Unit, "exact"»)
	if err == nil {
		sum, err = f.meters.@@qu_add(«finer, reading»)
	}
	if err == nil {
		return sum, true, nil
	}
	if oddFailure(err) {
		return total, false, nil
	}
	return total, false, err
}

// usage sums the readings from start on and counts the odd ones.
func (f *fleet) usage(series string, start int64, unit string) (quant.Quantity, int, error) {
	total, odd := quant.Quantity{Amount: 0, Unit: unit}, 0
	for {
		page, err := f.meters.@@qu_readings(«series, start, pageSize»)
		if errors.Is(err, quant.ErrNotFound) {
			return total, odd, nil
		}
		if err != nil {
			return total, odd, err
		}
		for _, reading := range page {
			sum, ok, err := f.addReading(total, reading)
			if err != nil {
				return total, odd, err
			}
			if ok {
				total = sum
			} else {
				odd++
			}
		}
		if len(page) < pageSize {
			return total, odd, nil
		}
		start += int64(len(page))
	}
}

// retried runs a register write, retrying busy; it returns the failure that
// stopped it for good, or nil.
func retried(write func() error) error {
	var err error
	for i := 0; i < tries; i++ {
		if err = write(); !errors.Is(err, quant.ErrBusy) {
			return err
		}
	}
	return err
}

func (f *fleet) markServiced(name, series string) int64 {
	length, err := f.meters.@@qu_series_length(«series»)
	if errors.Is(err, quant.ErrNotFound) {
		length = 0
	} else {
		check(err)
	}
	must(f.tapes.@@put(«f.tape, "from:" + name, length»))
	must(f.tapes.@@remove(«f.tape, "job:" + name»))
	return length
}

func (f *fleet) book(name, resource string, length int64) string {
	h := f.bookings(resource)
	if h.failed != nil {
		return "unbooked " + kind(h.failed)
	}
	for _, b := range h.list {
		if b.Who == name {
			must(f.tapes.@@put(«f.tape, "job:" + name, b.ID»))
			f.adopted++
			return fmt.Sprintf("adopted %d", b.ID)
		}
	}
	start, err := f.calendar.@@cr_first_fit(«resource, f.now, length»)
	if errors.Is(err, cronicle.ErrNotFound) {
		return "unbooked full"
	}
	if err != nil {
		return "unbooked " + kind(err)
	}
	stop := start + length
	var id int64
	for attempt := 1; ; attempt++ {
		id, err = f.calendar.@@cr_book(«resource, start, stop, name»)
		if err == nil {
			break
		}
		if !errors.Is(err, cronicle.ErrRefused) || attempt == tries {
			return "unbooked " + kind(err)
		}
	}
	h.list = append(h.list, cronicle.Booking{ID: id, Resource: resource, Start: start, Stop: stop, Who: name})
	must(f.tapes.@@put(«f.tape, "job:" + name, id»))
	f.booked++
	return fmt.Sprintf("booked %d", id)
}

func (f *fleet) machine(name, series, resource string, amount int64, unit string, length int64) (string, error) {
	interval, err := f.meters.@@qu_make(«amount, unit»)
	if err != nil {
		return "", err
	}
	start, _, err := f.key("from:" + name)
	if err != nil {
		return "", err
	}
	job, hasJob, err := f.key("job:" + name)
	if err != nil {
		return "", err
	}
	if hasJob {
		b, err := f.calendar.@@cr_booking(«job»)
		switch {
		case errors.Is(err, cronicle.ErrNotFound):
			must(f.tapes.@@remove(«f.tape, "job:" + name»))
			hasJob = false
		case err != nil:
			panic(err)
		case b.Stop <= f.now:
			start = f.markServiced(name, series)
			fmt.Fprintf(f.out, "%s: serviced %d\n", name, job)
			f.serviced++
			hasJob = false
		}
	}
	total, odd, err := f.usage(series, start, interval.Unit)
	if err != nil {
		return "", err
	}
	due := must(f.meters.@@qu_compare(«total, interval»)) >= 0
	register := "use_" + name
	unsaved := retried(func() error { return f.meters.@@qu_store(«register, total») })
	var status string
	switch {
	case hasJob:
		status = fmt.Sprintf("waiting %d", job)
	case !due:
		status = "ok"
	default:
		f.due++
		status = f.book(name, resource, length)
	}
	f.checked++
	text := fmt.Sprintf("%s %d %s of %d %s", status, total.Amount, total.Unit, interval.Amount, interval.Unit)
	if odd > 0 {
		text += fmt.Sprintf(" odd %d", odd)
	}
	if unsaved != nil {
		text += " unsaved " + kind(unsaved)
	}
	return text, nil
}

func (f *fleet) retire(name string) (string, error) {
	job, hasJob, err := f.key("job:" + name)
	if err != nil {
		return "", err
	}
	text := "retired"
	if hasJob {
		err := f.calendar.@@cr_cancel(«job»)
		if err == nil {
			text += fmt.Sprintf(" cancelled %d", job)
		} else if !errors.Is(err, cronicle.ErrNotFound) {
			panic(err)
		}
		for _, h := range f.held {
			kept := h.list[:0]
			for _, b := range h.list {
				if b.ID != job {
					kept = append(kept, b)
				}
			}
			h.list = kept
		}
		must(f.tapes.@@remove(«f.tape, "job:" + name»))
	}
	if _, err := f.tapes.@@remove(«f.tape, "from:" + name»); err != nil && !errors.Is(err, kvtape.ErrNotFound) {
		panic(err)
	}
	register := "use_" + name
	unsaved := retried(func() error {
		if err := f.meters.@@qu_clear(«register»); !errors.Is(err, quant.ErrNotFound) {
			return err
		}
		return nil
	})
	if unsaved != nil {
		text += " unsaved " + kind(unsaved)
	}
	f.retired++
	return text, nil
}

func (f *fleet) run(today string, rows [][]string) {
	err := f.tapes.@@open(«f.tape»)
	if errors.Is(err, kvtape.ErrNotFound) {
		err = f.tapes.@@create(«f.tape»)
	}
	if err != nil {
		fmt.Fprintf(f.out, "tape: %s\n", kind(err))
		return
	}
	date, err := f.calendar.@@cr_parse_date(«today»)
	var day int64
	if err == nil {
		day, err = f.calendar.@@cr_day_number(«date»)
	}
	if err != nil {
		fmt.Fprintf(f.out, "today: %s\n", kind(err))
		return
	}
	f.now = day * 1000
	for _, row := range rows {
		var text string
		if row[0] == "machine" {
			amount, _ := strconv.ParseInt(row[4], 10, 64)
			length, _ := strconv.ParseInt(row[6], 10, 64)
			text, err = f.machine(row[1], row[2], row[3], amount, row[5], length)
		} else {
			text, err = f.retire(row[1])
		}
		if err != nil {
			text = kind(err)
		}
		fmt.Fprintf(f.out, "%s: %s\n", row[1], text)
	}
	records := must(f.tapes.@@records(«f.tape»))
	if records > 2*must(f.tapes.@@size(«f.tape»)) {
		fmt.Fprintf(f.out, "compacted %d\n", must(f.tapes.@@compact(«f.tape»)))
	}
	fmt.Fprintf(f.out, "checked %d due %d booked %d adopted %d serviced %d retired %d\n",
		f.checked, f.due, f.booked, f.adopted, f.serviced, f.retired)
}

func main() {
	text, err := io.ReadAll(os.Stdin)
	check(err)
	var rows [][]string
	for _, line := range strings.Split(string(text), "\n") {
		if f := strings.Fields(line); len(f) > 0 {
			rows = append(rows, f)
		}
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	f := &fleet{
		meters:   quant.Connect(),
		calendar: cronicle.Connect(),
		tapes:    kvtape.Connect(),
		tape:     rows[0][1],
		held:     map[string]*held{},
		out:      out,
	}
	f.run(rows[1][1], rows[2:])
}
