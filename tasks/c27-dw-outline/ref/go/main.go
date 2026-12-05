package main

import (
	"bufio"
	"errors"
	"fmt"
	"io"
	"os"
	"strings"

	"lr/docweave"
)

const page = 50

func names(client *docweave.Client, lines []string) []string {
	out := []string{}
	for _, line := range lines {
		if line != "*" {
			out = append(out, line)
			continue
		}
		after := ""
		for {
			got, err := client.@@dw_docs(«after, page»)
			if err != nil {
				panic(err)
			}
			out = append(out, got...)
			if len(got) < page {
				break
			}
			after = got[len(got)-1]
		}
	}
	return out
}

func walk(client *docweave.Client, name string) ([]docweave.Step, error) {
	steps := []docweave.Step{}
	after := int64(0)
	for {
		got, err := client.@@dw_walk(«name, after, page»)
		if err != nil {
			return nil, err
		}
		steps = append(steps, got...)
		if len(got) < page {
			return steps, nil
		}
		after = got[len(got)-1].ID
	}
}

type row struct {
	node   int64
	number string
	title  string
}

func outline(client *docweave.Client, name string, w io.Writer) {
	steps, err := walk(client, name)
	switch {
	case errors.Is(err, docweave.ErrInvalid):
		fmt.Fprintf(w, "%s: invalid\n", name)
		return
	case errors.Is(err, docweave.ErrNotFound):
		fmt.Fprintf(w, "%s: not_found\n", name)
		return
	case err != nil:
		panic(err)
	}
	fmt.Fprintf(w, "%s: %d nodes\n", name, len(steps))
	numbers := []string{}
	counts := []int{}
	last := map[int64]docweave.Step{}
	rows := []row{}
	paras := map[int64]int{}
	for _, s := range steps {
		last[s.Depth] = s
		switch {
		case s.Kind == "section":
			counts = counts[:min(len(counts), int(s.Depth))]
			numbers = numbers[:len(counts)]
			if len(counts) == int(s.Depth) {
				counts[len(counts)-1]++
				numbers[len(numbers)-1] = fmt.Sprint(counts[len(counts)-1])
			} else {
				counts = append(counts, 1)
				numbers = append(numbers, "1")
			}
			title, err := client.@@dw_text_of(«name, s.ID»)
			if err != nil {
				panic(err)
			}
			rows = append(rows, row{s.ID, strings.Join(numbers, "."), title})
		case s.Kind == "para" && last[s.Depth-1].Kind == "section":
			paras[last[s.Depth-1].ID]++
		}
	}
	for _, r := range rows {
		fmt.Fprintf(w, "%s %s (%d)\n", r.number, r.title, paras[r.node])
	}
}

func main() {
	data, _ := io.ReadAll(os.Stdin)
	lines := []string{}
	for _, l := range strings.Split(string(data), "\n") {
		if l != "" {
			lines = append(lines, l)
		}
	}
	client := docweave.Connect()
	w := bufio.NewWriter(os.Stdout)
	defer w.Flush()
	for _, name := range names(client, lines) {
		outline(client, name, w)
	}
}
