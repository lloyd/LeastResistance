package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strconv"
	"strings"

	"lr/pulse"
)

func kindOf(err error) string {
	for _, k := range []error{pulse.ErrInvalid, pulse.ErrNotFound, pulse.ErrConflict, pulse.ErrRetryable} {
		if errors.Is(err, k) {
			return k.Error()
		}
	}
	panic(err)
}

func num(s string) int64 {
	v, _ := strconv.ParseInt(s, 10, 64)
	return v
}

func main() {
	client := pulse.Connect()
	data, _ := io.ReadAll(os.Stdin)
	var out []string
	last := map[int64]int64{}
	var mine []int64

	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		a := f[1:]
		var text string
		var err error
		switch f[0] {
		case "source":
			err = client.@@pu_open_source(«a[0]»)
			text = "ok"
		case "map":
			err = client.@@pu_map(«a[0], a[1], num(a[2]), num(a[3])»)
			text = "ok"
		case "filter":
			err = client.@@pu_filter(«a[0], a[1], num(a[2]), num(a[3])»)
			text = "ok"
		case "window":
			err = client.@@pu_window(«a[0], a[1], num(a[2])»)
			text = "ok"
		case "debounce":
			err = client.@@pu_debounce(«a[0], a[1], num(a[2])»)
			text = "ok"
		case "merge":
			err = client.@@pu_merge(«a[0], a[1], a[2]»)
			text = "ok"
		case "watch":
			var id int64
			watcher := func(ev pulse.Event) bool {
				out = append(out, fmt.Sprintf("got %d %d %d %d", id, ev.ID, ev.Tick, ev.Value))
				last[id] = ev.ID
				return true
			}
			id, err = client.@@pu_subscribe(«a[0], watcher»)
			if err == nil {
				mine = append(mine, id)
				text = fmt.Sprintf("watching %s as %d", a[0], id)
			}
		case "publish":
			var id int64
			id, err = client.@@pu_publish(«a[0], num(a[1])»)
			text = fmt.Sprintf("published %d", id)
		case "run":
			var n int64
			n, err = client.@@pu_advance(«num(a[0])»)
			text = fmt.Sprintf("emitted %d", n)
		default:
			continue
		}
		if err != nil {
			text = "error " + kindOf(err)
		}
		out = append(out, text)
	}
	for _, sub := range mine {
		acked := int64(0)
		if id, ok := last[sub]; ok {
			var err error
			if acked, err = client.@@pu_ack(«sub, id»); err != nil {
				panic(err)
			}
		}
		out = append(out, fmt.Sprintf("%d acked %d", sub, acked))
		if err := client.@@pu_unsubscribe(«sub»); err != nil {
			panic(err)
		}
		out = append(out, fmt.Sprintf("%d closed", sub))
	}
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, l := range out {
		fmt.Fprintln(w, l)
	}
}
