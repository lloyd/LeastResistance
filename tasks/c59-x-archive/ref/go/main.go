package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/kvtape"
	"lr/pulse"
)

const (
	uptoKey  = "upto"
	pageSize = 100
)

var kinds = []struct {
	err  error
	name string
}{
	{pulse.ErrInvalid, "invalid"},
	{pulse.ErrNotFound, "not_found"},
	{pulse.ErrConflict, "conflict"},
	{pulse.ErrRetryable, "retryable"},
	{kvtape.ErrInvalid, "invalid"},
	{kvtape.ErrNotFound, "not_found"},
	{kvtape.ErrConflict, "conflict"},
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

func eventKey(id int64) string { return fmt.Sprintf("e:%010d", id) }

// retried repeats fn while it fails with retryable.
func retried(fn func() (int64, error)) (int64, error) {
	for {
		v, err := fn()
		if !errors.Is(err, pulse.ErrRetryable) {
			return v, err
		}
	}
}

type archiver struct {
	events    *pulse.Client
	tapes     *kvtape.Client
	batchSize int
}

// dropTail removes the event puts after the watermark and returns how many.
func (a *archiver) dropTail(tape string, watermark int64) int64 {
	var tail int64
	after := eventKey(watermark)
	for {
		got := must(a.tapes.@@scan(«tape, "e:", after, pageSize»))
		tail += int64(len(got))
		if len(got) < pageSize {
			break
		}
		after = got[len(got)-1].Key
	}
	if tail > 0 {
		end := must(a.tapes.@@records(«tape»)) - tail
		must(0, a.tapes.@@rewind(«tape, end»))
	}
	return tail
}

func (a *archiver) pendingEvents(sub int64) []pulse.Event {
	var items []pulse.Event
	var after int64
	for {
		got := must(a.events.@@pu_pending(«sub, after, pageSize»))
		items = append(items, got...)
		if len(got) < pageSize {
			return items
		}
		after = got[len(got)-1].ID
	}
}

// prepare attaches the subscription and makes sure the tape exists.
func (a *archiver) prepare(sub int64, tape string) error {
	handler := func(pulse.Event) bool { return true }
	if _, err := a.events.@@pu_attach(«sub, handler»); err != nil {
		return err
	}
	err := a.tapes.@@open(«tape»)
	if errors.Is(err, kvtape.ErrNotFound) {
		err = a.tapes.@@create(«tape»)
	}
	return err
}

// drain returns the text after "SUB: " and how many events were written.
func (a *archiver) drain(sub int64, tape string) (string, int64) {
	if err := a.prepare(sub, tape); err != nil {
		return kind(err), 0
	}
	if len(must(a.events.@@pu_dead_letters(«sub, 0, 1»))) > 0 {
		must(retried(func() (int64, error) { return a.events.@@pu_redrive(«sub») }))
	}
	watermark, err := a.tapes.@@get(«tape, uptoKey»)
	if errors.Is(err, kvtape.ErrNotFound) {
		watermark, err = 0, nil
	}
	must(0, err)
	dropped := a.dropTail(tape, watermark)
	var fresh []pulse.Event
	old := false
	for _, e := range a.pendingEvents(sub) {
		if e.ID <= watermark {
			old = true
		} else {
			fresh = append(fresh, e)
		}
	}
	var acked int64
	if old {
		acked += must(a.events.@@pu_ack(«sub, watermark»))
	}
	for i := 0; i < len(fresh); i += a.batchSize {
		batch := fresh[i:min(i+a.batchSize, len(fresh))]
		for _, e := range batch {
			key := eventKey(e.ID)
			must(a.tapes.@@put(«tape, key, e.Value»))
		}
		watermark = batch[len(batch)-1].ID
		must(a.tapes.@@put(«tape, uptoKey, watermark»))
		acked += must(a.events.@@pu_ack(«sub, watermark»))
	}
	return fmt.Sprintf("dropped %d wrote %d acked %d at %d", dropped, len(fresh), acked, watermark), int64(len(fresh))
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	var lines [][]string
	for _, line := range strings.Split(string(data), "\n") {
		if f := strings.Fields(line); len(f) > 0 {
			lines = append(lines, f)
		}
	}
	out := bufio.NewWriter(os.Stdout)
	defer out.Flush()
	batchSize, _ := strconv.Atoi(lines[0][1])
	source := lines[1][1]
	a := &archiver{events: pulse.Connect(), tapes: kvtape.Connect(), batchSize: batchSize}
	var total int64
	for _, f := range lines[2:] {
		sub, _ := strconv.ParseInt(f[1], 10, 64)
		text, wrote := a.drain(sub, f[2])
		fmt.Fprintf(out, "%s: %s\n", f[1], text)
		total += wrote
		if wrote == 0 {
			continue
		}
		id, err := retried(func() (int64, error) { return a.events.@@pu_publish(«source, wrote») })
		if err != nil {
			fmt.Fprintf(out, "notify %s\n", kind(err))
		} else {
			fmt.Fprintf(out, "notified %d\n", id)
		}
	}
	fmt.Fprintf(out, "archived %d\n", total)
}
