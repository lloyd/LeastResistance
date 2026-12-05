package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strings"

	"lr/parcelpost"
)

var order = []string{"created", "labeled", "in_transit", "out_for_delivery", "delivered", "held", "lost", "cancelled"}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := parcelpost.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	found := map[string]string{}
	status := map[string]string{}
	var touched []string
	seen := map[string]bool{}
	for _, line := range strings.Split(string(data), "\n") {
		f := strings.Fields(line)
		if len(f) == 0 {
			continue
		}
		t := f[0]
		if _, ok := found[t]; !ok {
			p, err := client.@@pp_find_tracking(«t»)
			switch {
			case errors.Is(err, parcelpost.ErrInvalid):
				p = "invalid"
			case errors.Is(err, parcelpost.ErrNotFound):
				p = "unknown"
			case err != nil:
				panic(err)
			}
			found[t] = p
		}
		p := found[t]
		if p == "invalid" || p == "unknown" {
			fmt.Fprintf(w, "%s %s\n", t, p)
			continue
		}
		if !seen[p] {
			seen[p] = true
			touched = append(touched, p)
		}
		var now string
		var err error
		switch f[1] {
		case "scan":
			now, err = client.@@pp_scan(«p, f[2], f[3]»)
		case "hold":
			now, err = "held", client.@@pp_hold(«p, f[2]»)
		default:
			now, err = client.@@pp_release(«p»)
		}
		switch {
		case errors.Is(err, parcelpost.ErrIllegal):
			fmt.Fprintf(w, "%s rejected\n", t)
		case errors.Is(err, parcelpost.ErrInvalid):
			fmt.Fprintf(w, "%s invalid\n", t)
		case err != nil:
			panic(err)
		default:
			status[p] = now
			fmt.Fprintf(w, "%s %s\n", t, now)
		}
	}
	for _, p := range touched {
		if _, ok := status[p]; !ok {
			s, err := client.@@pp_parcel_status(«p»)
			if err != nil {
				panic(err)
			}
			status[p] = s
		}
	}
	fmt.Fprintf(w, "summary %d\n", len(touched))
	for _, s := range order {
		n := 0
		for _, p := range touched {
			if status[p] == s {
				n++
			}
		}
		if n > 0 {
			fmt.Fprintf(w, "  %s %d\n", s, n)
		}
	}
}
