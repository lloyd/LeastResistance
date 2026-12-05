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

func main() {
	data, _ := io.ReadAll(os.Stdin)
	client := parcelpost.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()

	for _, line := range strings.Split(string(data), "\n") {
		t := strings.TrimSpace(line)
		if t == "" {
			continue
		}
		p, err := client.@@pp_find_tracking(«t»)
		if errors.Is(err, parcelpost.ErrInvalid) {
			fmt.Fprintf(w, "%s invalid\n", t)
			continue
		}
		if errors.Is(err, parcelpost.ErrNotFound) {
			fmt.Fprintf(w, "%s unknown\n", t)
			continue
		}
		if err != nil {
			panic(err)
		}
		status, err := client.@@pp_parcel_status(«p»)
		if err != nil {
			panic(err)
		}
		head := t + " " + p + " " + status
		if status == "held" {
			reason, err := client.@@pp_hold_reason(«p»)
			if err != nil {
				panic(err)
			}
			head += " " + reason
		}
		fmt.Fprintln(w, head)
		n := int64(0)
		for {
			page, err := client.@@pp_history(«p, n, 20»)
			if err != nil {
				panic(err)
			}
			for _, e := range page {
				n++
				fmt.Fprintf(w, "  %d %s %s\n", n, e.First, e.Second)
			}
			if len(page) < 20 {
				break
			}
		}
	}
}
