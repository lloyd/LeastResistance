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

	"lr/pulse"
)

const tries = 3

func num(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func kindOf(err error) string {
	for _, k := range []error{pulse.ErrInvalid, pulse.ErrNotFound, pulse.ErrConflict, pulse.ErrRetryable} {
		if errors.Is(err, k) {
			return k.Error()
		}
	}
	panic(err)
}

// retried calls fn until it stops failing with retryable, at most tries times,
// and returns its result, the number of calls and the last error.
func retried(fn func() (int64, error)) (int64, int, error) {
	var v int64
	var err error
	for k := 1; k <= tries; k++ {
		if v, err = fn(); !errors.Is(err, pulse.ErrRetryable) {
			return v, k, err
		}
	}
	return v, tries, err
}

func main() {
	client := pulse.Connect()
	data, _ := io.ReadAll(os.Stdin)
	var out []string
	handlerFor := func(id *int64) pulse.Callback {
		return func(ev pulse.Event) bool {
			ok := ev.Value >= 0
			verdict := "fail"
			if ok {
				verdict = "ok"
			}
			out = append(out, fmt.Sprintf("got %d %d %d %s", *id, ev.ID, ev.Value, verdict))
			return ok
		}
	}

	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		a := f[1:]
		var text string
		var err error
		switch f[0] {
		case "watch":
			sub := new(int64)
			*sub, err = client.@@pu_subscribe(«a[0], handlerFor(sub)»)
			text = fmt.Sprintf("watching %s as %d", a[0], *sub)
		case "attach":
			sub := num(a[0])
			var n int64
			n, err = client.@@pu_attach(«sub, handlerFor(&sub)»)
			text = fmt.Sprintf("attached %d handled %d", sub, n)
		case "detach":
			err = client.@@pu_detach(«num(a[0])»)
			text = "detached " + a[0]
		case "status":
			sub := num(a[0])
			var target string
			var attached bool
			if target, err = client.@@pu_target(«sub»); err == nil {
				attached, err = client.@@pu_attached(«sub»)
			}
			text = fmt.Sprintf("%d on %s detached", sub, target)
			if attached {
				text = fmt.Sprintf("%d on %s attached", sub, target)
			}
		case "publish":
			var id int64
			var k int
			id, k, err = retried(func() (int64, error) { return client.@@pu_publish(«a[0], num(a[1])») })
			text = fmt.Sprintf("published %d tries %d", id, k)
		case "at":
			err = client.@@pu_schedule(«a[0], num(a[1]), num(a[2])»)
			text = "scheduled"
		case "cancel":
			var n int64
			n, err = client.@@pu_cancel_scheduled(«a[0], num(a[1])»)
			text = fmt.Sprintf("cancelled %d", n)
		case "run":
			var n int64
			n, err = client.@@pu_advance(«num(a[0])»)
			text = fmt.Sprintf("emitted %d", n)
		case "next":
			var t int64
			t, err = client.@@pu_next_due()
			text = fmt.Sprintf("next %d", t)
			if errors.Is(err, pulse.ErrNotFound) {
				text, err = "next none", nil
			}
		case "now":
			var t int64
			t, err = client.@@pu_now()
			text = fmt.Sprintf("now %d", t)
		case "redrive":
			sub := num(a[0])
			var moved int64
			var k int
			moved, k, err = retried(func() (int64, error) { return client.@@pu_redrive(«sub») })
			text = fmt.Sprintf("redriven %d moved %d tries %d", sub, moved, k)
		case "nack":
			err = client.@@pu_nack(«num(a[0]), num(a[1])»)
			text = "nacked"
		case "ack":
			var n int64
			n, err = client.@@pu_ack(«num(a[0]), math.MaxInt64»)
			text = fmt.Sprintf("acked %d", n)
		default:
			continue
		}
		switch {
		case errors.Is(err, pulse.ErrRetryable):
			text = fmt.Sprintf("gave up after %d tries", tries)
		case err != nil:
			text = "error " + kindOf(err)
		}
		out = append(out, text)
	}
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, l := range out {
		fmt.Fprintln(w, l)
	}
}
